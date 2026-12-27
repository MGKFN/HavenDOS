#!/usr/bin/env python3
"""apps_0920.py -- v0.9.20: every app in apps/, installed and opened.

A signed test catalogue is served to QEMU as in applib_0919.py (the ISO
must trust the test key: see there). Each app is installed with the `app`
command, checked in APPS/<id>, opened on the desktop, and played with for
a moment by the keys and clicks of STEPS; a picture is kept of each. An
app fails if it did not install, did not start, or stopped with an error
(the log says "<id> stopped" for Python, "guard" for a crash).

  python3 harness/apps_0920.py [havendos.iso] [--only=id,id] [--port=N]

Several can run side by side with different --port and --only.
SHOTS=<dir> keeps the pictures. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import applib_0919 as A


def opt(name, default=""):
    return next((a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--%s=" % name)), default)


A.ONLY = ()
A.PORT = int(opt("port", "18095"))
A.WORK = "/tmp/hd_apps_%d" % A.PORT
COLS, ROWS = A.COLS, A.ROWS

# what to press once the app is open; every app also gets a look first
STEPS = {
    "solitair": ["spc", "spc", "h"], "sudoku": ["ret", "right", "5"], "four": ["ret", "3", "ret"],
    "lights": ["ret", "right", "ret"], "hangman": ["e", "a", "t"], "comets": ["ret", "left", "spc", "up"],
    "quiz": ["ret", "1", "ret"], "hacker": ["a", "b", "c", "d", "e"], "fortune": ["spc"], "asciiart": ["h", "i"],
    "chess": ["up", "ret", "up", "up", "ret", "wait4", "shot", "right", "right", "ret", "shotb"],
    # the graphics settings (0.9.21.2): the panel, another level, and the game again; then one benchmark
    "tour3d": ["wait2", "g", "wait1", "shot", "left", "left", "wait1", "shotb", "esc", "wait2", "shotc", "b", "wait35", "shotd"],
    "castle3d": ["wait4", "g", "wait1", "shot", "right", "right", "wait1", "shotb", "esc", "wait3", "shotc", "b", "wait25", "shotd"],
    "cube": ["wait15", "esc", "wait2", "down", "ret", "wait1", "down", "down", "down", "ret", "wait2", "down", "down", "down",
             "down", "down", "down", "down", "wait1", "shot", "ret", "wait4", "shotb"],
    "dice": ["spc"], "pinball": ["hold2:down", "shot", "wait1", "left", "shotb", "right", "left"], "doom": ["g", "wait1", "right", "wait1", "shotp", "esc", "wait1", "esc", "ret", "ret", "ret", "ret", "wait3", "shot", "hold2:up", "hold1:ctrl", "shotb", "f11", "wait2"],
}


def klog(q):
    """The kernel's log, read out of the guest's memory: the lines are
    {ms, level, text}, and g_lines is where the ELF says."""
    import re
    import subprocess
    elf = os.path.join(ROOT, "build64/havendos64.elf" if "x86_64" in os.environ.get("HAVENDOS_QEMU", "") else "havendos.elf")
    at, size = max((int(b, 16), int(a, 16)) for a, b in re.findall(
        r"^([0-9a-f]+) ([0-9a-f]+) . g_lines$", subprocess.check_output(["nm", "-S", elf], text=True), re.M))[::-1]
    f = "/tmp/hd_klog_%d.bin" % A.PORT
    q.cmd_qmp("pmemsave", val=at, size=size, filename=f)
    return "\n".join(t.decode() for t in re.findall(rb"[\x20-\x7e]{6,}", open(f, "rb").read()))


def demo_desktop(q):
    """GRUB's first entry with " demo" added: the guest's desktop, with no
    setup and no sign-in."""
    time.sleep(6)
    q.key("e"); time.sleep(1.0)
    q.key("down"); time.sleep(0.2); q.key("down"); time.sleep(0.2)
    q.key("end"); time.sleep(0.2)
    q.type(" demo", settle=0.12); time.sleep(0.4)
    q.key("f10"); time.sleep(14)


def main():
    import qemu as Q
    import windows_099 as W9
    os.makedirs(A.WORK, exist_ok=True)
    www = os.path.join(A.WORK, "www")
    A.build(www, A.TEST_SEED, extra_app=False)
    srv = A.serve(www)
    shots = os.environ.get("SHOTS")
    ids = [i for i in opt("only").split(",") if i] or \
        sorted(d for d in os.listdir(os.path.join(ROOT, "apps")) if os.path.isdir(os.path.join(ROOT, "apps", d)))
    if len(sys.argv) < 2 or "--port" not in " ".join(sys.argv):
        Q.kill_stale()

    def keep(q, name):
        if shots:                       # a file of our own: others run beside us
            from PIL import Image
            f = "/tmp/hd_apps_%d.ppm" % A.PORT
            q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
            Image.open(f).convert("RGB").save(os.path.join(shots, "app-%s.png" % name))

    # --wav=FILE: a sound card, and what it plays into FILE
    sound = ["-audiodev", "wav,id=snd,path=" + opt("wav"), "-device", "intel-hda",
             "-device", "hda-duplex,audiodev=snd"] if opt("wav") else []
    W9.COLS, W9.ROWS = COLS, ROWS
    with Q.Qemu(iso=A.ISO, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
                                           "-nic", "user,model=e1000"] + sound) as q:
        demo_desktop(q)
        W9.open_app(q, "terminal", settle=3.0)
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(1)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(1)
        q.line("cls"); q.line("app list"); time.sleep(4)
        keep(q, "terminal")
        A.check("the catalogue is read and its signature is good", "signature good" in klog(q), klog(q)[-600:])
        for i in ids:
            q.line("app install " + i)
            for _ in range(20):
                time.sleep(1)
                if "installed %s " % i in klog(q):
                    break
            A.check("%s installs" % i, "installed %s " % i in klog(q), klog(q)[-600:])
        for i in ids:
            W9.open_app(q, "terminal", settle=2.0)
            q.line("cls"); q.line("app open " + i); time.sleep(4.0)
            keep(q, i)
            for k in (opt("steps").split("+") if opt("steps") else STEPS.get(i, [])):
                if k.startswith("wait"):
                    time.sleep(int(k[4:]))
                elif k.startswith("shot"):
                    keep(q, i + "-1" + k[4:])
                elif k.startswith("hold"):          # hold2:up -- a key kept down for 2 seconds
                    secs, name = k[4:].split(":")
                    for down in (True, False):
                        q.cmd_qmp("input-send-event", events=[{"type": "key", "data": {
                            "down": down, "key": {"type": "qcode", "data": name}}}])
                        time.sleep(int(secs) if down else 0.2)
                else:
                    q.key(k); time.sleep(0.4)
            time.sleep(1.0); keep(q, i + "-2")
            log = klog(q); open("/tmp/klog_%s.txt" % i, "w").write(log)
            A.check("%s runs" % i, ("applib: run %s " % i) in log and ("%s stopped" % i) not in log
                    and "not loaded" not in log and "faulted" not in log, log[-600:])
            q.key("alt", "f4"); time.sleep(1.5)
        srv.shutdown()
    print("%d/%d passed" % (sum(A.results), len(A.results)))
    sys.exit(0 if all(A.results) else 1)


if __name__ == "__main__":
    main()
