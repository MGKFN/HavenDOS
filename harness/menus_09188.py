#!/usr/bin/env python3
"""menus_09188.py -- v0.9.18.8: menus close like Windows, and the X closes.

Kyan, 20 Dec: "when right clicking the menu keeps open ... when u click
left click or somewhere else right click the menu goes along ... also the
X button on windows opens start menu when clicking". On QEMU's 1280x800
at 128x50 with QEMU's absolute pointer:

  1. a right-click on the desktop opens its menu; a left click elsewhere
     on the desktop closes it
  2. a right-click elsewhere moves it: the first spot is clear again and
     the menu is at the second
  3. the Start menu closes on a click on the desktop
  4. with a Terminal window open and the desktop clicked (so the desktop
     is the task in front), the Terminal's X closes the Terminal and does
     NOT open the Start menu

SHOTS=<dir> keeps pictures of each step.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
import px_mouse as PM                                   # noqa: E402
from mouse_apps import boot_to_shell, ev                # noqa: E402
import windows_099 as W9                                # noqa: E402

ROOT = os.path.dirname(HERE)
ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
COLS, ROWS, SW, SH = 128, 50, 1280, 800
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-900:])
    return ok


def keep(q, name, img=None):
    if os.environ.get("SHOTS"):
        (img or PM.shot(q)).save(os.path.join(os.environ["SHOTS"], "m09188-%s.png" % name))


def to(q, x, y):
    """QEMU's vmmouse is the pointer once HavenDOS turns it on
    (v0.9.15.21): absolute, so the pointer goes straight to a pixel."""
    # it spans the desktop's reach, x 128..1152 here (measured: 0.8 x + 128)
    ax = max(0, min(32767, (x - 128) * 32768 * 5 // (4 * SW)))
    ev(q, [{"type": "abs", "data": {"axis": "x", "value": ax}},
           {"type": "abs", "data": {"axis": "y", "value": y * 32768 // SH}}])
    time.sleep(0.6)


def press(q, button):
    ev(q, [{"type": "btn", "data": {"down": True, "button": button}}]); time.sleep(0.12)
    ev(q, [{"type": "btn", "data": {"down": False, "button": button}}]); time.sleep(1.5)


def diff(a, b, x0, y0, x1, y1, step=4):
    return sum(1 for y in range(y0, y1, step) for x in range(x0, x1, step)
               if a.getpixel((x, y)) != b.getpixel((x, y)))


def main():
    Q.kill_stale()
    W9.COLS, W9.ROWS = COLS, ROWS
    with Q.Qemu(iso=ISO, mem=512, extra=["-device", "qemu-xhci,id=xhci",
                                         "-device", "usb-mouse,bus=xhci.0"]) as q:
        boot_to_shell(q)
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)
        for _ in range(2):
            q.key("esc"); time.sleep(0.5)

        A, B = (1000, 200), (700, 450)                 # two empty spots of the desktop
        to(q, *A); time.sleep(0.5)
        clean = PM.shot(q); keep(q, "0-desktop", clean)
        press(q, "right")
        img = PM.shot(q); keep(q, "1-menu", img)
        check("right-click: the desktop's menu opens at the pointer",
              diff(img, clean, A[0] + 4, A[1] + 6, A[0] + 90, A[1] + 110) > 150)

        to(q, *B); press(q, "left")
        img = PM.shot(q); keep(q, "2-left-elsewhere", img)
        check("a left click elsewhere on the desktop closes it",
              diff(img, clean, A[0] + 4, A[1] + 6, A[0] + 90, A[1] + 110) < 20,
              diff(img, clean, A[0] + 4, A[1] + 6, A[0] + 90, A[1] + 110))

        to(q, *A); press(q, "right")
        to(q, *B); press(q, "right")
        img = PM.shot(q); keep(q, "3-right-elsewhere", img)
        check("a right-click elsewhere: the menu is gone from the first spot ...",
              diff(img, clean, A[0] + 4, A[1] + 6, A[0] + 90, A[1] + 110) < 20,
              diff(img, clean, A[0] + 4, A[1] + 6, A[0] + 90, A[1] + 110))
        check("  ... and open at the second",
              diff(img, clean, B[0] + 4, B[1] + 6, B[0] + 90, B[1] + 110) > 150,
              diff(img, clean, B[0] + 4, B[1] + 6, B[0] + 90, B[1] + 110))
        q.key("esc"); time.sleep(1.0)

        # the Start menu, and a click on the desktop
        q.key("meta_l"); time.sleep(1.5)
        img = PM.shot(q); keep(q, "4-start", img)
        opened = diff(img, clean, 20, 200, 500, SH - 60)
        to(q, 1100, 300); press(q, "left")
        img = PM.shot(q); keep(q, "5-start-closed", img)
        check("the Start menu closes on a click on the desktop",
              opened > 500 and diff(img, clean, 20, 200, 500, SH - 60) < 40,
              (opened, diff(img, clean, 20, 200, 500, SH - 60)))

        # the X, with the desktop in front
        W9.open_app(q, "terminal")
        img = PM.shot(q); keep(q, "6-terminal", img)
        f = W9.frame(img)
        check("the Terminal opens in a window", f is not None, f)
        if f:
            x0, y0, x1, y1, bot = f
            spot = (1200, 120) if x1 < 1180 else (40, SH - 120)
            to(q, *spot); press(q, "left")              # the desktop: now it is in front
            to(q, x1 - 8, (y0 + y1) // 2); time.sleep(0.6)
            keep(q, "7-on-x")
            press(q, "left"); time.sleep(2.0)
            img = PM.shot(q); keep(q, "8-after-x", img)
            check("the X closes the Terminal", W9.frame(img) is None, W9.frame(img))
            d = diff(img, clean, 20, 200, 500, SH - 60)
            check("  ... and does not open the Start menu", d < 40, d)
    n = sum(results)
    print("\n%d/%d" % (n, len(results)))
    return 0 if results and n == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
