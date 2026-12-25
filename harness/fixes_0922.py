#!/usr/bin/env python3
"""fixes_0922.py -- Caps Lock's light, the full screen message, the Trash.

  caps     the light, asked of QEMU itself (a VNC client is told about it):
           on the PS/2 keyboard, and on a USB one in a machine without PS/2
  banner   "Full screen -- F11 ..." goes away again: in a game that never
           waits (Pinball), and in a text app (the Terminal)
  trash    the Trash as a folder of File Manager
  snap     the snap choices don't open under a pointer that didn't move

  python3 harness/fixes_0922.py [havendos.iso] [--only=caps,trash] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures;
-i leaves the steps to the file OUT/do (see office_0920.py)."""
import os
import socket
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import office_0920 as O
import apps_0921 as X
from PIL import Image

A, P, Q, W9 = O.A, O.P, O.Q, O.W9


class Lights:
    """What QEMU's keyboard shows: RFB with its LED state extension (-261)."""
    def __init__(self, port):
        self.state, self.log = None, []
        self.s = socket.create_connection(("127.0.0.1", port), 10)
        self.rd(12); self.s.sendall(b"RFB 003.008\n")
        self.rd(self.rd(1)[0]); self.s.sendall(b"\x01"); self.rd(4)
        self.s.sendall(b"\x01"); b = self.rd(24); self.rd(struct.unpack(">I", b[20:])[0])
        self.s.sendall(struct.pack(">BxHii", 2, 2, 0, -261))
        self.s.settimeout(None)
        threading.Thread(target=self.run, daemon=True).start()

    def rd(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise EOFError
            b += c
        return b

    def run(self):
        try:
            while True:
                t = self.rd(1)[0]
                if t != 0:
                    raise ValueError("message %d" % t)
                for _ in range(struct.unpack(">xH", self.rd(3))[0]):
                    x, y, w, h, e = struct.unpack(">HHHHi", self.rd(12))
                    if e == -261:
                        self.state = self.rd(1)[0]; self.log.append(self.state)
                    elif e == 0:
                        self.rd(w * h * 4)
                    else:
                        raise ValueError("encoding %d" % e)
        except (EOFError, OSError):
            pass

    def caps(self):
        return bool(self.state and self.state & 4)


def caps():
    for name, extra in (("ps2", []), ("usb", ["-machine", "pc,i8042=off", "-device", "usb-kbd,bus=xhci.0"])):
        n = A.PORT % 1000 + (50 if extra else 0)
        img, vm = X.boot("caps-" + name, extra=["-vnc", "127.0.0.1:%d" % n] + extra)
        with vm as q:
            P.demo_desktop(q); led = Lights(5900 + n); d = O.Desk(q, "caps-" + name)
            W9.open_app(q, "terminal", settle=3)
            if "-i" in sys.argv:
                O.talk(d); print(led.log); continue
            A.check("%s: off to begin with" % name, not led.caps(), led.log)
            q.key("caps_lock"); time.sleep(1)
            A.check("%s: Caps Lock on, and its light" % name, led.caps(), led.log)
            q.line("echo abc 123 > /capslock.txt"); time.sleep(0.5)
            q.key("caps_lock"); time.sleep(1)
            A.check("%s: off again, and its light" % name, not led.caps(), led.log)
            q.line("dmesg clear"); q.line("cls"); q.line("cat /capslock.txt"); time.sleep(1)
            d.shot("typed")


def pill(im):
    """The message over a pixel window: a dark bar low in the middle."""
    return sum(im.getpixel((x, y))[:3] == (0x23, 0x26, 0x2D) for x in range(500, 780, 4) for y in range(600, 760, 2))


def banner():
    img, vm = X.boot("banner", ["pinball"])
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "banner")
        X.install(q, "pinball")
        if "-i" in sys.argv:
            return O.talk(d)
        # F11 in the Terminal: in 0.9.21 its text was gone, for good, and the message stayed
        text = lambda n: Image.open(d.shot(n)).convert("RGB")
        ink = lambda im: sum(max(im.getpixel((x, y))) > 120 for x in range(4, 500, 3) for y in range(36, 600, 3))
        q.line("cls"); q.line("ver"); time.sleep(1); one = text("text-window")
        q.key("f11"); time.sleep(1.2); said = text("text-1s"); time.sleep(4); after = text("text-5s")
        bar = [sum(im.getpixel((x, y))[2] > 100 for x in range(700, 1270, 10) for y in range(640, 790, 5)) for im in (said, after)]
        A.check("the Terminal says it too, and it goes away", bar[0] > 50 and bar[1] == 0, bar)
        q.line("ver"); time.sleep(1); two = text("text-typed")
        q.key("f11"); time.sleep(1.5); back = text("text-back")
        n = [ink(i) for i in (one, after, two, back)]
        A.check("... its text stays, and what is typed there shows", n[1] > 20 and n[2] > 1.5 * n[1] and n[3] > 1.5 * n[0], n)
        q.line("cls"); q.line("app open pinball"); time.sleep(5)
        q.key("f11"); time.sleep(1.2)
        A.check("the game says how to leave full screen", pill(Image.open(d.shot("game-1s"))) > 100)
        time.sleep(4)
        A.check("... and stops saying it", pill(Image.open(d.shot("game-5s"))) == 0)
        q.key("f11"); time.sleep(1.5)


