#!/usr/bin/env python3
"""castle3d_09202.py -- v0.9.20.2: Castle 3D, installed from a test
catalogue and played.

  python3 harness/castle3d_09202.py [havendos.iso] [--port=N]

Starts a game, walks, shoots and opens the menu, checks that the picture
moves and there is sound, and adds a second set of game files through File
Manager. Needs an ISO that trusts the test key (see applib_0919.py).
SHOTS=<dir> keeps pictures. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import array
import os
import sys
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import apps_0920 as P
import qemu as Q
import windows_099 as W9
from PIL import Image, ImageChops

A = P.A
W9.COLS, W9.ROWS = A.COLS, A.ROWS
bad = []


def check(name, ok, got=""):
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)[-600:]), flush=True)
    if not ok:
        bad.append(name)


def main():
    A.ONLY = ("castle3d",)
    A.WORK = "/tmp/hd_c3_%d" % A.PORT
    www, wav = os.path.join(A.WORK, "www"), os.path.join(A.WORK, "out.wav")
    os.makedirs(A.WORK, exist_ok=True)
    A.build(www, A.TEST_SEED, extra_app=False)
    # our own files under the names of the original's stand in for a copy of it
    with zipfile.ZipFile(os.path.join(www, "mine.w3d"), "w", zipfile.ZIP_DEFLATED) as z:
        for n in ("vswap", "maphead", "maptemp", "vgahead", "vgagraph", "vgadict", "audiohed", "audiot"):
            z.write(os.path.join(ROOT, "apps", "castle3d", n + ".hvn"), "WOLF3D/%s.WL6" % n.upper())
    srv = A.serve(www)
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    ppm = os.path.join(A.WORK, "s.ppm")
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=[
            "-nic", "user,model=e1000", "-audiodev", "wav,id=snd,path=" + wav,
            "-device", "intel-hda", "-device", "hda-output,audiodev=snd"]) as q:
        def grab(name=""):
            q.cmd_qmp("screendump", filename=ppm); time.sleep(0.2)
            im = Image.open(ppm).convert("RGB")
            if name and os.environ.get("SHOTS"):
                im.save(os.path.join(os.environ["SHOTS"], "c3-%s.png" % name))
            return im

        def click(x, y):
            q.cmd_qmp("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                                                  {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
            time.sleep(0.3)
            for d in (True, False):
                q.cmd_qmp("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}]); time.sleep(0.2)

        def hold(key, s):
            for d in (True, False):
                q.cmd_qmp("input-send-event", events=[{"type": "key", "data": {"down": d, "key": {"type": "qcode", "data": key}}}])
                if d:
                    time.sleep(s)

        def differ(a, b):
            return ImageChops.difference(a.crop((300, 120, 900, 560)), b.crop((300, 120, 900, 560))).getbbox() is not None
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        q.line("app install castle3d"); time.sleep(9)
        q.line("app open castle3d"); time.sleep(5)
        grab("title")
        q.key("ret"); time.sleep(2); grab("menu")
        q.key("ret"); time.sleep(2); grab("skill")
        q.key("ret"); time.sleep(5)
        a = grab("play1")
        hold("up", 0.7); hold("right", 0.5); b = grab("play2")
        check("the game runs, and you can walk", differ(a, b))
        hold("ctrl", 0.6); grab("shoot")
        for i in range(2):
            hold("up", 1.2); hold("spc", 0.2); time.sleep(0.8); hold("up", 0.8); hold("right", 0.35); grab("walk%d" % i)
        q.key("esc"); time.sleep(1.5); grab("menu2")
        q.key("esc"); time.sleep(1.5); grab("back")
        check("no crash", "guard" not in P.klog(q), P.klog(q))
        q.key("esc"); time.sleep(1.5); click(1031, 80); time.sleep(2); grab("closed")
        log = P.klog(q)
        check("it closes", "castle3d: ended (0)" in log, log)
        q.line("wget http://10.0.2.2:%d/mine.w3d AMINE.W3D" % A.PORT); time.sleep(5); grab("wget")
        W9.open_app(q, "file manager", settle=3)
        q.key("home"); time.sleep(0.3); q.key("down"); time.sleep(0.4); grab("files"); q.key("ret"); time.sleep(7); grab("added")
        q.key("ret"); time.sleep(2); q.key("ret"); time.sleep(2); grab("added2")
        log = P.klog(q)
        check("your own files play", "layout: Wolfenstein" in log and "guard" not in log, log)
    srv.shutdown()
    s = array.array("h", open(wav, "rb").read()[44:][:(os.path.getsize(wav) - 44) // 2 * 2])
    loud = sum(1 for v in s[::50] if abs(v) > 300)
    check("there was sound", loud > 2000, loud)
    print("castle3d: %s" % ("passed" if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


main()
