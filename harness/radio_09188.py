#!/usr/bin/env python3
"""radio_09188.py -- 0.9.18.9: internet radio, and music that does not stutter.

A small radio station runs on the host (QEMU's user network reaches it
at 10.0.2.2): an MP3 of a 1 kHz tone, sent at about real time, three
ways --

    /icy       "ICY 200 OK" (SHOUTcast 1) with ICY metadata every 8000
               bytes, the title changing as it goes
    /chunked   HTTP/1.1 with chunked transfer encoding, no metadata
    /redir     a 302 to /icy, as station directories hand out

What HavenDOS played is checked by listening to QEMU's intel-hda output
(-audiodev wav), as sound_0917.py does.

  1. `radio url .../icy` connects and the tone is heard, without a gap
  2. `radio` shows the song title the station sent
  3. while it plays, `cp` of an 8 MB file on the USB stick -- the main
     path busy for seconds, the stutter Kyan heard -- and still no gap
  4. `radio stop` stops it
  5. /chunked plays; /redir is followed
  6. Music > Radio opens (a picture with SHOTS); with no internet to the
     station list it says why instead of hanging

Needs ffmpeg, mtools, numpy. Run:  python3 harness/radio_09188.py [iso]
"""
import os
import socket
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
import px_mouse as PM                                   # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402
from usb_storage import make_stick                      # noqa: E402
from sound_0917 import Capture, heard                   # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
WORK = "/tmp/hd_radio09188"
CAP = os.path.join(WORK, "capture.wav")
PORT = 18088
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-1500:].replace("\n", "\n          "))
    return ok


def run(*a):
    subprocess.run(list(a), check=True, capture_output=True)


# ── the station ──────────────────────────────────────────────────────
MP3 = b""
TITLES = ["Test Artist - Song One", "Other Band - Second Song"]


