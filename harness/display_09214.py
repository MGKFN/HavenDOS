#!/usr/bin/env python3
"""display_09214.py -- three display bugs of 0.9.21.3, in pictures and checks.

  retro    Retro PC a second time: nothing of its list is left round the old PC
  caret    the Terminal's cursor stands at the prompt after a snapped window
           is maximised and put back, and after it is resized with the mouse
  size     Settings > Display > Size with a Terminal behind it: the Terminal
           stays readable (a 1920x1080 panel; 1280x800 has one size only)

  python3 harness/display_09214.py [havendos.iso] [--only=retro,caret,size] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures."""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fixes_09212 as H
from PIL import Image, ImageChops

A, O, P, W9, X = H.A, H.O, H.P, H.W9, H.X


def see(d, n):
    return Image.open(d.shot(n)).convert("RGB")


def retro():
    img, vm = X.boot("retro")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "retro")
        W9.open_app(q, "retro pc", settle=3)
        if "-i" in sys.argv:
            return O.talk(d)
        ring = lambda im: im.crop((168, 110, 206, 520)).getextrema()       # left of the old screen; a second window opens 32 px further
        q.key("ret"); time.sleep(5); one = see(d, "first")
        A.check("retro: the first time, only the surround", max(b for a, b in ring(one)) < 40, ring(one))
        q.key("f4"); time.sleep(2); lst = see(d, "list")
        A.check("retro: F4 goes back to the list", max(b for a, b in ring(lst)) > 100, ring(lst))
        q.key("ret"); time.sleep(5); two = see(d, "second")
        A.check("retro: the second time too", max(b for a, b in ring(two)) < 40, ring(two))
        q.key("f4"); time.sleep(1.5); q.key("esc"); time.sleep(1.5)
        W9.open_app(q, "retro pc", settle=3); q.key("ret"); time.sleep(5); three = see(d, "opened-again")
        A.check("retro: and in a new window", max(b for a, b in ring(three)) < 40, ring(three))


def carets(im, box, cw, ch):
    """Cells of box that are one solid light colour: the caret on a space."""
    out = []
    x0, y0, x1, y1 = box
    for y in range(y0, y1 - ch + 1, ch):
        for x in range(x0, x1 - cw + 1, cw):
            c = im.crop((x, y, x + cw, y + ch)).getcolors(4)
            if c and len(c) == 1 and max(c[0][1]) > 100:
                out.append(((x - x0) // cw, (y - y0) // ch))
    return out


def caret():
    img, vm = X.boot("caret")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "caret")
        W9.open_app(q, "terminal", settle=3)
        if "-i" in sys.argv:
            return O.talk(d)
        q.key("meta_l", "right"); time.sleep(1.5); q.key("esc"); time.sleep(1)
        q.line("cls"); q.line("ver"); q.line("ls /"); time.sleep(2)

        def at_prompt(name, box):
            im = see(d, name); c = carets(im, box, 16, 32)
            rows = [r for r in range((box[3] - box[1]) // 32)
                    if max(b for a, b in im.crop((box[0], box[1] + r * 32, box[0] + 60, box[1] + r * 32 + 32)).getextrema()) > 90]
            A.check("caret: %s: one, on the last line" % name, len(c) == 1 and rows and c[0][1] == rows[-1], (c, rows))
        R = (640, 32, 1280, 736)
        at_prompt("snapped", R)
        for i in range(2):
            q.key("meta_l", "up"); time.sleep(1.2); see(d, "max%d" % i)
            q.key("meta_l", "down"); time.sleep(1.2); at_prompt("restored%d" % i, R)
        d.click(1208, 16); time.sleep(1.2); see(d, "max-click"); d.click(1208, 16); time.sleep(1.2); at_prompt("clicked", R)
        for _ in range(4):
            q.line("ls /"); time.sleep(0.6)
        time.sleep(1); at_prompt("full", R)
        q.key("meta_l", "up"); time.sleep(1.2); see(d, "quarter")
        q.key("meta_l", "up"); time.sleep(1.2); q.key("meta_l", "down"); time.sleep(1.2); see(d, "after")


def size():
    # the Terminal's text left of Settings: the same behind it as in front
    left = (82, 60, 230, 900)
    was, A.ISO = A.ISO, H.full_hd(A.ISO)
    img, vm = X.boot("size", extra=["-vga", "std", "-global", "VGA.vgamem_mb=32"])
    try:
        with vm as q:
            P.demo_desktop(q); d = O.Desk(q, "size")
            W9.open_app(q, "terminal", settle=3)
            if "-i" in sys.argv:
                return O.talk(d)
            q.line("cls"); q.line("ver"); q.line("ls /"); time.sleep(2); see(d, "before")
            W9.open_app(q, "files", settle=3)
            W9.open_app(q, "display", settle=3); see(d, "settings")
            for n in ("150", "175", "200", "100", "125"):
                q.key("right"); time.sleep(3); behind = see(d, n)
                if n in ("150", "100"):
                    q.key("alt", "f4"); time.sleep(1.5); see(d, n + "-files")
                    q.key("alt", "tab"); time.sleep(1.5); front = see(d, n + "-term")
                    diff = ImageChops.difference(behind.crop(left), front.crop(left)).convert("L")
                    off = sum(p > 60 for p in diff.getdata()); ink = sum(p > 120 for p in front.crop(left).convert("L").getdata())
                    A.check("size: %s%%: the Terminal behind Settings shows its text" % n, ink > 300 and off < ink / 10, (off, ink))
                    q.line("ver"); time.sleep(1); see(d, n + "-typed")
                    W9.open_app(q, "display", settle=3)
    finally:
        A.ISO = was


ALL = {"retro": retro, "caret": caret, "size": size}

if __name__ == "__main__":
    os.makedirs(O.OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for n in O.opt("only", ",".join(ALL)).split(","):
        ALL[n]()
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)
