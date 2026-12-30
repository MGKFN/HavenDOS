#!/usr/bin/env python3
"""retropc_09217.py -- Retro PC as an app (1.1.0), in QEMU.

  shelf    it installs from a stick, the shelf shows, FreeDOS boots and types;
           a file saved on its floppy is there the next time, "Start over"
           puts the floppy back
  mode13   BOOT OS 0.5.2's mode 13h desktop, in its own colours
  elks     ELKS's desktop, and the mouse in it
  open     a floppy opened in File Manager starts and goes on the shelf
  bridge   (0.9.21.7) `retro` with and without the app, and the disk an old
           Retro PC saved moves to the new one

  python3 harness/retropc_09217.py <havendos.elf> [--only=shelf,mode13] [--ring3] [--port=N]

<havendos.elf> is the kernel to test, of any version from 0.9.20.2; with a
64-bit one: HAVENDOS_QEMU=qemu-system-x86_64. It needs apps/retropc/build/
retropc.hap (python3 sdk/hvbuild.py apps/retropc), mtools and grub-mkrescue.
SHOTS=<dir> keeps the pictures. Run cases side by side with other ports."""
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q
import windows_099 as W9
from mouse_apps import ev
from PIL import Image, ImageChops


def opt(name, default=""):
    return next((a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--%s=" % name)), default)


ELF = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.elf"))
PORT = opt("port", "18200")
WORK = "/tmp/hd_retropc_%s" % PORT
SHOTS = os.environ.get("SHOTS")
bad = []


def check(name, ok, got=""):
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)[-300:]), flush=True)
    if not ok:
        bad.append(name)


def iso():
    out, d = os.path.join(WORK, "t.iso"), os.path.join(WORK, "iso")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d + "/boot/grub")
    shutil.copy(ELF, d + "/boot/havendos.elf")
    head = open(os.path.join(ROOT, "isodir/boot/grub/grub.cfg")).read().split("\nmenuentry", 1)[0]
    head = head.replace("set timeout=", "set timeout=1 #")
    open(d + "/boot/grub/grub.cfg", "w").write(
        head + '\nset default=0\nmenuentry "t" {\n multiboot /boot/havendos.elf mode=desktop gfx=text live demo\n boot\n}\n')
    subprocess.run(["grub-mkrescue", "-o", out, d], check=True, capture_output=True)
    return out


def stick(files):
    img = os.path.join(WORK, "stick.img")
    with open(img, "wb") as f:                 # a partition table and one FAT32 partition, as sticks have
        f.truncate(64 << 20)
        n = (64 << 11) - 2048
        f.seek(446); f.write(bytes([0, 1, 1, 0, 0x0C, 0xFE, 0xFF, 0xFF]) + (2048).to_bytes(4, "little") + n.to_bytes(4, "little"))
        f.seek(510); f.write(b"\x55\xaa")
    at = img + "@@1M"
    subprocess.run(["mformat", "-i", at, "-F", "-T", str(n), "-h", "255", "-s", "63", "-v", "STICK", "::"], check=True)
    for src, dst in files:
        subprocess.run(["mcopy", "-i", at, src, "::" + dst], check=True)
    return img


class Stop(Exception):
    pass


