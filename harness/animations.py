#!/usr/bin/env python3
"""animations.py -- the desktop's animations, picture by picture.

  python3 harness/animations.py [havendos.iso] [--port=N] [--smp=N]

Opens, closes, minimises, maximises and snaps, with the machine stopped
every few milliseconds to look at it. For each: were there pictures between
the first and the last, does it end, and is the end what a repaint of the
whole screen draws. Then the same with animations switched off in Settings.
With --smp=1 and the 32-bit ISO, QEMU without KVM is so slow that the large
ones are left out (AN_MAX_US): "it moves" fails there, and that is the rule
at work. SHOTS=<dir> keeps the pictures as strips. 64-bit:
HAVENDOS_QEMU=qemu-system-x86_64.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu as Q
import apps_0920 as P
from mouse_apps import ev
from PIL import Image, ImageChops


def opt(name, d=""):
    return next((a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--%s=" % name)), d)


ROOT = os.path.dirname(HERE)
ISO = next((a for a in sys.argv[1:] if not a.startswith("-")), os.path.join(ROOT, "havendos.iso"))
PORT = opt("port", "7700")
SHOTS = os.environ.get("SHOTS")
bad = []


def check(name, ok, got=""):
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)), flush=True)
    if not ok:
        bad.append(name)


class Vm:
    def __init__(self, q):
        self.q = q
        self.ppm = "/tmp/hd_anim_%s.ppm" % PORT

    def see(self):
        self.q.cmd_qmp("screendump", filename=self.ppm)
        return Image.open(self.ppm).convert("RGB").copy()

    def mv(self, x, y, wait=0.15):
        ev(self.q, [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 1280)}},
                    {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
        time.sleep(wait)

    def btn(self, down, which="left"):
        ev(self.q, [{"type": "btn", "data": {"down": down, "button": which}}])

    def click(self, x, y, which="left"):
        self.mv(x, y); self.btn(True, which); time.sleep(0.05); self.btn(False, which)

    def key(self, *names):
        for down in (True, False):
            ev(self.q, [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}} for k in names])
            time.sleep(0.01)

    def film(self, do, ms=8, n=70, still=20):
        """What is on the screen every `ms` of the guest's time after do(),
        at least n times, and until `still` pictures in a row are the same.
        QEMU drops keys and clicks sent to a stopped machine: do() comes first."""
        out = [self.see()]
        do(); self.q.cmd_qmp("stop")
        while len(out) <= n or (len(out) < 300 and any(different(out[-1], f) for f in out[-still:-1])):
            self.q.cmd_qmp("cont"); time.sleep(ms / 1000.0); self.q.cmd_qmp("stop")
            out.append(self.see())
        self.q.cmd_qmp("cont")
        return out


def different(a, b):
    """Not the clock, and not a blinking caret."""
    d = ImageChops.difference(a.crop((0, 0, 1280, 740)), b.crop((0, 0, 1280, 740))).getbbox()
    return d is not None and (d[2] - d[0]) * (d[3] - d[1]) > 1200


def steps(frames):
    keep = [frames[0]]
    for f in frames[1:]:
        if different(keep[-1], f):
            keep.append(f)
    return keep


def strip(name, keep):
    if not SHOTS:
        return
    w, h, cols = 640, 400, 3
    pick = keep if len(keep) <= 12 else [keep[i * (len(keep) - 1) // 11] for i in range(12)]
    im = Image.new("RGB", (w * cols, h * ((len(pick) + cols - 1) // cols)))
    for i, f in enumerate(pick):
        im.paste(f.resize((w, h), Image.LANCZOS), (i % cols * w, i // cols * h))
    im.save(os.path.join(SHOTS, name + ".png"))


def same(name, a, b):
    ok = not different(a, b)
    check("  ... " + name, ok)
    if not ok and SHOTS:
        strip("differs-%d" % len(bad), [a, b, ImageChops.difference(a, b)])


def watch(vm, name, do, least=4):
    frames = vm.film(do)
    time.sleep(0.8)
    end = vm.see()
    keep = steps(frames)
    strip(name, keep + [end])
    print("       %s: %d pictures" % (name, len(keep) - 1))
    if least:
        check("%s: it moves" % name, len(keep) - 1 >= least, len(keep) - 1)
    else:
        # (a resize is still seen half painted: the frame, then what the app draws in it)
        check("%s: at once" % name, len(keep) - 1 <= 7, len(keep) - 1)
    same("and arrives", frames[-1], end)
    return end


def start(vm, what):
    """Types into the Start search. Enter is left to the caller."""
    vm.key("meta_l"); time.sleep(1.0); vm.q.type(what, settle=0.1); time.sleep(0.8)


# Calculator's place on the taskbar, and its buttons, from the right top corner of its window
TASK, MIN, CLOSE = (395, 768), (-120, 16), (-25, 16)


def corner(clean, now):
    """The right top corner of the one window on the desktop."""
    d = ImageChops.difference(clean, now).crop((0, 0, 1280, 735)).convert("L").point(lambda v: 255 if v > 24 else 0)
    x0, y0, x1, y1 = d.getbbox()
    mid = [y for y in range(y0, y1) if d.getpixel(((x0 + x1) // 2, y))]
    row = [x for x in range(x0, x1) if d.getpixel((x, mid[0] + 16))]
    return row[-1], mid[0]


def tour(vm, tag, least):
    """least: pictures an animation must have; 0: there must be none."""
    vm.mv(1150, 600); clean = vm.see()
    watch(vm, tag + "start-open", lambda: vm.key("meta_l"), least)
    watch(vm, tag + "start-close", lambda: vm.key("esc"), least)
    vm.mv(1150, 600); same("the desktop is as it was", clean, vm.see())
    watch(vm, tag + "menu", lambda: (vm.btn(True, "right"), vm.btn(False, "right")), least)
    vm.key("esc"); time.sleep(0.5)
    start(vm, "calculator")
    watch(vm, tag + "window-open", lambda: vm.key("ret"), least)
    vm.mv(1150, 620); one = vm.see()
    cx, cy = corner(clean, one)
    vm.mv(cx + MIN[0], cy + MIN[1])
    watch(vm, tag + "minimise", lambda: (vm.btn(True), time.sleep(0.01), vm.btn(False)), least)
    vm.mv(1150, 600); time.sleep(0.3); same("the desktop is as it was", clean, vm.see())
    vm.mv(*TASK)
    watch(vm, tag + "restore", lambda: (vm.btn(True), time.sleep(0.01), vm.btn(False)), least)
    vm.mv(1150, 620); time.sleep(0.3); same("the window is as it was", one, vm.see())
    watch(vm, tag + "maximise", lambda: vm.key("meta_l", "up"), least)
    watch(vm, tag + "from-full", lambda: vm.key("meta_l", "down"), least)
    watch(vm, tag + "snap", lambda: vm.key("meta_l", "left"), least)
    watch(vm, tag + "snap-back", lambda: vm.key("meta_l", "right"), least)
    vm.mv(cx + CLOSE[0], cy + CLOSE[1])
    watch(vm, tag + "window-close", lambda: (vm.btn(True), time.sleep(0.01), vm.btn(False)), least)
    vm.mv(1150, 600); time.sleep(0.3); same("the desktop is as it was", clean, vm.see())
    start(vm, "calculator"); vm.key("ret"); time.sleep(1.5)
    watch(vm, tag + "alt-f4", lambda: vm.key("alt", "f4"), least)
    vm.mv(1150, 600); time.sleep(0.3); same("the desktop is as it was", clean, vm.see())


def switch(vm):
    """Settings > Display > Animations"""
    start(vm, "animations"); vm.key("ret"); time.sleep(2)
    for _ in range(24):
        vm.key("down"); time.sleep(0.05)
    vm.key("up"); time.sleep(0.3); vm.key("ret"); time.sleep(0.5)
    vm.mv(700, 500)
    for _ in range(20):
        vm.btn(True, "wheel-down"); vm.btn(False, "wheel-down"); time.sleep(0.04)
    time.sleep(0.6)
    if SHOTS:
        vm.see().save(os.path.join(SHOTS, "settings.png"))


def main():
    Q.kill_stale() if "--port" not in " ".join(sys.argv) else None
    extra = ["-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0", "-smp", opt("smp", "2")]
    with Q.Qemu(iso=ISO, mem=768, sock="/tmp/hd_qmp_%s.sock" % PORT, extra=extra) as q:
        P.demo_desktop(q)
        vm = Vm(q); vm.mv(900, 500); time.sleep(3)
        if "-i" in sys.argv:
            return shell(vm)
        tour(vm, "", 6)
        switch(vm)
        vm.key("esc"); time.sleep(0.3); vm.key("esc"); time.sleep(1)
        tour(vm, "off-", 0)
    print("%s" % ("all passed" if not bad else "%d FAILED: %s" % (len(bad), bad)))
    sys.exit(1 if bad else 0)


def shell(vm):
    """Commands from a pipe, for trying things: /tmp/hd_anim_<port>.in, .out"""
    f = "/tmp/hd_anim_%s" % PORT
    if os.path.exists(f + ".in"):
        os.unlink(f + ".in")
    os.mkfifo(f + ".in")
    env = {"vm": vm, "q": vm.q, "time": time, "watch": watch, "tour": tour, "switch": switch, "start": start, "strip": strip, "steps": steps, "different": different}
    print("ready", flush=True)
    while True:
        with open(f + ".in") as p:
            code = p.read()
        if code.strip() == "quit":
            return
        try:
            exec(code, env)
        except Exception as e:
            print("error:", repr(e))
        print("--", flush=True)


if __name__ == "__main__":
    main()
