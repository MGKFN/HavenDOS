"""sounds.py -- effects and music of Castle 3D.

Copyright (C) 2026 Tech Haven Studios. GPL 2 or later, like the game.

Effects are samples (8 bits, 7042 Hz) or a few notes for the Yamaha chip.
Music is what an AdLib card of 1992 was told: register writes, 700 a second."""
import struct
import numpy as np

HZ = 7042
RNG = np.random.default_rng(7)


# ── samples ───────────────────────────────────────────────────────────
def T(s): return np.arange(int(s * HZ)) / HZ
def fade(x, a=.004, p=2.0):
    n = len(x); e = (1 - np.arange(n) / n) ** p
    k = max(1, int(a * HZ)); e[:k] *= np.linspace(0, 1, k)
    return x * e
def low(x, f):
    a, y, out = 1 - np.exp(-2 * np.pi * f / HZ), 0., np.empty(len(x))
    for i, v in enumerate(x): y += a * (v - y); out[i] = y
    return out
def hiss(s): return RNG.uniform(-1, 1, int(s * HZ))
def sweep(s, f0, f1, k=1.0, wave=np.sin):
    t = np.linspace(0, 1, int(s * HZ)); f = f0 + (f1 - f0) * t ** k
    return wave(2 * np.pi * np.cumsum(f) / HZ)
def square(p): return np.sign(np.sin(p)) * .7
def cat(*a): return np.concatenate(a)
def mix(*a):
    n = max(len(x) for x in a); o = np.zeros(n)
    for x in a: o[:len(x)] += x
    return o
def later(x, s): return cat(np.zeros(int(s * HZ)), x)
def bang(s, f, body): return fade(low(hiss(s), f) * 2.4 + sweep(s, body, body * .4) * .8, .001, 3.2)
def clank(s, fs, p=4): return fade(sum(np.sin(2 * np.pi * f * T(s)) for f in fs) / len(fs) * 1.6, .001, p)
def talk(notes, s=.09, ring=70):
    """A robot saying something: steps of tone, chopped by a hum."""
    return cat(*[fade(sweep(s, f, f * .92, 1, square) * (.6 + .4 * np.sin(2 * np.pi * ring * T(s))[:int(s * HZ)]), .005, .5) if f else np.zeros(int(s * HZ * .6)) for f in notes])
def wreck(s, f): return mix(fade(low(hiss(s), 1500) * 1.4, .002, 2), fade(sweep(s, f, 50, .6, square) * .7, .002, 1.4), later(clank(s * .7, (613, 941, 1510)), s * .25), later(clank(s * .4, (420, 777)), s * .55))
def servo(s, f0, f1): return low(sweep(s, f0, f1, 1, square) * .5 + hiss(s) * .25, 1400) * np.minimum(1, np.minimum(np.arange(int(s * HZ)), np.arange(int(s * HZ))[::-1]) / 300)


def samples():
    door = lambda a, b: mix(servo(.62, a, b) * .8, clank(.12, (180, 310)), later(bang(.12, 500, 90), .58))
    S = {0: talk((320, 320, 0, 460), .10), 1: cat(talk((210, 170), .06, 45), np.zeros(200), talk((230, 160), .07, 45)), 2: door(210, 90), 3: door(90, 210),
         4: bang(.20, 2300, 140), 5: bang(.32, 1700, 120), 6: bang(.17, 2700, 170), 7: talk((420, 380, 0, 300, 520), .09, 50), 8: talk((150, 150, 0, 120, 0, 190), .15, 33), 9: talk((180, 240, 180), .12, 40),
         10: bang(.26, 2500, 95), 11: bang(.22, 2000, 130), 12: wreck(.70, 520), 13: wreck(.62, 340), 14: fade(mix(low(hiss(.3), 900), sweep(.3, 260, 120)), .002, 1.6), 15: mix(low(hiss(1.6), 260) * 2.0, servo(1.6, 48, 55)) * np.minimum(1, np.linspace(6, 0, int(1.6 * HZ))),
         16: wreck(.55, 880), 17: wreck(.6, 700), 18: wreck(1.0, 240), 19: wreck(.7, 420), 20: wreck(.7, 300), 21: bang(.26, 1900, 125), 22: servo(.3, 300, 500), 23: talk((520, 420, 310, 0, 620), .07, 60), 24: wreck(1.0, 200),
         29: cat(fade(low(hiss(.08), 2200) * 2, .001, 2), clank(.16, (700, 1130))), 30: mix(clank(.5, (440, 880, 1320), 2), later(clank(.6, (660, 1320), 2), .18), later(servo(.8, 60, 150), .3)), 31: bang(.18, 420, 70), 32: cat(*[fade(np.sin(2 * np.pi * f * T(.13)) + .4 * np.sin(4 * np.pi * f * T(.13)), .004, .7) for f in (392, 523, 659, 784, 1046)])}
    quiet = wreck(.5, 300)
    out = []
    for i in range(46):
        x = S.get(i, quiet if i > 32 or 25 <= i <= 28 else None)
        x = x / max(1e-6, np.abs(x).max()) * .92
        out.append(bytes(np.clip(128 + x * 127, 0, 255).astype(np.uint8)))
    return out


