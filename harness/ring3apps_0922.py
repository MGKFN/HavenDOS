#!/usr/bin/env python3
"""ring3apps_0922.py -- App Library apps in ring 3, on a booted HavenDOS.

    python3 harness/ring3apps_0922.py <iso> 32|64 [--only=test,bad,ring0,apps] [--apps=chess,doom] [--film=x.mp4] [--tag=x]

<iso> has to start the desktop by itself, with `demo` on its command line.
The apps come from a USB stick as .hap files (sdk/hvbuild.py), and the
answers from the kernel's log, read out of the guest's memory.

  test   tests/ring3app in ring 3: every call of the table, checked; the
         window snapped to another size and full screen while it draws
  ring0  the same file in ring 0: the same answers
  bad    what an app must not do, one thing after another. Each time the app
         ends, the log says why, and the desktop goes on; an app that hangs
         closes with its X
  apps   the real ones: each opens in ring 3, runs, takes some keys
  games  the built-in games, each in ring 0 and in ring 3 (--apps= for a few)
  work   Images, Event Log, Text Editor, Haven Code and Python with files,
         programs and a wallpaper (--ring=0 to compare, --part=code for one of them)
  switch the switch for all apps in Settings > Security, and what is chosen
         by hand next to it. --by-switch: the other tests with that switch on
  gate   needs a kernel made with R3TEST=1 (tests/ring3builtin.inc): what a
         built-in app in ring 3 may not do

On an installed system: --disk=<image> --user=<name> --password=<password>,
with an ISO that starts the desktop without `live`. It works on a copy.

SHOTS=<dir> keeps pictures. Several can run side by side with their own --tag.
"""
import http.server
import json
import os
import re
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                       # noqa: E402
import windows_099 as W9               # noqa: E402
from mouse_apps import ev            # noqa: E402
from usb_storage import make_stick     # noqa: E402
from PIL import Image                  # noqa: E402


def package(app):
    """app's .hap, built if it is not there"""
    name = os.path.basename(app)
    hap = os.path.join(app, "build", name + ".hap")
    meta = json.load(open(os.path.join(app, "app.json"), encoding="utf-8"))
    if meta.get("kind", "python") == "native":
        if not os.path.exists(hap):
            subprocess.check_call([sys.executable, os.path.join(ROOT, "sdk", "hvbuild.py"), app], stdout=subprocess.DEVNULL)
        return hap
    inf = ["id=" + name, "name=" + meta["name"], "version=" + meta["version"], "author=" + meta["author"], "category=" + meta["category"],
           "main=" + meta["main"], "min=0.9.20", "net=%d" % ("net" in meta.get("permissions", [])), "kind=python"]
    files = {f: open(os.path.join(app, f), "rb").read() for f in os.listdir(app) if f != "app.json" and os.path.isfile(os.path.join(app, f))}
    files["app.inf"] = ("\n".join(inf) + "\n").encode()
    hap = "/tmp/hd_r3apps_%s_%s.hap" % (TAG, name)
    with open(hap, "wb") as f:
        f.write(b"HAP1\n" + b"".join(b"F %d %s\n" % (len(files[n]), n.encode()) + files[n] for n in sorted(files)) + b"E\n")
    return hap


