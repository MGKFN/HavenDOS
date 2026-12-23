#!/usr/bin/env python3
"""pyapps_09203.py -- v0.9.20.3: every Python app of the App Library opens.

  python3 harness/pyapps_09203.py [havendos.iso] [--port=N] [--only=dice,comets]

In 0.9.20.2 each of them stopped with a page fault as it opened, on 64-bit
only (include/pxui_types.h says why), and no test opened one there. This
installs them all from a test catalogue in a live session, opens each, gives
it a few keys and a click, and closes it. The kernel's log has to show it
running, and no fault and no Python error; the window has to be there and
go again.

Needs an ISO that trusts the test key (applib_0919.py says how).
SHOTS=<dir> keeps a picture of each. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import json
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
from mouse_apps import ev
from PIL import Image

A = P.A
W9.COLS, W9.ROWS = A.COLS, A.ROWS


def python_apps():
    out = []
    for d in sorted(os.listdir(os.path.join(ROOT, "apps"))):
        f = os.path.join(ROOT, "apps", d, "app.json")
        if os.path.exists(f) and json.load(open(f)).get("kind", "python") == "python":
            out.append(d)
    return out


def main():
    apps = [a for a in P.opt("only", "").split(",") if a] or python_apps()
    A.ONLY = tuple(apps)
    A.WORK = "/tmp/hd_pya_%d" % A.PORT
    www, ppm = os.path.join(A.WORK, "www"), os.path.join(A.WORK, "s.ppm")
    os.makedirs(A.WORK, exist_ok=True)
    A.build(www, A.TEST_SEED, extra_app=False)
    srv = A.serve(www)
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    bad = []
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-nic", "user,model=e1000"]) as q:
        def shot(name=""):
            q.cmd_qmp("screendump", filename=ppm); time.sleep(0.3)
            im = Image.open(ppm).convert("RGB")
            if name and os.environ.get("SHOTS"):
                im.save(os.path.join(os.environ["SHOTS"], "py-%s.png" % name))
            return im

        def click(x, y):
            ev(q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                   {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}]); time.sleep(0.15)
            for down in (True, False):
                ev(q, [{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(0.1)

        def window(im):
            """(left, top, right) of the active title bar, by its colour"""
            for y in range(4, 600, 4):
                xs = [x for x in range(0, 1280, 8) if im.getpixel((x, y)) == blue]
                if len(xs) > 30:
                    return xs[0], y, xs[-1]
            return None
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        for a in apps:
            q.line("app install " + a); time.sleep(4)
        blue = shot().getpixel((640, 6))              # the Terminal is in front now
        home = window(shot())
        for a in apps:
            q.line("clear"); time.sleep(0.6)
            n = len(P.klog(q))
            q.line("app open " + a); time.sleep(5)
            w = window(shot(a))
            for k in ("right", "ret", "a"):
                q.key(k); time.sleep(0.4)
            if w and w != home:
                click((w[0] + w[2]) // 2, w[1] + 200); time.sleep(0.6)
            log = P.klog(q)[max(0, n - 200):]
            wrong = [l for l in log.splitlines() if "guard" in l or ("applib: %s" % a) in l and "stopped" in l]
            ok = "run %s " % a in log and not wrong and w and w != home
            print("  %s %s opens%s" % ("ok  " if ok else "FAIL", a, "" if ok else "   %s %s" % (w, wrong or log[-300:])), flush=True)
            if not ok:
                bad.append(a)
            w = window(shot())
            if w and w != home:                       # its X, at the right of the title bar
                click(w[2] - 18, w[1] + 12); time.sleep(1.5)
                if window(shot()) != home:
                    print("  FAIL %s closes" % a, flush=True); bad.append(a + " closes")
                    shot(a + "-open"); break
    srv.shutdown()
    print("pyapps: %s" % ("%d passed" % len(apps) if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


main()
