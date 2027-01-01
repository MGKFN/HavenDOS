#!/usr/bin/env python3
"""browser_09219.py -- Haven Browser comes with HavenDOS, on an installed system.

  python3 harness/browser_09219.py <havendos.elf> <installed.img[.gz]> [--only=life,old,cut,use] [--port=N] [--password=...]

<installed.img> is the disk of an installed HavenDOS with one account; it is
copied, and <havendos.elf> goes on the copy, as an update would do. With a
64-bit kernel: HAVENDOS_QEMU=qemu-system-x86_64.

  life   the first start has the browser; it opens in ring 3 and shows a page
         of this PC; removed, it is not back at the next start; `app add`ed or
         not, nothing else of APPS changes
  old    an older browser (0.1.0, as the Beta had it) is replaced at the
         first start, and its DATA stays; a newer one is left alone
  cut    a start that was cut off halfway: APP.INF is there, the program is not
  use    what somebody does with it: a link, a second tab, a form, back, a
         bookmark that is there after a restart, a big page, a download on the
         disk, a server that never answers (the desktop goes on)
  https  a good certificate, one nobody signed, one for another site. Not in the
         default: the kernel must trust the test authority, see https_0912.py

SHOTS=<dir> keeps pictures. Needs mtools."""
import gzip
import io
import http.server
import os
import re
import shutil
import ssl
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                       # noqa: E402
import windows_099 as W9               # noqa: E402
from PIL import Image, ImageChops                  # noqa: E402


def opt(name, default=""):
    return next((a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--%s=" % name)), default)


if len(sys.argv) < 3:
    sys.exit(__doc__)
ELF, BASE = sys.argv[1:3]
PORT = opt("port", "19200")
WORK = "/tmp/hd_browser_%s" % PORT
SHOTS = os.environ.get("SHOTS")
VERSION = re.search(r'"version": "([^"]+)"', open(os.path.join(ROOT, "apps/havenweb/app.json")).read()).group(1)
AT, SIZE = max(((int(a, 16), int(n, 16)) for a, n in re.findall(
    r"^([0-9a-f]+) ([0-9a-f]+) . g_lines$", subprocess.check_output(["nm", "-S", ELF], text=True), re.M)), key=lambda x: x[1])
SIZE32 = os.path.getsize(os.path.join(ROOT, "apps/havenweb/build/app32.hx"))
GREEN = (20, 160, 90)
fails = 0


def check(name, ok, got=""):
    global fails
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)[-600:]), flush=True)
    fails += not ok


