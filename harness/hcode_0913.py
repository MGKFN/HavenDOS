#!/usr/bin/env python3
"""hcode_0913.py -- v0.9.13: Haven Code, the Trash, files on the desktop.

On QEMU's 1280x800 at 128x50:

  1. a fresh desktop has the starter icons and the Trash (a picture, SHOTS)
  2. Haven Code opens from the Start menu as a window
  3. Ctrl+P finds hello.py by name and opens it
  4. typing at the end of it and Ctrl+S saves (the Terminal reads it back,
     brackets paired as typed)
  5. F5 runs it with Python; the output is in the panel (a picture, SHOTS)
  6. its X closes it
  7. the command palette switches the theme and pins the file to the desktop
  8. dragging its tile onto the Trash puts the file in TRASH, and TRASH.CFG
     remembers where it was
  9. the Trash (a folder of File Manager since v0.9.21.1) lists it; Enter asks,
     and "Put back" restores it to where it was
 10. `trash hello.py` from the Terminal does the same

SHOTS=<dir> keeps pictures of each step.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
import px_mouse as PM                                   # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402
import windows_099 as W9                                # noqa: E402

ROOT = os.path.dirname(HERE)
ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
COLS, ROWS = 128, 50
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-900:])
    return ok


def keep(q, name):
    if os.environ.get("SHOTS"):
        PM.shot(q).save(os.path.join(os.environ["SHOTS"], "hc0913-%s.png" % name))


def screen(q):
    import fbtext
    q.shot("/tmp/hc0913.ppm"); time.sleep(0.4)
    t = fbtext.text("/tmp/hc0913.ppm", COLS, ROWS)
    return t if isinstance(t, str) else "\n".join(t)


def slow(q):
    orig = q.line
    q.line = lambda s, settle=0.09, pause=0.35: orig(s, settle=settle, pause=pause)


def close_window(q):
    f = W9.frame(PM.shot(q))
    if f:
        PM.to(q, f[2] - 24, (f[1] + f[3]) // 2); PM.click(q); time.sleep(2.5)
    return f


def main():
    Q.kill_stale()
    W9.COLS, W9.ROWS = COLS, ROWS
    with Q.Qemu(iso=ISO, mem=512, extra=["-device", "qemu-xhci,id=xhci",
                                         "-device", "usb-mouse,bus=xhci.0"]) as q:
        boot_to_shell(q)
        slow(q)
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)
        keep(q, "desktop")

        # the file goes in the home folder, where Haven Code's tree starts
        W9.open_app(q, "terminal", settle=4.0)
        q.line("echo print('hello from Haven Code') > hello.py"); time.sleep(1.5)
        close_window(q)

        W9.open_app(q, "haven code", settle=4.0)
        f = W9.frame(PM.shot(q)); keep(q, "open")
        check("Haven Code opens as a window", f is not None, f)

        q.key("ctrl", "p"); time.sleep(1.0)
        q.type("hello", settle=0.1); time.sleep(0.8)
        keep(q, "quickopen")
        q.key("ret"); time.sleep(1.5)
        q.key("ctrl", "end"); time.sleep(0.4)
        q.key("ret"); time.sleep(0.3)
        q.type("print(len([1, 2, 3]) * 14)", settle=0.1); time.sleep(0.5)
        q.key("ctrl", "s"); time.sleep(1.5)
        keep(q, "edited")
        q.key("f5"); time.sleep(5.0)
        keep(q, "run")
        # the command palette: a theme, then pin this file to the desktop
        q.key("ctrl", "shift", "p"); time.sleep(1.0)
        q.type("light", settle=0.1); time.sleep(0.6)
        keep(q, "palette")
        q.key("ret"); time.sleep(1.5)
        keep(q, "light")
        q.key("ctrl", "shift", "p"); time.sleep(1.0)
        q.type("pin to", settle=0.1); time.sleep(0.6); q.key("ret"); time.sleep(1.5)
        f = close_window(q)
        check("its X closes it", f is not None and W9.frame(PM.shot(q)) is None, f)

        W9.open_app(q, "terminal", settle=4.0)
        q.line("cls"); time.sleep(1)
        q.line("cat hello.py"); time.sleep(1.5)
        s = screen(q)
        check("Ctrl+P opened it and Ctrl+S saved the new line",
              "print('hello from Haven Code')" in s and "print(len([1, 2, 3]) * 14)" in s, s[-700:])
        check("... brackets typed over, not doubled", "14))" not in s and "3]])" not in s, s[-700:])
        close_window(q)

        # hello.py is on the desktop now, after the Trash: drag it onto it
        keep(q, "pinned")
        PM.to(q, 915, 62); PM.drag(q, -104, 0); time.sleep(2.0)
        keep(q, "dragged")
        W9.open_app(q, "terminal", settle=4.0)
        q.line("cls"); time.sleep(1)
        q.line("trash"); time.sleep(1.5)
        q.line("cat /TRASH.CFG"); time.sleep(1.5)
        s = screen(q)
        check("hello.py dragged from the desktop onto the Trash went in", "holds 1 file" in s, s[-500:])
        check("... TRASH.CFG remembers where it was", "home/admin/hello.py" in s.lower(), s[-700:])
        close_window(q)

        W9.open_app(q, "trash", settle=4.0)
        keep(q, "trashwin")
        f = W9.frame(PM.shot(q))
        check("the Trash opens in a window", f is not None, f)
        q.key("ret"); time.sleep(1.0); q.key("ret"); time.sleep(2.0)     # "Put back" is the first button
        keep(q, "restored")
        close_window(q)

        W9.open_app(q, "terminal", settle=4.0)
        q.line("cls"); time.sleep(1)
        q.line("cat hello.py"); time.sleep(1.5)
        q.line("trash"); time.sleep(1.5)
        s = screen(q)
        check("Enter in the Trash restored it where it was", "hello from Haven Code" in s, s[-700:])
        check("... and the Trash is empty again", "holds 0 files" in s, s[-700:])
        q.line("trash hello.py"); time.sleep(1.5)
        q.line("trash"); time.sleep(1.5)
        s = screen(q); keep(q, "trashcmd")
        check("`trash hello.py` moves it too", "moved to the trash: home/admin/hello.py" in s.lower() and "holds 1 file" in s, s[-700:])

    n = sum(results)
    print("\n%d/%d" % (n, len(results)))
    sys.exit(0 if n == len(results) else 1)


if __name__ == "__main__":
    main()
