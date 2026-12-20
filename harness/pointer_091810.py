#!/usr/bin/env python3
"""pointer_091810.py -- 0.9.18.10: the pointer moves from a copy of the screen.

Kyan, 20 Dec: "slowdowns when mouse moves". A move used to repaint the
square under the old arrow from the window manager's layers -- over the
taskbar or the Start menu, the whole bar or menu drawn again. Now it is
put back from wm_mir, a copy of the screen without the pointer.

The risk of a copy is a stale one: an arrow left behind, or an old
picture put back. So:

  1. on the desktop with a Terminal window open, the pointer is taken on
     a long walk -- over the desktop, the window, its title bar, the
     taskbar -- and brought back to where it started: the screen must be
     what it was, pixel for pixel (the clock's corner aside)
  2. the same over an open Start menu, whose items light up under it
  3. text printed in the Terminal UNDER the arrow, then the arrow moved
     off: the text is there, not the old picture
  4. `perf bench` says how long a move takes now and the old way

Run:  python3 harness/pointer_091810.py [iso]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
import px_mouse as PM                                   # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402
import windows_099 as W9                                # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
COLS, ROWS = 128, 50
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-1500:].replace("\n", "\n          "))
    return ok


def grab(q):
    import numpy as np
    return np.asarray(PM.shot(q), dtype=np.int16)


def diff(a, b, mask_clock=True):
    import numpy as np
    d = np.abs(a - b).sum(axis=2) > 24
    if mask_clock:
        h, w = d.shape
        d[h - 70:, w - 260:] = False      # the clock and the date
    ys, xs = np.nonzero(d)
    if not len(ys):
        return 0, None
    return int(d.sum()), (int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max()))


def walk_loop(q, legs):
    """small steps (no acceleration), each leg undone in reverse"""
    for axis, n in legs:
        PM.walk(q, axis, n, step=2)
    for axis, n in reversed(legs):
        PM.walk(q, axis, -n, step=2)
    time.sleep(1.0)


def main():
    print("0.9.18.10: the pointer moves from a copy of the screen")
    Q.kill_stale()
    with Q.Qemu(iso=ISO, mem=512, extra=["-device", "qemu-xhci,id=xhci",
                                         "-device", "usb-mouse,bus=xhci.0"]) as q:
        boot_to_shell(q)
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        W9.COLS, W9.ROWS = COLS, ROWS
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)
        W9.open_app(q, "terminal", settle=4.0)
        PM.park(q); time.sleep(0.5)
        PM.walk(q, "x", 300, step=4); PM.walk(q, "y", 260, step=4); time.sleep(1.0)
        s0 = grab(q)

        # 1. a long walk and back
        walk_loop(q, [("x", 200), ("y", -200), ("x", 260), ("y", 420), ("x", -380), ("y", 120)])
        s1 = grab(q)
        n, box = diff(s0, s1)
        check("a long walk and back: the screen is as it was", n == 0, "%d pixels differ in %s" % (n, box))
        if n and os.environ.get("SHOTS"):
            PM.shot(q).save(os.path.join(os.environ["SHOTS"], "pointer-after-walk.png"))

        # 2. over the Start menu
        q.key("meta_l"); time.sleep(1.5)
        m0 = grab(q)
        walk_loop(q, [("y", 120), ("x", -200), ("y", 160), ("x", -60)])
        m1 = grab(q)
        n, box = diff(m0, m1)
        check("over the Start menu and back: as it was", n == 0, "%d pixels differ in %s" % (n, box))
        if os.environ.get("SHOTS"):
            PM.shot(q).save(os.path.join(os.environ["SHOTS"], "pointer-startmenu.png"))
        q.key("esc"); time.sleep(1.5)

        # 3. text printed under the arrow, then the arrow moved off
        tx, ty = PM.tip(q) or (None, None)
        q.line("cls"); time.sleep(1.0)
        for i in range(30):
            q.line(("echo LINE%02d-" % i) + "X" * 30, pause=0.05)
        time.sleep(1.5)
        PM.walk(q, "x", 200, step=4); time.sleep(0.4)
        PM.walk(q, "x", -200, step=4); time.sleep(0.4)
        PM.walk(q, "y", 300, step=4); time.sleep(1.0)
        txt = q.screen()
        want = ["LINE%02d-" % i + "X" * 30 for i in range(30)]
        seen = [w for w in want if w in txt]
        bad = [l for l in txt.splitlines() if "LINE" in l and "echo" not in l and not any(w in l for w in want)]
        check("the arrow over changing text leaves no picture behind",
              len(seen) >= 15 and not bad, "%d lines intact, damaged: %r" % (len(seen), bad[:3]))

        # 4. perf bench
        q.line("cls"); time.sleep(1.0)
        q.line("perf bench"); time.sleep(12)
        s = q.screen()
        print("\n".join("          " + l.strip() for l in s.splitlines() if "pointer" in l or "screen copy" in l))
        check("`perf bench` times the pointer both ways", "the pointer moved" in s, s)
        check("... and moves come from the screen copy", "from the screen copy" in s and "copy in use" in s, s)

    print("\n%d/%d passed" % (sum(results), len(results)))
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
