#!/usr/bin/env python3
"""make_art.py -- draws the texture pack and makes the sounds that ClassiCube
comes with on HavenDOS (../../default.zip and ../../sounds.zip).

    python3 apps/cube/src/art/make_art.py        # numpy, Pillow; a second

Everything here is made by this script: no pixel and no sample comes from
Minecraft or from ClassiCube's own packs. The letters are HavenDOS's
include/font8x8.h (font8x8 by Daniel Hepper, public domain).

Copyright (C) 2026 Tech Haven Studios. BSD-3, like the game (../license.txt)."""
import io
import os
import re
import wave
import zipfile
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..")
N = 16


# ── tiles ─────────────────────────────────────────────────────────────
def rgb(h): return np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], float)


def noise(seed, cells=(4, 8, 16), weights=(.5, .3, .2), sx=1, sy=1):
    """0..1, and the left edge fits the right one, the top the bottom."""
    r = np.random.default_rng(seed)
    v = np.zeros((N, N))
    y, x = np.mgrid[0:N, 0:N]
    for c, w in zip(cells, weights):
        cx, cy = max(1, c // sx), max(1, c // sy)
        g = r.random((cy, cx))
        fx, fy = x * cx / N, y * cy / N
        x0, y0 = fx.astype(int), fy.astype(int)
        u, t = fx - x0, fy - y0
        u, t = u * u * (3 - 2 * u), t * t * (3 - 2 * t)
        a = g[y0 % cy, x0 % cx] * (1 - u) + g[y0 % cy, (x0 + 1) % cx] * u
        b = g[(y0 + 1) % cy, x0 % cx] * (1 - u) + g[(y0 + 1) % cy, (x0 + 1) % cx] * u
        v += w * (a * (1 - t) + b * t)
    return (v - v.min()) / (v.max() - v.min())


def ramp(v, *colours):
    """A few flat shades, dark to light, as a pixel artist would use."""
    c = np.array([rgb(h) for h in colours])
    return c[(np.clip(v, 0, .999) * len(c)).astype(int)]


def tile(px, a=None):
    t = np.zeros((N, N, 4))
    t[..., :3] = px
    t[..., 3] = 255 if a is None else a
    return t


def picture(rows, key):
    """A tile from letters: '.' is nothing."""
    t = np.zeros((N, N, 4))
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            if ch != ".":
                t[y, x, :3], t[y, x, 3] = rgb(key[ch]), 255
    return t


def bevel(px, light=22, dark=26):
    px = px.copy()
    px[0, :] += light; px[:, 0] += light
    px[-1, :] -= dark; px[:, -1] -= dark
    return px


def stones(seed, count, gap, *shades):
    """Round stones that go on over the edges: the nearest of `count` points."""
    r = np.random.default_rng(seed)
    pts = [r.random(2) * N]
    while len(pts) < count:                          # of 12 places the one furthest from the rest
        new = r.random((12, 2)) * N
        far = [min(np.hypot(*np.minimum(abs(p - q), N - abs(p - q))) for q in pts) for p in new]
        pts.append(new[int(np.argmax(far))])
    y, x = np.mgrid[0:N, 0:N] + .5
    d = np.stack([np.hypot(np.minimum(abs(x - q[0]), N - abs(x - q[0])), np.minimum(abs(y - q[1]), N - abs(y - q[1]))) for q in pts])
    s = np.sort(d, 0)
    edge, near = s[1] - s[0], d.argmin(0)
    tone = r.random(count)[near] * .35
    ly = np.array([q[1] for q in pts])[near]
    lx = np.array([q[0] for q in pts])[near]
    lit = -(((y - ly + N / 2) % N - N / 2) + ((x - lx + N / 2) % N - N / 2)) * .07
    v = .3 + tone + lit + noise(seed + 1) * .2
    v[edge < gap] = 0
    return ramp(v, *shades)


def bricks(px_a, mortar, h, w, shift):
    px = px_a.copy()
    for y in range(N):
        row = y // h
        for x in range(N):
            xx = (x + row * shift) % w
            if y % h == h - 1 or xx == w - 1: px[y, x] = mortar
            elif y % h == 0 or xx == 0: px[y, x] += 16
            elif y % h == h - 2 or xx == w - 2: px[y, x] -= 14
    return px


def planks(seed, *shades):
    v = noise(seed, (4, 8, 16), (.4, .35, .25), sx=4, sy=1) * .75 + .12
    r = np.random.default_rng(seed)
    for k in range(4):
        v[k * 4:k * 4 + 4] += r.uniform(-.1, .1)
        v[k * 4 + 3] = 0
        x = (3 + k * 7) % N
        v[k * 4:k * 4 + 3, x] = .08
        v[k * 4 + 1, (x + 2) % N] = .15             # a nail
    return ramp(v, *shades)


def ore(seed, *gem):
    px = STONE.copy()
    r = np.random.default_rng(seed)
    for cx, cy in ((3, 3), (11, 2), (7, 8), (2, 12), (12, 11)):
        for dy in range(-1, 2):
            for dx in range(-1, 2):
                if abs(dx) + abs(dy) == 2 and r.random() < .6: continue
                px[(cy + dy) % N, (cx + dx) % N] = rgb(gem[0 if dy > 0 or dx > 0 else 2 if dy < 0 and dx <= 0 else 1])
    return px


def cloth(h):
    y, x = np.mgrid[0:N, 0:N]
    c = rgb(h)
    v = (noise(77) - .5) * 14 + np.where((x + y) % 4 < 2, 5, -5) + np.where(y % 4 == 3, -7, 0)
    return np.clip(c + v[..., None], 0, 255)


STONE = ramp(noise(3, (4, 8, 16), (.35, .35, .3)) * .9 + .05, "6b6f78", "777b84", "80848d", "8a8e97", "959aa2")
DIRT = ramp(noise(5, (8, 16), (.5, .5)), "5a3d28", "6b4a31", "79563a", "866143", "94704f")
GRASS = ramp(noise(8, (8, 16), (.45, .55)), "3f8a35", "4b9a3e", "57a847", "66b653", "78c462")
SAND = ramp(noise(11, (4, 8, 16), (.4, .3, .3)), "d3c08a", "dbca96", "e2d3a2", "e9dcae", "efe5bc")


def metal(shades, part):
    y, x = np.mgrid[0:N, 0:N]
    v = .62 - y / 40 + (noise(21, (4, 8), (.6, .4), sx=4) - .5) * .25
    if part == "top": v = v + .12
    if part == "bottom": v = v - .22
    px = bevel(ramp(v, *shades), 26, 34)
    for cx, cy in ((2, 2), (13, 2), (2, 13), (13, 13)):
        px[cy, cx] = rgb(shades[0])
        px[cy - 1, cx - 1] += 12
    return px


def grass_side():
    px = DIRT.copy()
    drop = [3, 4, 3, 2, 4, 5, 3, 3, 4, 2, 3, 5, 4, 3, 2, 4]
    for x, d in enumerate(drop):
        px[:d, x] = GRASS[:d, x]
        px[d - 1, x] = rgb("3f8a35")
        px[d, x] -= 18
    return px


def log_side():
    v = noise(31, (4, 8, 16), (.4, .35, .25), sx=1, sy=4) * .9
    v[:, 5] = v[:, 11] = 0
    return ramp(v, "4a3421", "59402a", "664b32", "74573b")


def rings(outer, *shades):
    y, x = np.mgrid[0:N, 0:N] - 7.5
    d = np.maximum(abs(x), abs(y)) * .55 + np.hypot(x, y) * .45 + (noise(33) - .5)
    px = ramp((d * .5 % 1), *shades)
    px[d > 6.6] = rgb(outer)
    return px


def leaves():
    v = noise(35, (8, 16), (.45, .55))
    t = tile(ramp(v, "275f27", "2f7030", "3b8039", "4a9244", "5ba351"))
    t[..., 3] = np.where(noise(36, (8, 16), (.4, .6)) < .27, 0, 255)
    t[t[..., 3] == 0, :3] = rgb("275f27")            # seen from far away it is no hole
    return t


def obsidian():
    v = noise(41, (4, 8), (.6, .4))
    px = ramp(v * .8, "120d1e", "1b1430", "271d42", "372a58", "5a4788")
    for x, y in ((4, 3), (5, 2), (12, 9), (11, 10), (2, 12)): px[y, x] = rgb("8f7cc4")
    return px


def glass(frame, streak, a):
    t = np.zeros((N, N, 4))
    t[..., :3], t[..., 3] = rgb(streak), a
    t[[0, -1], :, :3] = t[:, [0, -1], :3] = rgb(frame)
    t[[0, -1], :, 3] = t[:, [0, -1], 3] = 255
    for k in range(5):
        for x, y in ((3 + k, 7 - k), (9 + k, 13 - k)):
            t[y, x, :3], t[y, x, 3] = rgb("ffffff"), 255
    return t


def book_shelf():
    px = planks(51, "6e4f2c", "8a673b", "a07a48", "b38b55")
    r = np.random.default_rng(9)
    cols = ["b0413e", "3f6fb0", "4b9a55", "d0a53c", "7d53a8", "2f8f98", "c06a35"]
    for y0 in (1, 9):
        px[y0:y0 + 6, 1:15] = rgb("2f2115")
        x = 1
        while x < 15:
            w, h, c = int(r.integers(1, 4)), int(r.integers(4, 7)), rgb(cols[int(r.integers(len(cols)))])
            for xx in range(x, min(15, x + w)):
                px[y0 + 6 - h:y0 + 6, xx] = c - 22 * (xx == x + w - 1 and w > 1)
                px[y0 + 7 - h, xx] = c + 45
            x += w
    return px


def tnt(side):
    px = np.zeros((N, N, 3)) + rgb("c8402f")
    if not side:
        y, x = np.mgrid[0:N, 0:N]
        px[(x % 4 < 3) & (y % 4 < 3)] = rgb("d9d2c5") if side is None else rgb("e6e0d4")
        if side is None: px[(x % 4 == 1) & (y % 4 == 1)] = rgb("4a4a4a")
        return px
    px[:, ::4] = rgb("9b2c20"); px[:, 1::4] = rgb("dc5b48")
    px[5:11] = rgb("efeadf"); px[5] = px[10] = rgb("cfc8ba")
    for x0, l in ((1, ("###", ".#.", ".#.", ".#.")), (6, ("#..#", "##.#", "#.##", "#..#")), (12, ("###", ".#.", ".#.", ".#."))):
        for y, row in enumerate(l):
            for x, ch in enumerate(row):
                if ch == "#": px[6 + y, x0 + x] = rgb("2b2b2b")
    return px


def fire():
    y, x = np.mgrid[0:N, 0:N]
    h = np.array([5, 7, 10, 8, 6, 9, 13, 15, 12, 9, 7, 11, 13, 9, 6, 4])[x]
    up = N - 1 - y
    v = 1 - up / h
    t = tile(ramp(v, "d8431f", "ee6a22", "f89a2e", "fdc648", "fff0a0"))
    t[..., 3] = np.where(up < h, 255, 0)
    return t


def crate():
    px = planks(61, "7a5a33", "96713f", "ab834c", "bd955b")
    frame = [rgb("8b6636"), rgb("6b4c26")]
    for k in range(2):
        px[k, :] = px[:, k] = px[15 - k, :] = px[:, 15 - k] = frame[k]
    for k in range(2, 14):
        px[k, k] = px[k, 15 - k] = frame[0]
        if k < 13: px[k + 1, k] = px[k + 1, 15 - k] = frame[1]
    return px


def pillar(part):
    y, x = np.mgrid[0:N, 0:N]
    if part != "side": return bevel(ramp(.75 - np.maximum(abs(x - 7.5), abs(y - 7.5)) % 4 / 9, "b9b5ac", "cbc7be", "dad7cf", "e7e4dd"), 14, 22)
    v = .85 - (x % 4 == 0) * .55 - (x % 4 == 3) * .2
    return ramp(v + (noise(71) - .5) * .1, "b0aca3", "c5c1b8", "d8d5cd", "e8e5de")


def magma():
    px = stones(81, 7, 1.6, "ffb13b", "3a2320", "472b27", "55332d", "63403a")
    hot = (px == rgb("ffb13b")).all(2)
    px[hot & (noise(82) < .5)] = rgb("ee6a22")
    return px


KEY = {"g": "3f8a35", "G": "66b653", "d": "2f6c2a", "y": "f4d13d", "o": "e09a1f", "r": "d9343c", "R": "f06a63",
       "p": "a01f2c", "b": "a57850", "B": "c39a6e", "k": "7b5535", "w": "f3ecdd", "s": "d9cdb8", "t": "6b4a31", "T": "8a6443"}
FLOWER = ["................"] * 3
SPRITES = {
    13: FLOWER + [".....yy.yy......", "....yyyyyyy.....", ".....yyoyy......", "....yyoooyy.....", ".....yyoyy......",
                  "....yyygyyy.....", "......yg........", ".......g..gg....", "...gg..g.gGg....", "...gGg.ggGg.....",
                  "....gGggGg......", ".....ggGg.......", ".......g........"],
    12: FLOWER + ["......rrr.......", ".....rRRrr......", "....rRrprrr.....", "....rrpprRr.....", "....prrrRrr.....",
                  ".....prrrp......", "......ppp.......", ".......g........", ".......g.ggg....", "...ggg.ggGg.....",
                  "....gGgggg......", ".....gggG.......", ".......g........"],
    29: ["................"] * 6 + [".....bbbbb......", "....bBBbbbb.....", "...bBBbbbbkb....", "...bbbbbbbkb....", "...kkkkkkkkk....",
                                   "......sws.......", "......sws.......", "......sws.......", "......sws.......", "......sss......."],
    28: ["................"] * 6 + [".....rrrrr......", "....rwwrrrr.....", "...rrwwrrwwr....", "...rrrrrrwwr....", "...pppwpppppp...",
                                   "......sws.......", "......sws.......", "......sws.......", "......sws.......", "......sss......."],
    15: [".......G........", "......gGg.......", ".....gGGgd......", "....gGGgggd.....", "...gGgggGgd.....", "...ggggGGggd....",
         "..gGgggggggd....", "..gggdgggGgd....", "...ggddggggd....", "....dgdtggd.....", "......dtdd......", ".......tT.......",
         ".......tT.......", ".......tT.......", ".......tT.......", "......ttTT......"],
    11: [".......bB.......", ".......Bb.......", ".......bk.......", ".......bB......."] * 4,
}
# "Red" to "White", then the five after them, in the order of ClassiCube's list
CLOTH = ["cf3b37", "df7c2d", "e3cb3b", "8fcb3a", "3fae49", "34a98a", "4fc3c9", "4a94d8", "4166d0", "6550cf", "9150cc",
         "c44fc4", "e06c9f", "33363d", "8d9199", "eceef1", "eeb3c8", "2f6a3a", "79502f", "2b3f94", "2c8f98"]


def terrain():
    t = {0: tile(GRASS), 1: tile(STONE), 2: tile(DIRT), 3: tile(grass_side()),
         4: tile(planks(14, "7d5c34", "a07a48", "b48c55", "c39b63", "cfa970")),
         5: tile(bevel(ramp(noise(16) * .5 + .3, "8d9098", "9da0a8", "abaeb5", "b8bbc1"))),
         6: tile(bevel(ramp(noise(17) * .6 + .35, "8d9098", "9da0a8", "abaeb5", "b8bbc1", "c5c8cd"))),
         7: tile(bricks(ramp(noise(18), "8f4234", "9c4a3a", "a85443", "b35e4b"), rgb("b9aea2"), 4, 8, 4)),
         8: tile(tnt(True)), 9: tile(tnt(None)), 10: tile(tnt(False)),
         14: tile(ramp(noise(19, (4, 8), (.6, .4), sy=2), "2b56c8", "3161d2", "3a6cdc", "4a7ce6"), 170),
         16: tile(stones(20, 9, 1.1, "50535b", "6c7079", "7d818a", "8d9199", "9ca0a7")),
         17: tile(stones(22, 11, .9, "14151a", "2b2d34", "3d4048", "53565f", "6d717a")),
         18: tile(SAND), 19: tile(stones(24, 22, .6, "5d5a58", "76726f", "8a8582", "9c9793", "aea9a5")),
         20: tile(log_side()), 21: tile(rings("4a3421", "a98455", "b8935f", "c5a26e")), 22: leaves(),
         30: tile(ramp(noise(26, (4, 8), (.6, .4)), "c8330f", "e05a17", "f08526", "fbb03a")),
         32: tile(ore(27, "b98a1e", "f0c43c", "ffe98a")), 33: tile(ore(28, "a5785c", "d2a98c", "ecd0ba")), 34: tile(ore(29, "17181c", "2a2c32", "474a52")),
         35: tile(book_shelf()), 37: tile(obsidian()), 38: fire(),
         48: tile(ramp(noise(43, (8, 16), (.5, .5)), "8d8a2a", "c9c244", "d6d053", "e2dd68", "ece883")),
         49: glass("c9e2ea", "dff3f8", 0), 50: tile(ramp(noise(44) * .7 + .3, "d5e2ee", "e2ebf4", "eef4f9", "fafcfe")), 51: glass("9cc8ef", "8fc0ee", 175),
         52: tile(bricks(STONE + 8, rgb("565a63"), 8, 16, 8)), 53: tile(crate()),
         54: tile(bricks(ramp(noise(45) * .4 + .5, "d8dde0", "e4e8ea", "eff2f3", "f8fafa"), rgb("a9b2b8"), 8, 8, 0)), 86: tile(magma())}
    moss = stones(20, 9, 1.1, "50535b", "6c7079", "7d818a", "8d9199", "9ca0a7")
    grown = noise(23, (4, 8, 16), (.5, .3, .2)) > .56
    moss[grown] = ramp(noise(25), "37642f", "447a38", "538c44")[grown]
    t[36] = tile(moss)
    sandstone = SAND * np.array([.95, .93, .88])
    cut = sandstone.copy(); cut[[4, 11]] -= 34; cut[[5, 12]] += 10; cut[15] -= 26
    t[25], t[41], t[57] = tile(bevel(sandstone, 10, 18)), tile(cut), tile(sandstone - 12)
    for k, part in enumerate(("top", "side", "bottom")):
        t[23 + 16 * k] = tile(metal(("9aa0a8", "b9bec5", "cdd1d6", "dfe2e6", "f1f3f5"), part))
        t[24 + 16 * k] = tile(metal(("b57d12", "dca421", "f0c23a", "f9d85f", "fff0a3"), part))
        t[26 + 16 * k] = tile(pillar(part))
    for i, h in enumerate(CLOTH): t[64 + i] = tile(cloth(h))
    for i, rows in SPRITES.items(): t[i] = picture(rows, KEY)
    im = np.zeros((256, 256, 4))
    im[..., :3] = rgb("4a4d57")
    for i, px in t.items(): im[i // 16 * N:i // 16 * N + N, i % 16 * N:i % 16 * N + N] = px
    return im


# ── the rest of the pack ──────────────────────────────────────────────
def letters():
    im = np.zeros((128, 128, 4))
    inc = os.path.join(HERE, "..", "..", "..", "..", "include")
    hexes = lambda t: [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})\b", t)]
    flat = hexes(open(os.path.join(inc, "font8x8.h")).read().split("font8x8[", 1)[1])
    rows = [flat[c * 8:c * 8 + 8] for c in range(256)]
    for i, r in re.findall(r"\{0x([0-9A-Fa-f]{2}),\{(.*?)\}\}", open(os.path.join(inc, "font8x8_ext.h")).read()):
        rows[int(i, 16)] = hexes(r)
    for c in range(256):
        px = np.array([[v >> (7 - x) & 1 for x in range(8)] for v in rows[c]])
        used = np.flatnonzero(px.any(0))
        if len(used): px = np.roll(px, -used[0], 1)       # the game leaves the room between letters itself
        im[c // 16 * 8:c // 16 * 8 + 8, c % 16 * 8:c % 16 * 8 + 8] = px[..., None] * 255.
    return im


def panel(w, h, top, bottom, edge, light):
    """A rounded button with a soft light at the top."""
    t = np.zeros((h, w, 4))
    k = np.linspace(0, 1, h)[:, None, None]
    t[..., :3], t[..., 3] = rgb(top) * (1 - k) + rgb(bottom) * k, 255
    t[1, 1:-1, :3] = rgb(light)
    t[[0, -1], :, :3] = t[:, [0, -1], :3] = rgb(edge)
    t[[0, 0, -1, -1], [0, -1, 0, -1], 3] = 0
    return t


def gui():
    im = np.zeros((256, 256, 4))
    bar = panel(182, 22, "2a3142", "1d2331", "0e121b", "4a556e")
    bar[..., 3] = np.where(bar[..., 3] > 0, 205, 0)
    for i in range(9):                                    # nine places
        bar[3:19, 3 + i * 20:19 + i * 20, :3] = rgb("3a4358")
        bar[3:19, 3 + i * 20:19 + i * 20, 3] = 150
    im[0:22, 0:182] = bar
    sel = np.zeros((22, 24, 4))                           # around the chosen one
    for k, h in ((0, "0e121b"), (1, "ffffff"), (2, "8fc0ff")):
        sel[k, k:24 - k] = sel[21 - k, k:24 - k] = [*rgb(h), 255]
        sel[k:22 - k, k] = sel[k:22 - k, 23 - k] = [*rgb(h), 255]
    im[22:44, 0:24] = sel
    im[46:66, 0:200] = panel(200, 20, "333845", "2a2f3a", "161920", "434957")       # off
    im[66:86, 0:200] = panel(200, 20, "56627c", "3f4960", "161c2a", "8592b0")       # a button
    im[86:106, 0:200] = panel(200, 20, "5b9bf0", "3a74d0", "17305e", "a8cdff")      # the mouse is on it
    return im


def icons():
    im = np.zeros((256, 256, 4))
    im[7, 3:12] = im[3:12, 7] = 255                       # the cross in the middle of the screen
    return im


def person():
    """The player's skin, 64x32: a face, a HavenDOS blue jumper, grey trousers."""
    im = np.zeros((32, 64, 4))
    def box(x, y, w, h, c, n=9):
        r = np.random.default_rng(x * 64 + y)
        im[y:y + h, x:x + w, :3] = np.clip(rgb(c) + r.uniform(-n, n, (h, w, 1)), 0, 255)
        im[y:y + h, x:x + w, 3] = 255
    skin, hair, jumper, trousers, shoe = "e0b08c", "4a3324", "3d7ee0", "3b4252", "23262e"
    box(0, 0, 32, 16, skin)
    box(8, 0, 8, 8, hair); box(16, 0, 8, 8, skin)
    for x, d in ((0, 5), (8, 2), (16, 5), (24, 7)): box(x, 8, 8, d, hair)
    box(8, 10, 1, 1, hair); box(15, 10, 1, 1, hair)
    for x in (9, 13):                                      # eyes and mouth
        im[12, x:x + 2, :3] = 250
        im[12, x + (x == 9), :3] = rgb("2f62b8")
    im[14, 10:14, :3] = rgb("a8654d")
    box(16, 16, 24, 16, jumper); box(20, 16, 8, 1, skin)
    box(22, 24, 4, 1, "cfe2ff", 0); box(22, 22, 1, 5, "cfe2ff", 0); box(25, 22, 1, 5, "cfe2ff", 0)      # an H
    box(40, 16, 16, 16, jumper); box(40, 26, 16, 6, skin); box(48, 16, 4, 4, skin)
    box(0, 16, 16, 16, trousers); box(0, 29, 16, 3, shoe); box(8, 16, 4, 4, shoe)
    return im


def clouds():
    r = np.random.default_rng(4)
    y, x = np.mgrid[0:64, 0:64]
    v = np.zeros((64, 64))
    for f in range(1, 9):
        for g in range(-8, 9):
            v += np.cos(2 * np.pi * (x * f + y * g) / 64 + r.random() * 6.3) / (f * f + g * g) ** .75
    im = np.zeros((256, 256, 4))
    im[..., :3] = 255
    im[..., 3] = np.kron(v > np.quantile(v, .68), np.ones((4, 4))) * 255
    return im


def rain():
    im = np.zeros((256, 64, 4))
    r = np.random.default_rng(5)
    for _ in range(90):
        x, y, n = int(r.integers(64)), int(r.integers(256)), int(r.integers(8, 22))
        for k in range(n): im[(y + k) % 256, x] = [96, 140, 225, 60 + 150 * k / n]
    return im


def snow():
    im = np.zeros((256, 64, 4))
    r = np.random.default_rng(6)
    for _ in range(170):
        x, y = int(r.integers(64)), int(r.integers(256))
        for dx, dy, a in ((0, 0, 255), (1, 0, 130), (0, 1, 130), (-1, 0, 130), (0, -1, 130)): im[(y + dy) % 256, (x + dx) % 64] = [255, 255, 255, a]
    return im


def particles():
    im = np.zeros((128, 128, 4))
    im[14:16, 2:5] = [110, 155, 235, 255]                 # a drop that hits the ground
    im[14, 2, 3] = im[14, 4, 3] = 0
    return im


# ── sounds ────────────────────────────────────────────────────────────
RATE = 22050


def hiss(r, n, low, high):
    """Noise between two frequencies."""
    f = np.fft.rfft(r.normal(size=n))
    hz = np.fft.rfftfreq(n, 1 / RATE)
    f *= 1 / (1 + (low / np.maximum(hz, 1)) ** 4) / (1 + (hz / high) ** 4)
    v = np.fft.irfft(f, n)
    return v / abs(v).max()


def sound(kind, step, k):
    r = np.random.default_rng([len(kind), sum(map(ord, kind)), step, k])
    n = int(RATE * (.16 if step else .26))
    t = np.arange(n) / RATE
    tune = r.uniform(.92, 1.08)
    def thud(hz, fall): return np.sin(2 * np.pi * hz * tune * (t - t * t * 1.2)) * np.exp(-t * fall)
    def grains(count, low, high, long):                    # many little crunches
        v = np.zeros(n)
        for at in np.sort(r.uniform(0, .5 * n, count)).astype(int):
            m = min(n - at, int(RATE * long))
            v[at:at + m] += hiss(r, m, low, high) * np.exp(-np.arange(m) / m * 5) * r.uniform(.4, 1) * (1 - at / n)
        return v
    if kind == "wood":     v = thud(190, 38) + .55 * thud(430, 55) + .3 * hiss(r, n, 500, 2500) * np.exp(-t * 70)
    elif kind == "stone":  v = .55 * thud(260, 60) + .8 * hiss(r, n, 700, 3800) * np.exp(-t * 48) + .3 * grains(3, 900, 4000, .02)
    elif kind == "gravel": v = grains(16, 500, 4200, .03) + .25 * thud(130, 45)
    elif kind == "grass":  v = grains(11, 900, 6000, .035) * .8 + .2 * thud(110, 45)
    elif kind == "sand":   v = hiss(r, n, 1200, 6500) * np.exp(-t * 20) * np.minimum(1, t * 120) + .4 * grains(8, 900, 5000, .03)
    elif kind == "snow":   v = grains(9, 500, 2600, .05) + .3 * hiss(r, n, 600, 2000) * np.exp(-t * 25)
    elif kind == "cloth":  v = hiss(r, n, 150, 1100) * np.exp(-t * 28) * np.minimum(1, t * 200) + .3 * thud(95, 40)
    else:                                                  # glass: it rings, and falls in pieces
        n = int(RATE * .42); t = np.arange(n) / RATE
        v = .7 * hiss(r, n, 2500, 9000) * np.exp(-t * 26)
        for _ in range(9):
            at, hz = r.uniform(0, .16), r.uniform(2300, 6400)
            v += .35 * np.sin(2 * np.pi * hz * t) * np.exp(-np.maximum(t - at, 0) * r.uniform(25, 50)) * (t > at)
    v *= np.minimum(1, (len(v) - np.arange(len(v))) / 300)
    b = io.BytesIO()
    with wave.open(b, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes((v / abs(v).max() * 23000).astype("<i2").tobytes())
    return b.getvalue()


def png(a):
    b = io.BytesIO()
    Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA").save(b, "PNG")
    return b.getvalue()


def pack(name, files):
    with zipfile.ZipFile(os.path.join(OUT, name), "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in sorted(files):
            z.writestr(zipfile.ZipInfo(f, (2026, 12, 24, 0, 0, 0)), files[f], zipfile.ZIP_DEFLATED)
    print("%s: %d files, %d KB" % (name, len(files), os.path.getsize(os.path.join(OUT, name)) // 1024))


if __name__ == "__main__":
    art = {"terrain": terrain(), "default": letters(), "gui": gui(), "icons": icons(), "char": person(),
           "clouds": clouds(), "rain": rain(), "snow": snow(), "particles": particles()}
    art["gui_classic"] = art["gui"]
    pack("default.zip", {k + ".png": png(v) for k, v in art.items()})
    s = {}
    for kind in ("wood", "stone", "gravel", "grass", "sand", "snow", "cloth", "glass"):
        for k in (1, 2, 3):
            s["dig_%s%d.wav" % (kind, k)] = sound(kind, 0, k)
            if kind != "glass": s["step_%s%d.wav" % (kind, k)] = sound(kind, 1, k)
    pack("sounds.zip", s)
