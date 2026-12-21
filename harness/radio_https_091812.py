#!/usr/bin/env python3
"""radio_https_091812.py -- v0.9.18.12: an https:// station does not freeze the desktop.

On Kyan's HP, Sky Radio Christmas (an https:// stream) hung on
"Connecting..." and nothing responded. The radio's kpoll client read the
stream with tlsb_pending() + tlsb_recv(): "pending" as soon as one byte
of a TLS record was in, and then a wait for the whole record -- up to
16 KB, a second of a 128 kb/s station -- on every read.

The station here is TLS (a certificate for 10.0.2.2 from the test
authority of harness/https_0912.py) and sends at real time in 16 KB
records, one a second, after a 3-second burst:
  1. `radio url https://10.0.2.2:18443/icy` connects and the 1 kHz is heard
  2. the shell answers within a second while it plays, ten times over
  3. `radio stop` returns: tlsb_close() waited for the station's
     close_notify, reading what came first, and a station never stops
  4. headers that never end (no blank line) give up instead of hanging
  5. a station that takes the connection and never answers is given
     up on within the 20 s limit, https and http

The ISO under test must trust the test authority:
  python3 harness/https_0912.py --make-certs
  python3 tools/make_ca_roots.py --extra /tmp/hd_https/ca.pem && make
(and put the real roots back after: python3 tools/make_ca_roots.py && make).
"""
import os
import socket
import ssl
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402
from sound_0917 import Capture, heard                   # noqa: E402
import radio_09188 as R                                 # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
WORK = "/tmp/hd_radio_https"
CAP = os.path.join(WORK, "capture.wav")
PORT = 18443
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-1500:].replace("\n", "\n          "))
    return ok


def serve(conn):
    try:
        req = b""
        while b"\r\n\r\n" not in req:
            d = conn.recv(4096)
            if not d:
                return
            req += d
        path = req.split(b"\r\n")[0].decode().split(" ")[1]
        if path.startswith("/endless"):
            # a status line, then header-ish lines forever, never a blank one
            conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\n")
            for i in range(100000):
                conn.sendall(b"X-Filler-%d: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n" % i)
                time.sleep(0.01)
            return
        conn.sendall(b"ICY 200 OK\r\nicy-name: Test FM TLS\r\ncontent-type: audio/mpeg\r\nicy-br: 128\r\n\r\n")
        mp3 = R.MP3
        pos = 0

        def piece(n):
            nonlocal pos
            out = mp3[pos:pos + n]
            if len(out) < n:
                out += mp3[:n - len(out)]
            pos = (pos + n) % len(mp3)
            return out
        conn.sendall(piece(48000))                       # a 3-second burst
        t0 = time.time()
        sent = 0
        while True:
            ahead = sent - (time.time() - t0) * 16000
            if ahead > 0:
                time.sleep(ahead / 16000.0)
                continue
            conn.sendall(piece(16000))                   # one big record a second
            sent += 16000
    except (BrokenPipeError, ConnectionResetError, OSError, ssl.SSLError):
        pass
    finally:
        try:
            conn.close()
        except OSError:
            pass


def station():
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain("/tmp/hd_https/good.pem", "/tmp/hd_https/good.key")
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", PORT))
    s.listen(8)

    def loop():
        while True:
            c, _ = s.accept()
            try:
                c = ctx.wrap_socket(c, server_side=True)
            except (ssl.SSLError, OSError):
                c.close()
                continue
            threading.Thread(target=serve, args=(c,), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()


def silent():
    """port 18444: takes the connection and never says a word"""
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", 18444))
    s.listen(8)
    held = []

    def loop():
        while True:
            c, _ = s.accept()
            held.append(c)
    threading.Thread(target=loop, daemon=True).start()


_done = [0]


def back_at_prompt(q, t0, limit=150):
    """seconds until the shell runs the NEXT command: `echo DONEn`, typed
    at once, is only answered once the one before it has finished"""
    _done[0] += 1
    tag = "DONE%d" % _done[0]
    q.line("echo " + tag)
    while time.time() - t0 < limit:
        if any(l.strip() == tag for l in q.screen().splitlines()):
            return time.time() - t0
        time.sleep(0.5)
    return 999.0


def answer_time(q, tag):
    """seconds from typing `echo <tag>` until its output is on the screen"""
    t0 = time.time()
    q.line("echo " + tag)
    while time.time() - t0 < 20:
        lines = q.screen().splitlines()
        if any(l.strip() == tag for l in lines):
            return time.time() - t0
        time.sleep(0.1)
    return 99.0


def main():
    print("0.9.18.12: an https:// station plays and the desktop keeps answering")
    os.makedirs(WORK, exist_ok=True)
    R.WORK = WORK
    stick = R.fixtures()
    station()
    silent()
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
        base = [answer_time(q, "BASE%d" % i) for i in range(3)]
        print("          the shell answers in %s s with nothing playing" % ", ".join("%.1f" % b for b in base))

        # 1. connect and hear it
        q.line("cls"); time.sleep(1)
        t0 = cap.seconds()
        tc = time.time()
        q.line("radio url https://10.0.2.2:%d/icy" % PORT)
        q.wait_for("Connected", 60)
        print("          connected in %.1f s" % (time.time() - tc))
        time.sleep(10)
        s = q.screen()
        segs = cap.segments(t0, cap.seconds())
        k = heard(segs, 1000, 25)
        check("`radio url https://...` connects", "Connected" in s, s)
        check("... and its 1 kHz is heard", k and len(k) >= 50, "%d segments\n%s" % (len(k or []), s))

        # 2. the shell keeps answering while it plays
        q.line("cls"); time.sleep(1)
        ts = []
        for i in range(10):
            ts.append(answer_time(q, "PING%d" % i))
            if i % 3 == 2:
                q.line("cls"); time.sleep(0.5)
        print("          the shell answers in %s s while it plays" % ", ".join("%.1f" % t for t in ts))
        check("the shell answers within 1.5 s every time while it plays", max(ts) < 1.5 + max(base), ts)
        q.line("cls"); time.sleep(1)
        q.line("radio"); time.sleep(2)
        s = q.screen()
        check("... and the radio still plays after that", "Live radio" in s, s)
        q.line("cls"); time.sleep(1)
        tc = time.time()
        q.line("radio stop")
        took = back_at_prompt(q, tc)
        check("`radio stop` on an https station returns (%.0f s; it froze for good before)" % took, took < 8, q.screen())

        # 3. headers that never end
        q.line("cls"); time.sleep(1)
        tc = time.time()
        q.line("radio url https://10.0.2.2:%d/endless" % PORT)
        took = back_at_prompt(q, tc)
        q.line("radio"); time.sleep(2)
        s = q.screen()
        check("headers that never end: it gives up (%.0f s) instead of hanging" % took, took < 40, s)

        # 4. a station that takes the connection and never answers
        q.line("cls"); time.sleep(1)
        tc = time.time()
        q.line("radio url https://10.0.2.2:18444/x")
        took = back_at_prompt(q, tc)
        s = q.screen()
        print("\n".join("          " + l.strip() for l in s.splitlines() if l.strip()))
        check("a station that never answers: given up on in %.0f s (20 s limit)" % took, took < 32, s)
        q.line("cls"); time.sleep(1)
        tc = time.time()
        q.line("radio url http://10.0.2.2:18444/x")
        took = back_at_prompt(q, tc)
        check("... the same over plain http: %.0f s" % took, took < 32, q.screen())

    print("\n%d/%d passed" % (sum(results), len(results)))
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
