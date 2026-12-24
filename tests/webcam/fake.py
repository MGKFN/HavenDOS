#!/usr/bin/env python3
"""fake.py -- a webcam that isn't there (v0.9.21).

It speaks the usbredir protocol, so QEMU shows it to the guest as a real
USB 2 device, with everything a laptop's camera has: two functions (the
second is the infrared camera for face login), MJPEG without Huffman
tables, YUY2, seven alternate settings up to 3 x 1024 bytes a packet, and
errors when asked for.

    cam = Webcam(port); cam.start()
    qemu ... -device qemu-xhci,id=xhci -chardev socket,id=cam,host=127.0.0.1,port=PORT
             -device usb-redir,chardev=cam,bus=xhci.0

The picture has a red bar on its left, a blue one on its right and the
word LEFT, so that a mirrored one can be told from a true one."""
import io
import socket
import struct
import sys
import threading
import time

from PIL import Image, ImageDraw, ImageFont

HELLO, CONNECT, DISCONNECT, RESET, IF_INFO, EP_INFO, SET_CONF, GET_CONF, CONF_ST, SET_ALT, GET_ALT, ALT_ST, START_ISO, STOP_ISO, ISO_ST = range(15)
CONTROL, ISO_PACKET, STALL = 100, 102, 4
SIZES = [(1280, 720), (640, 480), (320, 240), (1920, 1080)]
RAW = [(320, 240), (160, 120)]
ALTS = [(1, 128), (1, 512), (1, 1024), (2, 1024), (3, 640), (3, 800), (3, 1024)]
NAME = "HP TrueVision HD Camera"