# ── the chip ──────────────────────────────────────────────────────────
# modulator and carrier: 20h, 40h, 60h, 80h, E0h; then C0h
SQUARE = (0x21, 0x21, 0x8A, 0x04, 0xF2, 0xF2, 0x24, 0x26, 1, 0, 0x06)
BASS = (0x21, 0x21, 0x15, 0x02, 0xF2, 0xE3, 0x35, 0x46, 0, 0, 0x08)
LEAD = (0x31, 0x21, 0x1A, 0x05, 0xD3, 0xC2, 0x34, 0x25, 0, 0, 0x0A)
HORN = (0x21, 0x21, 0x1C, 0x04, 0x71, 0x81, 0x23, 0x24, 0, 0, 0x0E)
PLUCK = (0x02, 0x01, 0x20, 0x06, 0xF5, 0xF4, 0x55, 0x55, 0, 0, 0x00)
PAD = (0x61, 0x61, 0x22, 0x0C, 0x41, 0x42, 0x12, 0x13, 0, 0, 0x06)
KICK = (0x00, 0x00, 0x0B, 0x00, 0xF8, 0xF6, 0x88, 0x77, 0, 0, 0x08)
SNARE = (0x0E, 0x02, 0x00, 0x02, 0xF8, 0xF7, 0x79, 0x98, 0, 0, 0x0E)
HAT = (0x0F, 0x0C, 0x02, 0x10, 0xFA, 0xFB, 0xBB, 0xCC, 1, 0, 0x0E)
OPS = (0, 1, 2, 8, 9, 10, 16, 17, 18)


def fnum(hz):
    for b in range(8):
        f = round(hz * (1 << (20 - b)) / 49716)
        if f < 1024: return f, b
    return 1023, 7


class Song:
    def __init__(self, bpm):
        self.t, self.ev, self.n = 700 * 60 / bpm / 4, [], 0              # a step is a sixteenth
        self.busy = {}

    def reg(self, at, r, v): self.ev.append((int(at), self.n, r, v)); self.n += 1

    def voice(self, ch, ins, loud=0):
        o = OPS[ch]
        for r, i in ((0x20, 0), (0x40, 2), (0x60, 4), (0x80, 6), (0xE0, 8)):
            self.reg(0, r + o, ins[i]); self.reg(0, r + o + 3, min(63, ins[i + 1] + loud) if r == 0x40 else ins[i + 1])
        self.reg(0, 0xC0 + ch, ins[10])

    def note(self, ch, step, steps, midi):
        f, b = fnum(440 * 2 ** ((midi - 69) / 12))
        a, z = step * self.t, (step + steps) * self.t - 6
        self.reg(a, 0xB0 + ch, (b << 2) | f >> 8); self.reg(a + 1, 0xA0 + ch, f & 255); self.reg(a + 1, 0xB0 + ch, 0x20 | b << 2 | f >> 8)
        self.reg(z, 0xB0 + ch, (b << 2) | f >> 8)

    def data(self, steps):
        ev = sorted(self.ev); end = int(steps * self.t); out = []
        ev = [e for e in ev if e[0] <= end]
        for i, (at, _, r, v) in enumerate(ev):
            nxt = ev[i + 1][0] if i + 1 < len(ev) else end
            out.append(struct.pack("<BBH", r, v, max(0, nxt - at)))
        d = struct.pack("<BBH", 0, 0, 0) + b"".join(out)
        return struct.pack("<H", len(d)) + d


MINOR, MAJOR = (0, 2, 3, 5, 7, 8, 10), (0, 2, 4, 5, 7, 9, 11)


