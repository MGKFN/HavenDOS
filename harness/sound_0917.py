#!/usr/bin/env python3
"""sound_0917.py -- 0.9.17: sound through Intel HD Audio, MP3 and WAV, the Music app.

QEMU's `intel-hda` with `hda-duplex`, its output written to a WAV file
by `-audiodev wav`, so what HavenDOS PLAYED is checked by listening to
it -- an FFT of the capture -- and not by trusting what it printed.

  1. `sound` finds the controller and the codec, one output pin
  2. `sound test` -- the chime's three notes (659, 784, 1047 Hz) are in
     the capture
  3. `play /USB/TONE1K.MP3` (an MP3 made by ffmpeg, 44.1 kHz stereo,
     with an ID3 tag) -- the title is read from the tag, and 1 kHz is in
     the capture, steady (no gaps), for about its length
  4. `play /USB/TONE500.WAV` (22.05 kHz mono) -- 500 Hz in the capture
  5. `sound volume 30` -- the next tone is quieter than the same at 60
  6. the Music app lists both files; Enter plays the first (a picture,
     SHOTS); Esc closes it and the music goes on
  7. the end of an MP3 moves on to the next song by itself

Needs ffmpeg and mtools. Run:  python3 harness/sound_0917.py [iso]
"""
import os
import subprocess
import sys
import time
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
import px_mouse as PM                                   # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402
from usb_storage import make_stick                      # noqa: E402
import windows_099 as W9                                # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
WORK = "/tmp/hd_snd0917"
CAP = os.path.join(WORK, "capture.wav")
COLS, ROWS = 128, 50
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-1200:].replace("\n", "\n          "))
    return ok


def keep(q, name):
    if os.environ.get("SHOTS"):
        PM.shot(q).save(os.path.join(os.environ["SHOTS"], "snd0917-%s.png" % name))


