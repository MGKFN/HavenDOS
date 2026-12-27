# Everything a Python app is given, once: in ring 3 each of these goes
# through ring3/pyhost.c, in ring 0 straight to the kernel, and the answers
# must be the same. harness/ring3apps_0922.py --only=py reads the log.
# x: end with the result. h: hang. r: recurse. m: take memory. e: an error.
import haven
import haven3d
import math
import random
import struct
import sys
import time
import other

good = 0
bad = []


def check(name, ok):
    global good
    if ok:
        good += 1
    else:
        bad.append(name)


def raises(kind, fn, *a):
    try:
        fn(*a)
    except kind:
        return True
    return False


def checks():
    w, h = haven.size()
    check("size", w > 100 and h > 100)
    t = haven.theme()
    check("theme", len(t) == 14 and t["size"] > 5 and t["bg"] != t["text"])
    haven.clear()
    haven.clear(0x102030)
    haven.fill(10, 10, 50, 50, 0xFF0000)
    haven.fill(-1000, -1000, 100000, 1010, 0x00FF00)
    haven.fill(w - 5, h - 5, 2000000000, 2000000000, 0x0000FF)
    haven.panel(70, 10, 80, 50)
    haven.circle(200, 40, 25, 0xFFFFFF)
    haven.text(10, 70, "Text", size=20, bold=True, color=0xFFFFFF, bg=0x102030)
    haven.text(10, 95, 12345, maxw=200)
    haven.text(w + 50, 95, "outside")
    a, b = haven.text_w("one"), haven.text_w("one one")
    check("text_w", 0 < a < b and haven.text_w("ab" * 2000) > 100 * a and haven.line_h() > 5)
    px = bytearray(b"\x10\x20\x30\xff" * 16)
    haven.image(230, 10, 4, 4, px)
    haven.image(-2, -2, 4, 4, px)
    check("image", raises(ValueError, haven.image, 0, 0, 5, 5, px))
    iw, ih, pic = haven.load_image("pic.png")
    check("load_image", iw > 10 and len(pic) == iw * ih * 4)
    haven.image(w - iw - 10, 10, iw, ih, pic)
    check("no picture", raises(OSError, haven.load_image, "none.png") and raises(ValueError, haven.load_image, "other.py"))
    check("button", haven.button(10, 130, 100, 30, "Button", True) is False)
    check("toggle", haven.toggle(10, 170, 150, 30, "On", True) is True and haven.checkbox(170, 170, 150, 30, "Off", False) is False)
    check("textfield", haven.textfield(10, 210, 200, 30, "héllo", False, "hint") == ("héllo", False, False))
    check("listbox", haven.listbox(10, 250, 200, 100, ["a", "b"] * 500, 3, 0, False)[0] == 3)
    haven.progress(10, 360, 200, 12, 40)
    haven.pointer("text")
    haven.pointer("arrow")
    check("pointer", raises(ValueError, haven.pointer, "what"))
    haven.wheel(True)
    haven.toast("A message", "success")
    haven.present()

    haven.copy("on the clipboard €")
    check("copy", haven.paste() == "on the clipboard €")
    haven.copy("x" * 3000)
    check("copy a lot", len(haven.paste()) == 3000)

    big = bytes(i & 255 for i in range(3000)) * 60
    for n in haven.files():
        haven.remove(n)
    check("no files", haven.files() == [] and haven.read("a.txt") is None and not haven.exists("a.txt"))
    check("write", haven.write("a.txt", "abc") and haven.write("big.bin", big))
    check("read", haven.read("a.txt") == b"abc" and haven.read("big.bin") == big)
    check("files", sorted(haven.files()) == ["a.txt", "big.bin"] or sorted(haven.files()) == ["A.TXT", "BIG.BIN"])
    check("own files", haven.read("other.py") is None and not haven.exists("main.py"))
    check("names", raises(ValueError, haven.read, "../x") and raises(ValueError, haven.write, "a/b", "") and raises(ValueError, haven.exists, "/etc"))
    check("remove", haven.remove("a.txt") and not haven.remove("a.txt") and haven.remove("big.bin"))
    check("no net", raises(OSError, haven.get, "http://10.0.2.2:1/"))

    check("import", other.more(other.VALUE) == 42 and raises(ImportError, __import__, "nothing"))
    check("floats", abs(math.sin(1) - 0.841471) < 1e-5 and abs(math.sqrt(2) ** 2 - 2) < 1e-5 and "%.3f" % 3.14159 == "3.142")
    check("numbers", str(2 ** 100) == "1267650600228229401496703205376")
    check("struct", struct.unpack("<HfI", struct.pack("<HfI", 7, 1.5, 99)) == (7, 1.5, 99))
    check("random", len(set(random.randint(0, 10 ** 6) for _ in range(20))) > 10)
    t0 = time.ticks_ms()
    time.sleep(0.2)
    check("sleep", 150 < time.ticks_diff(time.ticks_ms(), t0) < 3000)
    check("time", time.time() > 1.7e9)
    check("errors", raises(ZeroDivisionError, lambda: 1 // 0) and raises(RuntimeError, deep, 0))
    x = [str(i) * 20 for i in range(3000)]
    for k in range(60):
        x[k * 50] = [k] * 500
    check("garbage", len(x) == 3000 and x[2999] == "2999" * 20 and x[50][3] == 1)


def deep(n):
    return deep(n + 1) + 1


def speed():
    t0 = time.ticks_ms()
    n = 0
    for i in range(200000):
        n += i % 7
    t1 = time.ticks_ms()
    for i in range(2000):
        haven.fill(i % 300, 300, 20, 20, i)
    t2 = time.ticks_ms()
    for i in range(500):
        haven.text(10, 380, "speed")
    return "loop %d ms, 2000 fills %d ms, 500 texts %d ms" % (t1 - t0, t2 - t1, time.ticks_ms() - t2)


haven.frame()
checks()
haven.frame(False)
said = speed()
frames = 0
while haven.frame(False):
    frames += 1
    k = haven.key()
    w, h = haven.size()
    haven.clear()
    haven3d.begin(0x203040)
    haven3d.camera(0, 2, 6, 0, 0, 0)
    haven3d.push()
    haven3d.turn(frames * 3, 0, 1, 0)
    haven3d.color(0x40C0FF)
    haven3d.cube(2)
    haven3d.pop()
    haven3d.end()
    haven.text(16, 16, "%d good, bad: %s, frame %d" % (good, bad, frames), color=0xFFFFFF, bg=0x203040)
    if k == ord("h"):
        while True:
            pass
    elif k == ord("r"):
        deep(0)
    elif k == ord("m"):
        x = []
        while True:
            x.append(bytearray(100000))
    elif k == ord("e"):
        {}["a mistake"]
    elif k == ord("q"):
        sys.exit()
    elif k == ord("x"):
        raise Exception("%d good, bad: %s\n%s" % (good, bad, said))
