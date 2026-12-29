#!/usr/bin/env python3
"""round_09214.py -- the app round of 0.9.21.4: File Manager and Text Editor.

  files    sorting by a click on a title, several files with Shift, Ctrl and
           Ctrl+A, copied, moved and thrown away together, a folder of the
           path clicked, a name typed
  editor   long lines go on in the next row, Save As, the right-click menu

  python3 harness/round_09214.py [havendos.iso] [--only=files,editor] [--ring=3] [--port=N] [-i]

What the disk holds in the end is checked; for the rest look at the pictures
(SHOTS=<dir>). 64-bit: HAVENDOS_QEMU=qemu-system-x86_64. The sorting, picking
and wrapping themselves: tests/test_fxlist.c and tests/test_hcwrap.c."""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fixes_0922 as F
from PIL import Image, ImageChops

A, O, P, W9, X = F.A, F.O, F.P, F.W9, F.X
RING = O.opt("ring", "0")


def term(q, *lines):
    W9.open_app(q, "terminal", settle=2.5)
    for l in lines:
        q.line(l); time.sleep(0.7)
    time.sleep(1.5); q.key("alt", "f4"); time.sleep(1)


def read(img, n):
    return subprocess.run(["mtype", "-i", img, "::" + n], capture_output=True, text=True).stdout


def see(d, n):
    return Image.open(d.shot(n)).convert("RGB")


ROW = lambda i: 193 + 36 * i                 # the rows of the list, in the window as it opens
NAME, KIND, SIZE = (("click", x, 160) for x in (400, 862, 1020))


def files():
    img, vm = X.boot("files")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "files")
        term(q, "mkdir /LAB", "mkdir /LAB/DEEP", "mkdir /LAB/DEEP/END", "mkdir /OUT", "echo b > /LAB/BEE.TXT", "echo b > /LAB/ANT.PY",
             "echo a long line of many letters > /LAB/COW.TXT", "echo mid mid mid > /LAB/CAT.MD")
        W9.open_app(q, "file manager", settle=3)
        d.play([("click", 240, 191), "wait0.7", "=lab", "wait0.5", ("shot", "typed"), "ret", "wait1", ("shot", "lab")])
        if "-i" in sys.argv:
            return O.talk(d)
        # DEEP, ANT, BEE, CAT, COW
        for n, h in (("size", SIZE), ("size-back", SIZE), ("kind", KIND), ("name", NAME), ("name-back", NAME), ("name-again", NAME)):
            d.play([h, ("move", 700, 560), "wait0.4", ("shot", n)])
        d.play([("click", 500, ROW(1)), "shift+down", "shift+down", "wait0.3", ("shot", "shift"), "ctrl+c", "wait0.4", ("shot", "copied")])
        # the path: down two folders, and a click on LAB
        d.play([("click", 500, ROW(0)), "ret", "wait0.8", "ret", "wait0.8", ("shot", "deep"), ("click", 418, 120), "wait0.8", ("shot", "path")])
        # to OUT: ANT, BEE and CAT come there
        d.play([("click", 240, 191), "wait0.7", "=out", "wait0.3", "ret", "wait0.8", "ctrl+v", "wait1.5", ("shot", "pasted")])
        # Ctrl+click: ANT and CAT are cut and go into LAB/DEEP; then all of OUT into the Trash
        d.play([("click", 500, ROW(0))]); q.cmd_qmp("input-send-event", events=[{"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": "ctrl"}}}])
        d.play([("click", 500, ROW(2))]); q.cmd_qmp("input-send-event", events=[{"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": "ctrl"}}}])
        d.play(["wait0.3", ("shot", "ctrl"), ("click", 500, ROW(2), "right"), "wait0.6", ("shot", "menu"), "down", "ret", "wait0.5", ("shot", "cut")])
        d.play([("click", 240, 191), "wait0.7", "=lab", "ret", "wait0.8", ("click", 500, ROW(0)), "ret", "wait0.8", "ctrl+v", "wait1.5", ("shot", "moved")])
        d.play([("click", 240, 191), "wait0.7", "=lab", "ret", "wait0.8", "ctrl+a", "wait0.3", ("shot", "all"), "esc", "wait0.3", ("shot", "none"),
                "ctrl+a", "delete", "wait2", ("shot", "trashed")])
        # two files that are cut and pasted in the Trash
        d.play([("click", 500, ROW(0)), "ret", "wait0.8", "end", "shift+up", "wait0.3", ("shot", "two"), "ctrl+x", ("click", 240, 263), "wait0.8", "ctrl+v", "wait1.5", ("shot", "in-trash"), "esc", "wait1"])
        term(q, "ls /LAB > /USB/LAB.TXT", "ls /LAB/DEEP > /USB/DEEP.TXT", "ls /OUT > /USB/OUT.TXT", "trash > /USB/TRASH.TXT")
        log = P.klog(q)
    got = {n: read(img, n + ".TXT").upper() for n in ("LAB", "DEEP", "OUT", "TRASH")}
    has = lambda n: [f for f in ("ANT", "BEE", "CAT", "COW", "DEEP", "END") if f in got[n].split(".") or f in got[n].replace(".", " ").replace("/", " ").split()]
    A.check("three were copied, two of them moved on", has("OUT") == ["BEE"], got["OUT"])
    A.check("Ctrl+A and Delete: the files are gone, the folder stays", has("LAB") == ["DEEP"], got["LAB"])
    A.check("the two went into the Trash from the folder below", has("DEEP") == ["END"], got["DEEP"])
    A.check("the Trash holds all six", "HOLDS 6 FILES" in got["TRASH"], got["TRASH"])
    A.check("nothing crashed", "guard" not in log)


