#!/usr/bin/env python3
"""Build the browser demo for techhavenstudios.com/products/havendos/demo/.

    python3 tools/webdemo/build_webdemo.py OUT_DIR

Needs: a built isodir/boot/havendos.elf, grub-mkrescue, node + npm (for
the v86 package), Python Playwright with Chromium, and the zstandard
module (pip install playwright zstandard).

What it makes in OUT_DIR, ready to upload as one folder:
  index.html          the page (from tools/webdemo/index.html)
  libv86.js v86.wasm  the emulator (npm package "v86", BSD-2)
  bios/               SeaBIOS and its VGA BIOS (LGPL-3, from the v86 repo)
  havendos.iso        a demo ISO: one GRUB entry, no wait,
                      `mode=desktop gfx=text demo quiet`
  state.bin.zst       that ISO's machine, saved at the desktop, so the page
                      starts in seconds instead of booting for ~35
  poster.png          the desktop, for the start screen

The saved state only fits THIS iso, THESE bios files and the memory size
in index.html. Rebuild the whole folder for every release.
"""
import http.server, os, shutil, subprocess, sys, tempfile, threading, time, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
BIOS = "https://raw.githubusercontent.com/copy/v86/master/bios/"

GRUB = """# HavenDOS web demo. One entry, no wait.
insmod all_video
insmod gfxterm
set gfxmode=1280x800,1024x768,auto
set gfxpayload=keep
set timeout=0
set default=0
menuentry "HavenDOS web demo" {
    multiboot /boot/havendos.elf mode=desktop gfx=text demo quiet
    boot
}
"""


class RangeHandler(http.server.SimpleHTTPRequestHandler):
    """http.server with byte ranges -- the page reads the ISO with them."""
    def log_message(self, *a): pass

    def send_head(self):
        rng = self.headers.get("Range")
        path = self.translate_path(self.path)
        if not rng or not os.path.isfile(path):
            return super().send_head()
        size = os.path.getsize(path)
        a, b = rng.replace("bytes=", "").split("-")
        a = int(a); b = int(b) if b else size - 1
        f = open(path, "rb"); f.seek(a)
        self.send_response(206)
        self.send_header("Content-Type", self.guess_type(path))
        self.send_header("Content-Range", f"bytes {a}-{b}/{size}")
        self.send_header("Content-Length", str(b - a + 1))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()
        self.wfile.write(f.read(b - a + 1)); f.close()
        return None


def serve(d):
    h = lambda *a, **k: RangeHandler(*a, directory=d, **k)
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), h)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s


def main():
    out = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "webdemo-out")
    os.makedirs(os.path.join(out, "bios"), exist_ok=True)

    # 1. the demo ISO
    elf = os.path.join(ROOT, "isodir", "boot", "havendos.elf")
    with tempfile.TemporaryDirectory() as t:
        os.makedirs(os.path.join(t, "boot", "grub"))
        shutil.copy(elf, os.path.join(t, "boot"))
        open(os.path.join(t, "boot", "grub", "grub.cfg"), "w").write(GRUB)
        subprocess.run(["grub-mkrescue", "-o", os.path.join(out, "havendos.iso"), t],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    # 2. the emulator and its BIOS
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(["npm", "init", "-y"], cwd=t, check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["npm", "i", "v86"], cwd=t, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        b = os.path.join(t, "node_modules", "v86")
        shutil.copy(os.path.join(b, "build", "libv86.js"), out)
        shutil.copy(os.path.join(b, "build", "v86.wasm"), out)
        if os.path.exists(os.path.join(b, "LICENSE")):
            shutil.copy(os.path.join(b, "LICENSE"), os.path.join(out, "LICENSE-v86.txt"))
    for f in ("seabios.bin", "vgabios.bin"):
        urllib.request.urlretrieve(BIOS + f, os.path.join(out, "bios", f))

    # 3. the page, with the ISO's size (async reads need it)
    iso_size = os.path.getsize(os.path.join(out, "havendos.iso"))
    page = open(os.path.join(HERE, "index.html")).read()
    page = page.replace("const ISO_SIZE = 0;", f"const ISO_SIZE = {iso_size};")
    import re
    ver = re.search(r"#define HAVENDOS_VER_NUM\s+\"([^\"]+)\"", open(os.path.join(ROOT, "include", "version.h")).read()).group(1)
    page = page.replace('id="ver">v0.9.15.21 Beta', f'id="ver">v{ver} Beta')
    open(os.path.join(out, "index.html"), "w").write(page)

    # 4. boot it once, headless, and save the machine at the desktop
    from playwright.sync_api import sync_playwright
    import zstandard
    boot = """<!doctype html><body style="margin:0"><div id="sc"><div></div><canvas></canvas></div>
<script src="libv86.js"></script><script>
window.emu = new V86({ wasm_path:"v86.wasm", memory_size:128*1024*1024, vga_memory_size:16*1024*1024,
  screen_container:document.getElementById("sc"), bios:{url:"bios/seabios.bin"},
  vga_bios:{url:"bios/vgabios.bin"}, cdrom:{url:"havendos.iso", async:true, size:%d},
  autostart:true, disable_speaker:true });
</script></body>""" % iso_size
    open(os.path.join(out, "_boot.html"), "w").write(boot)
    srv = serve(out)
    try:
        with sync_playwright() as p:
            br = p.chromium.launch(args=["--no-sandbox"])
            pg = br.new_page(viewport={"width": 1280, "height": 800})
            pg.goto(f"http://127.0.0.1:{srv.server_address[1]}/_boot.html")
            pg.wait_for_timeout(50_000)                   # ~35 s to the desktop, plus margin
            pg.mouse.move(900, 500); pg.wait_for_timeout(1500)
            pg.screenshot(path=os.path.join(out, "poster.png"))
            data = pg.evaluate("""async () => { const st = new Uint8Array(await emu.save_state());
                let s = ''; for (let i = 0; i < st.length; i += 32768)
                  s += String.fromCharCode.apply(null, st.subarray(i, i + 32768));
                return btoa(s); }""")
            br.close()
    finally:
        srv.shutdown()
        os.remove(os.path.join(out, "_boot.html"))
    import base64
    raw = base64.b64decode(data)
    z = zstandard.ZstdCompressor(level=19, threads=2).compress(raw)
    open(os.path.join(out, "state.bin.zst"), "wb").write(z)
    shutil.copy(os.path.join(HERE, "README.txt"), out)
    print(f"web demo in {out}: state {len(raw)//1024} KB -> {len(z)//1024} KB, iso {iso_size//1024} KB")


if __name__ == "__main__":
    main()