class Disk:
    def __init__(self, name):
        self.img = os.path.join(WORK, name + ".img")
        base = os.path.join(WORK, "base.img")
        subprocess.check_call(["cp", "--sparse=always", base, self.img])
        self.at = self.img + "@@1M"
        self.put(ELF, "/BOOT/HAVENDOS.ELF")

    def put(self, src, dst):
        subprocess.check_call(["mcopy", "-D", "o", "-i", self.at, src, "::" + dst])

    def text(self, dst, s):
        f = os.path.join(WORK, "put.txt")
        open(f, "w").write(s)
        self.put(f, dst)

    def mkdir(self, d):
        subprocess.call(["mmd", "-D", "s", "-i", self.at, "::" + d], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def read(self, p):
        r = subprocess.run(["mtype", "-i", self.at, "::" + p], capture_output=True)
        return r.stdout.decode("latin1") if r.returncode == 0 else None

    def program(self):
        """how long the program on the disk is, or None"""
        r = subprocess.run(["mtype", "-i", self.at, "::/APPS/havenweb/app32.hx"], capture_output=True)
        return len(r.stdout) if r.returncode == 0 else None

    def version(self):
        m = re.search(r"^version=(.*)$", self.read("/APPS/havenweb/APP.INF") or "", re.M)
        return m.group(1).strip() if m else None


class Run:
    """One start of the PC, signed in, with the Terminal open."""
    def __init__(self, disk, name):
        self.name = name
        self.vm = Q.Qemu(disk=disk.img, boot="c", mem=1024, usb=False, sock=WORK + "/qmp", extra=["-nic", "user,model=e1000", "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0"])

    def __enter__(self):
        self.q = self.vm.__enter__()
        t = time.time()
        while time.time() - t < 150:
            time.sleep(1.5)
            im = self.shot()
            if im.size[0] >= 1280 and im.getpixel((640, 320)) == (191, 90, 242):
                break
        else:
            check("the sign-in screen", False, self.name)
        time.sleep(2.5)
        self.q.type(opt("password", "demo1234"), settle=0.12); self.q.key("ret"); time.sleep(9)
        W9.open_app(self.q, "terminal", settle=2.5)
        return self

    def __exit__(self, *a):
        time.sleep(2)
        return self.vm.__exit__(*a)

    def line(self, s, wait=1.0):
        self.q.line(s); time.sleep(wait)

    def shot(self, name=None):
        p = WORK + "/s.ppm"
        self.q.cmd_qmp("screendump", filename=p)
        time.sleep(0.25)
        im = Image.open(p).convert("RGB")
        if name and SHOTS:
            im.save(os.path.join(SHOTS, "%s%s.png" % (opt("tag"), name)))
        return im

    def log(self):
        f = WORK + "/log.bin"
        self.q.cmd_qmp("pmemsave", val=AT, size=SIZE, filename=f)
        return "\n".join(t.decode() for t in re.findall(rb"[\x20-\x7e]{6,}", open(f, "rb").read()))


def serve():
    class H(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            body = (b"<html><head><title>Hello</title><style>.box{background:#14a05a;padding:40px;color:#fff}</style></head>"
                    b"<body><h1>A page from this PC</h1><div class='box'><p>Haven Browser came with HavenDOS.</p></div></body></html>")
            self.send_response(200)
            self.send_header("Content-Type", "text/html"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)

        def log_message(self, *a):
            seen.append(self.path)
    seen = []
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s.server_address[1], seen


LONG = "".join("<h2>Part %d</h2>\n<p>It\u2019s \u201cpart %d\u201d \u2013 caf\u00e9, na\u00efve \u2026 <a href='/part/%d'>more</a></p>\n<ul>\n<li>one</li>\n<li>two</li>\n</ul>\n" % (i, i, i) for i in range(3000))


def picture():
    b = io.BytesIO()
    Image.new("RGB", (200, 100), GREEN).save(b, "PNG")
    return b.getvalue()


PAGES = {
    "/": ("text/html; charset=utf-8", "<html><head><title>Start \u2013 caf\u00e9</title><style>@media (max-width:600px){p{color:red}} nav ul{list-style:none} nav li{display:inline-block}"
                       "body{color:#222}</style></head><body><nav><ul>\n<li><a href='/two'>Second page</a></li> <li><a href='/find'>Form</a></li>\n</ul></nav>"
                       "<h1>\u201cHello\u201d from this PC</h1><p>Dark text &rsquo;on&rsquo; a dark page &raquo; still readable &hellip;</p><img src=/pic.png></body></html>"),
    "/pic.png": ("image/png", picture()),
    "/two": ("text/html", "<title>Second</title><h1>Second page</h1>"),
    "/find": ("text/html", "<title>Form</title><form action='/found'><input name=q> <select name=c><option value=1>Denmark<option value=2>Norway</select> <input type=checkbox name=x checked> <button>Find</button></form>"),
    "/found": ("text/html", "<title>Found</title><h1>Found it</h1>"),
    "/long": ("text/html; charset=utf-8", "<title>Long</title><h1>A long page</h1>" + LONG),
    "/files/tool.bin": ("application/octet-stream", bytes(range(256)) * 4800),
}


def site(tls=None):
    """PAGES on this PC; /hang is never answered. Returns the port and what was asked for."""
    class H(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            seen.append(self.path)
            if self.path == "/hang":
                time.sleep(60); return
            kind, body = PAGES.get(self.path.split("?")[0], ("text/html", "<title>Other</title><h1>Other</h1>"))
            body = body if isinstance(body, bytes) else body.encode()
            self.send_response(200)
            self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)

        def log_message(self, *a):
            pass
    seen = []
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    if tls:
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain("/tmp/hd_https/%s.pem" % tls, "/tmp/hd_https/%s.key" % tls)
        s.socket = c.wrap_socket(s.socket, server_side=True)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s.server_address[1], seen


class Browser:
    """The browser's window in a Run, and a pointer that counts in pixels."""
    X, Y, W = 161, 96, 894                     # its inside on a 1280x800 screen

    def __init__(self, r):
        self.r, self.q = r, r.q
        r.line("ifconfig dhcp", 5)
        r.line("app open havenweb", 5)

    def go(self, url, seen=None, want=None, limit=25):
        self.q.key("ctrl", "l"); time.sleep(0.4)
        self.q.type(url + "\n", settle=0.06)
        return self.asked(seen, want, limit) if seen is not None else None

    def asked(self, seen, want, limit=25, since=0):
        """wait until the server was asked for this, and the page had time to come"""
        t = time.time()
        while time.time() - t < limit:
            if want in seen[since:]:
                time.sleep(2.5)
                return True
            time.sleep(0.2)
        return False

    def click(self, x, y, settle=0.6):
        def send(*e):
            self.q.cmd_qmp("input-send-event", events=list(e)); time.sleep(0.15)
        send(*[{"type": "abs", "data": {"axis": a, "value": int(v * 32767 / n)}} for a, v, n in (("x", self.X + x, 1280), ("y", self.Y + y, 800))])
        for down in (True, False):
            send({"type": "btn", "data": {"down": down, "button": "left"}})
        time.sleep(settle)


def use():
    port, seen = site()
    at = "http://10.0.2.2:%d" % port
    d = Disk("use")
    with Run(d, "use") as r:
        b = Browser(r)
        check("a page opens", b.go(at + "/", seen, "/"), seen)
        im = r.shot("use-1-page")
        n = sum(c for c, k in im.getcolors(1 << 22) if k == GREEN)
        check("... with its picture", n == 200 * 100 and "/pic.png" in seen, (n, seen, r.log()))
        b.click(75, 108)
        check("a click on a link opens it", b.asked(seen, "/two"), seen)
        b.q.key("alt", "left")
        time.sleep(3)
        check("back loads the page before", seen.count("/") == 2, seen)
        b.q.key("ctrl", "d"); time.sleep(1)
        b.q.key("ctrl", "t"); time.sleep(1)
        check("a second tab", b.go(at + "/find", seen, "/find"), seen)
        b.click(60, 105)
        b.q.type("blue sky", settle=0.06); time.sleep(0.5)
        r.shot("use-2-form")
        b.q.key("ret")
        check("a form is sent", b.asked(seen, "/found?q=blue%20sky&c=1&x=on"), seen)
        r.shot("use-3-found")
        t = time.time()
        check("a page of %d KB" % (len(PAGES["/long"][1].encode()) // 1024), b.go(at + "/long", seen, "/long"), seen)
        r.shot("use-4-long")
        b.q.key("end"); time.sleep(3)
        r.shot("use-5-long-end")
        check("a file", b.go(at + "/files/tool.bin", seen, "/files/tool.bin"), seen)
        r.shot("use-6-file")
        b.q.key("ret"); time.sleep(2)
        r.shot("use-7-save")
        b.q.key("ret"); time.sleep(6)
        r.shot("use-8-saved")
        check("a server that does not answer is asked", b.go(at + "/hang", seen, "/hang"), seen)
        was = r.shot()
        r.q.key("meta_l"); time.sleep(1.5)
        now = r.shot("use-9-hang")
        check("the desktop goes on while a server does not answer", ImageChops.difference(was.crop((10, 190, 640, 720)), now.crop((10, 190, 640, 720))).getbbox() is not None)
        r.q.key("esc"); time.sleep(1)
        b.click(871, -16); time.sleep(2)          # the window's X, while it still waits
        r.shot("use-9-closed")
        check("... and the browser can be closed then", "app havenweb: ended" in r.log(), r.log())
    size = len(PAGES["/files/tool.bin"][1])
    got = subprocess.run(["mtype", "-i", d.at, "::/HOME/demo/tool.bin"], capture_output=True).stdout
    check("the file of %d KB is on the disk, whole" % (size // 1024), got == PAGES["/files/tool.bin"][1], len(got))
    with Run(d, "again") as r:
        b = Browser(r)
        r.shot("use-10-start")
        n = len(seen)
        b.click(300, 343)
        check("the bookmark is there after a restart, and opens", b.asked(seen, "/", since=n), seen[n:])
        r.shot("use-11-bookmark")


def https():
    good, seen = site("good")
    self_signed, no1 = site("selfsigned")
    other, no2 = site("othername")
    d = Disk("https")
    with Run(d, "https") as r:
        b = Browser(r)
        check("HTTPS with a good certificate", b.go("https://10.0.2.2:%d/" % good, seen, "/"), seen)
        r.shot("https-1-good")
        b.go("https://10.0.2.2:%d/" % self_signed); time.sleep(6)
        r.shot("https-2-self-signed")
        b.go("https://10.0.2.2:%d/" % other); time.sleep(6)
        r.shot("https-3-other-site")
        check("the other two are never asked for a page", not no1 and not no2, (no1, no2))


def life():
    port, seen = serve()
    d = Disk("life")
    with Run(d, "first") as r:
        check("the first start puts the browser there", "installed havenweb " + VERSION in r.log(), r.log())
        r.line("ifconfig dhcp", 5)
        r.line("app open havenweb", 5)
        r.shot("browser-start")
        r.q.key("ctrl", "l"); time.sleep(0.6)
        r.q.type("http://10.0.2.2:%d/\n" % port, settle=0.1); time.sleep(6)
        im = r.shot("browser-page")
        n = sum(c for c, k in im.getcolors(1 << 22) if max(abs(k[i] - GREEN[i]) for i in range(3)) < 6)
        log = r.log()
        check("it runs in ring 3, as an app", "applib: run havenweb" in log and re.search(r"app havenweb: .*loaded.*ring 3", log), log)
        check("it shows a page", n > 8000 and len(seen) > 0, (n, seen))
    check("the disk has it, and the note", d.version() == VERSION and (d.read("/APPS/BUNDLED") or "").strip() == VERSION, (d.version(), d.read("/APPS/BUNDLED")))
    with Run(d, "second") as r:
        check("the second start leaves it alone", "installed havenweb" not in r.log())
        r.line("app remove havenweb", 3)
    check("it can be removed", d.version() is None, d.version())
    with Run(d, "third") as r:
        r.line("app", 1.5)
        r.shot("removed")
        check("removed, it is not back at the next start", "installed havenweb" not in r.log(), r.log())
    check("... nor on the disk", d.version() is None, d.version())


def old():
    for have, want in (("0.1.0", VERSION), ("9.0", "9.0")):
        d = Disk("old")
        for p in ("/APPS", "/APPS/havenweb", "/APPS/havenweb/DATA"):
            d.mkdir(p)
        d.text("/APPS/havenweb/APP.INF", "name=Haven Browser\nversion=%s\nauthor=Tech Haven Studios\ncategory=Apps\nmain=app32.hx\nmin=0.9.21\nnet=1\nkind=native\n" % have)
        d.text("/APPS/havenweb/app32.hx", "old")
        d.text("/APPS/havenweb/DATA/bookmark.txt", "mine")
        with Run(d, "old") as r:
            log = r.log()
        check("%s becomes %s" % (have, want), d.version() == want, (d.version(), log))
        check("... and what the person had in it stays", d.read("/APPS/havenweb/DATA/bookmark.txt") == "mine")
        check("... its program is %s" % ("new" if have != want else "the same"), d.program() == (3 if have == want else SIZE32), d.program())


def cut():
    d = Disk("cut")
    d.mkdir("/APPS"); d.mkdir("/APPS/havenweb")
    d.text("/APPS/havenweb/APP.INF", "name=Haven Browser\nversion=%s\nauthor=Tech Haven Studios\ncategory=Apps\nmain=app32.hx\nmin=0.9.21.8\nnet=1\nkind=native\n" % VERSION)
    with Run(d, "cut") as r:
        log = r.log()
    check("half a browser is put there again, whole", d.program() == SIZE32 and (d.read("/APPS/BUNDLED") or "").strip() == VERSION, (d.program(), log))


def main():
    shutil.rmtree(WORK, ignore_errors=True); os.makedirs(WORK)
    if SHOTS:
        os.makedirs(SHOTS, exist_ok=True)
    base = os.path.join(WORK, "base.img")
    if BASE.endswith(".gz"):
        with gzip.open(BASE) as f, open(base, "wb") as g:
            shutil.copyfileobj(f, g)
    else:
        os.symlink(os.path.abspath(BASE), base)
    for n in opt("only", "life,old,cut,use").split(","):
        print(n, flush=True)
        {"life": life, "old": old, "cut": cut, "use": use, "https": https}[n]()
    shutil.rmtree(WORK, ignore_errors=True)
    print("FAILED: %d" % fails if fails else "all good")
    sys.exit(bool(fails))


main()
