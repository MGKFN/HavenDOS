#!/usr/bin/env python3
"""round_09213.py -- the app round of 0.9.21.3: Music, Event Log, User Guide, Alt+F4,
and Settings pages that are longer than their window.

  python3 harness/round_09213.py [havendos.iso] [--ring=3] [--only=music,events,guide,close,long] [--port=N]

A USB stick with a few songs, and two favourite stations that are copied
into the user's folder. SHOTS=<dir> takes pictures: look at them. Run it in
the tree the ISO was built in. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
Needs ffmpeg and mtools. The sorting and finding itself: tests/test_music.c;
the favourites file: tests/test_radio.c."""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import games_rounds as G
import qemu as Q
from mouse_apps import ev
from usb_storage import make_stick

T, P, W9, check = G.T, G.P, G.W9, G.check
RING = P.opt("ring", "0")
ANIMATIONS_Y = 527
WORK = "/tmp/hd_round_%d" % T.A.PORT


def stick():
    os.makedirs(WORK, exist_ok=True)
    img, song, fav = (os.path.join(WORK, n) for n in ("stick.img", "song.mp3", "RADIO.TXT"))
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "sine=440:d=60", "-b:a", "64k", song], check=True)
    with open(fav, "w") as f:
        f.write("Haven Test FM\thttp://10.0.2.2:9/a\t128\tNL  128 kb/s  test\nSecond Station\thttp://10.0.2.2:9/b\t64\tDE  64 kb/s  talk\n")
    make_stick(img, mb=64, fat=32)
    part = img + "@@1M"
    subprocess.run(["mmd", "-i", part, "::ALBUM"], check=True)
    for n in ("ALBUM/10 - Ten.mp3", "ALBUM/2 - Two.mp3", "ALBUM/1 - One.mp3", "zebra.mp3", "Banana.mp3", "apple.mp3"):
        subprocess.run(["mcopy", "-i", part, song, "::" + n], check=True)
    subprocess.run(["mcopy", "-i", part, fav, "::RADIO.TXT"], check=True)
    return img


def term(q, g, *lines, shot=None):
    W9.open_app(q, "terminal", settle=2.5)
    for l in lines:
        q.line(l); time.sleep(0.8)
    if shot:
        g.shot(shot)
    q.line("exit"); time.sleep(1.2)


def music(q, g):
    term(q, g, "cp /USB/RADIO.TXT ~/RADIO.TXT", "cat ~/RADIO.TXT", shot="fav-file")
    W9.open_app(q, "music", settle=4); g.shot("music")
    q.key("ctrl", "f"); time.sleep(0.4); q.type("album t", settle=0.1); time.sleep(0.5); g.shot("music-find")
    g.keys("down", "ret", wait=0.8); g.shot("music-found")             # Ten, the second of two
    g.keys("esc", wait=0.6); g.shot("music-esc")                       # the box empties, the window stays
    g.keys("spc", "tab", wait=0.8); g.shot("radio")                    # paused; the favourites
    d = 33 if RING == "3" else 0                                       # one window later: a step down and right
    g.click(944 + d, 217 + d); time.sleep(1); g.shot("radio-less")             # the first is let go; the button takes it back
    g.keys("esc", wait=1.2)
    W9.open_app(q, "music", settle=2.5); g.shot("music-again"); g.keys("esc", wait=1.2)
    term(q, g, "radio favourites", "cat ~/RADIO.TXT", shot="radio-cmd")


def events(q, g):
    W9.open_app(q, "event log", settle=2.5)
    q.type("usb", settle=0.1); time.sleep(0.4); g.keys("up", "up", wait=0.4); q.key("ctrl", "c"); time.sleep(0.6); g.shot("events-copied")
    g.keys("esc", "esc", wait=0.8)
    W9.open_app(q, "notes", settle=2.5); q.key("ctrl", "v"); time.sleep(0.5); g.keys("ret", wait=0.8); g.shot("events-pasted"); g.keys("esc", wait=1)


