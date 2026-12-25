#!/usr/bin/env python3
"""fixes_0921.py -- what the first 0.9.21 Beta got wrong.

  files    a picture opened from a folder that Images doesn't list itself
           ("This file is too big (over 48 MB)")
  full     Camera with the whole screen (F11): it went dark
  classic  Camera in the Classic look: "Opening..." for ever, no way out

  python3 harness/fixes_0921.py [havendos.iso] [--only=files,full] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures;
-i leaves the steps to the file OUT/do (see office_0920.py)."""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "tests", "webcam"))
import office_0920 as O
import apps_0921 as X
import fake
from PIL import Image

A, P, Q, W9 = O.A, O.P, O.Q, O.W9
CAM = A.PORT + 1


def classic_desktop(q):
    """GRUB's last entry with " demo" added."""
    time.sleep(6)
    for _ in range(12):
        q.key("down"); time.sleep(0.15)
    q.key("e"); time.sleep(1.0)
    q.key("down"); time.sleep(0.2); q.key("down"); time.sleep(0.2)
    q.key("end"); time.sleep(0.2)
    q.type(" demo", settle=0.12); time.sleep(0.4)
    q.key("f10"); time.sleep(16)


def look(f):
    return Image.open(f).convert("RGB")


def redblue(im):
    """The webcam's picture has a red bar and a blue one at its sides."""
    px = [im.getpixel((x, y)) for x in range(0, im.width, 8) for y in range(0, im.height, 8)]
    return sum(r > 200 and g < 60 and b < 60 for r, g, b in px) > 200 and sum(b > 200 and g < 60 and r < 60 for r, g, b in px) > 200


def files():
    photo = X.photo(O.OUT)
    img, vm = X.boot("files")
    subprocess.run(["mmd", "-i", img, "::PHOTOS"], check=True)
    subprocess.run(["mcopy", "-i", img, photo, "::PHOTOS/HILLS.JPG"], check=True)
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "files")
        if "-i" in sys.argv:
            return O.talk(d)
        d.play([("click", 345, 768), "wait3", ("click", 250, 196), "wait2", "ret", "wait2", "ret", "wait4"])
        A.check("a picture in a folder of the stick opens", look(d.shot("opened")).getpixel((560, 300))[0] > 200)


def with_camera(name, start, steps, port):
    cam = fake.Webcam(port); cam.start()
    img, vm = X.boot(name, extra=["-chardev", "socket,id=cam,host=127.0.0.1,port=%d" % port,
                                  "-device", "usb-redir,chardev=cam,bus=xhci.0,id=camera"])
    with vm as q:
        start(q); d = O.Desk(q, name)
        if "-i" in sys.argv:
            return O.talk(d)
        steps(d, cam)


def full():
    def steps(d, cam):
        d.play(["meta_l", "wait1.2", "=camera", "wait1", "ret", "wait6", "f11", "wait4"])
        im = look(d.shot("full"))
        A.check("full screen, and the camera goes on", redblue(im) and im.getpixel((20, 400))[2] > 170)
        d.play(["esc", "wait3"])
        A.check("Esc closes it", not redblue(look(d.shot("closed"))) and not cam.streaming)
    with_camera("full", P.demo_desktop, steps, CAM)


def classic():
    def steps(d, cam):
        d.play(["meta_l", "wait1"] + ["down"] * 5 + ["right", "wait1", "down", "ret", "wait6"])
        A.check("the camera's picture is there", redblue(look(d.shot("camera"))))
        d.play(["ret", "wait3", ("click", 46, 762), "wait5"])
        im = look(d.shot("photo"))
        A.check("a click on the last photo shows it in Images", redblue(im) and im.getpixel((360, 300))[0] > 200 and im.getpixel((100, 300))[2] < 60)
        d.play(["esc", "wait3"])
        A.check("Esc goes back to the camera", redblue(look(d.shot("back"))))
        d.play(["esc", "wait3"])
        A.check("Esc closes it", not redblue(look(d.shot("closed"))) and not cam.streaming)
    with_camera("classic", classic_desktop, steps, CAM + 1)


ALL = {"files": files, "full": full, "classic": classic}

if __name__ == "__main__":
    os.makedirs(O.OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for n in O.opt("only", ",".join(ALL)).split(","):
        ALL[n]()
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)
