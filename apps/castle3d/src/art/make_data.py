#!/usr/bin/env python3
"""make_data.py -- writes the game files of Castle 3D (../../*.hvn) in the
format of Wolfenstein 3D's, out of the four files next to this one.

    python3 apps/castle3d/src/art/make_data.py          # half a minute; numpy, Pillow

Copyright (C) 2026 Tech Haven Studios. GPL 2 or later, like the game."""
import heapq
import multiprocessing
import os
import re
import struct
import numpy as np
from PIL import ImageFont, Image, ImageDraw
import floors
import models as M
import pictures as P
import sounds

HERE = os.path.dirname(os.path.abspath(__file__))
SRC, OUT = os.path.join(HERE, ".."), os.path.join(HERE, "..", "..")
NAMES = open(os.path.join(SRC, "layouts_gen.h")).read()
MAPS = open(os.path.join(SRC, "layouts_gen.cpp")).read()


def enum(first):                                 # the names of an enum, in order
    body = next(b for b in re.findall(r"enum\s*\{(.*?)\}", NAMES, re.S) if re.search(r"\b%s\b" % first, b))
    out, v = {}, 0
    for w in re.findall(r"(\w+)(?:\s*=\s*(\d+))?\s*,", body):
        v = int(w[1]) if w[1] else v
        out[w[0]] = v; v += 1
    return out
def table(name):
    return [int(x) for x in re.findall(r"-?\d+", re.search(name + r"\[\d+\] = \{(.*?)\}", MAPS, re.S).group(1))]


