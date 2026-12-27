#!/usr/bin/env python3
"""pointer_09202.py -- v0.9.20.2: the pointer in games, and the App
Library's list.

  python3 harness/pointer_09202.py [havendos.iso] --part=doom|castle|cube|games|list [--port=N] [--kbd=usb]

Needs an ISO that trusts the test key (applib_0919.py says how). Whether
the pointer is on the screen, and where, is read from the driver's own
variables in the guest's memory. SHOTS=<dir> keeps pictures.
"""
import os
import re
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import apps_0920 as P
import qemu as Q
import windows_099 as W9
from mouse_apps import ev

A = P.A
W9.COLS, W9.ROWS = A.COLS, A.ROWS
X64 = "x86_64" in os.environ.get("HAVENDOS_QEMU", "")
ELF = os.path.join(ROOT, "build64/havendos64.elf" if X64 else "havendos.elf")
SYMS = {n: int(a, 16) for a, n in re.findall(r"^([0-9a-f]+) . (\w+)$", subprocess.check_output(["nm", ELF], text=True), re.M)}
BASE = 0xffffffff80000000 if X64 and min(SYMS.values()) > 1 << 40 else 0
bad = []


def check(name, ok, got=""):
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)), flush=True)
    if not ok:
        bad.append(name)


class Guest:
    def __init__(self, q):
        self.q = q

    def peek(self, sym):
        f = "/tmp/hd_ptr_%d.bin" % A.PORT
        self.q.cmd_qmp("pmemsave", val=SYMS[sym] - BASE, size=4, filename=f)
        return struct.unpack("<i", open(f, "rb").read(4))[0]

    def arrow(self):
        time.sleep(0.4)
        return self.peek("fbc_ptr_on")

    def at(self):
        return self.peek("mouse_x"), self.peek("mouse_y")

    def mv(self, x, y):
        ev(self.q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                    {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
        time.sleep(0.12)

    def button(self, down, which="left"):
        ev(self.q, [{"type": "btn", "data": {"down": down, "button": which}}])
        time.sleep(0.15)

    def click(self, x, y):
        self.mv(x, y); self.button(True); self.button(False)

    def shot(self, name):
        d = os.environ.get("SHOTS")
        if d:
            from PIL import Image
            f = "/tmp/hd_ptr_%d.ppm" % A.PORT
            self.q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
            Image.open(f).convert("RGB").save(os.path.join(d, "ptr-%s.png" % name))


def library(q):
    W9.open_app(q, "terminal", settle=3)
    q.line("ifconfig dhcp"); time.sleep(6)
    q.line("mkdir /APPS"); time.sleep(0.6)
    q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)


def pause(g, name, key="esc"):
    """The menu of a game that has the mouse: the pointer is there without a
    move (0.9.21.3), stays while the keys choose, and goes with the menu."""
    check("%s: no pointer in the game" % name, not g.arrow())
    g.q.key(key); time.sleep(1.2)
    check("%s: the pointer is there as soon as the menu is" % name, g.arrow())
    g.shot(name + "-menu")
    a = g.at(); g.mv(600, 300); g.mv(700 if a[0] < 38 else 500, 260)
    check("%s: and it moves" % name, g.arrow() and g.at() != a, (g.arrow(), a, g.at()))


def doom(q, g):
    library(q)
    q.line("app install doom"); time.sleep(9)
    q.line("app open doom"); time.sleep(7)
    g.mv(600, 400); g.mv(640, 420)
    check("DOOM: the pointer is free on the title", g.arrow())
    for k in ("esc", "ret", "ret", "ret"):
        q.key(k); time.sleep(0.8)
    time.sleep(3)
    a = g.at(); g.mv(500, 300); g.mv(300, 200)
    check("the pointer stays where it is while it is DOOM's", g.at() == a, (a, g.at()))
    g.shot("doom")
    pause(g, "DOOM")
    q.key("down"); time.sleep(0.5)
    check("DOOM: the keys of the menu leave it alone", g.arrow())
    q.key("esc"); time.sleep(0.8)
    check("back in the game it is gone", not g.arrow())
    q.key("meta_l"); time.sleep(1.5)
    check("the Windows key gives it back, with Start open", g.arrow())
    g.shot("doom-start")
    q.key("esc"); time.sleep(1); g.mv(700, 420); g.mv(690, 410)
    check("and it is free after Start closes", g.arrow())
    g.click(640, 420); time.sleep(0.5); g.mv(600, 400)
    check("a click in the window takes it again", not g.arrow())


def castle(q, g):
    library(q)
    q.line("app install castle3d"); time.sleep(9)
    q.line("app open castle3d"); time.sleep(6)
    g.mv(600, 400); g.mv(640, 420)
    check("Castle 3D: the pointer is free on the title", g.arrow())
    for k in ("ret", "ret", "ret", "ret"):
        q.key(k); time.sleep(2.0)
    time.sleep(4)
    g.shot("castle")
    pause(g, "Castle 3D")
    g.click(563, 500); time.sleep(4)
    g.shot("castle-back")
    check("a click on Back to Game, and it is gone", not g.arrow())


def cube(q, g):
    library(q)
    q.line("app install cube"); time.sleep(10)
    q.line("app open cube"); time.sleep(20)
    pause(g, "ClassiCube")
    q.key("esc"); time.sleep(1.5)
    check("back in the game it is gone", not g.arrow())
    pause(g, "ClassiCube, the blocks", "b")


def games(q, g):
    W9.open_app(q, "tetris", settle=3)
    g.mv(600, 400); g.mv(640, 420)
    check("Tetris: no pointer over the game", not g.arrow())
    g.shot("tetris")
    g.mv(640, 780); g.mv(600, 785)
    check("it is there over the taskbar", g.arrow())
    g.mv(640, 420); q.key("p"); time.sleep(0.6)
    check("and while Tetris is paused, without a move", g.arrow())
    q.key("q"); time.sleep(1.5); g.mv(500, 400)
    check("and after the game", g.arrow())
    W9.open_app(q, "breakout", settle=3)
    g.mv(600, 400); g.mv(640, 420)
    check("Breakout: no pointer, the paddle follows", not g.arrow())
    q.key("q"); time.sleep(1.5); g.mv(500, 400); g.mv(520, 400)
    check("and it is back after Breakout", g.arrow())


def lists(q, g):
    from PIL import Image, ImageChops
    library(q)
    W9.open_app(q, "applib", settle=8)
    g.mv(640, 500); time.sleep(6)
    g.shot("list-0")
    f = "/tmp/hd_ptr_%d.ppm" % A.PORT

    def grab():
        q.cmd_qmp("screendump", filename=f); time.sleep(0.15)
        return Image.open(f).convert("RGB").copy()
    before = grab()
    g.button(True, "wheel-down"); g.button(False, "wheel-down")
    time.sleep(1.2); end = grab(); g.shot("list-1")
    check("the wheel moves the list", ImageChops.difference(before, end).getbbox() is not None)
    check("the header stays", ImageChops.difference(before.crop((150, 60, 1100, 160)), end.crop((150, 60, 1100, 160))).getbbox() is None)
    for _ in range(12):
        g.button(True, "wheel-down"); g.button(False, "wheel-down")
    time.sleep(1.5); low = grab(); g.shot("list-2")
    check("twelve more reach the end", ImageChops.difference(end, low).getbbox() is not None)
    q.key("home"); time.sleep(1.5); g.shot("list-3")
    top = grab()
    check("Home goes back to the top", ImageChops.difference(before.crop((180, 230, 620, 600)), top.crop((180, 230, 620, 600))).getbbox() is None)
    g.mv(1047, 260); g.button(True); g.mv(1047, 330); g.mv(1047, 400); time.sleep(0.4); g.shot("list-4")
    drag = grab(); g.button(False)
    check("dragging the scrollbar moves the list", ImageChops.difference(top.crop((180, 230, 1000, 600)), drag.crop((180, 230, 1000, 600))).getbbox() is not None)
    q.key("end"); time.sleep(1.5); g.shot("list-5")
    g.mv(1160 - 160, 400)
    check("nothing crashed", "guard" not in P.klog(q))


def main():
    part = P.opt("part", "doom")
    A.ONLY = {"doom": ("doom",), "castle": ("castle3d",), "cube": ("cube",)}.get(part, ())
    A.WORK = "/tmp/hd_ptrw_%d" % A.PORT
    www = os.path.join(A.WORK, "www")
    os.makedirs(A.WORK, exist_ok=True)
    srv = None
    if part != "games":
        A.build(www, A.TEST_SEED, extra_app=False)
        srv = A.serve(www)
    # QEMU gives the keys to a USB keyboard as soon as there is one
    kbd = ["-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0"] if P.opt("kbd") == "usb" else []
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-nic", "user,model=e1000"] + kbd) as q:
        P.demo_desktop(q)
        {"doom": doom, "castle": castle, "cube": cube, "games": games, "list": lists}[part](q, Guest(q))
    if srv:
        srv.shutdown()
    print("%s: %s" % (part, "passed" if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
