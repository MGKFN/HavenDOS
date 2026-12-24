#!/usr/bin/env python3
"""judge.py PROGRAM -- the video player's core against ffmpeg. Films are made
here with ffmpeg in every way a phone, a PC or a website makes them. The
pictures have to be the same to the last bit, as H.264 asks, except films with
B pictures in "spatial direct" mode: there OpenH264's edge filter is a few
pixels in a picture off by a little, in ffmpeg's eyes. The sound has to be close."""
import array
import hashlib
import os
import random
import subprocess
import sys
import tempfile

prog, n, bad = sys.argv[1], 0, 0
NEW = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:allocator_may_return_null=1", UBSAN_OPTIONS="print_stacktrace=1")


def ck(what, ok, more=""):
    global n, bad
    n += 1
    if not ok:
        bad += 1
        print("  FAIL", what, more)


def tool(*a):
    return subprocess.run([prog] + [str(x) for x in a], capture_output=True, env=NEW, timeout=300)


def ff(*a):
    subprocess.run(["ffmpeg", "-v", "error", "-y"] + [str(x) for x in a], check=True)


def pcm_rms(a, b):
    """how far apart, best of small shifts"""
    best = 1e9                                          # the two decoders add their own noise below 16 bits
    for d in range(-3000, 3001, 1):
        x, y = (a[2 * d:], b) if d >= 0 else (a, b[-2 * d:])
        x, y = x[20000:20000 + 1200:2], y[20000:20000 + 1200:2]
        if len(x) < 600 or len(y) < 600:
            continue
        best = min(best, (sum((p - q) ** 2 for p, q in zip(x, y)) / 600) ** .5)
    return best