LONG = "the quick brown fox jumps over the lazy dog and runs into the forest where it lives with a family of owls that like to read long books at night when the moon is out"


def editor():
    img, vm = X.boot("editor")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "editor")
        if RING == "3":
            term(q, "app ring3 notepad on", "app ring3 code on")
        W9.open_app(q, "text editor", settle=3)
        if "-i" in sys.argv:
            return O.talk(d)
        d.play(["=" + LONG, "ret", "ret", "=short", "ctrl+s", "wait1", "=ONE.TXT", "ret", "wait1.5", ("shot", "saved")])
        # up by the rows on the screen: into the second row of the first line
        d.play(["up", "up", "=XX", "wait0.3", ("shot", "row2"), "up", "=YY", "wait0.3", ("shot", "row1")])
        o = 32 if RING == "3" else 0                    # one window later: a step down and right
        # a click in the second row, a selection over both, and what is copied
        d.play([("click", 300 + o, 125 + o), "=ZZ", "wait0.3", ("shot", "click"), ("drag", 300 + o, 109 + o, 400 + o, 125 + o), "wait0.3", ("shot", "drag"), "ctrl+c", "ctrl+end", "ret", "ctrl+v", "wait0.3", ("shot", "copied")])
        d.play([("click", 600 + o, 400 + o, "right"), "wait0.6", ("shot", "menu"), ("click", 640 + o, 534 + o), "wait1.2", ("shot", "save-as")])
        for _ in range(3):
            q.key("backspace"); time.sleep(0.1)
        d.play(["wait0.3", "=MD", "ret", "wait1.5", ("shot", "saved-as"), "=more", "ctrl+s", "wait1", ("shot", "saved-both")])
        d.play(["ctrl+shift+s", "wait1", ("shot", "again"), "esc", "wait0.6", "ctrl+home", "alt+z", "wait0.5", ("shot", "no-wrap"), "end", "wait0.3", ("shot", "no-wrap-end"), "alt+z", "wait0.5", ("shot", "wrap-again")])
        # a page of long lines: down, up, and the end of it
        d.play(["ctrl+n", "wait0.8"])
        for i in range(9):
            d.play(["=%d word word word " % i, "ctrl+a", "ctrl+c", "ctrl+end", "ctrl+v", "wait0.2"])
        d.play(["wait1", ("shot", "page-end"), "ctrl+home", "wait0.5", ("shot", "page-top"), "pgdn", "wait0.5", ("shot", "page-down"), "pgup", "wait0.5", ("shot", "page-up"), "down", "down", "down", "wait0.4", ("shot", "page-3")])
        q.key("alt", "f4"); time.sleep(1.5); d.shot("closing"); d.play(["esc", "wait0.6"]); d.shot("still")
        # Haven Code does not wrap until it is told to
        q.key("alt", "f4"); time.sleep(1.5); d.play(["right", "ret", "wait1.5", ("shot", "closed")])
        term(q, "cp ~/ONE.TXT /USB/ONE.TXT", "cp ~/ONEMD /USB/TWO.TXT", "cp ~/ONE.MD /USB/TWO.TXT", "ls ~ > /USB/HOME.TXT")
        log = P.klog(q)
    one, two = read(img, "ONE.TXT"), read(img, "TWO.TXT")
    A.check("the file has no line breaks that nobody typed", one.split("\n")[0] == LONG and len(one.rstrip("\n").split("\n")) == 3, one)
    A.check("Save As left the first file alone", "XX" not in one and "more" not in one, one)
    A.check("... and what came after went into the new one", all(s in two for s in ("XX", "YY", "ZZ", "more")), (two, read(img, "HOME.TXT")))
    A.check("nothing crashed", "guard" not in log)
    if RING == "3":
        A.check("it ran in ring 3", "ring 3" in log and "may not" not in log, [l for l in log.splitlines() if "ring 3" in l or "may not" in l][:5])


ALL = {"files": files, "editor": editor}

if __name__ == "__main__":
    os.makedirs(O.OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for n in O.opt("only", ",".join(ALL)).split(","):
        ALL[n]()
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)