def picture(w, h, i, n):
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(0, h, 8):
        d.rectangle((0, y, w, y + 7), fill=(60 + 120 * y // h, 120, 200 - 120 * y // h))
    d.rectangle((0, 0, w // 10, h), fill=(220, 30, 30))
    d.rectangle((w - w // 10, 0, w, h), fill=(30, 30, 220))
    x = w // 5 + (w * 3 // 5 - h // 6) * i // n
    d.ellipse((x, h // 2, x + h // 6, h // 2 + h // 6), fill=(255, 230, 60))
    d.text((w // 7, h // 8), "LEFT %02d" % i, fill="white", font=ImageFont.load_default(h // 6))
    return im


def no_tables(j):
    """The JPEG without its Huffman tables, as most webcams send it."""
    o, i = bytearray(j[:2]), 2
    while j[i + 1] != 0xDA:
        n = struct.unpack(">H", j[i + 2:i + 4])[0]
        if j[i + 1] not in (0xC4, 0xE0):
            o += j[i:i + 2 + n]
        i += 2 + n
    return bytes(o + j[i:])


def yuy2(im):
    y, cb, cr = im.convert("YCbCr").split()
    half = (im.width // 2, im.height)
    y = [16 + v * 219 // 255 for v in y.tobytes()]
    u, v = [[16 + (c * 224 // 255) for c in p.resize(half, Image.BOX).tobytes()] for p in (cb, cr)]
    o = bytearray(len(y) * 2)
    o[0::2] = bytes(y); o[1::4] = bytes(u); o[3::4] = bytes(v)
    return bytes(o)


def ep(addr, attr, mps, iv):
    return struct.pack("<BBBBHB", 7, 5, addr, attr, mps, iv)


def iface(n, alt, eps, cls, sub, proto=0):
    return bytes([9, 4, n, alt, eps, cls, sub, proto, 0])


def frame(kind, i, w, h, size, ivs):
    b = bytes([kind, i, 0]) + struct.pack("<HHIIIIB", w, h, w * h * 16, w * h * 480, size, ivs[0], len(ivs))
    b += b"".join(struct.pack("<I", v) for v in ivs)
    return bytes([len(b) + 2, 0x24]) + b


def function(vc, epn, formats, alts, bcd):
    ct = bytes([18, 0x24, 2, 1, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0]) + bytes([9, 0x24, 3, 2, 1, 1, 0, 1, 0])
    head = bytes([13, 0x24, 1]) + struct.pack("<HHI", bcd, 13 + len(ct), 48000000) + bytes([1, vc + 1])
    o = bytes([8, 0x0B, vc, 2, 0x0E, 3, 0, 0]) + iface(vc, 0, 1, 0x0E, 1) + head + ct + ep(0x80 | epn + 1, 3, 16, 6) + bytes([5, 0x25, 3, 16, 0])
    f = b"".join(formats)
    o += iface(vc + 1, 0, 0, 0x0E, 2)
    o += bytes([13, 0x24, 1, 1]) + struct.pack("<H", 13 + len(f)) + bytes([0x80 | epn, 0, 1, 0, 0, 0, 0]) + f
    for i, (m, s) in enumerate(alts):
        o += iface(vc + 1, i + 1, 1, 0x0E, 2) + ep(0x80 | epn, 5, (m - 1) << 11 | s, 1)
    return o


IV = [333333, 666666]
MJPEG = bytes([11, 0x24, 6, 1, len(SIZES), 0, 1, 0, 0, 0, 0]) + b"".join(frame(7, i + 1, w, h, w * h * 2, IV) for i, (w, h) in enumerate(SIZES))
GUID = b"YUY2" + bytes.fromhex("000010008000 00aa00389b71")
YUY = bytes([27, 0x24, 4, 2, len(RAW)]) + GUID + bytes([16, 1, 0, 0, 0, 0]) + b"".join(frame(5, i + 1, w, h, w * h * 2, IV) for i, (w, h) in enumerate(RAW))
INFRA = bytes([27, 0x24, 4, 1, 1]) + GUID + bytes([16, 1, 0, 0, 0, 0]) + frame(5, 1, 340, 340, 340 * 340 * 2, IV)
BODY = function(0, 1, [MJPEG, YUY], ALTS, 0x0100) + function(2, 3, [INFRA], [(1, 1024)], 0x0150)
CONFIG = struct.pack("<BBHBBBBB", 9, 2, 9 + len(BODY), 4, 1, 0, 0x80, 250) + BODY
DEVICE = struct.pack("<BBHBBBBHHHBBBB", 18, 1, 0x0200, 0xEF, 2, 1, 64, 0x0408, 0x5365, 0x0011, 1, 2, 0, 1)


class Webcam(threading.Thread):
    def __init__(self, port, log=False):
        super().__init__(daemon=True)
        self.log = log
        self.sock = socket.socket(); self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", port)); self.sock.listen(1)
        self.lock = threading.Lock()
        self.alt, self.streaming, self.mode, self.sent, self.starts = [0] * 4, False, None, 0, 0
        self.drop = 0                                       # every so many packets one is lost
        self.refuse = False                                 # VS_COMMIT stalls
        self.probe = bytes(26)
        self.films = {}
        self.c = None

    # ---- the wire
    def send(self, t, data=b"", ident=0):
        with self.lock:
            self.c.sendall(struct.pack("<III" if t == HELLO else "<IIQ", t, len(data), ident) + data)

    def recv(self, n):
        b = b""
        while len(b) < n:
            k = self.c.recv(n - len(b))
            if not k:
                raise EOFError
            b += k
        return b

    def info(self):
        n = 4
        self.send(IF_INFO, struct.pack("<I", n) + bytes(range(4)) + bytes(28) + bytes([14] * 4) + bytes(28) + bytes([1, 2, 1, 2]) + bytes(28) + bytes(32))
        ty, iv, fi, mp = bytearray([255] * 32), bytearray(32), bytearray(32), [0] * 32
        def on(i, t, v, f, m):
            ty[i], iv[i], fi[i], mp[i] = t, v, f, m
        on(0, 0, 0, 0, 64); on(16, 0, 0, 0, 64)
        on(16 + 2, 3, 6, 0, 16); on(16 + 4, 3, 6, 2, 16)
        if self.alt[1]:
            m, s = ALTS[self.alt[1] - 1]; on(16 + 1, 1, 1, 1, m * s)
        if self.alt[3]:
            on(16 + 3, 1, 1, 3, 1024)
        self.send(EP_INFO, bytes(ty + iv + fi) + struct.pack("<32H", *mp))

    def plug(self):
        self.alt = [0] * 4
        self.info()
        self.send(CONNECT, bytes([2, 0xEF, 2, 1]) + struct.pack("<HHH", 0x0408, 0x5365, 0x0011))

    def unplug(self):
        self.streaming = False
        self.send(DISCONNECT)

    def run(self):
        while True:
            self.c, _ = self.sock.accept()
            self.c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            self.streaming = False
            try:
                self.send(HELLO, b"HavenDOS test webcam".ljust(64, b"\0") + struct.pack("<I", 1 << 1 | 1 << 4 | 1 << 5 | 1 << 6))
                self.serve()
            except (EOFError, OSError):
                self.streaming = False

    def serve(self):
        while True:
            t, n = struct.unpack("<II", self.recv(8)); i = struct.unpack("<I", self.recv(4))[0] if t == HELLO else struct.unpack("<Q", self.recv(8))[0]
            d = self.recv(n)
            if self.log and t != CONTROL:
                print("cam <-", t, d[:16].hex(), flush=True)
            if t == HELLO:
                self.plug()
            elif t == SET_CONF:
                self.alt = [0] * 4; self.info(); self.send(CONF_ST, bytes([0, d[0]]), i)
            elif t == GET_CONF:
                self.send(CONF_ST, bytes([0, 1]), i)
            elif t == SET_ALT:
                self.streaming = False
                self.alt[d[0]] = d[1]; self.info(); self.send(ALT_ST, bytes([0, d[0], d[1]]), i)
            elif t == GET_ALT:
                self.send(ALT_ST, bytes([0, d[0], self.alt[d[0]]]), i)
            elif t == START_ISO:
                self.send(ISO_ST, bytes([0, d[0]]), i)
                if d[0] == 0x81 and self.alt[1]:
                    self.streaming = True; self.starts += 1
                    threading.Thread(target=self.stream, args=(self.starts,), daemon=True).start()
            elif t == STOP_ISO:
                self.streaming = False; self.send(ISO_ST, bytes([0, d[0]]), i)
            elif t == RESET:
                self.streaming = False; self.alt = [0] * 4
            elif t == CONTROL:
                self.control(i, d)

    def control(self, i, d):
        e, req, rt, _, val, idx, ln = struct.unpack("<BBBBHHH", d[:10]); data = d[10:]
        a = None
        if rt == 0x80 and req == 6:
            k, s = val >> 8, val & 255
            if k == 1: a = DEVICE
            elif k == 2: a = CONFIG
            elif k == 3 and s == 0: a = bytes([4, 3, 9, 4])
            elif k == 3 and s < 3: u = ("Quanta" if s == 1 else NAME).encode("utf-16le"); a = bytes([len(u) + 2, 3]) + u
        elif rt == 0xA1 and idx & 255 == 1 and req == 0x81 and val >> 8 in (1, 2):
            a = self.probe
        elif rt == 0x21 and idx & 255 == 1 and req == 1 and val >> 8 in (1, 2) and not (self.refuse and val >> 8 == 2):
            hint, f, fr, iv = struct.unpack("<HBBI", data[:8])
            sizes = SIZES if f == 1 else RAW
            if 1 <= f <= 2 and 1 <= fr <= len(sizes):
                w, h = sizes[fr - 1]
                pay = 3072 if w >= 1280 or f == 2 else 1600
                self.probe = struct.pack("<HBBIHHHHHII", hint, f, fr, iv, 0, 0, 0, 0, 0, w * h * 2, pay)
                self.mode = (f, w, h, iv); a = b""
        if self.log:
            print("cam ctl %02x %02x %04x %04x %d -> %s" % (rt, req, val, idx, ln, "stall" if a is None else len(a)), flush=True)
        if a is None:
            return self.send(CONTROL, struct.pack("<BBBBHHH", e, req, rt, STALL, val, idx, 0), i)
        if rt & 0x80:
            a = a[:ln]
            return self.send(CONTROL, struct.pack("<BBBBHHH", e, req, rt, 0, val, idx, len(a)) + a, i)
        self.send(CONTROL, struct.pack("<BBBBHHH", e, req, rt, 0, val, idx, ln), i)

    def film(self):
        f, w, h, _ = self.mode
        if (f, w, h) not in self.films:
            o = []
            for i in range(12):
                p = picture(w, h, i, 12)
                if f == 2:
                    o.append(yuy2(p))
                else:
                    b = io.BytesIO(); p.save(b, "JPEG", quality=80, subsampling=1); o.append(no_tables(b.getvalue()))
            self.films[f, w, h] = o
        return self.films[f, w, h]

    def stream(self, mine):
        film = self.film(); every = self.mode[3] / 1e7
        m, s = ALTS[self.alt[1] - 1]; room = m * s
        t0, packets, pic, at, fid, due = time.time(), 0, 0, 0, 0, 0.0
        while self.streaming and self.starts == mine:
            out = bytearray(); now = time.time() - t0
            while packets < now * 8000:
                body = b""
                if packets / 8000 >= due:
                    j = film[pic % len(film)]; body = j[at:at + room - 12]; at += len(body); last = at >= len(j)
                    head = bytes([12, 0x8C | fid | (2 if last else 0)]) + bytes(10)
                    if last:
                        at = 0; fid ^= 1; pic += 1; due = max(due + every, packets / 8000)
                else:
                    head = bytes([12, 0x8C | fid]) + bytes(10) if packets & 1 else b""
                packets += 1; self.sent = pic
                if self.drop and packets % self.drop == 0:
                    head = body = b""
                p = head + body
                out += struct.pack("<IIQ", ISO_PACKET, 4 + len(p), packets) + struct.pack("<BBH", 0x81, 0, len(p)) + p
            try:
                with self.lock:
                    self.c.sendall(out)
            except OSError:
                return
            time.sleep(0.004)


if __name__ == "__main__":
    w = Webcam(int(sys.argv[1]) if len(sys.argv) > 1 else 8098, log=True)
    w.start(); print("webcam on port", w.sock.getsockname()[1])
    while True:
        time.sleep(5); print("streaming" if w.streaming else "off", w.mode, w.sent)
