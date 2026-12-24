#!/usr/bin/env python3
"""run.py -- Writer, Sheets and Slides on a PC, without HavenDOS (Linux, gcc).

  python3 tests/office/run.py            build and check
  python3 tests/office/run.py --write    keep the answers of formulas.txt as the right ones

Checks every formula of formulas.txt (they are in formulas.xlsx) against
formulas.ok, and that a workbook and a
presentation come through a save unchanged, and plays 24 times 260 random
clicks and keys on Slides (--fuzz=N for more). Leaves three programs in OUT
(default /tmp/hd_office_pc): `writer`, `sheets` and `slides`, the apps
themselves, played by a
script of steps: STEPS=file APPDIR=apps/writer APPDATA=dir OUT/writer. The
steps are at the top of host.c. harness/office_0920.py tests in HavenDOS.
LibreOffice 24.2 gives the same answers but for nine, where Sheets does what
Excel does: "a"&1&TRUE, SUM with "6" in it, AVERAGEA, COUNT and COUNTA over
truth values and empty text, the two XLOOKUPs, SQRT(-1) and TRUE>"z"."""
import os
import random
import re
import shutil
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.environ.get("OUT", "/tmp/hd_office_pc")
W, S = os.path.join(ROOT, "apps/writer/src"), os.path.join(ROOT, "apps/sheets/src")
P = os.path.join(ROOT, "apps/slides/src")
CC = ["gcc", "-O1", "-g", "-fsanitize=address,undefined", "-DHOST", "-D_GNU_SOURCE", "-w", "-I" + os.path.join(ROOT, "sdk/include"), "-I" + S, "-I" + W]
bad = 0


def build(name, files):
    subprocess.run(CC + files + ["-lm", "-o", os.path.join(OUT, name)], check=True)


def check(name, ok, why=""):
    global bad
    bad += not ok
    print("  %s  %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "\n        " + str(why)[:1500]))


def run(*a):
    return subprocess.run([os.path.join(OUT, a[0])] + list(a[1:]), capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))


def monkey(seed, first):
    """clicks and keys as they come, from the same seed the same ones"""
    r, o = random.Random(seed), (["open " + first] if first else []) + ["wait 1"]
    keys = ["10", "0x09", "27", "8", "0x147", "0x148", "0x149", "0x14B", "0x14D", "0x14F", "0x150", "0x151", "0x153"]
    for _ in range(260):
        k, x, y, m = r.random(), r.randint(200, 1090), r.randint(75, 690), r.choice(["", "", "", "s", "c"])
        menu = "menu %d" % r.randint(0, 14)
        if k < .22:
            o.append("click %d %d %s" % (x, y, m))
        elif k < .34:
            o.append("drag %d %d %d %d" % (x, y, x + r.randint(-200, 200), y + r.randint(-150, 150)))
        elif k < .44:
            o += [menu, "click %d 16" % r.choice([25, 70, 120, 172, 228, 292, 354])]
        elif k < .52:
            o += ["click %d 50" % r.randint(10, 900), "wait 1", "click %d %d" % (r.randint(180, 700), r.randint(80, 380))]
        elif k < .6:
            o += [menu, "right %d %d" % (x, y)]
        elif k < .72:
            o.append("type " + r.choice(["Hello world", "a", "\u00e4\u20ac x", "long text that has to wrap over a few lines of the box"]))
        elif k < .97:
            o.append("key %s %s" % (r.choice(keys), r.choice(["", "s", "c", "cs"])) if r.random() < .6 else "key %s c" % r.choice("zzyacxvdgbiu"))
        elif k < .985:
            o.append("dbl %d %d" % (x, y))
        else:
            o += ["key 0x13F", "wait 2", "key 0x14D", "wait 2", "key 27"]
        if r.random() < .2:
            o.append("wait 1")
    return "\n".join(o + ["key 27", "key 27", "wait 1", "key 27"] + ["answer 1"] * 4) + "\n"


