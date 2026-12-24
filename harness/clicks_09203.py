#!/usr/bin/env python3
"""clicks_09203.py -- v0.9.20.3: clicks that got lost, and a live session
with room for seven apps.

  python3 harness/clicks_09203.py [havendos.iso] [--port=N]

  - seven apps from a test catalogue install in the live session (its RAM
    disk held 64 files in all);
  - 3D Tour, full screen: about one frame a second in QEMU, so a click is
    over before the app looks again. Each one has to arrive;
  - Writer behind Sheets: a click anywhere on Writer's title bar, also on
    its last pixels, where the resize band of Sheets lies over it.

Needs an ISO that trusts the test key (applib_0919.py says how). Which
window is in front is read from the guest's memory. SHOTS=<dir> keeps
pictures. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import os
import random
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
from PIL import Image

A = P.A
W9.COLS, W9.ROWS = A.COLS, A.ROWS
APPS = ("castle3d", "gbplayer", "sheets", "writer", "tour3d", "dice", "paint")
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

    def front(self):
        f = "/tmp/hd_clk_%d.bin" % A.PORT
        self.q.cmd_qmp("pmemsave", val=SYMS["g_front"] - BASE, size=4, filename=f)
        return struct.unpack("<i", open(f, "rb").read(4))[0]

    def shot(self, name=""):
        f = "/tmp/hd_clk_%d.ppm" % A.PORT
        self.q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
        im = Image.open(f).convert("RGB")
        if name and os.environ.get("SHOTS"):
            im.save(os.path.join(os.environ["SHOTS"], "clicks-%s.png" % name))
        return im

    def click(self, x, y, hold=0.06):
        ev(self.q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                    {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
        time.sleep(0.12)
        for down in (True, False):
            ev(self.q, [{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(hold)


def tour(q, g):
    """Island, Shapes, Planets: the chosen one's button is orange."""
    xs, y = (60, 154, 248), 776

    def which():
        im = g.shot()
        for i, x in enumerate(xs):
            r, gr, _ = im.getpixel((x - 38, y))
            if r > 200 and gr < 140:
                return i
        return -1
    home = g.front()
    im = g.shot(); bar = {p: im.getpixel(p) for p in ((700, 745), (900, 745), (900, 790))}
    q.line("app open tour3d"); time.sleep(5)
    q.key("f"); time.sleep(5)
    for k in "231":                                   # each place is made once
        q.key(k); time.sleep(6)
    g.shot("tour")
    random.seed(3)
    lost = []
    for k in range(8):
        now = which(); to = (now + 1 + k % 2) % 3
        time.sleep(random.random())
        g.click(xs[to], y)
        t0 = time.time()
        while time.time() - t0 < 12 and which() != to:
            time.sleep(0.2)
        if which() != to:
            lost.append((now, to))
    check("3D Tour: 8 short clicks, all of them arrive", not lost, lost)
    q.key("f"); t0 = time.time(); time.sleep(1)
    while time.time() - t0 < 30:                      # a window again: the taskbar is back.
        im = g.shot()                                 # On 32-bit one frame can take five seconds here.
        if all(im.getpixel(p) == bar[p] for p in bar):
            break
        time.sleep(0.3)
    time.sleep(1)
    g.click(1032, 80); time.sleep(4)                  # its X, once it is a window again
    check("a click on its X closes it", g.front() == home, g.front())


def titles(q, g):
    q.line("app open writer"); time.sleep(5); writer = g.front()
    W9.open_app(q, "sheets", settle=5); sheets = g.front()
    g.shot("titles")
    missed = []
    for y in range(99, 128, 4):                       # Writer's title bar is 96..127, one step down from 3D Tour's
        if g.front() != sheets:
            g.click(1110, 452); time.sleep(0.6)       # the strip of Sheets that Writer leaves free
        g.click(700, y); time.sleep(0.6)
        if g.front() != writer:
            missed.append(y)
    check("a click anywhere on the title bar behind brings that window forward", writer != sheets and not missed, missed)


def main():
    A.ONLY = APPS
    A.WORK = "/tmp/hd_clk_%d" % A.PORT
    www = os.path.join(A.WORK, "www")
    os.makedirs(A.WORK, exist_ok=True)
    A.build(www, A.TEST_SEED, extra_app=False)
    srv = A.serve(www)
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-nic", "user,model=e1000"]) as q:
        g = Guest(q)
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        for a in APPS:
            q.line("app install " + a); time.sleep(6)
        log = P.klog(q)
        gone = [a for a in APPS if "installed " + a not in log]
        check("seven apps install in the live session", not gone, gone)
        tour(q, g)
        titles(q, g)
        check("nothing crashed", "guard" not in P.klog(q))
    srv.shutdown()
    print("clicks: %s" % ("passed" if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


main()