# ── colours ───────────────────────────────────────────────────────────
def colour(i): return tuple(int(v) for v in PAL[i])
PAL = np.array([[int(v) * 255 // 63 for v in t] for t in re.findall(r"RGB\(\s*(\d+),\s*(\d+),\s*(\d+)\)", open(os.path.join(SRC, "wolfpal.inc")).read())], float)
KEEP = [*range(0x31), 0x37, 0x47, 0x4a, 0x4f, *range(0x77, 0x84), 0x9c, 0xd0, 255]      # the program names these by number
CEILING = (0x90, 0x91, 0x92, 0x93, 0x99)                                               # floors 1 to 4, and the last
for k in range(16): PAL[0x20 + k] = np.array((70, 96, 186)) * (1 - k / 15) + np.array((8, 12, 34)) * k / 15       # its menus are blue
for k in range(9): PAL[0x77 + k] = np.array((104, 118, 160)) * (1 - k / 13)                             # and so is the frame
for k, c in zip(CEILING, ((44, 48, 60), (74, 58, 42), (34, 44, 70), (64, 34, 32), (52, 24, 26))): PAL[k] = c


def choose(art):
    """The free places of the palette go to the colours that the art has most."""
    px = np.concatenate([(a[a[..., 3] > 0][:, :3] if a.shape[2] == 4 else a.reshape(-1, 3)) for a in art]).astype(float).clip(0, 255)
    u, n = np.unique((px // 5).astype(int) @ (4096, 64, 1), return_counts=True)
    c = np.stack([u >> 12, u >> 6 & 63, u & 63], 1) * 5. + 2
    w, fix = n ** .5, sorted({*KEEP, *CEILING})
    free = [i for i in range(256) if i not in fix]
    r = np.random.default_rng(3)
    mid = np.concatenate([PAL[fix[:-1]], c[r.choice(len(c), len(free), False, w / w.sum())]])
    near = lambda: np.concatenate([(((c[i:i + 4096, None] - mid[None]) * WEIGHT) ** 2).sum(2).argmin(1) for i in range(0, len(c), 4096)])
    for _ in range(14):
        k = near()
        for j in range(len(fix) - 1, len(mid)):
            m = k == j
            if m.any(): mid[j] = (c[m] * w[m, None]).sum(0) / w[m].sum()
            else: mid[j] = c[r.integers(len(c))]
    PAL[free] = mid[len(fix) - 1:].round()


WEIGHT = np.array((.9, 1.3, .8))
def index(a):
    """The nearest colours of the palette; green counts most, as to the eye."""
    a = np.clip(np.asarray(a, float), 0, 255)
    q = (a // 4).astype(int); key = q[..., 0] << 12 | q[..., 1] << 6 | q[..., 2]
    u, inv = np.unique(key, return_inverse=True)
    c = np.stack([u >> 12, u >> 6 & 63, u & 63], 1) * 4. + 2
    best = np.empty(len(u), np.uint8)
    for i in range(0, len(u), 2048):
        d = (((c[i:i + 2048, None] - PAL[None]) * WEIGHT) ** 2).sum(2); d[:, 255] = 1e9       # 255 is a strange one
        best[i:i + 2048] = d.argmin(1)
    return best[inv].reshape(a.shape[:2])


# ── vswap: walls, sprites, samples ────────────────────────────────────
def sprite(rgba):
    a, px = rgba[..., 3] > 0, index(rgba[..., :3])
    cols = np.nonzero(a.any(0))[0]
    if not len(cols): return struct.pack("<HHHH", 32, 32, 6, 0)
    l, r = int(cols[0]), int(cols[-1])
    n = r - l + 1
    pix, posts, ofs = b"", [], []
    base = 4 + 2 * n
    for x in range(l, r + 1):
        runs, y = [], 0
        while y < 64:
            if not a[y, x]: y += 1; continue
            e = y
            while e < 64 and a[e, x]: e += 1
            runs.append((y, e, base + len(pix))); pix += px[y:e, x].tobytes(); y = e
        posts.append(runs)
    if len(pix) & 1: pix += b"\0"
    cmd, at = b"", base + len(pix)
    for runs in posts:
        ofs.append(at + len(cmd))
        for y, e, o in runs: cmd += struct.pack("<HHH", e * 2, (o - y) & 0xFFFF, y * 2)
        cmd += b"\0\0"
    return struct.pack("<HH", l, r) + struct.pack("<%dH" % n, *ofs) + pix + cmd


def draw(job): return M.render(*job[0], **job[1])


def sprites():
    """name: picture. The work is shared among the processor's cores."""
    S, R = {}, lambda *a, **k: (a, k)
    for kind, short in (("grd", "GRD"), ("ofc", "OFC"), ("ss", "SS"), ("mut", "MUT")):
        n = "SPR_%s_" % short
        for d in range(8):
            S[n + "S_%d" % (d + 1)] = R(M.walker(kind), 45 * d)
            for f in range(4): S[n + "W%d_%d" % (f + 1, d + 1)] = R(M.walker(kind, step=f), 45 * d)
        S[n + "PAIN_1"], S[n + "PAIN_2"] = R(M.walker(kind, hurt=1), 14), R(M.walker(kind, hurt=1), -14)
        for k in (0, 1, 2): p, t = M.wreck(kind, k); S[n + "DIE_%d" % (k + 1)] = R(p, 0, t)
        p, t = M.wreck(kind, 3); S[n + "DEAD"] = S[n + "DIE_4"] = R(p, 0, t)
        S[n + "SHOOT1"], S[n + "SHOOT2"], S[n + "SHOOT3"] = R(M.walker(kind, aim=.6)), R(M.walker(kind, aim=1)), R(M.walker(kind, aim=1, fire=1))
        S[n + "SHOOT4"] = R(M.walker(kind, aim=1, fire=2))
        if kind == "mut": S[n + "SHOOT2"], S[n + "SHOOT3"] = S[n + "SHOOT3"], S[n + "SHOOT2"]      # its two guns take turns
    for d in range(8):
        for f in range(4): S["SPR_DOG_W%d_%d" % (f + 1, d + 1)] = R(M.hound(f), 45 * d)
    for k in (0, 1, 2): p, t = M.wreck("dog", k); S["SPR_DOG_DIE_%d" % (k + 1)] = R(p, 0, t)
    S["SPR_DOG_DEAD"] = R(M.wreck("dog", 3)[0])
    for k in (1, 2, 3): S["SPR_DOG_JUMP%d" % k] = R(M.hound(0, (.5, 1, .4)[k - 1]))
    for f in range(4): S["SPR_BOSS_W%d" % (f + 1)] = R(M.boss(f)); S["SPR_BJ_W%d" % (f + 1)] = R(M.hero(f)); S["SPR_BJ_JUMP%d" % (f + 1)] = R(M.hero(0, f))
    for k in (1, 2, 3): S["SPR_BOSS_SHOOT%d" % k] = R(M.boss(aim=1, fire=(0, 1, 2)[k - 1])); S["SPR_BOSS_DIE%d" % k] = R(*(lambda p, t: (p, 0, t))(*M.wreck("boss", k - 1)))
    S["SPR_BOSS_DEAD"] = R(M.wreck("boss", 3)[0])
    for i, parts in M.things().items():
        small = 20 <= i <= 33 or i in (6, 41, 42)
        S["SPR_STAT_%d" % i] = R(parts, down=.55 if i in (0, 43) else .10, view=.72 if small else 1, cy=.36 if small else .5)
    for kind, n in (("knife", "KNIFE"), ("pistol", "PISTOL"), ("machine", "MACHINEGUN"), ("chain", "CHAIN")):
        for f in range(5):
            name = "SPR_%s%s" % (n, "READY" if not f else "ATK%d" % f)
            S[name if name != "SPR_MACHINEGUNATK3" else "MACHINEGUNATK3"] = R(M.held(kind, f), view=.72, cy=.36, down=.55 if kind != "knife" else .1)
    have = enum("SPR_DEMO")
    S = {n: job for n, job in S.items() if n in have}            # not every robot has a fourth picture of each
    with multiprocessing.get_context("fork").Pool() as pool: return dict(zip(S, pool.map(draw, S.values(), 8)))


def wall_art(): return P.walls(), {k: P.door(k) for k in ("plain", "jamb", "lift", "lock")}


def vswap(W, D, S):
    pages = []
    flat = lambda a: index(a).T.tobytes()                       # columns first
    for k in range(1, max(W) + 1): pages += [flat(W[k][0]), flat(W[k][1])]
    for k in ("plain", "jamb", "lift", "lock"): d = D[k]; pages += [flat(d), flat(d * .7)]
    first = len(pages)
    names, phys = enum("SPR_DEMO"), table("sprmap_wl6")
    none, by = sprite(np.zeros((64, 64, 4), np.uint8)), {phys[v]: k for k, v in names.items() if phys[v] >= 0}
    for i in range(max(phys) + 1): pages.append(sprite(S[by[i]]) if by.get(i) in S else none)
    sound, info = len(pages), b""
    for s in sounds.samples():
        info += struct.pack("<HH", len(pages) - sound, len(s))
        for i in range(0, len(s), 4096): pages.append(s[i:i + 4096])
    pages.append(info)
    n = len(pages); at = 6 + 6 * n
    ofs, lens, body = b"", b"", b""
    pad = -at % 512; body += bytes(pad); at += pad
    for p in pages:
        ofs += struct.pack("<I", at); lens += struct.pack("<H", len(p))
        q = p + bytes(-len(p) % 512); body += q; at += len(q)
    return struct.pack("<HHH", n, first, sound) + ofs + lens + body


# ── vgagraph: screens, letters, the rest ──────────────────────────────
def planar(ix):
    h, w = ix.shape
    assert w % 4 == 0, ix.shape
    return b"".join(ix[:, p::4].tobytes() for p in range(4))


def font(size, height, path=P.FONT):
    f = ImageFont.truetype(path, size)
    loc, wid, data, at = [0] * 256, [0] * 256, b"", 2 + 512 + 256
    asc = f.getmetrics()[0]
    for c in [*range(32, 127), *range(129, 139)]:                # 129 and on: digits of one width, for the scores
        k, c = c, c if c < 127 else c - 129 + 48
        w = max(2, round(f.getlength(chr(c)))) + (c == 32)
        im = Image.new("L", (w, height)); d = ImageDraw.Draw(im); d.fontmode = "1"
        d.text((0, round((height - size * 1.18) / 2)), chr(c), 255, f)
        a = (np.asarray(im) > 127).astype(np.uint8)
        loc[k], wid[k] = at + len(data), w
        data += a.tobytes()
    return struct.pack("<h256h256b", height, *loc, *wid) + data


HELP = """^P
^C28The castle
^C00
The robots of the old castle stopped listening. Go in, floor by floor, and switch them off. The switch of the lift is at the end of each floor.

Arrows or WASD: walk     Mouse: turn
Ctrl or click: fire     Space: open
Shift: run     Alt: step sideways
1 to 4: weapons     Esc: the menu

A wall that looks special may be a door. Push it with Space.
^P
^C28Your own Wolfenstein 3D
^C00
Do you have the original game? Put its files in a .zip, change the end of its name to .w3d, and open it in File Manager. This app then plays that too.

It needs vswap, maphead, gamemaps, vgahead, vgagraph, vgadict, audiohed and audiot. Spear of Destiny works as well.
^E
"""
END = """^P
^C28The castle is yours
^C00
The Castellan lies still, and one by one the lights in the towers go out. The robots stand where they stood and wait for someone to tell them what to do.

You could start with the floors. They need sweeping.

Thank you for playing.
^E
"""


def screens():
    red, black = colour(0x2d), (0, 0, 0)
    teal = colour(0x7f); I = {}
    head = lambda s, w, h=48, z=22: P.heading(s, w, h, z, black)
    I["C_OPTIONSPIC"], I["C_CONTROLPIC"], I["C_CUSTOMIZEPIC"] = head("Options", 152), head("Control", 160), head("Customize", 160)
    I["C_LOADGAMEPIC"], I["C_SAVEGAMEPIC"] = head("Load Game", 200), head("Save Game", 200)
    for n, s in (("C_FXTITLEPIC", "Sound effects"), ("C_DIGITITLEPIC", "Voices and shots"), ("C_MUSICTITLEPIC", "Music")): I[n] = P.heading(s, 144, 16, 12, red)
    hint = np.broadcast_to(red, (16, 104, 3)).copy(); I["C_MOUSELBACKPIC"] = P.letters(hint, "Enter: yes   Esc: back", 52, 8, 8, (230, 190, 190))
    def cursor(lit):
        return P.model([M.rod((-.42, .5, .1), (.05, .5, .1), .10, (60, 64, 78)), M.box(-.10, .36, .1, .06, .14, .05, (222, 120, 34)), M.rod((.05, .53, .1), (.40, .53, .1), .065, M.STEEL)] + (M.flash(.44, .53, .1, .07) if lit else []), 24, 16, red)
    I["C_CURSOR1PIC"], I["C_CURSOR2PIC"] = cursor(0), cursor(1)
    for n, on in (("C_NOTSELECTEDPIC", 0), ("C_SELECTEDPIC", 1)):
        I[n] = P.model([M.ball(0, .5, 0, .20, (90, 230, 110) if on else (70, 40, 40), .5 * on), M.ring(0, .5, 0, .001, .001, M.STEEL)], 24, 12, red)
    for i, (n, k) in enumerate((("C_BABYMODEPIC", "dog"), ("C_EASYPIC", "grd"), ("C_NORMALPIC", "ss"), ("C_HARDPIC", "boss"))):
        parts = M.hound(1) if k == "dog" else M.boss() if k == "boss" else M.walker(k, aim=1)
        I[n] = P.model(parts, 24, 32, red, 30 if k == "dog" else 15, *((.62, .22) if k == "dog" else (.55, .70) if k == "boss" else (.42, .68)), ss=3)
    I["C_LOADSAVEDISKPIC"] = P.model([M.box(0, .5, 0, .30, .30, .04, (50, 80, 160)), M.box(0, .64, .04, .18, .12, .02, M.WHITE), M.box(0, .30, .04, .13, .08, .02, M.STEEL)], 24, 16, red)
    for i in (1, 2): I["C_DISKLOADING%dPIC" % i] = P.model([M.box(0, .5, 0, .32, .32, .04, (50, 80, 160) if i == 1 else (80, 120, 220)), M.box(0, .64, .04, .18, .12, .02, M.WHITE), M.box(0, .30, .04, .13, .08, .02, M.STEEL)], 24, 24, teal)
    for i in range(1, 7): I["C_EPISODE%dPIC" % i] = P.night(88, 55)[28:52]
    for n, s, w in (("C_LEVELPIC", "Floor", 40), ("C_NAMEPIC", "Name", 40), ("C_SCOREPIC", "Score", 48)): I[n] = P.text(s, w, 8, 8, (240, 190, 64), red, align="l")
    I["HIGHSCORESPIC"] = head("High Scores", 224, 56, 28)
    I["C_MOUSEPIC"] = P.text("Mouse", 64, 16, 12, (240, 190, 64), red); I["C_KEYBOARDPIC"] = P.text("Keyboard", 96, 16, 12, (240, 190, 64), red)
    for n in ("C_JOY1PIC", "C_JOY2PIC", "C_JOYSTICKPIC", "C_CODEPIC", "C_TIMECODEPIC"): I[n] = P.text("", 24, 16, 8, black, red)
    # the end of a floor
    bg = colour(0x7f)
    I["L_GUYPIC"], I["L_GUY2PIC"] = (P.model(M.hero(0, -1), 88, 88, bg, t, .95, .47) for t in (20, 26))
    I["L_BJWINSPIC"] = P.model(M.hero(0, 2), 88, 128, bg, 0, 1.0, .56)
    glyph = lambda c, w=16: np.where((g := P.glyph(c, w))[..., :1] < 60, bg, g)
    for i in range(10): I["L_NUM%dPIC" % i] = glyph(str(i))
    for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ": I["L_%sPIC" % c] = glyph(c)
    I["L_COLONPIC"], I["L_EXPOINTPIC"], I["L_APOSTROPHEPIC"], I["L_PERCENTPIC"] = glyph(":", 8), glyph("!", 8), glyph("'", 8), glyph("%")
    # whole screens
    I["TITLEPIC"], I["CREDITSPIC"] = P.title(), P.credits(); I["PG13PIC"] = P.text("", 96, 24, 8, black)
    # the bar below
    bar = np.broadcast_to(np.array((30, 44, 92.)), (40, 320, 3)).copy()
    bar *= np.linspace(1.25, .8, 40)[:, None, None]; bar[:2] = (120, 140, 200); bar[38:] = (10, 16, 40)
    for x0, x1, s in ((4, 40, "FLOOR"), (42, 98, "SCORE"), (100, 132, "LIVES"), (134, 162, ""), (164, 204, "HEALTH"), (206, 236, "AMMO"), (238, 250, ""), (252, 310, "")):
        bar[4:37, x0:x1] = np.array((16, 24, 56)); bar[4, x0:x1] = bar[4:37, x0] = (6, 10, 26); bar[36, x0:x1] = bar[4:37, x1 - 1] = (90, 110, 170)
        if s: bar = P.letters(bar, s, (x0 + x1) / 2, 10, 7, (150, 172, 226))
    I["STATUSBARPIC"] = bar; hole = np.array((16, 24, 56.))
    for i in range(10): I["N_%dPIC" % i] = P.text(str(i), 8, 16, 13, (244, 214, 120), tuple(hole.astype(int)))
    I["N_BLANKPIC"] = np.broadcast_to(hole, (16, 8, 3))
    for n, c in (("NOKEYPIC", None), ("GOLDKEYPIC", M.GOLD), ("SILVERKEYPIC", (200, 208, 220))):
        k = [] if not c else [M.ball(0, .68, 0, .15, c), M.ball(0, .68, .13, .07, M.BLACK), M.rod((0, .55, 0), (0, .16, 0), .055, c), M.box(.09, .20, 0, .07, .035, .03, c), M.box(.08, .34, 0, .06, .03, .03, c)]
        I[n] = P.model(k or [M.ball(0, 9, 0, .1, M.BLACK)], 8, 16, hole, ss=6)
    gun = {"KNIFEPIC": [M.rod((-.30, .5, 0), (-.10, .5, 0), .045, M.BLACK), M.box(-.09, .5, 0, .015, .09, .03, M.GOLD), M.rod((-.07, .5, 0), (.36, .51, 0), .03, M.WHITE)],
           "GUNPIC": [M.box(.02, .55, 0, .24, .055, .04, M.STEEL), M.box(-.14, .43, 0, .055, .12, .035, M.WOOD), M.rod((-.03, .45, 0), (.03, .47, 0), .015, M.DARK)],
           "MACHINEGUNPIC": [M.box(-.02, .54, 0, .20, .05, .04, M.DARK), M.rod((.16, .55, 0), (.44, .55, 0), .025, M.STEEL), M.box(.04, .42, 0, .032, .10, .03, M.BLACK), M.box(-.14, .44, 0, .035, .08, .03, M.WOOD), M.box(-.34, .52, 0, .12, .05, .03, M.WOOD)],
           "GATLINGGUNPIC": [M.box(-.18, .52, 0, .15, .09, .08, M.DARK), M.rod((-.30, .62, 0), (-.05, .66, 0), .025, M.BLACK), M.ball(-.18, .40, 0, .08, M.GOLD)] + [M.rod((-.03, .52 + d, z), (.42, .52 + d, z), .026, M.STEEL) for d, z in ((.05, 0), (-.05, 0), (0, .05))]}
    for n, k in gun.items(): I[n] = P.model(k, 48, 24, hole, ss=4)
    fbg = tuple(hole.astype(int))
    for h in range(7):
        for j, c in enumerate("ABC"): I["FACE%d%sPIC" % (h + 1, c)] = P.face(h, (0, -1, 1)[j], bg=fbg)
    I["FACE8APIC"], I["GOTGATLINGPIC"], I["BJOUCHPIC"], I["MUTANTBJPIC"] = P.face(7, bg=fbg), P.face(0, 0, "grin", bg=fbg), P.face(3, 0, "ouch", bg=fbg), P.face(5, bg=fbg)
    for k in (1, 2, 3): I["GODMODEFACE%dPIC" % k] = P.face(0, k - 2, "gold", bg=fbg)
    I["BJWAITING1PIC"], I["BJWAITING2PIC"] = P.face(0, 0, "grin", bg=fbg), P.face(0, 1, bg=fbg)
    box = lambda s, w, h, z: P.letters(np.where((np.indices((h, w)).min(0)[..., None] < 2) | (np.minimum(h - 1 - np.arange(h)[:, None], w - 1 - np.arange(w)[None])[..., None] < 2), (222, 176, 60), (22, 32, 74)), s, w / 2, h / 2, z, (240, 240, 250))
    I["PAUSEDPIC"], I["GETPSYCHEDPIC"] = box("Paused", 64, 32, 13), box("Get ready!", 224, 48, 24)
    # the frame of the pages of text, and of small windows
    pap = colour(0x11); I["H_TOPWINDOWPIC"] = np.broadcast_to(colour(0x2d), (8, 320, 3)); I["H_LEFTWINDOWPIC"] = I["H_RIGHTWINDOWPIC"] = np.broadcast_to(colour(0x2d), (192, 8, 3))
    I["H_BOTTOMINFOPIC"] = P.letters(np.broadcast_to(colour(0x2d), (24, 304, 3)).copy(), "Arrows turn the pages. Esc goes back.", 152, 12, 9, (240, 220, 220))
    for n in ("H_BJPIC", "H_CASTLEPIC", "H_BLAZEPIC"): I[n] = np.broadcast_to(pap, (8, 8, 3))

    return {n: np.asarray(p) for n, p in I.items()}


def graphics(I):
    names, phys = enum("C_BACKDROPPIC"), table("gfxmap_wl6")
    t8 = np.full((72, 8, 8), 15, np.uint8)
    for i, (dx, dy) in enumerate(((1, 1), (0, 1), (-1, 1), (1, 0), (-1, 0), (1, -1), (0, -1), (-1, -1))):      # corners and sides
        for y in range(8):
            for x in range(8):
                a = 7 - x if dx > 0 else x if dx < 0 else -9
                b = 7 - y if dy > 0 else y if dy < 0 else -9
                k = max(a, b) if dx and dy else (a if dx else b)
                t8[i, y, x] = 15 if k < 3 else 0 if k == 3 else 0x17 if k < 6 else 0x19
    chunks, n = {}, 149
    sizes, first = {}, 3
    last = phys[names["TILE8"]]
    for name, v in names.items():
        p = phys[v] if v < len(phys) else -1
        if p < 0: continue
        if first <= p < last:
            assert name in I, name
            ix = index(I[name]); sizes[p] = ix.shape[::-1]
            d = planar(ix); chunks[p] = struct.pack("<I", len(d)), d
        elif p == last: d = b"".join(planar(t) for t in t8); chunks[p] = b"", d
        elif name in ("T_HELPART", "T_ENDART1"): d = (HELP if name == "T_HELPART" else END).encode() + b"\0"; chunks[p] = struct.pack("<I", len(d)), d
        elif p < n: chunks[p] = struct.pack("<I", 4), b"^E\n\0"
    for p, d in ((0, b"".join(struct.pack("<hh", *sizes[k]) for k in range(first, last))), (1, font(9, 10)), (2, font(11, 13))): chunks[p] = struct.pack("<I", len(d)), d
    # Huffman's tree, over all of it
    freq = np.bincount(np.frombuffer(b"".join(c[1] for c in chunks.values()), np.uint8), minlength=256) + 1
    heap = [(int(f), i, i) for i, f in enumerate(freq)]; heapq.heapify(heap)
    nodes, k = [], 256
    while len(heap) > 1:
        a, b = heapq.heappop(heap), heapq.heappop(heap)
        nodes.append((a[2], b[2])); heapq.heappush(heap, (a[0] + b[0], k, k)); k += 1
    code, st = {}, [(510, "")]
    while st:
        i, c = st.pop()
        if i < 256: code[i] = c; continue
        st += [(nodes[i - 256][0], c + "0"), (nodes[i - 256][1], c + "1")]
    out, ofs = b"", []
    for p in range(n):
        h, d = chunks.get(p, (struct.pack("<I", 4), b"^E\n\0"))
        bits = "".join([code[x] for x in d]); bits += "0" * (-len(bits) % 8)
        ofs.append(len(out)); out += h + np.packbits(np.frombuffer(bits.encode(), np.uint8) - 48, bitorder="little").tobytes()
    ofs.append(len(out))
    return b"".join(struct.pack("<I", o)[:3] for o in ofs), out, b"".join(struct.pack("<HH", *x) for x in nodes) + bytes(4)


# ── audiot, and the floors ────────────────────────────────────────────
def audio():
    snd, sm, mus, mm = enum("HITWALLSND"), table("soundmap_wl6"), enum("XFUNKIE_MUS"), table("musicmap_wl6")
    n = 87
    by, chips, tunes = {sm[v]: k for k, v in snd.items() if v < len(sm)}, sounds.chips(), sounds.music()
    plain, pc = sounds.chip([(200, 4)], 10), struct.pack("<IH", 2, 10) + b"\x40\0"
    play = {"NAZI_NOR": "march", "WONDERIN": "menu", "GETTHEM": "run", "SEARCHN": "sneak", "POW": "iron", "SUSPENSE": "run", "WARMARCH": "iron", "CORNER": "sneak", "ENDLEVEL": "glory", "ROSTER": "glory", "URAHERO": "glory", "VICMARCH": "glory"}
    chunks = [pc] * n + [chips.get(by.get(i), plain) for i in range(n)] + [b""] * n
    of = {mm[v]: k[:-4] for k, v in mus.items() if v < len(mm)}
    # a tune is kept once: later chunks that want it start with a copy only if they are used
    chunks += [tunes[play[of[i]]] if of.get(i) in play else struct.pack("<HBBH", 4, 0, 0, 700) for i in range(27)]
    ofs, out = [], b""
    for c in chunks: ofs.append(len(out)); out += c
    return struct.pack("<%dI" % (len(ofs) + 1), *ofs, len(out)), out


def maps():
    tag, out, heads = 0xABCD, b"TED5v1.0", [-1] * 100
    def rlew(a):
        a, o, i = a.ravel().tolist(), [], 0
        while i < len(a):
            j = i
            while j < len(a) and a[j] == a[i]: j += 1
            o += [tag, j - i, a[i]] if j - i > 3 else a[i:j]; i = j
        return struct.pack("<H%dH" % len(o), len(a) * 2, *o)
    names = ("The gatehouse", "The kitchens", "The machine hall", "The red wing", "", "", "", "", "The Castellan", "")
    for k, (walls, info) in sorted(floors.floors().items()):
        at, ln = [], []
        for pl in (walls, info, np.zeros((64, 64), int)):
            d = rlew(pl); at.append(len(out)); ln.append(len(d)); out += d
        heads[k] = len(out)
        out += struct.pack("<3I3HHH16s", *at, *ln, 64, 64, names[k].encode()[:15])
    return struct.pack("<H100i", tag, *heads), out


def main():
    W, D = wall_art()
    S, I = sprites(), screens()
    choose([x for w in W.values() for x in w] + [x * k for x in D.values() for k in (1, .7)] + list(S.values()) + list(I.values()))
    files = {"palette": PAL.clip(0, 255).astype(np.uint8).tobytes(), "vswap": vswap(W, D, S)}
    files["vgahead"], files["vgagraph"], files["vgadict"] = graphics(I)
    files["audiohed"], files["audiot"] = audio()
    files["maphead"], files["maptemp"] = maps()
    for n, d in files.items():
        open(os.path.join(OUT, n + ".hvn"), "wb").write(d); print("%-9s %7d" % (n, len(d)))
    print("together  %7d" % sum(map(len, files.values())))


if __name__ == "__main__":
    main()