def play(seed, first):
    d = os.path.join(OUT, "play%d" % seed)
    os.makedirs(d, exist_ok=True)
    if first:                                               # a copy: random keys save, too
        first = shutil.copy(first, os.path.join(d, "played.pptx"))
    open(os.path.join(d, "steps"), "w", encoding="utf-8").write(monkey(seed, first))
    r = subprocess.run([os.path.join(OUT, "slides")], capture_output=True, text=True, errors="replace", cwd=d, timeout=300,
                       env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0", STEPS="steps", APPDATA=d, APPDIR=os.path.join(ROOT, "apps/slides")))
    m = re.search(r".*(runtime error|ERROR: Addr).*", r.stdout + r.stderr)
    return None if not r.returncode and not m else "seed %d: %s" % (seed, m.group(0) if m else "ends with %d" % r.returncode)


def parts(f):
    z = zipfile.ZipFile(f)
    return {n: z.read(n) for n in z.namelist()}


def deck():
    a, b, c = os.path.join(HERE, "features.pptx"), os.path.join(OUT, "same.pptx"), os.path.join(OUT, "touch.pptx")
    os.environ["APPDIR"] = os.path.join(ROOT, "apps/slides")
    r = run("ptool", a, b)
    check("a presentation is read and written", r.returncode == 0 and "rror" not in r.stderr, r.stderr)
    x, y = parts(a), parts(b)
    other = [n for n in set(x) | set(y) if x.get(n) != y.get(n) and n not in ("[Content_Types].xml", "ppt/presentation.xml")]
    check("and holds the same", not other, other)
    r = run("ptool", a, "touch", c)
    check("also when every shape is written anew", r.returncode == 0 and "rror" not in r.stderr, r.stderr)
    check("with the same words", run("ptool", a, "text").stdout == run("ptool", c, "text").stdout and run("ptool", a, "text").stdout)
    n = next((int(v[7:]) for v in sys.argv if v.startswith("--fuzz=")), 24)
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        wrong = [w for w in ex.map(lambda s: play(s, a if s % 2 else ""), range(1, n + 1)) if w]
    check("%d times random clicks and keys on Slides" % n, not wrong, "\n        ".join(wrong))


def main():
    os.makedirs(OUT, exist_ok=True)
    src = lambda d, *n: [os.path.join(d, x + ".c") for x in n]
    shared = src(W, "buf", "zip", "xml")
    draw = [os.path.join(HERE, "host.c"), os.path.join(ROOT, "sdk/lib/draw.c")]
    build("stool", [os.path.join(HERE, "stool.c")] + src(S, "book", "calc", "numfmt", "xlsx") + shared)
    build("writer", draw + [os.path.join(W, f) for f in sorted(os.listdir(W)) if f.endswith(".c")])
    build("sheets", draw + src(S, "main", "grid", "book", "calc", "numfmt", "xlsx") + shared + src(W, "font", "pdf", "ui"))
    slides = src(P, "deck", "pptin", "pptout", "design", "text", "paint")
    build("slides", draw + slides + src(P, "main", "show") + shared + src(W, "font", "pdf", "ui"))
    build("ptool", ["-DTOOL", os.path.join(HERE, "ptool.c")] + draw + slides + shared + src(W, "font", "pdf"))

    lines = [l for l in open(os.path.join(HERE, "formulas.txt"), encoding="utf-8").read().split("\n") if l]
    r = run("stool", os.path.join(HERE, "formulas.xlsx"), "-v")
    got = [l for l in r.stdout.split("\n") if l.startswith("F\tA")]
    ok = os.path.join(HERE, "formulas.ok")
    if "--write" in sys.argv:
        open(ok, "w", encoding="utf-8").write("\n".join(got) + "\n")
    want = [l for l in open(ok, encoding="utf-8").read().split("\n") if l.startswith("F\tA")]
    diff = [(lines[i] if i < len(lines) else "?", a, b) for i, (a, b) in enumerate(zip(want, got)) if a != b]
    check("%d formulas" % len(want), len(want) == len(got) and not diff and not r.stderr, diff[:5] or r.stderr)

    a, b = os.path.join(HERE, "marks.xlsx"), os.path.join(OUT, "marks.xlsx")
    r = run("stool", a, b)
    check("a workbook is read and written", r.returncode == 0 and "ERROR" not in r.stderr, r.stderr)
    check("and holds the same", run("stool", a, "-v").stdout == run("stool", b, "-v").stdout)
    deck()
    print("%s" % ("all passed" if not bad else "%d failed" % bad))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