def opt(name, default=""):
    return next((a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--%s=" % name)), default)


if len(sys.argv) < 3 or sys.argv[2] not in ("32", "64"):
    sys.exit(__doc__)
ISO, BITS = sys.argv[1:3]
ONLY = opt("only", "test,bad,ring0,apps").split(",")  # and py, speed
APPS = [a for a in opt("apps", "chess").split(",") if a]
TAG = opt("tag", BITS)
RING = opt("ring", "3")                # --ring=0: the apps in ring 0, to compare
USER = opt("user", "guest")
BY_SWITCH = "--by-switch" in sys.argv
ELF = opt("elf", os.path.join(ROOT, "havendos.elf" if BITS == "32" else "build64/havendos64.elf"))       # the kernel in the ISO
AT, SIZE = max(((int(a, 16), int(n, 16)) for a, n in re.findall(
    r"^([0-9a-f]+) ([0-9a-f]+) . g_lines$", subprocess.check_output(["nm", "-S", ELF], text=True), re.M)), key=lambda x: x[1])
KEYS = {"chess": ["up", "ret", "up", "up", "ret", "wait3"], "doom": ["esc", "ret", "ret", "ret", "ret", "wait4", "up", "ctrl"],
        "pinball": ["down", "wait2", "left", "right"], "castle3d": ["ret", "ret", "ret", "ret", "wait4", "up"],
        "gbplayer": ["ret", "wait3", "ret"], "writer": ["h", "e", "l", "l", "o"], "sheets": ["1", "2", "ret", "3"], "slides": ["wait1"], "video": ["wait1"],
        "tour3d": ["w", "w", "tab", "wait3"], "cube": ["ret", "ret", "wait4", "w", "w"]}
GAMES = {"2048": ["left", "up", "left", "up", "right", "down"], "tetris": ["left", "up", "spc", "right", "right", "spc", "wait2"],
         "snake": ["ret", "right", "wait2", "down", "wait5"], "memory": ["ret", "right", "ret", "wait2"], "tictactoe": ["ret", "wait2", "right", "ret", "wait2"],
         "breakout": ["spc", "left", "left", "wait2", "right"], "pong": ["ret", "spc", "up", "up", "wait2", "down"], "mines": ["ret", "right", "down", "ret", "wait2"]}
# the other built-in apps: --only=games --apps=more
MORE = {"calc": ["1", "2", "shift+8", "3", "ret", "wait1"], "todo": ["t", "e", "a", "ret", "wait1", "ret", "wait1"], "notes": ["n", "o", "t", "e", "ret", "wait1"],
        "calendar": ["right", "right", "down", "wait1"], "clock": ["tab", "wait2"], "stopwatch": ["spc", "wait2", "l", "wait1"],
        "guide": ["down", "down", "pgdn", "wait1"], "manual": ["l", "s", "wait1", "down"], "legal": ["down", "pgdn", "wait1"],
        "images": ["wait1", "e", "wait1"], "events": ["w", "i", "f", "i", "wait1", "up"], "music": ["wait1", "tab", "wait1", "tab"], "edit": ["h", "i", "ret", "o", "k", "wait1"],
        "code": ["ctrl+shift+p", "wait1", "esc", "ctrl+n", "wait1"], "python": ["1", "2", "shift+8", "3", "ret", "wait1"]}
CLOSE = {"edit": ["right", "ret"]}       # Save, Don't save, Cancel
ALL = dict(GAMES, **MORE)
fails = 0


def check(name, ok, got=""):
    global fails
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "\n" + str(got)), flush=True)
    fails += not ok


LINE = 4 + 1 + int(re.search(r"#define KLOG_LINE_LEN\s+(\d+)", open(os.path.join(ROOT, "include", "klog.h")).read() + open(os.path.join(ROOT, "kernel", "klog.c")).read()).group(1))
LINE = (LINE + 3) & ~3                 # klog_line_t: ms, level, text
seen, lines = set(), []


def log(q):
    """Every line so far, oldest first; also those the log has let go of."""
    f = "/tmp/hd_r3apps_%s.bin" % TAG
    q.cmd_qmp("pmemsave", val=AT, size=SIZE, filename=f)
    d = open(f, "rb").read()
    new = []
    for i in range(0, SIZE - LINE + 1, LINE):
        ms, t = int.from_bytes(d[i:i + 4], "little"), d[i + 5:i + LINE].split(b"\0")[0].decode("latin1")
        if t and (ms, t) not in seen:
            seen.add((ms, t)); new.append((ms, t))
    lines.extend(t for _, t in sorted(new, key=lambda x: x[0]))
    return lines


def count(q, pat):
    return sum(1 for x in log(q) if re.search(pat, x))


def wait(q, pat, more_than=0, limit=25):
    """The last line of the log that has pat, once there are more of them."""
    end = time.time() + limit
    while time.time() < end:
        hit = [x for x in log(q) if re.search(pat, x)]
        if len(hit) > more_than:
            return hit[-1]
        time.sleep(0.4)
    return ""


def tail(q, n=14):
    return "\n".join("        " + x for x in log(q) if re.search("app|ring|WARN|panic|fault", x))[-1800:]


def shot(q, name):
    if os.environ.get("SHOTS"):
        f = "/tmp/hd_r3apps_%s.ppm" % TAG
        q.shot(f); time.sleep(0.4)
        Image.open(f).convert("RGB").save(os.path.join(os.environ["SHOTS"], "%s-%s.png" % (TAG, name)))


def cmd(q, line, settle=1.0):
    """In the one Terminal, which is in front again when an app has ended."""
    q.line(line); time.sleep(settle)


def set_ring(q, app, on):
    cmd(q, "app ring3 %s %s" % (app, "off" if not on else "auto" if BY_SWITCH else "on"), 0.8)


def turn(q, name):
    """The switch in Settings > Security, by keyboard."""
    cmd(q, "settings security", 4.0)
    for _ in range(5):
        q.key("down"); time.sleep(0.3)
    q.key("ret"); time.sleep(1.5); shot(q, name); q.key("esc"); time.sleep(0.8); q.key("esc"); time.sleep(2)


