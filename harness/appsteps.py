#!/usr/bin/env python3
"""appsteps.py -- play steps in App Library apps, on a booted HavenDOS.

  python3 harness/appsteps.py [havendos.iso] --only=dice,four [--port=N]

For the regular updates of the apps (docs/APP-ROUNDS.md): installs them
from a test catalogue, opens each, plays its STEPS, closes it, opens it
again where a step says so, and takes a picture at every `shot`. It fails
when an app stops with an error or its window is missing. Whether it looks
right, and kept what it should, is for you to see: SHOTS=<dir>.

Steps are those of sdk/tryapp.py (click X Y, key K, type TEXT, wait S),
with X and Y inside the window, as there. `again` closes and reopens.

Needs an ISO that trusts the test key (applib_0919.py says how), and the
tree it was built in. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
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
KEYS = {"enter": "ret", "space": "spc", "back": "backspace", "del": "delete"}

STEPS = {
    "dice": "shot a; key right; key space; wait 2; key 1; wait 1; key space; wait 2; shot b; again; shot c",
    "lights": "shot a; key space; key u; wait 1; key space; wait 1; shot b",
    "hangman": "key e; key a; key t; key n; wait 1; shot a; key s; key r; key o; key i; key l; wait 1; shot b",
    "fortune": "key space; key k; wait 1; shot a; again; shot b",
    "asciiart": "type dos; wait 1; shot a; key tab; type two; wait 1; shot b",
    "hacker": "key right; type qwertyuiopasdfghjklqwertyuiop; key tab; wait 6; shot a; again; wait 2; shot b",
    "four": "key 4; wait 4; key 4; wait 4; key h; wait 3; shot a; key u; wait 2; shot b",
}


def main():
    apps = [a for a in P.opt("only", "").split(",") if a] or list(STEPS)
    A.ONLY = tuple(apps)
    A.WORK = "/tmp/hd_steps_%d" % A.PORT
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
                im.save(os.path.join(os.environ["SHOTS"], "step-%s.png" % name))
            return im

        def click(x, y):
            ev(q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                   {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}]); time.sleep(0.15)
            for down in (True, False):
                ev(q, [{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(0.1)

        def window():
            """(left, top, right) of the title bar in front, by its colour"""
            im = shot()
            for y in range(4, 600, 4):
                xs = [x for x in range(0, 1280, 8) if im.getpixel((x, y)) == blue]
                if len(xs) > 30:
                    return xs[0], y, xs[-1]
            return None

        def close():
            w = window()
            if w and w != home:
                click(w[2] - 18, w[1] + 12); time.sleep(1)
                # off the title bars: a pointer that rests on the next window's
                # maximise button opens the snap choices, and those take the keys
                ev(q, [{"type": "abs", "data": {"axis": "x", "value": 32000}},
                       {"type": "abs", "data": {"axis": "y", "value": 27000}}]); time.sleep(0.5)

        def fail(app, what):
            print("  FAIL %s: %s" % (app, what), flush=True); bad.append(app)

        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        for a in apps:
            q.line("app install " + a); time.sleep(4)
        blue = shot().getpixel((640, 6))              # the Terminal is in front now
        home = window()
        for a in apps:
            before = len(bad)
            q.line("clear"); time.sleep(0.6)
            q.line("app open " + a); time.sleep(5)
            w = window()
            if not w or w == home:
                fail(a, "no window"); continue
            for step in STEPS[a].split(";"):
                c, _, rest = step.strip().partition(" ")
                if c == "key":
                    q.key(KEYS.get(rest, rest)); time.sleep(0.4)
                elif c == "type":
                    q.type(rest); time.sleep(0.5)
                elif c == "click":
                    x, y = [int(v) for v in rest.split()]
                    click(w[0] + x, w[1] // 32 * 32 + 32 + y); time.sleep(0.5)
                elif c == "wait":
                    time.sleep(float(rest))
                elif c == "shot":
                    shot("%s-%s" % (a, rest))
                elif c == "again":
                    close()
                    q.line("app open " + a); time.sleep(5)
                    w = window()
                if window() == home:
                    fail(a, "gone after `%s`" % step.strip()); break
            close()
            log = P.klog(q)
            if "guard" in log or "applib: %s stopped" % a in log:
                fail(a, [l for l in log.splitlines() if "guard" in l or "stopped" in l][-2:])
            if len(bad) == before:
                print("  ok   %s" % a, flush=True)
    srv.shutdown()
    print("appsteps: %s" % ("%d passed" % len(apps) if not bad else "FAILED: %s" % ", ".join(bad)))
    sys.exit(bool(bad))


main()