def trash():
    img, vm = X.boot("trash")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "trash")
        W9.open_app(q, "terminal", settle=3)
        for l in ("echo hello there > /notes.txt", "mkdir /SCHOOL", "echo b > /SCHOOL/TASK.TXT", "echo c > /old.txt",
                  "trash /notes.txt", "trash /SCHOOL/TASK.TXT", "trash /old.txt", "echo d > /TRASH/LOOSE.TXT"):
            q.line(l); time.sleep(0.4)
        d.play([("click", 1144, 16), "wait1"])
        if "-i" in sys.argv:
            return O.talk(d)
        icon, twice = ("click", 630, 90), [("btn", True), ("btn", False)] * 2
        title = lambda n: Image.open(d.shot(n)).convert("RGB")
        # the shortcut opens File Manager at the Trash; TASK.TXT goes back, notes.txt goes for good
        d.play([icon, "wait2", ("shot", "folder"), ("click", 500, 265), ("click", 870, 120), "wait1", ("shot", "put-back"),
                ("move", 500, 265)] + twice + ["wait1", ("shot", "asked"), "tab", "ret", "wait1", ("shot", "deleted")])
        # minimised in another folder: the shortcut brings it back, in the Trash
        d.play([("click", 240, 191), "wait1", ("shot", "computer"), ("click", 936, 80), "wait1"])
        away = title("minimised"); d.play([icon, "wait2"]); back = title("again")
        A.check("a minimised File Manager comes back for the shortcut", away.getpixel((700, 400)) != back.getpixel((700, 400)))
        d.play([("click", 936, 80), "wait1", "meta_l", "wait1", "=trash", "wait1.5", ("shot", "search"), "esc", "wait0.5", "esc", "wait0.5"])
        W9.open_app(q, "terminal", settle=2)
        for l in ("ls /TRASH > /USB/IN.TXT", "ls /SCHOOL > /USB/SCHOOL.TXT", "ls / > /USB/ROOT.TXT"):
            q.line(l); time.sleep(1.5)
        d.shot("listed")
        # "Empty Trash..." on the shortcut
        d.play([("click", 1160, 48), "wait1", ("click", 630, 90, "right"), "wait1", ("shot", "menu"), ("click", 665, 192), "wait2",
                ("shot", "empty-asked"), "ret", "wait1.5", ("shot", "empty"), "esc", "wait1"])
        W9.open_app(q, "terminal", settle=2)
        q.line("trash > /USB/AFTER.TXT"); time.sleep(3); d.shot("after")
    got = {n: subprocess.run(["mtype", "-i", img, "::%s.TXT" % n], capture_output=True, text=True).stdout.upper()
           for n in ("IN", "SCHOOL", "ROOT", "AFTER")}
    A.check("put back: TASK.TXT is in SCHOOL again", "TASK.TXT" in got["SCHOOL"] and "TASK.TXT" not in got["IN"], got)
    A.check("deleted for good: notes.txt is nowhere", "OLD.TXT" in got["IN"] and "NOTES.TXT" not in got["IN"] + got["ROOT"], got)
    A.check("Empty Trash on the shortcut empties it", "HOLDS 0 FILES" in got["AFTER"], got)


def snap():
    img, vm = X.boot("snap")
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "snap")
        # File Manager opens with its maximise button under the pointer
        d.move(952, 48); time.sleep(1); W9.open_app(q, "files", settle=4)
        under = lambda n: Image.open(d.shot(n)).convert("RGB").crop((700, 140, 1050, 300)).tobytes()
        rest = under("resting"); d.play([("move", 600, 450), "wait1"]); free = under("away")
        A.check("no snap choices under a pointer that rests", rest == free)
        d.play([("move", 952, 48), "wait1.5"])
        A.check("... and they do open when it moves there and stays", under("moved") != free)


ALL = {"caps": caps, "banner": banner, "trash": trash, "snap": snap}

if __name__ == "__main__":
    os.makedirs(O.OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for n in O.opt("only", ",".join(ALL)).split(","):
        ALL[n]()
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)