def compose(bpm, root, scale, chords, tune, bass, arp, drums, lead=LEAD, arpv=PLUCK, passes=2, pad=True):
    """chords: a degree for each bar; tune: for each bar "degree:steps ..." with
    - for a rest and ' for an octave up; bass, arp, drums: 16 steps."""
    s = Song(bpm)
    deg = lambda d: root + 12 * (d // 7) + scale[d % 7]
    for ch, ins, l in ((1, BASS, 2), (2, lead, 3), (3, arpv, 8), (4, PAD, 6), (5, PAD, 6), (6, KICK, 0), (7, SNARE, 4), (8, HAT, 4)): s.voice(ch, ins, l)
    bar = 0
    for p in range(passes):
        for i, c in enumerate(chords):
            at = bar * 16
            tones = (c, c + 2, c + 4, c + 7)
            for k, b in enumerate(bass):
                if b != ".": s.note(1, at + k, 1.7, deg(c + {"r": 0, "f": 4, "o": 7, "t": 2}[b]) - 24)
            for k, b in enumerate(arp):
                if b != ".": s.note(3, at + k, 1, deg(tones[int(b)]))
            if pad:
                s.note(4, at, 15.5, deg(c + 2) - 12); s.note(5, at, 15.5, deg(c + 4) - 12)
            for k, b in enumerate(drums):
                if b in "kb": s.note(6, at + k, 1, 33)
                if b in "sb": s.note(7, at + k, 1, 57)
                if b in "hks": s.note(8, at + k, .7, 86)
            k = 0
            for w in tune[(p * len(chords) + i) % len(tune)].split():
                d, n = w.split(":")
                if d != "-": s.note(2, at + k, int(n) - .2, deg(int(d.rstrip("'")) + 7 * d.count("'")) + (0 if root > 55 else 12))
                k += int(n)
            bar += 1
    return s.data(bar * 16)


def music():
    march = compose(112, 50, MINOR, (0, 0, 5, 4, 0, 3, 4, 0),
                    ("0:4 0:2 2:2 4:6 3:2", "2:4 3:2 2:2 0:8", "5:4 5:2 6:2 7:6 5:2", "4:12 -:4", "7:4 6:2 5:2 4:6 2:2", "3:4 5:2 4:2 3:8", "4:4 3:2 2:2 1:4 -1:4", "0:12 -:4"),
                    "r...r.r.f...r.f.", "................", "k..hs.hkk.k.s.hh", HORN)
    menu = compose(84, 57, MINOR, (0, 5, 3, 4, 0, 5, 1, 4),
                   ("4:6 3:2 2:8", "0:6 2:2 4:8", "3:6 4:2 5:8", "4:10 -:6", "7:6 6:2 4:8", "5:6 4:2 2:8", "3:4 2:4 1:4 3:4", "4:8 -:8"),
                   "r.......f.......", "0.1.2.3.2.1.2.1.", "k...h...s...h...", LEAD)
    run = compose(138, 52, MINOR, (0, 0, 3, 0, 5, 6, 0, 4),
                  ("0:2 -:1 0:1 2:2 3:2 4:4 -:4", "4:2 3:2 2:2 0:2 -1:4 0:4", "3:2 -:1 3:1 5:2 6:2 7:4 -:4", "4:3 3:3 2:2 0:8", "5:2 5:2 7:2 5:2 4:4 2:4", "6:2 6:2 8:2 6:2 4:8", "7:3 4:3 2:2 3:3 2:3 0:2", "1:4 2:2 1:2 -1:8"),
                  "rrorrrorrrorfrof", "0..2..1.0..2..3.", "k.hhs.hhk.khs.hh", LEAD, SQUARE, pad=False)
    sneak = compose(96, 48, MINOR, (0, 0, 1, 0, 3, 2, 1, 4),
                    ("0:1 -:3 2:1 -:3 3:2 2:2 0:4", "-:4 4:1 -:1 4:1 -:1 3:4 -:4", "1:1 -:3 3:1 -:3 5:2 3:2 1:4", "0:8 -:8", "5:1 -:3 7:1 -:3 8:2 7:2 5:4", "4:6 -:2 2:6 -:2", "3:2 1:2 3:2 5:2 8:4 -:4", "6:4 4:4 1:4 -:4"),
                    "r.....f.r...t.f.", "..0...1...2...1.", "k...h..hs...h.hh", PLUCK)
    iron = compose(124, 45, MINOR, (0, 0, 1, 1, 0, 0, 4, 4),
                   ("0:8 1:8", "0:4 -1:4 0:8", "1:8 3:8", "1:4 0:4 -1:8", "7:6 5:2 4:8", "3:4 2:4 0:8", "4:4 5:4 6:4 8:4", "7:12 -:4"),
                   "r.rrr.rrr.rrf.o.", "0.2.1.2.0.2.1.3.", "k.kks..kk.kks.hh", HORN, SQUARE)
    glory = compose(116, 55, MAJOR, (0, 3, 4, 0, 5, 3, 4, 0),
                    ("0:2 0:2 4:4 4:2 5:2 4:4", "3:4 5:4 7:8", "6:4 5:2 4:2 3:4 1:4", "2:6 1:2 0:8", "5:2 5:2 7:4 9:4 7:4", "5:4 3:4 5:8", "4:4 6:4 8:4 6:4", "7:12 -:4"),
                    "r...f...r...f.r.", "0.1.2.1.0.1.2.3.", "k..hs..hk.khs..h", HORN)
    return dict(march=march, menu=menu, run=run, sneak=sneak, iron=iron, glory=glory)


# ── a few notes ───────────────────────────────────────────────────────
def chip(notes, prio=20, ins=SQUARE):
    """notes: (Hz or 0, 140ths of a second)"""
    top = max(f for f, _ in notes) or 440
    b = next(b for b in range(8) if top * (1 << (20 - b)) / 49716 < 256) if top < 1540 else 7
    d = bytes(v for f, n in notes for v in [min(255, max(1, round(f * (1 << (20 - b)) / 49716))) if f else 0] * n) + b"\0"
    i = bytes((ins[0], ins[1], ins[2], ins[3], ins[4], ins[5], ins[6], ins[7], ins[8], ins[9], ins[10], 0, 0, 0, 0, 0))
    return struct.pack("<IH", len(d), prio) + i + bytes([b]) + d


def chips():
    up = lambda *f: [(x, 7) for x in f]
    return {"HITWALLSND": chip([(90, 3), (70, 4)], 5, KICK), "SELECTWPNSND": chip(up(300, 420)), "SELECTITEMSND": chip(up(520, 700), 30), "MOVEGUN2SND": chip([(330, 3)], 10), "MOVEGUN1SND": chip([(300, 3)], 10),
            "NOWAYSND": chip([(140, 6), (0, 3), (110, 9)], 30), "PLAYERDEATHSND": chip([(600 - i * 22, 4) for i in range(24)], 90), "GETKEYSND": chip(up(659, 784, 988, 1318), 60, PLUCK), "NOITEMSND": chip([(120, 8)], 15),
            "DONOTHINGSND": chip([(130, 5), (0, 2), (100, 7)], 15), "ATKKNIFESND": chip([(700 - i * 60, 2) for i in range(9)], 20, HAT), "HITENEMYSND": chip([(240, 3), (180, 4)], 20, SNARE), "SHOOTDOORSND": chip([(200, 4)], 10, SNARE),
            "GETMACHINESND": chip(up(392, 494, 587, 784), 60), "GETAMMOSND": chip([(520, 4), (0, 2), (780, 6)], 40), "GETAMMOBOXSND": chip([(520, 4), (0, 2), (780, 6)], 40), "SHOOTSND": chip([(500, 2), (300, 3), (180, 4)], 40, SNARE), "HEALTH1SND": chip(up(440, 554), 40, PLUCK), "HEALTH2SND": chip(up(440, 554, 659, 880), 40, PLUCK),
            "BONUS1SND": chip(up(784, 988), 50, PLUCK), "BONUS2SND": chip(up(784, 988, 1175), 50, PLUCK), "BONUS3SND": chip(up(784, 988, 1175, 1480), 50, PLUCK), "BONUS4SND": chip(up(880, 1108, 1318, 1480, 1318, 1480), 50, PLUCK), "GETGATLINGSND": chip(up(392, 494, 587, 784, 988, 1175), 70),
            "ESCPRESSEDSND": chip(up(420, 300), 40), "ENDBONUS1SND": chip([(880, 3)], 40, PLUCK), "ENDBONUS2SND": chip([(988, 6), (1318, 12)], 45, PLUCK), "BONUS1UPSND": chip(up(523, 659, 784, 1046, 784, 1046, 1318), 80, PLUCK), "NOBONUSSND": chip([(160, 8), (120, 12)], 45), "PERCENT100SND": chip(up(784, 988, 1175, 1480), 45, PLUCK)}
