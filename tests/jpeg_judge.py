#!/usr/bin/env python3
"""jpeg_judge.py PROGRAM -- kernel/jpeg.c against Pillow (libjpeg)."""
import io
import os
import random
import subprocess
import sys
import tempfile

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageOps, ImageStat

prog, bad, n, r = sys.argv[1], 0, 0, random.Random(2)


def ok(name, good):
    global bad, n
    n += 1
    if not good:
        bad += 1
        print("  FAIL", name)


def run(*a):
    return subprocess.run([prog] + [str(x) for x in a], capture_output=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))


def apart(a, b):
    return 999 if a.size != b.size else max(ImageStat.Stat(ImageChops.difference(a.convert("RGB"), b.convert("RGB"))).mean)


def strip_dht(b):
    o, i = b[:2], 2
    while b[i + 1] != 0xDA:
        k = 2 + b[i + 2] * 256 + b[i + 3]
        if b[i + 1] != 0xC4:
            o += b[i:i + k]
        i += k
    return o + b[i:]


im = Image.radial_gradient("L").resize((333, 217))
im = Image.merge("RGB", (im, ImageOps.mirror(im).rotate(20), Image.linear_gradient("L").resize(im.size)))
d = ImageDraw.Draw(im)
d.rectangle((40, 30, 140, 90), fill=(200, 30, 40))
d.ellipse((180, 60, 300, 190), fill=(250, 240, 60), outline=(0, 0, 0), width=4)
im = im.filter(ImageFilter.GaussianBlur(1))
with tempfile.TemporaryDirectory() as t:
    p = lambda x: os.path.join(t, x)
    src = {}
    for name, kw in (("4:4:4", dict(subsampling=0)), ("4:2:2", dict(subsampling=1)), ("4:2:0", dict(subsampling=2)), ("progressive", dict(progressive=True)),
                     ("optimised", dict(optimize=True)), ("poor", dict(quality=20))):
        b = io.BytesIO()
        im.save(b, "JPEG", **dict(dict(quality=88), **kw))
        src[name] = b.getvalue()
    b = io.BytesIO(); im.convert("L").save(b, "JPEG"); src["grey"] = b.getvalue()
    for name, b in src.items():
        open(p("a.jpg"), "wb").write(b)
        q = run(p("a.jpg"), p("a.ppm"))
        ok("reads " + name, q.returncode == 0 and apart(Image.open(p("a.ppm")), Image.open(io.BytesIO(b))) < 1.5)
    open(p("a.jpg"), "wb").write(strip_dht(src["4:2:2"]))
    ok("a webcam's frame, without tables", run(p("a.jpg"), p("a.ppm")).returncode == 0 and apart(Image.open(p("a.ppm")), im) < 3)
    run("complete", p("a.jpg"), p("b.jpg"))
    ok("and with them for other programs", apart(Image.open(p("b.jpg")), im) < 3)
    for turn in range(1, 9):
        e = Image.Exif(); e[0x112] = turn
        im.save(p("a.jpg"), "JPEG", quality=95, exif=e)
        run(p("a.jpg"), p("a.ppm"))
        ok("held way %d" % turn, apart(Image.open(p("a.ppm")), ImageOps.exif_transpose(Image.open(p("a.jpg")))) < 1.5)
    im.save(p("a.gif"))
    ok("a GIF", run(p("a.gif"), p("a.ppm")).returncode == 0 and apart(Image.open(p("a.ppm")), Image.open(p("a.gif"))) < .1)
    for size in ((333, 217), (16, 16), (1, 1), (17, 8), (640, 480)):
        a = im.resize(size)
        a.save(p("a.ppm"))
        b = io.BytesIO()
        a.save(b, "JPEG", quality=90, subsampling=2)        # as close as libjpeg gets
        ok("writes %dx%d" % size, run(p("a.ppm"), p("o.jpg"), 90).returncode == 0 and apart(Image.open(p("o.jpg")), a) < apart(Image.open(b), a) * 1.1 + .5)
    noise = Image.frombytes("RGB", (200, 200), r.randbytes(120000)); noise.save(p("a.ppm")); run(p("a.ppm"), p("o.jpg"), 100)
    m = Image.open(p("o.jpg")); m.load()
    ok("writes noise at quality 100", m.size == (200, 200))
    crash = 0
    for i in range(240):
        b = bytearray(r.choice(list(src.values())) if i % 4 else open(p("a.gif"), "rb").read())
        for _ in range(r.randint(1, 8)):
            b[r.randrange(len(b)) if r.random() < .5 else r.randrange(700)] = r.randrange(256)
        if r.random() < .3:
            b = b[:r.randrange(len(b))]
        open(p("x"), "wb").write(b)
        q = run(p("x"), p("x.ppm"))
        if q.returncode not in (0, 1) or b"Sanitizer" in q.stderr:
            crash += 1
            print(q.stderr[:900].decode(errors="replace"))
    ok("240 damaged ones, no crash (%d)" % crash, not crash)
print("%d/%d passed" % (n - bad, n))
sys.exit(bool(bad))