with tempfile.TemporaryDirectory() as t:
    P = lambda x: os.path.join(t, x)
    pic = lambda s="320x180", r=25, d=4: ["-f", "lavfi", "-i", "testsrc2=s=%s:r=%s:d=%s" % (s, r, d)]
    snd = lambda r=44100, d=4: ["-f", "lavfi", "-i", "sine=440:r=%d:d=%s,volume=0.8" % (r, d)]
    x264 = ["-c:v", "libx264", "-pix_fmt", "yuv420p"]
    films = {
        "baseline.mp4": pic() + snd() + x264 + ["-profile:v", "baseline", "-c:a", "aac"],
        "main.mp4": pic() + snd() + x264 + ["-profile:v", "main", "-bf", "2", "-c:a", "aac"],
        "high.mp4": pic() + snd() + x264 + ["-profile:v", "high", "-bf", "3", "-b_strategy", "2", "-refs", "5", "-c:a", "aac", "-ac", "2"],
        "pyramid.mp4": pic() + x264 + ["-bf", "8", "-x264-params", "b-pyramid=normal:weightb=1:weightp=2:keyint=30"],
        "slices.mp4": pic() + x264 + ["-x264-params", "slices=5"],
        "odd.mp4": pic("326x182", 30) + x264,
        "faststart.mp4": pic() + snd(48000) + x264 + ["-movflags", "+faststart", "-c:a", "aac", "-ac", "2"],
        "phone.mov": pic("640x360", "30000/1001") + snd(48000) + x264 + ["-c:a", "aac"],
        "hd.mp4": pic("1280x720", 30, 2) + x264 + ["-b:v", "6M"],
        "a.mpg": pic("352x288") + snd() + ["-c:v", "mpeg1video", "-b:v", "2M", "-bf", "2", "-c:a", "mp2"],
    }
    for name, a in films.items():
        f = P(name)
        ff(*a, f)
        q = tool(f, "raw", P("o.yuv"))
        ff("-i", f, "-fps_mode", "passthrough", "-pix_fmt", "yuv420p", "-f", "rawvideo", P("w.yuv"))
        o, w = open(P("o.yuv"), "rb").read(), open(P("w.yuv"), "rb").read()
        if name.endswith("mpg"):                      # MPEG-1 leaves the last bit of its arithmetic open
            d = max((abs(i - j) for i, j in zip(o[:2000000:7], w[:2000000:7])), default=99)
            ck(name + ": the pictures", abs(len(o) - len(w)) <= 352 * 288 * 3 // 2 * 2 and d < 30, (len(o), len(w), d))
        else:
            d = [abs(i - j) for i, j in zip(o[-6000000:], w[-6000000:])] if o != w and len(o) == len(w) else []
            exact = name in ("baseline.mp4",)
            ck(name + ": the pictures", o == w or (d and not exact and sum(d) / len(d) < .02 and max(d) <= 24), (len(o), len(w), d and (sum(d) / len(d), max(d))))
            if d:
                print("  %s: %.5f apart, at most %d" % (name, sum(d) / len(d), max(d)))
        if "sine" in " ".join(map(str, a)):
            tool(f, "pcm", P("o.pcm"))
            ff("-i", f, "-af", "pan=stereo|c0=c0|c1=c0", "-f", "s16le", P("w.pcm"))
            x, y = array.array("h", open(P("o.pcm"), "rb").read()), array.array("h", open(P("w.pcm"), "rb").read())
            r = pcm_rms(x, y)
            ck(name + ": the sound", abs(len(x) - len(y)) < 12000 and r < 400, (len(x), len(y), r))
        fr = [l.split() for l in tool(f, "frames").stdout.decode().split("\n") if l and l[0] in "-0123456789"]
        at = [int(l[0]) for l in fr]
        ck(name + ": the pictures come in order, on time", at == sorted(at) and len(at) > 40 and abs(at[0]) < 100 and all(20 < b - a < 60 for a, b in zip(at, at[1:])), at[:5])
        if not name.endswith("mpg"):
            s = tool(f, "frames", 1500, 200, 1000, 0).stdout.decode().split("\n")
            whole = {l[0]: l[1] for l in fr}
            got = [l.split() for l in s if l and l[0].isdigit()][len(fr):]
            ck(name + ": jumps land on the right picture", len(got) == 4 and all(whole.get(g[0]) == g[1] for g in got) and
               all(abs(int(g[0]) - m) <= 60 for g, m in zip(got, (1500, 200, 1000, 0))), got)
    # turned, sound only, too new, cut short
    ff("-display_rotation", "-90", "-i", P("baseline.mp4"), "-c", "copy", P("turned.mp4"))
    ck("held upright", tool(P("turned.mp4"), "frames").stdout.decode().split("\n")[0].endswith("t90"), tool(P("turned.mp4"), "frames").stdout[:60])
    ff(*snd(32000, 2), "-c:a", "aac", P("song.m4a"))
    ck("sound without pictures", b"sound 32000, picture 0" in tool(P("song.m4a"), "info").stdout)
    ff(*pic(d=1), "-c:v", "libx265", "-x265-params", "log-level=0", "-tag:v", "hvc1", P("new.mp4"))
    ck("H.265 is refused by name", b"H.265" in tool(P("new.mp4"), "info").stdout, tool(P("new.mp4"), "info").stdout)
    ff("-i", P("main.mp4"), "-c", "copy", P("a.mkv"))
    ck("MKV is refused by name", b"MKV" in tool(P("a.mkv"), "info").stdout)
    ff("-i", P("main.mp4"), "-c", "copy", "-movflags", "frag_keyframe+empty_moov", P("frag.mp4"))
    ck("one in pieces is refused", b"streaming" in tool(P("frag.mp4"), "info").stdout, tool(P("frag.mp4"), "info").stdout)
    b = open(P("faststart.mp4"), "rb").read()
    open(P("cut.mp4"), "wb").write(b[:len(b) // 2])
    q = tool(P("cut.mp4"), "frames")
    ck("cut short: what is there plays", q.returncode == 0 and 20 < q.stdout.count(b"\n") < 100, q.stdout.count(b"\n"))
    ff("-i", P("main.mp4"), "-t", "1", "-vf", "fps=10,scale=160:-1", P("a.gif"))
    q = tool(P("a.gif"), "frames").stdout.decode().split("\n")
    ck("a GIF", len(q) == 11 and [int(l.split()[0]) for l in q[:3]] == [0, 100, 200], q[:3])
    # broken ones: anything but a crash
    r, crash = random.Random(int(os.environ.get("SEED", "4"))), 0
    small = {}
    for name in ("high.mp4", "a.mpg", "a.gif", "slices.mp4"):
        ff("-i", P(name), "-t", "0.5", *([] if name[-3:] == "gif" else ["-c:v", "copy", "-c:a", "copy"] if name[-3:] == "mp4" else []), P("s_" + name))
        small[name] = open(P("s_" + name), "rb").read()
    for i in range(int(os.environ.get("FUZZ", "120"))):
        name = list(small)[i % 4]
        b = bytearray(small[name])
        moov = b.find(b"moov") if name[-3:] == "mp4" else 0
        for _ in range(r.randint(1, 12)):
            b[r.randrange(moov, len(b)) if r.random() < .5 else r.randrange(len(b))] = r.choice((0, 255, r.randrange(256)))
        open(P("x"), "wb").write(b)
        try:
            q = tool(P("x"), "frames", 100, 0)
            tool(P("x"), "pcm", P("x.pcm"))
        except subprocess.TimeoutExpired:
            crash += 1; print("  hangs", name, i); open("/tmp/hd_vbad_%d" % i, "wb").write(b); continue
        if q.returncode not in (0, 1) or b"Sanitizer" in q.stderr:
            crash += 1
            open("/tmp/hd_vbad_%d" % i, "wb").write(b)
            print("  %s %d: %s" % (name, i, q.stderr[:1200].decode(errors="replace")))
    ck("broken films, no crash (%d)" % crash, not crash)
print("%d/%d passed" % (n - bad, n))
sys.exit(bool(bad))
