#!/usr/bin/env python3
"""apps_0921.py -- v0.9.21 in HavenDOS itself: Slides, Video Player and
Weather from their .hap files on a USB stick, and what is new in Clock,
File Manager, Images and the Terminal.

  python3 sdk/hvbuild.py apps/slides    (and apps/video, apps/weather)
  python3 harness/apps_0921.py [havendos.iso] [--only=slides,video] [--port=N] [-i]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps the pictures;
-i leaves the steps to the file OUT/do (see office_0920.py). The films are
made by ffmpeg; the weather comes from tests/weather/fake.py, not from the
internet."""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import office_0920 as O
from PIL import Image

A, P, Q, W9, opt = O.A, O.P, O.Q, O.W9, O.opt
OUT, SHOTS = O.OUT, O.SHOTS
STICK, FIRST, OK = O.STICK, O.FIRST, O.OK
WEATHER = A.PORT + 2
STICK_HERE, SAVE = ("click", 300, 236), ("click", 954, 590)      # in the window of Open and Save, for an app opened over the Terminal


def films(d):
    ff = ["ffmpeg", "-v", "error", "-y"]
    pic = ["-f", "lavfi", "-i", "testsrc=size=%s:rate=25:duration=12", "-f", "lavfi", "-i", "sine=frequency=440:duration=12"]
    def make(name, size, *how):
        f = os.path.join(d, name)
        if not os.path.exists(f):
            subprocess.run(ff + [x % size if "%s" in x else x for x in pic] + list(how) + [f], check=True)
        return f
    return [make("FILM.MP4", "640x360", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest"),
            make("FILM.MPG", "352x288", "-c:v", "mpeg1video", "-b:v", "1M", "-c:a", "mp2", "-shortest"),
            make("MOVING.GIF", "160x120", "-an", "-t", "3", "-r", "10")]


def photo(d):
    f = os.path.join(d, "PHOTO.JPG")
    im = Image.new("RGB", (600, 400), (40, 90, 160)); im.paste((230, 40, 40), (0, 0, 200, 400)); im.paste((240, 220, 60), (400, 0, 600, 200))
    im.save(f, quality=92)
    return f


def boot(name, haps=(), files=(), mem=768, extra=()):
    disk = os.path.join(OUT, name + ".img")
    img = O.stick(disk, [os.path.join(ROOT, "apps", h, "build", h + ".hap") for h in haps] + list(files))
    return img, Q.Qemu(iso=A.ISO, mem=mem, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=[
        "-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
        "-audiodev", "none,id=snd", "-device", "intel-hda", "-device", "hda-output,audiodev=snd",
        "-drive", "if=none,id=stick,format=raw,file=" + disk, "-device", "usb-storage,drive=stick,bus=xhci.0"] + list(extra))


def install(q, i):
    W9.open_app(q, "terminal", settle=3.0)
    q.line("app add /USB/%s.HAP" % i.upper()); time.sleep(5); q.key("y"); time.sleep(0.3); q.key("ret"); time.sleep(6)
    log = P.klog(q)
    A.check("%s installs from the stick" % i, "installed %s " % i in log, log[-500:])


def line(q, s, wait=1.0):
    q.line(s); time.sleep(wait)


def fetch(img, *names):
    for f in names:
        subprocess.run(["mcopy", "-n", "-o", "-i", img, "::" + f, OUT])


def talk_or(d, steps):
    if "-i" in sys.argv:
        O.talk(d); return False
    steps(); return True


def quiet(q, i):
    log = P.klog(q)
    A.check("%s: nothing faulted" % i, "faulted" not in log and "%s stopped" % i not in log, log[-900:])


def slides():
    img, vm = boot("slides", ["slides"], [os.path.join(ROOT, "tests/office/features.pptx"), os.path.join(ROOT, "tests/office/photo.png")])
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "slides"); install(q, "slides")
        line(q, "app open slides", 5); d.shot("open")
        def steps():
            d.play([("click", 600, 340), "wait0.5", "=Hello from HavenDOS", "wait2", ("click", 600, 425), "wait0.5", "=Made in the emulator", "wait2", "ctrl+m", "wait1", ("shot", "new"),
                    "ctrl+s", "wait2", STICK_HERE, "wait1", SAVE, "wait3",
                    "ctrl+o", "wait2", STICK_HERE, "wait1", ("click", 500, 206), SAVE, "wait4", ("shot", "features"), "f5", "wait4", ("shot", "show"), "spc", "wait2", ("shot", "show2"), "esc", "wait2"])
            im = Image.open(os.path.join(SHOTS, "slides-show.png"))
            A.check("the show fills the screen", im.getpixel((640, 770))[0] == im.getpixel((10, 770))[0] and im.getpixel((640, 100)) == im.getpixel((1270, 100)), im.getpixel((640, 770)))
        done = talk_or(d, steps)
        quiet(q, "slides"); time.sleep(3)
    if done:
        from pptx import Presentation
        fetch(img, "Presentation.pptx")
        t = [[x.text_frame.text for x in s.shapes] for s in Presentation(os.path.join(OUT, "Presentation.pptx")).slides]
        A.check("what was typed is on the stick", t[:1] == [["Hello from HavenDOS", "Made in the emulator"]] and len(t) == 2, t)


