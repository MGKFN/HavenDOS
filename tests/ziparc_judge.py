#!/usr/bin/env python3
"""ziparc_judge.py PROGRAM -- shell/ziparc.c against Python's zipfile: its zips
read here, ours read there, damaged ones refused without a crash (the program
is built with the address sanitizer)."""
import io
import os
import random
import subprocess
import sys
import tempfile
import zipfile

prog, bad, n = sys.argv[1], 0, 0
r = random.Random(1)


def ok(name, good):
    global bad, n
    n += 1
    if not good:
        bad += 1
        print("  FAIL", name)


def run(*a):
    return subprocess.run([prog] + list(a), capture_output=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))


with tempfile.TemporaryDirectory() as d:
    p = lambda x: os.path.join(d, x)
    text = ("The quick brown fox. " * 3000).encode()
    files = {"empty": b"", "one": b"x", "text.txt": text, "noise.bin": r.randbytes(70000), "zeros": bytes(300000),
             "words": b"".join(r.choice([b"alpha ", b"beta ", b"gamma\n"]) for _ in range(40000))}
    for method, mn in ((zipfile.ZIP_STORED, "stored"), (zipfile.ZIP_DEFLATED, "deflated")):
        b = io.BytesIO()
        with zipfile.ZipFile(b, "w", method) as z:
            z.writestr("dir/", b"")
            for k, v in files.items():
                z.writestr("dir/" + k, v)
            z.writestr("f\u00fcr.txt", b"utf")
            z.comment = b"a comment at the end"
        open(p("a.zip"), "wb").write(b.getvalue())
        os.makedirs(p(mn))
        q = run("read", p("a.zip"), p(mn))
        ok(mn + " zip is read", q.returncode == 0 and b"dir dir" in q.stdout and "ok f\u00fcr.txt".encode("latin1") in q.stdout)
        for i, (k, v) in enumerate(files.items()):
            ok(mn + " " + k, os.path.exists(p("%s/%d" % (mn, i + 1))) and open(p("%s/%d" % (mn, i + 1)), "rb").read() == v)
    names = []
    for k, v in files.items():
        open(p(k), "wb").write(v)
        names.append(p(k))
    ok("a zip is made", run("make", p("o.zip"), *names).returncode == 0)
    z = zipfile.ZipFile(p("o.zip"))
    ok("Python finds it whole", z.testzip() is None and z.namelist()[0] == "folder \u00e4/")
    for k, v in files.items():
        ok("made " + k, z.read("folder \u00e4/" + k) == v)
    ok("and small", os.path.getsize(p("o.zip")) < 140000)
    src = open(p("a.zip"), "rb").read()
    crash = 0
    for i in range(300):
        b = bytearray(src)
        for _ in range(r.randint(1, 6)):
            k = r.randrange(len(b)) if r.random() < .3 else len(b) - r.randint(1, 900)
            b[k] = r.randrange(256)
        if r.random() < .2:
            b = b[r.randrange(len(b)):]
        open(p("b.zip"), "wb").write(b)
        q = run("read", p("b.zip"), p("stored"))
        crash += q.returncode not in (0, 1) or b"Sanitizer" in q.stderr or b"runtime error" in q.stderr
    ok("300 damaged zips, no crash (%d)" % crash, not crash)
print("%d/%d passed" % (n - bad, n))
sys.exit(bool(bad))