def run(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def fixtures():
    os.makedirs(WORK, exist_ok=True)
    ff = ["ffmpeg", "-loglevel", "error", "-y"]
    run(*ff, "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=44100:duration=6",
        "-ac", "2", "-b:a", "128k", "-metadata", "title=Test Tone", "-metadata", "artist=HavenDOS",
        WORK + "/tone1k.mp3")
    run(*ff, "-f", "lavfi", "-i", "sine=frequency=1500:sample_rate=48000:duration=3",
        "-ac", "2", "-b:a", "96k", WORK + "/tone15.mp3")
    run(*ff, "-f", "lavfi", "-i", "sine=frequency=500:sample_rate=22050:duration=4",
        "-ac", "1", "-c:a", "pcm_s16le", WORK + "/tone500.wav")
    stick = make_stick(os.path.join(WORK, "stick.img"), mb=64, fat=32)
    part = os.path.join(WORK, "part.img")
    run("dd", "if=" + stick, "of=" + part, "bs=512", "skip=2048", "status=none")
    run("mmd", "-i", part, "::MUSIC")
    run("mcopy", "-i", part, WORK + "/tone1k.mp3", "::MUSIC/TONE1K.MP3")
    run("mcopy", "-i", part, WORK + "/tone15.mp3", "::MUSIC/TONE15.MP3")
    run("mcopy", "-i", part, WORK + "/tone500.wav", "::TONE500.WAV")
    run("dd", "if=" + part, "of=" + stick, "bs=512", "seek=2048", "conv=notrunc", "status=none")
    # a data CD with Joliet names (long, lower case), for /CD in a USB CD drive
    tree = os.path.join(WORK, "cdtree")
    os.makedirs(tree + "/RoadTrip", exist_ok=True)
    run("cp", WORK + "/tone1k.mp3", tree + "/RoadTrip/Summer-Song.mp3")
    run("xorriso", "-as", "mkisofs", "-quiet", "-J", "-V", "MY MUSIC", "-o", WORK + "/cd.iso", tree)
    return stick


class Capture:
    """QEMU's WAV writer, read while it runs (its header sizes stay 0
    until QEMU exits cleanly, which a kill never does)."""
    def __init__(self, path):
        self.path = path

    def rate(self):
        d = open(self.path, "rb").read(44)
        return struct.unpack("<I", d[24:28])[0]

    def seconds(self):
        return (os.path.getsize(self.path) - 44) / 4.0 / self.rate()

    def segments(self, t0, t1, step=0.1):
        """(time, rms, peak Hz) of the left channel from t0 to t1"""
        import numpy as np
        rate = self.rate()
        with open(self.path, "rb") as f:
            f.seek(44 + int(t0 * rate) * 4)
            raw = f.read(int((t1 - t0) * rate) * 4)
        x = np.frombuffer(raw[:len(raw) // 4 * 4], dtype="<i2").reshape(-1, 2)[:, 0].astype(float)
        n = int(rate * step)
        out = []
        for i in range(len(x) // n):
            s = x[i * n:(i + 1) * n]
            r = float(np.sqrt((s ** 2).mean()))
            f = np.abs(np.fft.rfft(s * np.hanning(len(s))))
            out.append((t0 + i * step, r, float(np.argmax(f)) * rate / len(s)))
        return out


def heard(segs, hz, tol=30, rms=50):
    return [s for s in segs if s[1] > rms and abs(s[2] - hz) <= tol]


def shell_text(q):
    import fbtext
    q.shot("/tmp/snd0917.ppm"); time.sleep(0.4)
    t = fbtext.text("/tmp/snd0917.ppm", COLS, ROWS)
    return t if isinstance(t, str) else "\n".join(t)


def usb_headset(stick):
    """A USB Audio Class 1 headset on xHCI (QEMU usb-audio), no HD Audio."""
    cap_path = os.path.join(WORK, "usb.wav")
    if os.path.exists(cap_path):
        os.unlink(cap_path)
    cap = Capture(cap_path)
    Q.kill_stale()
    extra = ["-audiodev", "wav,id=snd1,path=" + cap_path,
             "-device", "qemu-xhci,id=xhci", "-device", "usb-audio,audiodev=snd1,bus=xhci.0"]
    with Q.Qemu(iso=ISO, mem=512, usbstick=stick, extra=extra) as q:
        boot_to_shell(q)
        q.line("cls"); time.sleep(3)
        q.line("sound"); time.sleep(2)
        s = q.screen()
        check("a USB headset is found and played through", "* 0: USB headset" in s, s)
        if os.environ.get("ONLY_USB"):
            q.line("cls"); time.sleep(1)
            q.line("dmesg | grep usb"); time.sleep(2)
            print(q.screen())
        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("play /USB/MUSIC/TONE1K.MP3"); time.sleep(9)
        segs = cap.segments(t0, cap.seconds())
        k = heard(segs, 1000, 20)
        if not 52 <= len(k) <= 64:
            q.line("sound"); time.sleep(2)
        check("... an MP3 comes out of it for about six seconds", 52 <= len(k) <= 64,
              "%d segments at 1 kHz, capture %.1f s\n%s" % (len(k), cap.seconds(), q.screen()))
        if k:
            first, last = k[0][0], k[-1][0]
            gaps = [s_ for s_ in segs if first + 0.2 < s_[0] < last - 0.2 and s_[1] < 300]
            check("... with no gaps in it", not gaps, gaps[:6])
        if os.environ.get("ONLY_USB"):
            q.line("cls"); time.sleep(1)
            q.line("sound"); time.sleep(2)
            print(q.screen())


def main():
    try:
        import numpy  # noqa: F401
    except ImportError:
        sys.exit("needs numpy")
    print("0.9.17: HD Audio, MP3 and WAV, the Music app (QEMU intel-hda, output captured)")
    stick = fixtures()
    if os.environ.get("ONLY_USB"):
        usb_headset(stick)
        print("\n%d/%d passed" % (sum(results), len(results)))
        return 0 if all(results) else 1
    if os.path.exists(CAP):
        os.unlink(CAP)
    cap = Capture(CAP)
    Q.kill_stale()
    extra = ["-audiodev", "wav,id=snd0,path=" + CAP, "-device", "intel-hda",
             "-device", "hda-duplex,audiodev=snd0",
             "-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
             "-drive", "if=none,id=cd,media=cdrom,file=" + WORK + "/cd.iso",
             "-device", "usb-storage,drive=cd,bus=xhci.0"]
    with Q.Qemu(iso=ISO, mem=512, usbstick=stick, extra=extra) as q:
        boot_to_shell(q)

        q.line("cls"); time.sleep(1)
        q.line("sound"); time.sleep(2)
        s = q.screen()
        check("`sound` finds the HD Audio controller and its codec",
              "HD Audio 8086:2668" in s and "Codec 0: 1AF40022".lower() in s.lower(), s)
        check("... and plays through it", "* 0: Speakers" in s, s)

        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("sound test"); time.sleep(3.5)
        segs = cap.segments(t0, cap.seconds())
        notes = [hz for hz in (659, 784, 1047) if heard(segs, hz, 25)]
        check("`sound test`: the chime's three notes are in the capture", len(notes) == 3,
              "heard %s; loud segments %s" % (notes, [s_ for s_ in segs if s_[1] > 50][:12]))

        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("play /USB/MUSIC/TONE1K.MP3"); time.sleep(8)
        s = q.screen()
        check("`play` an MP3: the title comes from its ID3 tag", "Playing Test Tone by HavenDOS" in s, s)
        check("... its length and format are read", "0:06" in s and "MP3 128 kb/s, 44.1 kHz" in s, s)
        segs = cap.segments(t0, cap.seconds())
        k = heard(segs, 1000, 20)
        check("... 1 kHz is in the capture for about six seconds", 52 <= len(k) <= 64,
              "%d segments at 1 kHz" % len(k))
        if k:
            first, last = k[0][0], k[-1][0]
            gaps = [s_ for s_ in segs if first + 0.2 < s_[0] < last - 0.2 and s_[1] < 300]
            check("... with no gaps in it", not gaps, gaps[:6])
            lvl60 = sorted(s_[1] for s_ in k)[len(k) // 2]

        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("play /USB/TONE500.WAV"); time.sleep(6)
        s = q.screen()
        check("`play` a WAV (22 kHz mono)", "WAV 16-bit, 22050 Hz, mono" in s, s)
        segs = cap.segments(t0, cap.seconds())
        check("... 500 Hz is in the capture", len(heard(segs, 500, 20)) >= 30,
              "%d segments" % len(heard(segs, 500, 20)))

        # /CD: a Joliet data disc in a USB CD drive
        q.line("cls"); time.sleep(1)
        q.line("ls /CD"); time.sleep(4)
        s = q.screen()
        check("/CD lists a data CD in a USB CD drive", "RoadTrip" in s, s)
        q.line("cls"); time.sleep(1)
        q.line("ls /CD/RoadTrip"); time.sleep(2)
        s = q.screen()
        check("... with its Joliet long name", "Summer-Song.mp3" in s, s)
        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("play /CD/RoadTrip/Summer-Song.mp3"); time.sleep(8)
        s = q.screen()
        segs = cap.segments(t0, cap.seconds())
        check("`play` an MP3 from the CD", "Playing Test Tone" in s and len(heard(segs, 1000, 20)) >= 45,
              s + "\n%d segments at 1 kHz" % len(heard(segs, 1000, 20)))
        keep(q, "cd")

        q.line("cls"); time.sleep(1)
        q.line("sound volume 30"); time.sleep(1)
        t0 = cap.seconds()
        q.line("play /USB/MUSIC/TONE1K.MP3"); time.sleep(8)
        segs = cap.segments(t0, cap.seconds())
        k = heard(segs, 1000, 20)
        if k and 'lvl60' in dir():
            lvl30 = sorted(s_[1] for s_ in k)[len(k) // 2]
            check("`sound volume 30` plays at a quarter of the level of 60 (the curve is v^2)",
                  0.18 < lvl30 / lvl60 < 0.32, "60: %.0f, 30: %.0f" % (lvl60, lvl30))
        else:
            check("`sound volume 30` plays", False, "no 1 kHz heard")
        q.line("play stop"); time.sleep(1)
        q.line("sound volume 60"); time.sleep(1)

        # the volume keys (PS/2 E0 30 / E0 2E / E0 20 -- QEMU's volumeup etc.)
        q.line("cls"); time.sleep(1)
        q.key("volumeup"); time.sleep(0.8)
        q.key("volumeup"); time.sleep(0.8)
        q.key("volumedown"); time.sleep(0.8)
        q.key("audiomute"); time.sleep(0.8)
        s = q.screen()
        check("the volume keys: up, up, down, mute -- the last one says so", "Sound muted" in s, s)
        q.key("audiomute"); time.sleep(0.8)
        q.line("cls"); time.sleep(1)
        q.line("sound"); time.sleep(2)
        s = q.screen()
        check("... and it is 65%, not muted, after mute again", "Volume 65%, system" in s, s)
        q.line("sound volume 60"); time.sleep(1)

        # the desktop and the Music app
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        W9.COLS, W9.ROWS = COLS, ROWS
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)
        t0 = cap.seconds()
        W9.open_app(q, "music", settle=5.0)
        f = W9.frame(PM.shot(q))
        check("Music opens as a window", f is not None, f)
        keep(q, "library")
        q.key("ret"); time.sleep(4.0)
        keep(q, "playing")
        segs = cap.segments(t0, cap.seconds())
        playing = heard(segs, 1500, 30) or heard(segs, 1000, 20) or heard(segs, 500, 20)
        check("Enter in Music plays the song selected", bool(playing),
              [s_ for s_ in segs if s_[1] > 50][:10])
        q.key("esc"); time.sleep(2.0)
        t1 = cap.seconds()
        time.sleep(3.0)
        segs = cap.segments(t1, cap.seconds())
        check("closing Music does not stop the music", len([s_ for s_ in segs if s_[1] > 200]) >= 10,
              segs[:10])
        # the queue: TONE15 is 3 s; the library order is MUSIC/TONE15, MUSIC/TONE1K, TONE500
        # or similar -- whatever came first, more than one song must follow on its own
        time.sleep(12)
        segs = cap.segments(t0, cap.seconds())
        kinds = [hz for hz in (500, 1000, 1500) if len(heard(segs, hz, 30)) >= 10]
        check("the queue moves on to the next song by itself", len(kinds) >= 2, kinds)

        W9.open_app(q, "terminal", settle=4.0)
        q.line("settings sound"); time.sleep(2.5)
        keep(q, "settings")
        q.key("esc"); time.sleep(1.0); q.key("esc"); time.sleep(1.0)

    usb_headset(stick)

    ok = sum(results)
    print("\n%d/%d passed" % (ok, len(results)))
    return 0 if ok == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
