#!/usr/bin/env python3
"""fixes_09212.py -- Settings and System from the Terminal, the number pad.

  open     `open matrix`, `open updates`, `settings sound`, `sysinfo network`:
           each in a window of its own, and the Terminal is still text after
  pad      the number pad: with Num Lock on and off, and its light, on a USB
           keyboard in a machine without PS/2, and on a PS/2 one
  hd       a 1920x1080 panel, which starts at 125%: the Terminal keeps what
           its commands print, and the desktop its layout. QEMU's 1280x800
           is exactly 80x25 and shows neither bug

  python3 harness/fixes_09212.py [havendos.iso] [--only=open,pad,hd] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures.
At most two at once: with more, keys arrive before the windows do."""
import os
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fixes_0922 as F
from PIL import Image, ImageChops

A, O, P, W9, X = F.A, F.O, F.P, F.W9, F.X


def opened():
    img, vm = X.boot("open")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "open")
        W9.open_app(q, "terminal", settle=3)
        if "-i" in sys.argv:
            return O.talk(d)
        see = lambda n: Image.open(d.shot(n)).convert("RGB")
        # the Terminal's text and title, without the last line (the caret blinks)
        same = lambda a, b, box: ImageChops.difference(a.crop(box), b.crop(box)).getbbox() is None
        for cmd in ("open matrix", "open updates", "settings sound", "sysinfo network"):
            n = cmd.replace(" ", "-")
            q.line("cls"); q.line("ver"); time.sleep(1); before = see(n + "-before")
            q.line(cmd); time.sleep(4); during = see(n)
            # a second window: the Terminal's title bar is not the one in front
            A.check("%s: a window of its own" % cmd, not same(before, during, (0, 0, 700, 30)) and not same(before, during, (300, 740, 700, 799)))
            if "sysinfo" not in cmd:
                q.key("esc"); time.sleep(0.7)                 # Settings: from the page to the list
            q.key("esc"); time.sleep(2); after = see(n + "-closed")
            A.check("  ... and the Terminal has its text again", same(before, after, (0, 32, 700, 120)))
            q.line("ver"); time.sleep(1)
            A.check("  ... and takes more", not same(after, see(n + "-more"), (0, 120, 700, 260)))


def pad():
    keys = ["kp_%d" % i for i in range(10)] + ["kp_decimal", "kp_divide", "kp_multiply", "kp_subtract", "kp_add"]
    for name, extra in (("usb", ["-machine", "pc,i8042=off", "-device", "usb-kbd,bus=xhci.0"]), ("ps2", [])):
        n = A.PORT % 1000 + (50 if extra else 0)
        img, vm = X.boot("pad-" + name, extra=["-vnc", "127.0.0.1:%d" % n] + extra)
        with vm as q:
            P.demo_desktop(q); led = F.Lights(5900 + n); d = O.Desk(q, "pad-" + name)
            W9.open_app(q, "terminal", settle=3)
            num = lambda: bool((led.state or 0) & 2)
            A.check("%s: Num Lock's light is %s to begin with" % (name, "on" if extra else "off"), num() == bool(extra), led.log)
            if not extra:
                q.key("num_lock"); time.sleep(1)
                A.check("ps2: Num Lock, and its light", num(), led.log)
            q.type("echo ", settle=0.1)
            for k in keys:
                q.key(k); time.sleep(0.15)
            q.type(" > /usb/pad.txt", settle=0.1); q.key("kp_enter"); time.sleep(2)
            q.key("num_lock"); time.sleep(1)
            A.check("%s: off, and its light" % name, not num(), led.log)
            # off: 4 is Left, 7 is Home
            q.type("cho ok > /usb/nav.tx", settle=0.1); q.key("kp_7"); q.type("e", settle=0.1); q.key("kp_1"); q.type("t", settle=0.1)
            q.key("kp_enter"); time.sleep(2); d.shot("typed")
        got = [subprocess.run(["mtype", "-i", img, "::" + f], capture_output=True, text=True).stdout.strip() for f in ("PAD.TXT", "NAV.TXT")]
        A.check("%s: every key of the pad types" % name, got[0] == "0123456789./*-+", got)
        A.check("%s: and moves with Num Lock off" % name, got[1] == "ok", got)


def full_hd(iso):
    """A copy of the ISO whose kernel asks GRUB for 1920x1080: the size is in
    its multiboot header (boot/boot.S), above grub.cfg's gfxmode."""
    b, n, p = bytearray(open(iso, "rb").read()), 0, -1
    while (p := b.find(struct.pack("<I", 0x1BADB002), p + 1)) >= 0:
        m, f, c = struct.unpack_from("<III", b, p)
        if (m + f + c) & 0xffffffff == 0 and f & 4 and struct.unpack_from("<II", b, p + 36) == (1280, 800):
            struct.pack_into("<II", b, p + 36, 1920, 1080); n += 1
    assert n, "no multiboot header with 1280x800 in " + iso
    out = os.path.join(O.OUT, "hd-%d.iso" % A.PORT)
    open(out, "wb").write(b)
    return out


def hd():
    was, A.ISO = A.ISO, full_hd(A.ISO)
    img, vm = X.boot("hd", extra=["-vga", "std", "-global", "VGA.vgamem_mb=32"])
    try:
        with vm as q:
            P.demo_desktop(q); d = O.Desk(q, "hd")
            see = lambda n: Image.open(d.shot(n)).convert("RGB")
            same = lambda a, b, box: ImageChops.difference(a.crop(box), b.crop(box)).getbbox() is None
            # rows of the Terminal (its window is 80,44 to 1680,956) with any text
            rows = lambda im: sum(max(im.crop((82, y, 1660, y + 40)).convert("L").tobytes()) > 60 for y in range(44, 924, 40))
            desk = see("desktop")
            A.check("hd: the panel is 1920x1080", desk.size == (1920, 1080), desk.size)
            W9.open_app(q, "terminal", settle=3)
            if "-i" in sys.argv:
                return O.talk(d)
            first = see("terminal")
            A.check("hd: the Terminal's greeting stays", rows(first) >= 6, rows(first))
            A.check("hd: the taskbar stays where it was", same(desk, first, (0, 1005, 370, 1075)))
            q.line("cls"); q.line("ver"); time.sleep(1); q.line("ls /"); time.sleep(2)
            out = see("commands")
            A.check("hd: what the commands print stays", rows(out) >= 10, rows(out))
            q.key("f11"); time.sleep(1); q.line("ls /"); q.line("ls /"); time.sleep(4)      # full, so that the next one scrolls
            q.key("f11"); time.sleep(1); q.key("f11"); time.sleep(0.7); q.line("ver"); time.sleep(4)
            full = see("full")
            cyan = sum(1 for y in range(0, 1080, 8) if full.getpixel((1500, y))[2] > full.getpixel((1500, y))[0] + 60)
            A.check("hd: the full screen message is not left in the text", cyan == 0, cyan)
            q.key("f11"); time.sleep(1)
    finally:
        A.ISO = was


ALL = {"open": opened, "pad": pad, "hd": hd}

if __name__ == "__main__":
    os.makedirs(O.OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for n in O.opt("only", ",".join(ALL)).split(","):
        ALL[n]()
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)