def video():
    img, vm = boot("video", ["video"], films(OUT))
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "video"); install(q, "video")
        line(q, "app open video", 4); d.shot("open")
        def steps():
            def seen(name, box=(160, 100, 1056, 560)):
                im = Image.open(d.shot(name)).crop(box).resize((64, 32)); c = {tuple(v // 86 for v in im.getpixel((x, y))) for x in range(64) for y in range(32)}
                return im.tobytes(), len(c)
            for k, f in enumerate(("mp4", "mpg", "gif")):
                d.play([("click", 608, 375), "wait2"] if not k else ["ctrl+o", "wait2"])
                d.play([STICK_HERE, "wait1.5", ("click", 500, 206 + 32 * k), SAVE, "wait4"])
                a = seen(f); time.sleep(1); b = seen(f + "2")
                A.check("%s plays: there is a picture, and it moves" % f, a[1] > 6 and a[0] != b[0], a[1])
                if not k:
                    d.play(["f", "wait2"]); a = seen("full", (0, 40, 1280, 700)); A.check("on the full screen", a[1] > 6, a[1]); d.play(["esc", "wait2"])
        talk_or(d, steps)
        quiet(q, "video")


def weather():
    """A Python app has no .hap: it comes from a test catalogue, and the ISO has to trust its key (applib_0919.py says how)."""
    A.ONLY, A.WORK = ("weather",), os.path.join(OUT, "www-weather")
    www = os.path.join(A.WORK, "www"); os.makedirs(A.WORK, exist_ok=True)
    A.build(www, A.TEST_SEED, extra_app=False); lib = A.serve(www)
    img, vm = boot("weather", extra=["-nic", "user,model=e1000"])
    srv = subprocess.Popen([sys.executable, "-I", os.path.join(ROOT, "tests/weather/fake.py"), str(WEATHER)], stderr=subprocess.DEVNULL)
    try:
        with vm as q:
            P.demo_desktop(q); d = O.Desk(q, "weather")
            W9.open_app(q, "terminal", settle=3)
            line(q, "ifconfig dhcp", 6); line(q, "mkdir /APPS"); line(q, "echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT)
            line(q, "app install weather", 6); line(q, "mkdir /APPS/weather/DATA"); line(q, "echo http://10.0.2.2:%d > /APPS/weather/DATA/server" % WEATHER)
            line(q, "ls /APPS/weather"); d.shot("folder"); line(q, "app open weather", 6); d.shot("open")
            def steps():
                d.play(["=berlin", "ret", "wait4", ("shot", "places"), ("click", 400, 234), "wait6"])
                im = Image.open(d.shot("berlin")).convert("RGB")
                A.check("the week's bars are there", sum(im.getpixel((900, y))[0] > 200 and im.getpixel((900, y))[2] < 90 for y in range(400, 580)) > 15)
            talk_or(d, steps)
            quiet(q, "weather")
    finally:
        srv.terminate(); lib.shutdown()


def desk():
    img, vm = boot("desk", [], [photo(OUT), os.path.join(ROOT, "tests/office/photo.png")] + films(OUT)[2:])
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "desk")
        def twice(x, y):
            d.move(x, y)
            for b in (True, False, True, False):
                d.btn(b)
        def steps():
            W9.open_app(q, "terminal", settle=3)
            d.play(["=cd /USB", "ret", "ctrl+shift+t", "wait2", "=zip PHOTO.JPG photos.zip", "ret", "wait3", ("shot", "tabs"), ("click", 1240, 16), "wait2"])
            d.play([("click", 345, 768), "wait3", ("click", 250, 227), "wait2", ("shot", "files")])
            twice(500, 300); d.play(["wait2", ("shot", "zip"), ("click", 985, 589), "wait3", ("shot", "extracted")])
            twice(450, 265); d.play(["wait3", ("click", 517, 155), "wait1", ("click", 326, 155), "wait1", ("click", 448, 155), "wait1", ("shot", "crop"), "ret", "wait1", ("click", 1022, 155), "wait3", ("shot", "copy"),
                                     ("click", 1062, 112), "wait2", ("click", 1032, 80), "wait1"])
            W9.open_app(q, "clock", settle=3)
            t = time.time() + 100                             # QEMU's clock is UTC
            d.play([("click", 616, 232), "wait1", ("click", 927, 289), "wait1", "=" + time.strftime("%H%M", time.gmtime(t)), "wait1", "tab", "=School", "ret", "wait1", ("shot", "alarm"), ("click", 1096, 144), "wait1"])
            time.sleep(max(0, t // 60 * 60 - time.time()) + 6)
            im = Image.open(d.shot("ringing")).convert("RGB")
            A.check("the alarm rings with Clock closed", max(im.getpixel((690, 222))) > 200 and im.getpixel((690, 222))[2] < 110, im.getpixel((690, 222)))
            d.play([("click", 720, 222), "wait2"])
            A.check("Stop stops it", Image.open(d.shot("stopped")).convert("RGB").getpixel((690, 222)) != im.getpixel((690, 222)))
        done = talk_or(d, steps)
        quiet(q, "desktop"); time.sleep(3)
    if done:
        import zipfile
        same = open(os.path.join(OUT, "PHOTO.JPG"), "rb").read(); os.remove(os.path.join(OUT, "PHOTO.JPG"))
        fetch(img, "photos.zip", "PHOTO (edited).jpg", "photos/PHOTO.JPG")
        A.check("and the extracted photo is the same", open(os.path.join(OUT, "PHOTO.JPG"), "rb").read() == same)
        A.check("the zip holds the photo", zipfile.ZipFile(os.path.join(OUT, "photos.zip")).read("PHOTO.JPG") == same)
        e = Image.open(os.path.join(OUT, "PHOTO (edited).jpg"))
        A.check("the edited copy is turned and cut", e.size == (320, 480) and e.getpixel((160, 40))[0] > 200, e.size)


ALL = {"slides": slides, "video": video, "weather": weather, "desk": desk}


def main():
    os.makedirs(OUT, exist_ok=True); os.makedirs(SHOTS, exist_ok=True)
    for i in opt("only", ",".join(ALL)).split(","):
        ALL[i]()
    print("%d/%d passed; files and pictures in %s" % (sum(A.results), len(A.results), SHOTS))
    sys.exit(0 if all(A.results) else 1)


if __name__ == "__main__":
    main()
