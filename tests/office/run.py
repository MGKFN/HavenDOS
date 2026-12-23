#!/usr/bin/env python3
"""run.py -- Writer and Sheets on a PC, without HavenDOS (Linux, gcc).

  python3 tests/office/run.py            build and check
  python3 tests/office/run.py --write    keep the answers of formulas.txt as the right ones

Checks every formula of formulas.txt (they are in formulas.xlsx) against
formulas.ok, and that a workbook and a
document come through a save unchanged. Leaves two programs in OUT (default
/tmp/hd_office_pc): `writer` and `sheets`, the apps themselves, played by a
script of steps: STEPS=file APPDIR=apps/writer APPDATA=dir OUT/writer. The
steps are at the top of host.c. harness/office_0920.py tests in HavenDOS.
LibreOffice 24.2 gives the same answers but for nine, where Sheets does what
Excel does: "a"&1&TRUE, SUM with "6" in it, AVERAGEA, COUNT and COUNTA over
truth values and empty text, the two XLOOKUPs, SQRT(-1) and TRUE>"z"."""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.environ.get("OUT", "/tmp/hd_office_pc")
W, S = os.path.join(ROOT, "apps/writer/src"), os.path.join(ROOT, "apps/sheets/src")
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


def main():
    os.makedirs(OUT, exist_ok=True)
    src = lambda d, *n: [os.path.join(d, x + ".c") for x in n]
    shared = src(W, "buf", "zip", "xml")
    draw = [os.path.join(HERE, "host.c"), os.path.join(ROOT, "sdk/lib/draw.c")]
    build("stool", [os.path.join(HERE, "stool.c")] + src(S, "book", "calc", "numfmt", "xlsx") + shared)
    build("writer", draw + [os.path.join(W, f) for f in sorted(os.listdir(W)) if f.endswith(".c")])
    build("sheets", draw + src(S, "main", "grid", "book", "calc", "numfmt", "xlsx") + shared + src(W, "font", "pdf", "ui"))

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
    print("%s" % ("all passed" if not bad else "%d failed" % bad))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