def the_switch(q):
    def where(app, close=True):
        """the ring app opens in: a built-in one in ring 0 says nothing in the log"""
        n = count(q, r"app %s: .*ring 3" % app); cmd(q, ("app open " if app == "ring3app" else "open ") + app, 3.5); r = count(q, r"app %s: .*ring 3" % app) > n
        snap(q, "up"); click(q, 1266, 14); time.sleep(2)
        return r
    check("off at first: Calculator is in ring 0", not where("calc"))
    cmd(q, "app ring3 snake on", 0.8)
    check("... and an app chosen by hand is not", where("snake"))
    turn(q, "switch-on")
    check("on: Calculator is in ring 3", where("calc"), tail(q)); check("... and Notes", where("notes"), tail(q))
    check("... and an app from the App Library", where("ring3app"), tail(q))
    cmd(q, "app ring3 calc off", 0.8); check("off by hand wins", not where("calc"))
    cmd(q, "app ring3 ring3app off", 0.8); check("... for the App Library too", not where("ring3app"))
    cmd(q, "app ring3 calc auto", 0.8); cmd(q, "app ring3 ring3app auto", 0.8); check("auto follows the switch again", where("calc") and where("ring3app"), tail(q))
    cmd(q, "clear", 0.5); cmd(q, "app ring3", 1.0); shot(q, "switch-list")
    turn(q, "switch-off")
    check("off again: Calculator is in ring 0", not where("calc")); check("... Snake stays in ring 3", where("snake"), tail(q))
    cmd(q, "app ring3 snake auto", 0.8)


def start(q, app, ring="3"):
    n = count(q, r"app %s: .* loaded" % app)
    cmd(q, "app open " + app, 0.2)
    s = wait(q, r"app %s: .* loaded" % app, n)
    check("%s opens in ring %s" % (app, ring), s.endswith("ring " + ring), s or tail(q))
    return bool(s)


def alive(q, what):
    """the desktop still answers"""
    n, c = count(q, "applib"), count(q, "checked: ")
    cmd(q, "app open ring3app", 3)
    check(what, count(q, "applib") > n, tail(q))
    wait(q, "checked: ", c, 60); time.sleep(1)      # it hears no key before
    q.key("x"); time.sleep(1.5)


def snap(q, key):
    q.key("meta_l", key); time.sleep(1.5)
    if key in ("left", "right"):
        q.key("esc"); time.sleep(0.7)       # "Put here as well": nothing