class Desk:
    def __init__(self, files=()):
        self.vm = Q.Qemu(iso=iso(), mem=768, usb=False, sock=WORK + "/qmp", extra=[
            "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0",
            "-drive", "if=none,id=st,format=raw,file=" + stick([(os.path.join(ROOT, "apps/retropc/build/retropc.hap"), "RETROPC.HAP"), *files]),
            "-device", "usb-storage,bus=xhci.0,drive=st"])

    def __enter__(self):
        self.q = self.vm.__enter__()
        time.sleep(float(opt("boot", "22")))
        W9.open_app(self.q, "terminal", settle=2.5)
        return self

    def __exit__(self, *a):
        return self.vm.__exit__(*a)

    def shot(self, name=None):
        p = WORK + "/s.ppm"
        self.q.cmd_qmp("screendump", filename=p)
        time.sleep(0.25)
        im = Image.open(p).convert("RGB")
        if name and SHOTS:
            im.save(os.path.join(SHOTS, "%s%s.png" % (opt("tag"), name)))
        return im

    def move(self, x, y):
        ev(self.q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                    {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
        time.sleep(0.12)

    def click(self, x, y, n=1):
        self.move(x, y)
        for _ in range(n):
            for down in (True, False):
                ev(self.q, [{"type": "btn", "data": {"down": down, "button": "left"}}])
                time.sleep(0.1)

    def line(self, s, wait=1.0):
        self.q.line(s)
        time.sleep(wait)

    def install(self):
        self.line("app add /USB/RETROPC.HAP", 5)
        self.q.key("y"); time.sleep(0.3); self.q.key("ret"); time.sleep(6)
        if "--ring3" in sys.argv:
            self.line("app ring3 retropc on", 1.5)
        self.shot("installed")

    def open(self):
        """opens it, and stops the case if what is in front is still the Terminal"""
        before = self.shot()
        self.line("app open retropc", 5)
        im = self.shot("shelf")
        ok = differ(before, im) > 100000
        check("the app is installed and opens", ok, differ(before, im))
        if not ok:
            raise Stop


def colours(im, box=(0, 40, 1280, 760)):
    return {c: n for n, c in im.crop(box).getcolors(1 << 20)}


def differ(a, b):
    from PIL import ImageChops
    d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 24 else 0)
    return sum(d.histogram()[255:])


def shelf():
    with Desk() as d:
        d.install()
        d.open()
        d.q.key("ret"); time.sleep(12)
        a = d.shot("freedos")
        d.q.type("echo kept > new.txt\n", settle=0.08); time.sleep(2)
        d.q.type("dir *.txt\n", settle=0.08); time.sleep(3)
        b = d.shot("freedos-dir")
        check("FreeDOS boots, takes keys and writes its floppy", differ(a, b) > 1500, differ(a, b))
        d.q.key("f4"); time.sleep(2.5)
        im = d.shot("shelf-again")
        d.q.key("ret"); time.sleep(12)
        d.q.type("cls\n", settle=0.08); time.sleep(1); a = d.shot()
        d.q.type("type new.txt\n", settle=0.08); time.sleep(2)
        kept = d.shot("freedos-kept")
        d.q.type("invaders\n", settle=0.08); time.sleep(5); d.shot("invaders")
        d.q.key("spc"); time.sleep(4)
        im = d.shot("invaders-game")
        check("INVADERS plays, in its colours", colours(im).get((255, 85, 85), 0) > 3000, sorted(colours(im).items(), key=lambda t: -t[1])[:8])
        d.q.key("f4"); time.sleep(2)
        d.q.key("delete"); time.sleep(1); d.shot("start-over")
        d.q.key("ret"); time.sleep(1.5); d.q.key("ret"); time.sleep(12)
        d.q.type("cls\n", settle=0.08); time.sleep(1)
        d.q.type("type new.txt\n", settle=0.08); time.sleep(2)
        gone = d.shot("freedos-new")
        check("what was saved is there again, and gone after Start over", differ(kept, gone) > 100 and differ(a, kept) > 300, (differ(kept, gone), differ(a, kept)))


def mode13():
    with Desk() as d:
        d.install()
        d.open()
        for _ in range(6):
            d.q.key("right"); time.sleep(0.15)
        d.q.key("ret"); time.sleep(2); d.shot("bootos-menu")
        d.q.key("down"); time.sleep(0.2); d.q.key("down"); time.sleep(0.2)
        d.q.key("ret"); time.sleep(5)
        # an emulator in an emulator: minutes. Its login has a light grey bar at the top, and stays the same
        a, t0 = d.shot(), time.time()
        while time.time() - t0 < float(opt("bootos", "900")):
            time.sleep(12); b = d.shot("bootos-login")
            grey = sum(n for k, n in colours(b).items() if all(abs(v - 170) < 4 for v in k))
            if differ(a, b) < 60 and grey > 15000:
                break
            a = b
        print("  (its login after %d s)" % (time.time() - t0), flush=True)
        for ch in "bootos\n":
            d.q.type(ch); time.sleep(0.6)
        time.sleep(2)
        for ch in "1234\n":
            d.q.type(ch); time.sleep(0.6)
        for _ in range(12):
            time.sleep(8); c = colours(d.shot("bootos-mode13"))
            if sum(n for k, n in c.items() if k[2] > 180 and k[0] < 60 and k[1] < 110) > 8000:
                break
        want = [(32, 85, 202), (40, 48, 93), (210, 210, 218)]
        near = [sum(n for k, n in c.items() if max(abs(k[i] - w[i]) for i in range(3)) < 14) for w in want]
        check("BOOT OS shows its mode 13h desktop", min(near) > 8000, (near, sorted(c.items(), key=lambda t: -t[1])[:8]))
        d.q.key("f4"); time.sleep(2); d.shot("bootos-left")


def elks():
    with Desk() as d:
        d.install()
        d.open()
        d.q.key("right"); time.sleep(0.3); d.q.key("ret"); time.sleep(float(opt("elks", "14")))
        d.shot("elks-login")
        d.q.type("nxstart\n", settle=0.12); time.sleep(16)
        a = d.shot("elks-desktop")
        for i in range(24):
            d.move(500 + i * 6, 420 + i * 4)
        n = 0
        for i in range(8):                      # slow in an emulator in an emulator
            time.sleep(2); b = d.shot("elks-mouse"); n = differ(a, b)
            print("  ", i, n, ImageChops.difference(a, b).getbbox(), flush=True)
        check("ELKS's desktop runs, and its arrow follows the mouse", len(colours(a)) > 3 and 40 < n < 6000, n)


def opening():
    from_ = os.path.join(ROOT, "apps/retropc/mikeos.img")
    with Desk([(from_, "MYDISK.IMG")]) as d:
        d.install()
        d.line("cp /USB/MYDISK.IMG /HOME/guest/MYDISK.IMG", 4)
        W9.open_app(d.q, "file manager", settle=3); d.shot("files")
        d.q.key("home"); time.sleep(0.3)
        d.q.key("down"); time.sleep(0.4); d.q.key("ret"); time.sleep(9)
        im = d.shot("own")
        check("a floppy from File Manager starts", sum(n for k, n in colours(im).items() if k[2] > 200 and k[0] < 100 and k[1] < 100) > 100000)
        d.q.key("f4"); time.sleep(2); d.shot("own-shelf")


def bridge():
    hdd = WORK + "/kdos.hdd"
    open(hdd, "wb").write(b"\0" * (9 * 512) + b"HELLO FROM THE OLD RETRO PC".ljust(512, b"\0") + b"\0" * (506 * 1016))
    data = open(hdd, "rb").read()[:16 * 63 * 512]
    open(hdd, "wb").write(data)
    with Desk([(hdd, "KDOS11B.HDD")]) as d:
        d.line("mkdir /RETRO"); d.line("cp /USB/KDOS11B.HDD /RETRO/KDOS11B.HDD", 2)
        d.line("retro", 3); d.shot("bridge-none")
        d.q.key("esc"); time.sleep(1.5)
        W9.open_app(d.q, "terminal", settle=2.5)
        d.install()
        d.line("retro", 6); d.shot("bridge-open")
        d.q.key("esc"); time.sleep(2)
        # the disk went along: two files are listed, where `ls` on a missing folder has one red line
        d.line("cls"); d.line("ls /APPS/retropc/DATA", 1.5); im = d.shot("bridge-moved")
        n = sum(c for c, k in im.crop((0, 130, 180, 185)).getcolors(1 << 20) if k[1] > 150 and k[0] < 160)
        check("K-DOS's disk from the old Retro PC is in the app", n > 200, n)


CASES = {"shelf": shelf, "mode13": mode13, "elks": elks, "open": opening, "bridge": bridge}


def main():
    os.makedirs(WORK, exist_ok=True)
    if SHOTS:
        os.makedirs(SHOTS, exist_ok=True)
    for n in opt("only", "shelf,mode13,elks,open").split(","):
        print("retropc: " + n, flush=True)
        try:
            CASES[n]()
        except Stop:
            pass
    print("retropc: %s" % ("all good" if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


main()
