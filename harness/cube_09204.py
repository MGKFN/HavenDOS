#!/usr/bin/env python3
"""cube_09204.py -- v0.9.20.4: ClassiCube, installed from a test catalogue
and played.

  python3 harness/cube_09204.py [havendos.iso] [--port=N]

First a new world: look, walk, inventory, menu. Then a flat world of our
own (.cw) through File Manager: a block goes, another comes, the game is
closed and opened again, and the changed world must be back. Needs an ISO that trusts the test key (see applib_0919.py).
SHOTS=<dir> keeps pictures. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import array
import gzip
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import apps_0920 as P
import qemu as Q
import windows_099 as W9
from PIL import Image, ImageChops

A = P.A
W9.COLS, W9.ROWS = A.COLS, A.ROWS
bad = []


def check(name, ok, got=""):
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)[-900:]), flush=True)
    if not ok:
        bad.append(name)


def flat_world(path):
    """a ClassicWorld file: grass on earth, nothing that moves"""
    X, Y, Z = 64, 32, 64
    text = lambda t: struct.pack(">H", len(t)) + t.encode()
    tag = lambda kind, name, data: bytes([kind]) + text(name) + data
    short = lambda name, v: tag(2, name, struct.pack(">h", v))
    byte = lambda name, v: tag(1, name, bytes([v]))
    blocks = bytes([3]) * (X * Z * 15) + bytes([2]) * (X * Z) + bytes(X * Z * (Y - 16))
    spawn = tag(10, "Spawn", short("X", 32) + short("Y", 17) + short("Z", 32) + byte("H", 0) + byte("P", 32) + b"\0")
    sky = tag(10, "EnvMapAppearance", tag(1, "CPEVersion", b"\1") + byte("SideBlock", 7) + byte("EdgeBlock", 3) + short("SideLevel", 16)
              + tag(8, "TextureURL", text("")) + b"\0")
    meta = tag(10, "Metadata", tag(10, "CPE", sky + b"\0") + b"\0")
    open(path, "wb").write(gzip.compress(tag(10, "ClassicWorld", byte("FormatVersion", 1) + tag(8, "Name", text("Flat"))
                           + tag(7, "UUID", struct.pack(">i", 16) + bytes(range(16))) + short("X", X) + short("Y", Y) + short("Z", Z)
                           + spawn + tag(7, "BlockArray", struct.pack(">i", len(blocks)) + blocks) + meta + b"\0")))


def main():
    A.ONLY = ("cube",)
    A.WORK = "/tmp/hd_cube_%d" % A.PORT
    www, wav = os.path.join(A.WORK, "www"), os.path.join(A.WORK, "out.wav")
    os.makedirs(A.WORK, exist_ok=True)
    A.build(www, A.TEST_SEED, extra_app=False)
    flat_world(os.path.join(www, "flat.cw"))
    srv = A.serve(www)
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    ppm = os.path.join(A.WORK, "s.ppm")
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=[
            "-nic", "user,model=e1000", "-audiodev", "wav,id=snd,path=" + wav,
            "-device", "intel-hda", "-device", "hda-output,audiodev=snd"]) as q:
        def grab(name="", at=(224, 160)):
            q.cmd_qmp("screendump", filename=ppm); time.sleep(0.2)
            im = Image.open(ppm).convert("RGB")
            im.info["at"] = at
            if name and os.environ.get("SHOTS"):
                im.save(os.path.join(os.environ["SHOTS"], "cube-%s.png" % name))
            return im

        def button(b, s=0.2):
            for d in (True, False):
                q.cmd_qmp("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": b}}]); time.sleep(s)

        at = [640, 400]

        def look(dx, dy):
            """the mouse moves; QEMU's says where it is, not how far it went"""
            n = max(1, max(abs(dx), abs(dy)) // 20)
            for i in range(1, n + 1):
                q.cmd_qmp("input-send-event", events=[
                    {"type": "abs", "data": {"axis": "x", "value": int((at[0] + dx * i // n) * 32767 / 1280)}},
                    {"type": "abs", "data": {"axis": "y", "value": int((at[1] + dy * i // n) * 32767 / 800)}}])
                time.sleep(0.03)
            at[0] += dx; at[1] += dy

        def hold(key, s):
            for d in (True, False):
                q.cmd_qmp("input-send-event", events=[{"type": "key", "data": {"down": d, "key": {"type": "qcode", "data": key}}}])
                if d:
                    time.sleep(s)

        def differ(a, b):
            return ImageChops.difference(a.crop((300, 120, 900, 560)), b.crop((300, 120, 900, 560))).getbbox() is not None
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        q.line("app install cube"); time.sleep(12)
        q.line("app open cube"); time.sleep(4); grab("load")
        time.sleep(14); a = grab("start")
        print("log:", P.klog(q)[-900:])
        look(0, 0); time.sleep(1); a = grab("start")
        look(200, 60); time.sleep(3); b = grab("look")
        check("the mouse looks around", differ(a, b))
        hold("w", 1.5); time.sleep(1); c = grab("walk")
        check("you can walk", differ(b, c))
        b = c
        hold("left", 1.5); time.sleep(2); a = grab("arrow")
        check("the arrow keys look around too", differ(a, b))
        q.key("b"); time.sleep(2); grab("inventory"); q.key("esc"); time.sleep(1)
        q.key("esc"); time.sleep(2); grab("menu"); q.key("esc"); time.sleep(1)
        def centre(im):
            """round the cross; at: the corner of the window's content, each next window stands lower"""
            x, y = im.info["at"]
            return im.crop((x + 300, y + 140, x + 640, y + 380))

        def many(a, b):
            """how much of the middle of the picture is another colour, in percent"""
            d = ImageChops.difference(centre(a), centre(b)).convert("L").point(lambda v: 255 if v > 24 else 0)
            return 100 * d.histogram()[255] // (d.size[0] * d.size[1])

        def close(x=1031, y=80):
            q.key("esc"); time.sleep(2)
            q.cmd_qmp("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                                                  {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
            time.sleep(1); button("left"); time.sleep(4)
        close()
        log = P.klog(q)
        check("it closes", "cube: ended (0)" in log, log)
        grab("closed")
        q.line("wget http://10.0.2.2:%d/flat.cw AFLAT.CW" % A.PORT); time.sleep(4)
        W9.open_app(q, "file manager", settle=3)
        q.key("home"); time.sleep(0.6); grab("files"); q.key("ret"); time.sleep(12)
        look(60, 0); time.sleep(3); a = grab("flat")            # not along the line between two blocks
        button("left"); time.sleep(4); b = grab("hole")
        check("a block breaks", many(a, b) > 5, many(a, b))
        q.key("3"); time.sleep(1); button("right"); time.sleep(4); c = grab("placed")
        check("a block is placed, another kind", many(a, c) > 5 and many(b, c) > 5, (many(a, c), many(b, c)))
        close(1095, 143)                                       # the second window stands lower
        W9.open_app(q, "terminal", settle=3)
        q.line("app open cube"); time.sleep(12); at[:] = [640, 400]; look(0, 0); d = grab("again", (288, 192))
        def brick(im):
            """dots of the brick's red, without the bar and the hand below"""
            x, y = im.info["at"]
            return sum(1 for r, g, b in zip(*[iter(im.crop((x, y + 60, x + 560, y + 455)).tobytes())] * 3) if r > 120 and g < 110 and b < 95 and r - g > 55)
        check("the changed world is back", brick(d) > 1500 and brick(a) < 200, (brick(a), brick(c), brick(d)))
        check("no crash", "guard" not in P.klog(q), P.klog(q))
    srv.shutdown()
    s = array.array("h", open(wav, "rb").read()[44:][:(os.path.getsize(wav) - 44) // 2 * 2])
    loud = sum(1 for v in s[::50] if abs(v) > 300)
    check("there was sound", loud > 20, loud)
    print("cube: %s" % ("passed" if not bad else "%d FAILED" % len(bad)))
    sys.exit(bool(bad))


main()