def click(q, x, y):
    ev(q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
           {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}]); time.sleep(0.5)
    for down in (True, False):
        ev(q, [{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(0.15)


class Web(http.server.BaseHTTPRequestHandler):
    """for tests/ring3net"""
    def do_GET(self):
        b = bytes(i & 255 for i in range(1000)) * 300 if self.path == "/big" else b"none"
        self.send_response(200 if self.path == "/big" else 404)
        self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)

    def log_message(self, *a):
        pass


def main():
    if "py" in ONLY:
        try:                                    # a second run at the same time uses the first one's
            threading.Thread(target=http.server.ThreadingHTTPServer(("127.0.0.1", 8093), Web).serve_forever, daemon=True).start()
        except OSError:
            pass
    img = "/tmp/hd_r3apps_%s.img" % TAG
    real = APPS if "apps" in ONLY or "speed" in ONLY else []
    paths = [os.path.join(ROOT, "tests", "ring3app")] + ([os.path.join(ROOT, "tests", "ring3py"), os.path.join(ROOT, "tests", "ring3net")] if "py" in ONLY else []) + [os.path.join(ROOT, "apps", a) for a in real]
    make_stick(img, mb=128, fat=32)
    for p in paths:
        subprocess.check_call(["mcopy", "-i", img + "@@1M", package(p), "::" + os.path.basename(p).upper() + ".HAP"])

    if opt("film"):                             # for the Video Player: H.264 and AAC
        subprocess.check_call(["mcopy", "-i", img + "@@1M", opt("film"), "::FILM.MP4"])

    print("apps in ring 3 on the %s-bit kernel" % BITS)
    if {"music", "search"} & set(opt("part", "music").split(",")):      # two songs: forty seconds of a tone each
        import math
        import struct
        import wave
        for name, hz in (("SONG ONE.WAV", 440), ("SONG TWO.WAV", 660)):
            f = "/tmp/hd_r3apps_%s.wav" % TAG
            with wave.open(f, "wb") as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050)
                w.writeframes(b"".join(struct.pack("<h", int(8000 * math.sin(2 * math.pi * hz * i / 22050))) for i in range(22050 * 40)))
            subprocess.check_call(["mcopy", "-i", img + "@@1M", f, "::" + name])
    disk = opt("disk")                          # an installed system: a copy of it, so the next run starts from the same one
    if disk:
        subprocess.check_call(["cp", "--sparse=always", disk, "/tmp/hd_r3apps_%s_disk.img" % TAG]); disk = "/tmp/hd_r3apps_%s_disk.img" % TAG
    with Q.Qemu(iso=ISO, mem=1024, usbstick=img, disk=disk or None, sock="/tmp/hd_r3apps_%s.sock" % TAG,
                binary="qemu-system-x86_64" if BITS == "64" else "qemu-system-i386",
                extra=["-smp", opt("smp", "1"), "-nic", "user,model=e1000", "-audiodev", "none,id=snd", "-device", "intel-hda", "-device", "hda-output,audiodev=snd"]) as q:
        for _ in range(60):
            time.sleep(1)
            if count(q, "ring 3: ready"):
                break
        time.sleep(float(os.environ.get("BOOT_WAIT", "14")))
        if opt("password"):
            shot(q, "signin"); q.type(opt("password")); q.key("ret"); time.sleep(8)
        shot(q, "desktop")
        W9.open_app(q, "terminal", settle=2.5)
        for p in paths:
            a = os.path.basename(p)
            cmd(q, "app add /usb/%s.hap" % a, 2.5)
            q.key("y"); time.sleep(3.0 if len(paths) < 3 else 4.0)
        if "switch" in ONLY:
            the_switch(q)
        if BY_SWITCH:                       # every app, by the switch in Settings instead of one by one
            turn(q, "switched")
        set_ring(q, "ring3app", 1)
        for a in real:
            set_ring(q, a, 1)
        cmd(q, "app ring3", 1.0); shot(q, "ring3-list")

        if "test" in ONLY and start(q, "ring3app"):
            s = wait(q, r"checked: \d+", limit=60)
            check("every call of the table gives the right answer", re.search(r"checked: (\d+) of \1 good", s), "\n".join(x for x in log(q) if "BAD" in x or "checked" in x))
            shot(q, "test")
            sizes = set()
            for k in ("left", "right", "up", "left"):
                snap(q, k)
                n = count(q, "alive")
                sizes.add(wait(q, "alive", n, 40).split(",")[-1])
            shot(q, "snapped")
            q.key("f11"); time.sleep(2); sizes.add(wait(q, "alive", count(q, "alive"), 60).split(",")[-1]); shot(q, "full")
            q.key("f11"); time.sleep(2)
            check("it goes on in windows of other sizes", len(sizes) >= 3 and "" not in sizes, sizes)
            n = count(q, "ring3app: ended"); q.key("x")
            check("it ends by itself", wait(q, r"ring3app: ended \(7\)", n), tail(q))

        if "bad" in ONLY:
            for key, what, why in (("r", "reads the kernel", "exception 14"), ("w", "writes to the kernel", "exception 14"),
                                   ("n", "reads address 0", "exception 14"), ("i", "turns interrupts off", "exception 13"),
                                   ("t", "changes its table", "exception 14"), ("s", "runs out of stack", "exception 14"),
                                   ("p", "hands the kernel's address to a call that reads", "exception 14"),
                                   ("q", "hands the kernel's address to a call that writes", "exception 14"),
                                   ("1", "draws 3D from the kernel's memory", "exception 14"), ("2", "makes a texture of the kernel's memory", "exception 14"),
                                   ("3", "writes nonsense where its 3D calls are kept", "exception 14")):
                c = count(q, "checked: ")
                if not start(q, "ring3app"):
                    break
                wait(q, "checked: ", c, 60); time.sleep(1)
                n = count(q, "stopped by the CPU"); q.key(key)
                s = wait(q, "stopped by the CPU", n)
                check("an app that %s is stopped" % what, why in s, s or tail(q))
                time.sleep(0.8); shot(q, "bad-" + key)
                q.key("ret"); time.sleep(0.8)
            for key, what, line in (("h", "hangs", "hanging"), ("4", "asks for 3D without end", "3D without end")):
                c = count(q, "checked: ")
                if not start(q, "ring3app"):
                    break
                wait(q, "checked: ", c, 90); time.sleep(1)
                if key == "h":
                    q.key("m")
                    s = wait(q, r"memory: \d+", limit=40)
                    check("an app that takes all memory gets no more than its share", re.search(r"memory: ([1-9]|1[0-2]) ", s), s or tail(q))
                if key == "4":
                    snap(q, "up")
                n = count(q, line); q.key(key)
                check("an app " + what, wait(q, line, n), tail(q))
                time.sleep(4); n = count(q, "did not answer")
                if key == "h":
                    snap(q, "up")
                shot(q, "hanging-" + key)
                click(q, 1266, 14)              # the X of a maximised window
                check("and its X closes it", wait(q, "did not answer", n), tail(q)); shot(q, "hung-" + key)
            alive(q, "the desktop goes on")

        if "ring0" in ONLY:
            cmd(q, "app ring3 ring3app off", 1.0)
            n = count(q, r"checked: \d+")
            if start(q, "ring3app", "0"):
                s = wait(q, r"checked: \d+", n, 60)
                check("the same file in ring 0 gives the same answers", re.search(r"checked: (\d+) of \1 good", s), "\n".join(x for x in log(q) if "BAD" in x or "checked" in x))
                q.key("x"); time.sleep(1)

        for a in [x for x in real if "apps" in ONLY]:
            if RING == "0":
                set_ring(q, a, 0)
            if not start(q, a, RING):
                continue
            time.sleep(5); shot(q, "app-%s-1" % a)
            if a == "video" and opt("film"):    # Open, Memory stick, the file below its folder, Open (as harness/apps_0921.py)
                for x, y in ((608, 375), (300, 236), (500, 238), (954, 590)):
                    click(q, x, y); time.sleep(1.5)
                time.sleep(3); pics = []
                for k in "ab":
                    f = "/tmp/hd_r3apps_%s.ppm" % TAG
                    q.shot(f); time.sleep(1.2); pics.append(Image.open(f).convert("RGB").crop((160, 100, 1056, 560)).tobytes()); shot(q, "film-" + k)
                check("a film plays", pics[0] != pics[1], tail(q))
            for k in KEYS.get(a, ["ret", "right", "spc", "a", "down", "ret"]):
                if k.startswith("wait"):
                    time.sleep(int(k[4:]))
                else:
                    q.key(k); time.sleep(0.6)
            time.sleep(2); shot(q, "app-%s-2" % a)
            check("%s runs" % a, not count(q, r"app %s: (stopped|ended|did not)|applib: %s stopped" % (a, a)), tail(q))
            snap(q, "left"); shot(q, "app-%s-3" % a); snap(q, "up"); snap(q, "up"); time.sleep(1)
            check("%s runs in a window of another size" % a, not count(q, r"app %s: (stopped|ended|did not)|applib: %s stopped" % (a, a)), tail(q))
            time.sleep(2); click(q, 1266, 14)       # a game may ask first
            for _ in range(3):                      # the click may only have shut "Put here as well"
                if wait(q, r"app %s: ended" % a, 0, 5):
                    break
                shot(q, "app-%s-4" % a)
                if a in ("writer", "sheets", "slides"):                 # "Don't save"; in a game any key takes the mouse again
                    q.key("right"); time.sleep(0.5); q.key("ret")
                if wait(q, r"app %s: ended" % a, 0, 5):
                    break
                click(q, 1266, 14)
            else:
                check("%s closes" % a, wait(q, r"app %s: ended" % a), tail(q))
        if "py" in ONLY:                    # Python, with memory of its own
            for ring in ("0", "3"):
                cmd(q, "app ring3 ring3py " + ("on" if ring == "3" else "off"), 1.0)
                n, k = count(q, "applib: run ring3py"), count(q, "ring3py stopped")
                cmd(q, "app open ring3py", 1.0); wait(q, "applib: run ring3py", n)
                s, end = "", time.time() + 90
                while not s and time.time() < end:
                    time.sleep(3); shot(q, "py-" + ring); q.key("x")
                    s = wait(q, "ring3py stopped", k, 2) and wait(q, "ring3py stopped: [A-Z]\\w*(Error|Exception)|ring3py stopped: Exception", k, 2)
                check("every call answers, in ring " + ring, re.search(r"stopped: Exception: \d\d good, bad: \[\]", s) and count(q, "ring3py stopped") > k, s or tail(q, 30))
                print("       " + wait(q, "stopped: loop", 0, 3)); lines[:] = [x for x in lines if "ring3py stopped" not in x]
                time.sleep(1); q.key("ret"); time.sleep(2)
            for ring in ("0", "3"):
                cmd(q, "app ring3 ring3net " + ("on" if ring == "3" else "off"), 1.0)
                n = count(q, "ring3net stopped: Exception"); cmd(q, "app open ring3net", 1.0)
                s = wait(q, "ring3net stopped: Exception", n, 90)
                time.sleep(1); log(q); said = [x.split("stopped: ")[1] for x in lines if "ring3net stopped: " in x]
                check("the internet, in ring " + ring, any("300000 bytes, True" in x for x in said) and "OSError: HTTP 404" in said and any(x.startswith("ValueError") for x in said), tail(q))
                print("       " + " | ".join(said[-4:])); lines[:] = [x for x in lines if "ring3net stopped" not in x]
                time.sleep(1); q.key("ret"); time.sleep(2)
            for key, what, line in (("r", "calls itself without end", "maximum recursion|RuntimeError"), ("m", "takes all memory", "MemoryError"),
                                    ("e", "makes a mistake", "KeyError"), ("q", "ends itself", "app ring3py: ended"), ("h", "hangs", "did not answer")):
                n = count(q, line)
                if not start(q, "ring3py"):
                    break
                time.sleep(14)
                if key == "h":
                    snap(q, "up"); time.sleep(1)
                q.key(key); time.sleep(4)
                if key == "h":
                    click(q, 1266, 14)
                check("a Python app that %s ends alone" % what, wait(q, line, n), tail(q))
                shot(q, "py-end-" + key); time.sleep(1); q.key("ret"); time.sleep(1.5)
            alive(q, "the desktop goes on")

        if "gate" in ONLY:                  # tests/ring3builtin.inc, one part for each game
            cmd(q, "write /HOME/SECRET.TXT hello", 1.0)
            for g in ALL:
                set_ring(q, g, 1)
            n = count(q, "app 2048: gate"); cmd(q, "open 2048", 1.0)
            s = wait(q, "app 2048: gate", n)
            check("only its own files, and every answer right", s.endswith("good"), s or tail(q)); q.key("esc"); time.sleep(2)
            n = count(q, "app python: gate"); cmd(q, "open python", 1.0); s = wait(q, "app python: gate", n)
            check("all files but the passwords and settings", s.endswith("good"), s or tail(q)); q.key("esc"); time.sleep(2)
            for g, what in (("snake", "reads the kernel"), ("tetris", "has its input written over the kernel"), ("memory", "has a text drawn from the kernel's memory"),
                            ("pong", "saves the kernel's memory"), ("tictactoe", "reads a file over the kernel"),
                            ("calc", "has the colours written over the kernel"), ("todo", "keeps the kernel's memory"), ("notes", "has the letters' widths written over the kernel"),
                            ("clock", "has the next alarm written over the kernel"), ("stopwatch", "sets an alarm from the kernel's memory"),
                            ("edit", "has a folder listed over the kernel"), ("code", "has the file to open written over the kernel"), ("events", "has the log written over the kernel"),
                            ("images", "makes the kernel's memory the wallpaper"), ("music", "has what plays written over the kernel"), ("manual", "has the letters written over the kernel"), ("guide", "has a path written over the kernel")):
                n = count(q, "app %s: stopped by the CPU" % g); cmd(q, "open " + g, 1.0)
                check("a built-in app that %s is stopped" % what, wait(q, "app %s: stopped by the CPU" % g, n), tail(q)); shot(q, "gate-" + g)
                q.key("ret"); time.sleep(1.5)
            n = count(q, "mines: did not answer"); cmd(q, "open mines", 5); snap(q, "up"); click(q, 1266, 14)
            check("one that hangs closes with its X", wait(q, "mines: did not answer", n), tail(q)); time.sleep(1); shot(q, "gate-mines")
            time.sleep(1); n = count(q, "app breakout: .*loaded"); cmd(q, "open breakout", 3)
            check("the desktop goes on", wait(q, "app breakout: .*loaded", n), tail(q))

        for ring in ("0", "3") if "games" in ONLY else ():
            for g in [x for x in ALL if x in APPS or (x in MORE and "more" in APPS) or (x in GAMES and not opt("apps"))]:
                set_ring(q, g, ring == "3")
                n, e = count(q, "app %s: .*loaded" % g), count(q, "app %s: ended" % g)
                cmd(q, "open " + g, 3.0)
                check("%s runs in ring %s" % (g, ring), (count(q, "app %s: .*loaded.*ring 3" % g) > n) == (ring == "3"), tail(q))
                shot(q, "game-%s-%s-1" % (g, ring))
                for k in ALL[g]:
                    if k.startswith("wait"):
                        time.sleep(int(k[4:]))
                    else:
                        q.key(*k.split("+")); time.sleep(0.4)
                shot(q, "game-%s-%s-2" % (g, ring))
                snap(q, "left"); shot(q, "game-%s-%s-3" % (g, ring)); snap(q, "up"); snap(q, "up"); time.sleep(1); shot(q, "game-%s-%s-4" % (g, ring))
                bad = count(q, "app %s: (stopped|did not)" % g)
                for _ in range(3):
                    click(q, 1266, 14); time.sleep(1.5)
                    for k in CLOSE.get(g, ()):
                        q.key(k); time.sleep(0.7)
                    if ring == "0" or count(q, "app %s: ended" % g) > e:
                        break
                check("%s closes with its X" % g, not bad and (ring == "0" or count(q, "app %s: ended" % g) > e), tail(q)); shot(q, "game-%s-%s-5" % (g, ring))
        if "games" in ONLY:
            cmd(q, "app ring3", 1.0); shot(q, "games-list"); cmd(q, "cat /APPS/RING3", 1.0); cmd(q, "cat /HOME/" + USER + "/GAMES.TXT", 1.0); shot(q, "games-scores")

        if "work" in ONLY:                  # Images, Event Log, the editors and Python: real work, in ring 3
            def keys(*ks, wait=0.5):
                for k in ks:
                    q.key(*k.split("+")); time.sleep(wait)

            def shut(app, *more):
                n = count(q, "app %s: ended" % app); snap(q, "up"); click(q, 1266, 14); time.sleep(1.5); keys(*more)
                check("%s closes" % app, RING == "0" or wait(q, "app %s: ended" % app, n), tail(q))
            for g in ("images", "events", "music", "edit", "code", "python", "calc", "todo", "clock", "stopwatch"):
                set_ring(q, g, RING != "0")
            cmd(q, "write /HOME/" + USER + "/T.PY print(6*7, sum(range(10)))", 1.0)
            cmd(q, "write /HOME/" + USER + "/LOOP.PY while 1: pass", 1.0); cmd(q, "screenshot", 3.0)
            part = opt("part", "images,events,music,edit,code,search,keep,python").split(",")
            if "images" in part:
                cmd(q, "open images", 5.0); shot(q, "work-images"); keys("w", wait=3); shot(q, "work-wall"); keys("e"); snap(q, "up"); snap(q, "up"); time.sleep(1); shot(q, "work-edit")
                click(q, 50, 58); time.sleep(3); shot(q, "work-turn"); keys("ctrl+s", wait=5); shot(q, "work-copy"); shut("images"); cmd(q, "ls /usb/Pictures", 1.5); shot(q, "work-copies")
            if "events" in part:
                cmd(q, "open events", 3.0); q.type("ring"); time.sleep(2); keys("up"); shot(q, "work-events"); snap(q, "up"); snap(q, "up"); time.sleep(1); click(q, 1229, 151); time.sleep(3); shot(q, "work-saved"); shut("events")
                cmd(q, "tail /EVENTS.TXT", 2.0); shot(q, "work-tail")
            if "music" in part:
                cmd(q, "open music", 5.0); shot(q, "work-music"); keys("down"); keys("ret", wait=3); shot(q, "work-plays"); keys("right", "minus", "s", "r", wait=1); shot(q, "work-player")
                shut("music"); cmd(q, "open music", 4.0); shot(q, "work-again"); keys("spc", wait=1); shot(q, "work-paused"); keys("tab", wait=1); shot(q, "work-radio"); shut("music")
            if "edit" in part:
                cmd(q, "open edit", 3.0); q.type("hello from ring three"); time.sleep(1); keys("ctrl+s", wait=1.5); q.type("three"); keys("ret", wait=2); shot(q, "work-named"); shut("edit")
                cmd(q, "cat /HOME/" + USER + "/three.TXT", 1.5); shot(q, "work-cat")
            if "code" in part:
                cmd(q, "open code", 3.0); keys("ctrl+p", wait=1.5); q.type("t.py"); keys("ret", wait=2); keys("f5", wait=3); shot(q, "work-py")
                keys("ctrl+p", wait=1.5); q.type("loop"); keys("ret", wait=2); keys("f5", wait=8); shot(q, "work-loop"); keys("ctrl+c", wait=2); shot(q, "work-stop")
                keys("ctrl+p", wait=1.5); q.type("hello.b"); keys("ret", wait=2); keys("f5", wait=4); shot(q, "work-h"); keys("esc"); shot(q, "work-h2"); shut("code")
            if "keep" in part:                  # what an app still knows the next time, and what goes on without it
                cmd(q, "open stopwatch", 3.0); keys("spc", wait=3); shut("stopwatch"); cmd(q, "open stopwatch", 4.0); shot(q, "work-keep-watch"); shut("stopwatch")
                cmd(q, "open convert", 3.0); shot(q, "work-keep-convert"); shut("calc")
                cmd(q, "open calc", 3.0); keys("6", "shift+8", "7", "ret", wait=1); shut("calc"); cmd(q, "open calc", 3.0); shot(q, "work-keep-calc"); shut("calc")
                cmd(q, "open todo", 3.0); q.type("milk"); keys("ret", wait=1.5); shot(q, "work-keep-todo1"); keys("ret", wait=1.5); shot(q, "work-keep-todo2"); shut("todo"); cmd(q, "open todo", 3.0); shot(q, "work-keep-todo3"); shut("todo")
                cmd(q, "open edit", 3.0); q.type("twice "); keys("ctrl+a", "ctrl+c", "end", "ctrl+v", wait=1); shot(q, "work-keep-paste"); shut("edit", "right", "ret")
                cmd(q, "open clock", 3.0)
                for k in range(3):
                    keys("tab", wait=1); shot(q, "work-keep-clock%d" % k)
                shut("clock")
            if "alarm" in part:                 # added in the app, rung by the desktop after the app has closed
                cmd(q, "date", 1.0); cmd(q, "open clock", 3.0); keys("tab", "n", wait=1.5); shot(q, "work-alarm-new")
                q.type(time.strftime("%H:%M", time.gmtime(time.time() + 100))); keys("ret", wait=1.5); shot(q, "work-alarm-name"); keys("ret", wait=1.5); shot(q, "work-alarm-set"); shut("clock")
                cmd(q, "open clock", 3.0); keys("tab", wait=1); shot(q, "work-alarm-again"); shut("clock")
                time.sleep(100); shot(q, "work-alarm-rings"); keys("esc", wait=1.5)     # it takes the keys (S is Snooze) until it is stopped
            if "search" in part:                # a file opened from Start, with the app closed and with it open
                cmd(q, "write /HOME/" + USER + "/ALPHA.TXT first", 1.0); cmd(q, "write /HOME/" + USER + "/BETA.TXT second", 1.0)
                for app, a, b in (("edit", "alpha.txt", "beta.txt"), ("music", "song one", "song two")):
                    n = count(q, "app %s: .*loaded" % app)
                    for k, f in enumerate((a, b)):
                        keys("meta_l", wait=1.5); q.type(f); time.sleep(2.5); shot(q, "work-find-%s%d" % (app, k)); keys("ret", wait=4); shot(q, "work-found-%s%d" % (app, k))
                    check("%s takes both files in one window" % app, RING == "0" or count(q, "app %s: .*loaded" % app) == n + 1, tail(q)); shut(app)
            if "python" in part:
                n = count(q, "app python: may not use"); cmd(q, "open python", 4.0)
                for s in ("import haven", "haven.write('/HOME/" + USER + "/P.TXT', 'from python')", "haven.read('/.accounts')", "haven.write('/APPS/RING3', 'x')", "[n for n in dir(haven)][:4]", "print(2**100)"):
                    q.line(s); time.sleep(1.5)
                shot(q, "work-prompt"); shut("python")
                check("Python may not read the accounts", RING == "0" or count(q, "app python: may not use") > n, tail(q))
                cmd(q, "cat /HOME/" + USER + "/P.TXT", 1.5); cmd(q, "cat /APPS/RING3", 1.5); shot(q, "work-end")

        if "speed" in ONLY:                 # with --only=speed --apps=tour3d, and --smp=4: 3D in ring 0 and in ring 3
            for ring in ("0", "3", "0", "3")[:int(opt("rounds", "4"))]:
                cmd(q, "app ring3 ring3app " + ("on" if ring == "3" else "off"), 1.0)
                n = count(q, "3D: ")
                if start(q, "ring3app", ring):
                    print("       ring %s: %s" % (ring, wait(q, "3D: ", n, 90)), flush=True); time.sleep(1); q.key("x"); time.sleep(2)
            for ring in ("0", "3"):
                cmd(q, "app ring3 tour3d " + ("on" if ring == "3" else "off"), 1.0)
                if start(q, "tour3d", ring):
                    time.sleep(4); q.key("b"); time.sleep(int(opt("bench", "45"))); shot(q, "bench-" + ring)
                    q.key("esc"); time.sleep(3); snap(q, "up"); snap(q, "up"); time.sleep(2)
                    n = count(q, "app tour3d: ended"); click(q, 1266, 14)
                    check("its X closes it", wait(q, "app tour3d: ended", n), tail(q)); shot(q, "bench-%s-end" % ring)
        check("no call needed more than its kernel stack", not count(q, "overran"), tail(q))
    print("%s" % ("all good" if not fails else "%d FAILED" % fails))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
