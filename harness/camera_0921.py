#!/usr/bin/env python3
"""camera_0921.py -- v0.9.21: the webcam driver and the Camera app, with the
simulated webcam of tests/webcam/fake.py on QEMU's USB 3 controller.

  python3 harness/camera_0921.py [havendos.iso] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures;
-i leaves the steps to the file OUT/do (see office_0920.py)."""
import glob
import os
import shutil
import subprocess
import sys
import time
import zipfile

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
    shutil.rmtree(OUT + "/PICS", ignore_errors=True)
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


SHUTTER, SIZE, MIRROR, THUMB = (576, 554), (840, 554), (240, 554), (174, 554)


def bars(path, box=(128, 64, 1024, 516)):
    f = path + ".cut.png"; Image.open(path).crop(box).save(f); r = colours(f); os.remove(f)
    return r


def steps(q, d, cam, img):
    a = d.shot("live"); time.sleep(1); b = d.shot("live2")
    r, bl = bars(a)
    A.check("the picture is there, and it is a mirror", cam.streaming and r and bl and r > bl, (r, bl))
    A.check("it moves", Image.open(a).crop((300, 280, 900, 380)).tobytes() != Image.open(b).crop((300, 280, 900, 380)).tobytes())
    A.check("it asked for 1280 x 720 as JPEG", cam.mode and cam.mode[:3] == (1, 1280, 720), cam.mode)
    d.click(*SHUTTER); d.shot("photo"); time.sleep(1.5)
    d.click(*MIRROR); q.key("spc"); time.sleep(2); d.click(*MIRROR)
    d.click(*SIZE); time.sleep(0.8); d.shot("sizes"); d.click(890, 536); time.sleep(3)      # 320 x 240 raw
    A.check("another size: 320 x 240 raw", cam.streaming and cam.mode[:3] == (2, 320, 240), cam.mode)
    r, bl = bars(d.shot("raw"))
    A.check("the raw picture has the same colours", r and bl and r > bl, (r, bl))
    d.click(*SHUTTER); time.sleep(1.5)
    d.click(960, 554); d.click(*SHUTTER); time.sleep(1); d.shot("countdown"); time.sleep(3.5)       # the timer
    d.click(*THUMB); time.sleep(3); d.shot("images")
    d.click(1032, 80); time.sleep(1)
    cam.drop = 97; time.sleep(3); n = cam.sent; time.sleep(2)
    A.check("lost packets do not stop it", cam.streaming and cam.sent > n)
    d.shot("drops"); cam.drop = 0
    d.click(904, 48); time.sleep(2)                                                         # minimise
    A.check("minimised: the camera is off", not cam.streaming and cam.alt[1] == 0, cam.alt)
    d.click(415, 764); time.sleep(3)
    A.check("back: it is on again", cam.streaming)
    cam.unplug(); time.sleep(3)
    d.shot("unplugged"); A.check("unplugged: it says so", bars(os.path.join(O.SHOTS, "camera-unplugged.png")) == (None, None))
    cam.plug(); time.sleep(6)
    A.check("plugged in again: the picture is back", cam.streaming); d.shot("again")
    cam.refuse = True; d.click(*SIZE); time.sleep(0.8); d.click(890, 434); time.sleep(3)
    d.shot("refused"); A.check("a camera that refuses is said to", not cam.streaming)
    cam.refuse = False
    d.click(1000, 48); time.sleep(2)
    W9.open_app(q, "camera", settle=5.0)
    A.check("opened again: on", cam.streaming); d.shot("reopened")
    d.click(1064, 112); time.sleep(2)                                                       # the third window opens two steps further on
    A.check("closed: the camera is off", not cam.streaming and cam.alt[1] == 0, cam.alt)
    W9.open_app(q, "terminal", settle=3.0)
    q.line("ls /HOME/guest/Pictures"); time.sleep(1); d.shot("files")
    q.line("zip /HOME/guest/Pictures /USB/PICS.ZIP"); time.sleep(5); d.shot("copied")
    log = P.klog(q); A.check("nothing faulted", "faulted" not in log, log[-600:]); time.sleep(3)
    subprocess.run(["mcopy", "-n", "-o", "-i", img, "::PICS.ZIP", OUT])
    zipfile.ZipFile(OUT + "/PICS.ZIP").extractall(OUT + "/PICS")
    f = sorted(x for x in glob.glob(OUT + "/PICS/**", recursive=True) if x.endswith(".jpg"))
    A.check("four photos", len(f) == 4, f)
    c = [colours(x) for x in f]; z = [Image.open(x).size for x in f]
    A.check("their sizes", z == [(1280, 720)] * 2 + [(320, 240)] * 2, z)
    A.check("the first is the way others see it, the second a mirror", len(c) == 4 and c[0][0] < c[0][1] and c[1][0] > c[1][1] and c[2][0] < c[2][1] and c[3][0] < c[3][1], c)


if __name__ == "__main__":
    main()