def guide(q, g):
    W9.open_app(q, "user guide", settle=2.5); g.shot("guide")
    for i in range(2, 12):
        g.keys("right", wait=0.5); g.shot("guide-%d" % i)
    g.keys("esc", wait=1)


def close(q, g):
    """Alt+F4 in an app that asks nothing, one that is typed in, the Terminal, and with nothing open"""
    for a in ("calculator", "notes", "terminal", "file manager", "settings", "2048"):
        W9.open_app(q, a, settle=2.5); g.shot("close-%s-a" % a.split()[0])
        q.key("alt", "f4"); time.sleep(1.5); g.shot("close-%s-b" % a.split()[0])
    q.key("alt", "f4"); time.sleep(1.5); g.shot("close-desktop")
    # `edit` in the Terminal closes and leaves the Terminal, with its prompt on the first row
    W9.open_app(q, "terminal", settle=2.5); q.line("edit a.txt"); time.sleep(2)
    q.key("alt", "f4"); time.sleep(1.5); g.shot("close-edit"); q.key("alt", "f4"); time.sleep(1.5); g.shot("close-edit-b")
    log = P.klog(q)
    check("Alt+F4 closed them, and nothing was stopped by force", "stopped" not in log, [l for l in log.splitlines() if "stopped" in l][:3])


def wheel(q, down, n):
    for _ in range(n):
        for d in (True, False):
            ev(q, [{"type": "btn", "data": {"down": d, "button": "wheel-down" if down else "wheel-up"}}])
        time.sleep(0.05)


def long(q, g):
    """Settings > Display is longer than its window: the wheel, the keys and the bar scroll it"""
    W9.open_app(q, "animations", settle=3); g.shot("long-a")
    g.mv(700, 500); wheel(q, True, 20); time.sleep(0.6); g.shot("long-wheel")
    g.click(900, ANIMATIONS_Y); time.sleep(0.8); g.shot("long-click")   # one click on the row that came in sight
    q.key("up"); time.sleep(0.4); g.shot("long-up")
    wheel(q, False, 20); time.sleep(0.6); g.shot("long-back")
    for _ in range(9):
        q.key("up"); time.sleep(0.08)
    for _ in range(9):
        q.key("down"); time.sleep(0.08)
    time.sleep(0.4); g.shot("long-keys")
    q.key("alt", "f4"); time.sleep(1)
    term(q, g, "grep animations /.havendos_config", shot="long-kept")
    q.key("alt", "f4"); time.sleep(1)


PARTS = {"music": music, "events": events, "guide": guide, "close": close, "long": long}
IDS = {"music": "music", "events": "events", "guide": "guide"}


def main():
    only = [a for a in P.opt("only", ",".join(PARTS)).split(",") if a]
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    extra = ["-audiodev", "none,id=snd0", "-device", "intel-hda", "-device", "hda-duplex,audiodev=snd0", "-nic", "user,model=e1000"]
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % T.A.PORT, usbstick=stick(), extra=extra) as q:
        P.demo_desktop(q)
        g = G.Guest(q)
        on = [IDS[n] for n in only if n in IDS]
        if RING == "3":
            term(q, g, *["app ring3 %s on" % n for n in on], shot="ring3-on")
        for n in only:
            PARTS[n](q, g)
        log = P.klog(q)
        check("nothing crashed", "guard" not in log)
        check("nothing was refused", "may not" not in log, [l for l in log.splitlines() if "may not" in l][:3])
        if RING == "3":
            check("they ran in ring 3", log.count("ring 3") >= len(on), [l for l in log.splitlines() if "ring 3" in l][:6])
    print("app round: %s" % ("passed" if not T.bad else "%d FAILED" % len(T.bad)))
    sys.exit(bool(T.bad))


if __name__ == "__main__":
    main()
