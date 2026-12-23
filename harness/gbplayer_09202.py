#!/usr/bin/env python3
"""gbplayer_09202.py -- v0.9.20.2: GB Player, installed from a test
catalogue and played.

  python3 harness/gbplayer_09202.py [havendos.iso] [--port=N]

Starts Tobu Tobu Girl, checks the picture moves and there is sound, saves
a moment and goes back to it, and adds a .gb file through File Manager.
Needs an ISO that trusts the test key (see applib_0919.py). SHOTS=<dir>
keeps pictures. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import array
import os
import sys
import time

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
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)[-400:]), flush=True)
    if not ok:
        bad.append(name)


def main():
    A.ONLY = ("gbplayer",)
    A.WORK = "/tmp/hd_gb_%d" % A.PORT
    www, wav = os.path.join(A.WORK, "www"), os.path.join(A.WORK, "out.wav")
    os.makedirs(A.WORK, exist_ok=True)
    A.build(www, A.TEST_SEED, extra_app=False)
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
                im.save(os.path.join(os.environ["SHOTS"], "gb-%s.png" % name))
            return im

        def differ(a, b):
            return ImageChops.difference(a.crop((300, 120, 900, 560)), b.crop((300, 120, 900, 560))).getbbox() is not None
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        q.line("app install gbplayer"); time.sleep(5)
        q.line("cp /APPS/gbplayer/libbet.gb /HOME/guest/MYGAME.GB"); time.sleep(1)
        q.line("app open gbplayer"); time.sleep(4)
        grab("shelf")
        q.key("ret"); time.sleep(8)
        for _ in range(3):
            q.key("ret"); time.sleep(1.2)
        a = grab("play1"); time.sleep(0.7); b = grab("play2")
        check("the game runs", differ(a, b))
        q.key("f5"); time.sleep(0.8); saved = grab("saved"); time.sleep(3)
        q.key("esc"); time.sleep(1); m1 = grab("menu"); time.sleep(0.5)
        check("Esc stops it, with a menu", not differ(m1, grab()))
        q.key("down"); q.key("down"); q.key("down"); q.key("ret"); time.sleep(0.8); grab("colours")
        q.key("esc"); time.sleep(0.8)
        q.key("f8"); time.sleep(0.4); grab("back")
        saved.close()
        q.key("esc"); time.sleep(0.6); q.key("up"); time.sleep(0.2); q.key("ret"); time.sleep(1.5); grab("shelf2")
        q.key("esc"); time.sleep(1.5)
        W9.open_app(q, "file manager", settle=3)
        q.key("home"); time.sleep(0.3); q.key("down"); time.sleep(0.4); grab("files"); q.key("ret"); time.sleep(6); grab("own")
        q.key("esc"); time.sleep(0.6); q.key("up"); time.sleep(0.2); q.key("ret"); time.sleep(1.5); grab("shelf3")
        log = P.klog(q)
        check("a .gb file from File Manager plays", "playing mygame" in log, log)
        check("no crash, no error", "guard" not in log and "gbplayer: ended (0)" in log, log)
    srv.shutdown()
    s = array.array("h", open(wav, "rb").read()[44:][:(os.path.getsize(wav) - 44) // 2 * 2])
    loud = sum(1 for v in s[::50] if abs(v) > 300)
    check("there was sound", loud > 2000, loud)
    print("gbplayer: %s" % ("passed" if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


main()