def serve(conn):
    try:
        req = b""
        while b"\r\n\r\n" not in req:
            d = conn.recv(4096)
            if not d:
                return
            req += d
        line = req.split(b"\r\n")[0].decode()
        path = line.split(" ")[1]
        meta = b"icy-metadata: 1" in req.lower()
        if path.startswith("/redir"):
            conn.sendall(b"HTTP/1.1 302 Found\r\nLocation: /icy\r\nContent-Length: 0\r\n\r\n")
            return
        chunked = path.startswith("/chunked")
        if chunked:
            conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\nTransfer-Encoding: chunked\r\n\r\n")
            meta = False
        else:
            h = b"ICY 200 OK\r\nicy-name: Test FM\r\ncontent-type: audio/mpeg\r\nicy-br: 128\r\n"
            if meta:
                h += b"icy-metaint: 8000\r\n"
            conn.sendall(h + b"\r\n")
        pos, since_meta, sent, t0, n_meta = 0, 0, 0, time.time(), 0
        while True:
            # about 1.15x real time (16000 bytes a second at 128 kb/s)
            ahead = sent - (time.time() - t0) * 16000 * 1.15 - 48000
            if ahead > 0:
                time.sleep(min(0.2, ahead / 16000.0))
                continue
            k = 2000
            piece = MP3[pos:pos + k]
            if len(piece) < k:
                piece += MP3[:k - len(piece)]
            pos = (pos + k) % len(MP3)
            out = b""
            if meta:
                while piece:
                    take = min(len(piece), 8000 - since_meta)
                    out += piece[:take]
                    piece = piece[take:]
                    since_meta += take
                    if since_meta == 8000:
                        since_meta = 0
                        title = TITLES[(n_meta // 40) % len(TITLES)]
                        n_meta += 1
                        m = ("StreamTitle='%s';" % title).encode()
                        m += b"\0" * ((16 - len(m) % 16) % 16)
                        out += bytes([len(m) // 16]) + m
            else:
                out = piece
            if chunked:
                out = b"%x\r\n" % len(out) + out + b"\r\n"
            conn.sendall(out)
            sent += k
    except (BrokenPipeError, ConnectionResetError, OSError):
        pass
    finally:
        conn.close()


def station():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", PORT))
    s.listen(8)

    def loop():
        while True:
            c, _ = s.accept()
            threading.Thread(target=serve, args=(c,), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()


def fixtures():
    global MP3
    os.makedirs(WORK, exist_ok=True)
    ff = ["ffmpeg", "-loglevel", "error", "-y"]
    run(*ff, "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=44100:duration=30",
        "-ac", "2", "-b:a", "128k", "-id3v2_version", "0", WORK + "/station.mp3")
    MP3 = open(WORK + "/station.mp3", "rb").read()
    stick = make_stick(os.path.join(WORK, "stick.img"), mb=64, fat=32)
    part = os.path.join(WORK, "part.img")
    run("dd", "if=" + stick, "of=" + part, "bs=512", "skip=2048", "status=none")
    with open(WORK + "/big.bin", "wb") as f:
        f.write(os.urandom(8 * 1024 * 1024))
    run("mcopy", "-i", part, WORK + "/big.bin", "::BIG.BIN")
    run("dd", "if=" + part, "of=" + stick, "bs=512", "seek=2048", "conv=notrunc", "status=none")
    return stick


def gaps_in(segs, rms=300):
    k = heard(segs, 1000, 25)
    if not k:
        return None, []
    first, last = k[0][0], k[-1][0]
    return k, [s for s in segs if first + 0.2 < s[0] < last - 0.2 and (s[1] < rms or abs(s[2] - 1000) > 25)]


def main():
    print("0.9.18.9: internet radio, and no gap while the main path is busy")
    stick = fixtures()
    station()
    if os.path.exists(CAP):
        os.unlink(CAP)
    cap = Capture(CAP)
    Q.kill_stale()
    extra = ["-audiodev", "wav,id=snd0,path=" + CAP, "-device", "intel-hda",
             "-device", "hda-duplex,audiodev=snd0", "-nic", "user,model=e1000"]
    with Q.Qemu(iso=ISO, mem=512, usbstick=stick, extra=extra) as q:
        boot_to_shell(q)
        q.line("ifconfig dhcp"); time.sleep(8)
        q.line("cls"); time.sleep(1)

        # 1. an ICY station
        t0 = cap.seconds()
        q.line("radio url http://10.0.2.2:%d/icy" % PORT); time.sleep(12)
        s = q.screen()
        check("`radio url` connects to an ICY station", "Connected" in s, s)
        segs = cap.segments(t0, cap.seconds())
        k, g = gaps_in(segs)
        check("... and its 1 kHz is heard", k and len(k) >= 60, "%s segments, capture %.1f s\n%s" % (len(k or []), cap.seconds(), s))
        check("... without a gap", k and not g, g[:8])

        if os.environ.get("DIAG"):
            for _ in range(3):
                q.line("cls"); time.sleep(1); q.line("sound"); time.sleep(3); print(q.screen())
            q.line("cls"); time.sleep(1); q.line("ls /USB"); time.sleep(2); print(q.screen())
        # 2. the title from the metadata
        q.line("cls"); time.sleep(1)
        q.line("radio"); time.sleep(2)
        s = q.screen()
        check("`radio` shows the song the station sent", "Test Artist - Song One" in s or "Other Band - Second Song" in s, s)
        check("... and that it is live MP3", "Live radio, MP3" in s, s)

        # 3. busy: an 8 MB copy on the stick while it plays
        q.line("cls"); time.sleep(1)
        q.line("sound"); time.sleep(2)
        import re
        m = re.search(r"(\d+) underruns", q.screen())
        under0 = int(m.group(1)) if m else -1
        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("cp /USB/BIG.BIN /USB/BIG2.BIN"); time.sleep(1)
        q.wait_for("admin@havendos", 120)
        time.sleep(4)
        t1 = cap.seconds()
        segs = cap.segments(t0, t1)
        k, g = gaps_in(segs)
        check("an 8 MB copy on the USB stick took %.1f s of play" % (t1 - t0), t1 - t0 > 4, "")
        check("... and the radio played through it without a gap", k and not g,
              "%s\n%s" % (g[:8], q.screen()))
        q.line("cls"); time.sleep(1)
        q.line("sound"); time.sleep(2)
        s = q.screen()
        m = re.search(r"(\d+) underruns", s)
        check("... fed by the timer (`sound` says so), no underrun during the copy",
              "the timer fed the card" in s and m and int(m.group(1)) == under0, "before: %d\n%s" % (under0, s))
        m = re.search(r"(\d+) decodes during", s)
        check("... and the music decoded during the copy itself", m and int(m.group(1)) > 10, s)

        # 4. stop
        q.line("radio stop"); time.sleep(2)
        t0 = cap.seconds(); time.sleep(3)
        segs = cap.segments(t0, cap.seconds())
        check("`radio stop` stops it", not heard(segs, 1000, 25), segs[:5])

        # 5. chunked, and a redirect
        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("radio url http://10.0.2.2:%d/chunked" % PORT); time.sleep(10)
        segs = cap.segments(t0, cap.seconds())
        k, g = gaps_in(segs)
        check("a chunked stream plays", k and len(k) >= 40 and not g, "%s %s\n%s" % (len(k or []), g[:6], q.screen()))
        q.line("radio stop"); time.sleep(2)
        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        q.line("radio url http://10.0.2.2:%d/redir" % PORT); time.sleep(10)
        segs = cap.segments(t0, cap.seconds())
        k, g = gaps_in(segs)
        check("a redirect is followed and plays", k and len(k) >= 40, "%s\n%s" % (len(k or []), q.screen()))
        q.line("radio stop"); time.sleep(2)

        # 6. Music > Radio
        q.line("cls"); time.sleep(1)
        q.line("radio metal")
        q.wait_for("no internet", 40)
        s = q.screen()
        check("`radio metal` without the internet says why, not hangs", "no internet" in s, s)
        # Music > Radio
        import windows_099 as W9
        q.line("cls"); time.sleep(1)
        q.line("radio url http://10.0.2.2:%d/icy" % PORT); time.sleep(6)
        COLS, ROWS = 128, 50
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        W9.COLS, W9.ROWS = COLS, ROWS
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)
        W9.open_app(q, "music", settle=5.0)
        if os.environ.get("SHOTS"):
            PM.shot(q).save(os.path.join(os.environ["SHOTS"], "radio-music-lib.png"))
        q.key("tab"); time.sleep(2)
        if os.environ.get("SHOTS"):
            PM.shot(q).save(os.path.join(os.environ["SHOTS"], "radio-music-tab.png"))
        q.key("ret"); time.sleep(1)    # nothing selected in an empty list: no crash
        q.key("esc"); time.sleep(2)
        t0 = cap.seconds(); time.sleep(3)
        check("Music > Radio opens and closes; the radio plays on",
              len(heard(cap.segments(t0, cap.seconds()), 1000, 25)) >= 20, "")
        if os.environ.get("SHOTS"):
            PM.shot(q).save(os.path.join(os.environ["SHOTS"], "radio-shell.png"))

    print("\n%d/%d passed" % (sum(results), len(results)))
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
