#!/usr/bin/env python3
"""camera_0921.py -- v0.9.21: the webcam driver and the Camera app, with the
simulated webcam of tests/webcam/fake.py on QEMU's USB 3 controller.

  python3 harness/camera_0921.py [havendos.iso] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures;
-i leaves the steps to the file OUT/do (see office_0920.py)."""
import glob
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "tests", "webcam"))
import office_0920 as O
import fake
from PIL import Image

A, P, Q, W9 = O.A, O.P, O.Q, O.W9
OUT, CAM = O.OUT, A.PORT + 1


def colours(path):
    """Is there red, and is there blue; and which of them is on the left."""
    im = Image.open(path).convert("RGB"); w, h = im.size
    red = [x for x in range(0, w, 4) if sum(r > 170 and g < 90 and b < 90 for r, g, b in (im.getpixel((x, y)) for y in range(h // 4, h * 3 // 4, 16))) > h // 80]
    blue = [x for x in range(0, w, 4) if sum(b > 170 and g < 90 and r < 90 for r, g, b in (im.getpixel((x, y)) for y in range(h // 4, h * 3 // 4, 16))) > h // 80]
    return (sum(red) / len(red) if red else None, sum(blue) / len(blue) if blue else None)


def main():
    os.makedirs(OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for f in glob.glob(OUT + "/*.JPG") + glob.glob(OUT + "/*.jpg"):
        os.remove(f)
    disk = os.path.join(OUT, "stick.img"); img = O.stick(disk, [])
    cam = fake.Webcam(CAM, log="-v" in sys.argv); cam.start()
    with Q.Qemu(iso=A.ISO, mem=768, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=[
            "-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
            "-chardev", "socket,id=cam,host=127.0.0.1,port=%d" % CAM, "-device", "usb-redir,chardev=cam,bus=xhci.0,id=camera,debug=1",
            "-drive", "if=none,id=stick,format=raw,file=" + disk, "-device", "usb-storage,drive=stick,bus=xhci.0"]) as q:
        P.demo_desktop(q)
        d = O.Desk(q, "camera")
        A.check("the camera is off until the app opens", cam.starts == 0)
        W9.open_app(q, "camera", settle=6.0)
        d.shot("live")
        if "-i" in sys.argv:
            O.talk(d)
            print(P.klog(q)[-3000:]); return
        steps(q, d, cam, img)
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)


def steps(q, d, cam, img):
    pass


if __name__ == "__main__":
    main()
