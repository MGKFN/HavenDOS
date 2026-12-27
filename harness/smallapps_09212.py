#!/usr/bin/env python3
"""smallapps_09212.py -- Calculator, Reminders, Notes, Calendar, Stopwatch.

  python3 harness/smallapps_09212.py [havendos.iso] [--ring=3] [--only=calc,todo] [--port=N]

What tests/test_smallapps.c cannot see: the real window, mouse and files.
Each app is closed and opened again, because that is where a ring 3 app
forgets. --ring=3 turns ring 3 on for all five first. SHOTS=<dir> takes
pictures: look at them. Run it in the tree the ISO was built in.
64-bit: HAVENDOS_QEMU=qemu-system-x86_64. The clock starts on Sunday 27
December 2026, 12:30."""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import games_rounds as G
import qemu as Q

T, P, W9, check = G.T, G.P, G.W9, G.check
RING = P.opt("ring", "0")


def again(q, g, name):
    g.keys("esc", wait=1.2)
    W9.open_app(q, name, settle=2.5)


def cat(q, g, path):
    """what is in a file: the Terminal copies it to the stick"""
    W9.open_app(q, "terminal", settle=2)
    q.line("cls"); q.line("cat " + path); time.sleep(0.8); g.shot("cat-" + path.strip("~/.").lower()[:5])
    q.line("exit"); time.sleep(1)


def calc(q, g):
    q.type("2^10", settle=0.1); g.keys("ret"); q.type("(9+16)r*p", settle=0.1); g.keys("ret"); g.shot("calc")
    q.type("999999999999*999999999999", settle=0.1); g.keys("ret"); g.shot("calc-big")
    again(q, g, "calculator"); g.shot("calc-again")


def todo(q, g):
    def add(what, when):
        q.type(what, settle=0.1); g.keys("ret", wait=0.8); q.type(when, settle=0.1); g.keys("ret", wait=0.8)
    add("Dentist", "fri 14:00"); add("Water the plants", "every day 8:00"); add("Milk", ""); add("Tea is ready", "in 1 min"); add("Rent", "31 jan every month")
    q.type("Wrong", settle=0.1); g.keys("ret", wait=0.8); q.type("whenever", settle=0.1); g.keys("ret", wait=0.8); g.shot("todo-wrong"); g.keys("esc", wait=0.8)
    g.shot("todo"); again(q, g, "reminders"); g.shot("todo-again")
    n = g.peek("notif_count")
    time.sleep(62); g.shot("todo-due")                      # the row is red
    check("the warning comes with an app in front", g.peek("notif_count") + n >= 3 and g.peek("notif_count") > 1, (n, g.peek("notif_count")))


def notes(q, g):
    for s in ("Buy a new cable for the screen", "A longer one, to see that a note of more than a line is shown whole, on as many lines as it needs, and not cut off at the edge of its card", "Call Sam"):
        q.type(s, settle=0.05); g.keys("ret", wait=0.5)
    g.keys("down", "down", wait=0.4); g.shot("notes")
    q.key("ctrl", "f"); time.sleep(0.4); q.type("cable", settle=0.1); time.sleep(0.4); g.shot("notes-find")
    g.keys("esc", wait=0.5); again(q, g, "notes"); g.shot("notes-again")


def calendar(q, g):
    g.shot("calendar"); g.keys("n", wait=0.8); q.type("Party", settle=0.1); g.keys("ret", wait=0.8); q.type("20:00", settle=0.1); g.keys("ret", wait=0.8)
    g.shot("calendar-new"); again(q, g, "calendar"); g.shot("calendar-again"); g.keys("right", wait=0.8); g.shot("calendar-jan")


def stopwatch(q, g):
    g.keys("spc")
    for w in (1.0, 0.4, 1.6, 0.8):
        time.sleep(w); g.keys("l")
    g.shot("watch"); again(q, g, "stopwatch"); g.keys("spc"); g.shot("watch-again")
    g.keys("tab", wait=0.6); g.shot("timer"); g.keys("right", "right", "up", wait=0.3); g.shot("timer-set")


def click(q, g):
    """Start with the mouse: up to 0.9.21.1 that click came again in every frame"""
    from PIL import Image, ImageChops
    # --at: where Start is (619,317 when it is the first window)
    d = os.environ.setdefault("SHOTS", "/tmp")
    x, y = (int(v) for v in P.opt("at", "0,0").split(","))
    if not x:
        g.shot("click"); return
    g.click(x, y); time.sleep(2); g.mv(x, y + 200); time.sleep(0.5)
    g.shot("click-a"); time.sleep(0.6); g.shot("click-b")
    a, b = (Image.open("%s/ptr-click-%s.png" % (d, n)) for n in "ab")
    same = lambda box: ImageChops.difference(a.crop(box), b.crop(box)).getbbox() is None
    check("the Stopwatch runs after a click on Start", not same((x - 200, y - 110, x + 150, y - 30)))
    check("and its buttons stay as they are", same((x - 100, y - 20, x + 60, y + 25)))


APPS = {"calc": ("calculator", calc), "todo": ("reminders", todo), "notes": ("notes", notes), "calendar": ("calendar", calendar), "stopwatch": ("stopwatch", stopwatch)}


def main():
    only = [a for a in P.opt("only", ",".join(APPS)).split(",") if a]
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % T.A.PORT, extra=["-rtc", "base=2026-12-27T12:30:00"]) as q:
        P.demo_desktop(q)
        g = G.Guest(q)
        if RING == "3":
            W9.open_app(q, "terminal", settle=2)
            for n in only:
                q.line("app ring3 %s on" % {"click": "stopwatch"}.get(n, n)); time.sleep(0.6)
            g.shot("ring3-on"); q.line("exit"); time.sleep(1)
        for n in only:
            if n == "click":
                W9.open_app(q, "stopwatch", settle=2.5); click(q, g)
                continue
            W9.open_app(q, APPS[n][0], settle=2.5)
            APPS[n][1](q, g)
            g.keys("esc", wait=1.2)
        log = P.klog(q)
        check("nothing crashed", "guard" not in log)
        check("nothing was refused", "may not" not in log, [l for l in log.splitlines() if "may not" in l][:3])
        if RING == "3":
            check("they ran in ring 3", log.count("ring 3") >= len(only), [l for l in log.splitlines() if "ring 3" in l][:6])
    print("small apps: %s" % ("passed" if not T.bad else "%d FAILED" % len(T.bad)))
    sys.exit(bool(T.bad))


if __name__ == "__main__":
    main()
