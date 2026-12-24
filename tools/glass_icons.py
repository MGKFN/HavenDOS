#!/usr/bin/env python3
"""glass_icons.py -- every HavenDOS app icon, as glass (v0.9.20.2).

Kyan, 23 Dec: "the icons arent liquid glass and are looking litterly AI
2022", and four pictures of what is liked. What those have in common:

  - a calm tile of white glass with a thin bright rim
  - a few big, simple shapes, no small symbols
  - each shape is a sheet of coloured glass: the light runs through it from
    one colour to another, and where two sheets lie over each other their
    colours MIX
  - a fine bright line where an edge catches the light, and a soft shadow
    in the shape's own colour

All drawings are our own.

    python3 tools/glass_icons.py [id ...]   writes tools/assets/coloricons
    python3 tools/make_color_icons.py       packs them into the kernel

For an app of your own (the App Library):

    from glass_icons import Icon, rr, disc, poly, line
    ic = Icon()                               # Icon("ink"), Icon("blue"), ...
    ic.glass(rr(60, 60, 150, 200, 24), "#38c6ff", "#1450ff")
    ic.glass(rr(110, 90, 200, 210, 24), "#7dff9c", "#0a9f4a")
    ic.save("icon.png")                       # 256 x 256, transparent corners

Places are in 256ths of the icon; the tile runs from 9 to 247, and shapes
look best between 48 and 208.
"""
import functools
import math
import os
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "assets", "coloricons")
FONT = os.path.join(HERE, "assets", "plexsans-600.ttf")
S = 256
SS = 4


# ── shapes: masks, S*SS across, 0..255 ─────────────────────────────────

def _new():
    m = Image.new("L", (S * SS, S * SS), 0)
    return m, ImageDraw.Draw(m)


def _p(pts):
    return [(x * SS, y * SS) for x, y in pts]


def rr(x0, y0, x1, y1, r):
    m, d = _new()
    d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], radius=r * SS, fill=255)
    return m


def disc(cx, cy, r, ry=None):
    m, d = _new()
    ry = r if ry is None else ry
    d.ellipse([(cx - r) * SS, (cy - ry) * SS, (cx + r) * SS, (cy + ry) * SS], fill=255)
    return m


def soften(m, r):
    """The same shape with its corners rounded by about r."""
    if r <= 0:
        return m
    b = m.filter(ImageFilter.GaussianBlur(r * SS * 0.62))
    return b.point(lambda v: 0 if v < 118 else 255 if v > 138 else (v - 118) * 255 // 20)


def poly(pts, r=0):
    m, d = _new()
    d.polygon(_p(pts), fill=255)
    return soften(m, r)


def line(pts, w, closed=False):
    """A tube w wide along the points, with round ends and corners."""
    m, d = _new()
    if closed:
        pts = list(pts) + [pts[0]]
    d.line(_p(pts), fill=255, width=int(w * SS))
    for x, y in pts:
        d.ellipse([(x - w / 2) * SS, (y - w / 2) * SS, (x + w / 2) * SS, (y + w / 2) * SS], fill=255)
    return m


def arc_pts(cx, cy, r, a0, a1, n=48):
    """Points on a circle; degrees, 0 at the top, clockwise."""
    return [(cx + r * math.sin(math.radians(a0 + (a1 - a0) * i / n)),
             cy - r * math.cos(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def ring(cx, cy, r, w):
    return minus(disc(cx, cy, r + w / 2), disc(cx, cy, r - w / 2))


def wedge(cx, cy, r, a0, a1, soft=6):
    return poly([(cx, cy)] + arc_pts(cx, cy, r, a0, a1), soft)


def text(s, size, cx, cy):
    m, d = _new()
    f = ImageFont.truetype(FONT, int(size * SS))
    b = d.textbbox((0, 0), s, font=f)
    d.text((cx * SS - (b[0] + b[2]) / 2, cy * SS - (b[1] + b[3]) / 2), s, font=f, fill=255)
    return m


def plus(*ms):
    out = ms[0]
    for m in ms[1:]:
        out = ImageChops.lighter(out, m)
    return out


def minus(a, b):
    return ImageChops.subtract(a, b)


def both(a, b):
    return ImageChops.darker(a, b)


def turn(m, deg, cx=128, cy=128):
    """Turned clockwise about (cx, cy)."""
    return m.rotate(-deg, Image.BICUBIC, center=(cx * SS, cy * SS))


# ── colours ────────────────────────────────────────────────────────────

def rgb(c):
    c = c.lstrip("#")
    return np.array([int(c[i:i + 2], 16) for i in (0, 2, 4)], np.float32) / 255.0


def _zoom(m, z):
    """The mask z times as big, about the middle."""
    if z == 1:
        return m
    c = S * SS / 2.0
    return m.transform(m.size, Image.AFFINE, (1 / z, 0, c - c / z, 0, 1 / z, c - c / z), Image.BICUBIC)


def _down(m):
    return np.asarray(m.resize((S, S), Image.BOX), np.float32) / 255.0


def _blur(a, r):
    im = Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(r)), np.float32) / 255.0


def _shift(a, dx, dy):
    out = np.zeros_like(a)
    out[max(0, dy):S + min(0, dy), max(0, dx):S + min(0, dx)] = \
        a[max(0, -dy):S - max(0, dy), max(0, -dx):S - max(0, dx)]
    return out


@functools.lru_cache(None)
def squircle(box, n=4.5):
    c = (np.arange(S * SS, dtype=np.float32) + 0.5) / SS - S / 2.0
    q = np.abs(c / (box / 2.0)) ** n
    m = (q[None, :] + q[:, None] <= 1).astype(np.uint8) * 255
    return np.asarray(Image.fromarray(m).resize((S, S), Image.BOX), np.float32) / 255.0


Y, X = np.mgrid[0:S, 0:S].astype(np.float32) / (S - 1)
# tile: top, bottom, and how much its rim stands out
TILES = {
    "white": ("#ffffff", "#e9ebf0"),
    "ink":   ("#3d434f", "#14171e"),
    "blue":  ("#5b8cff", "#1f4fe0"),
    "night": ("#4a3fb4", "#17123f"),
    "sky":   ("#8fd6ff", "#3a8df2"),
    "green": ("#4fd18a", "#128a4c"),
}


class Icon:
    """tile: a name from TILES, or None for a thing with its own outline.
    zoom: every shape that much bigger, about the middle."""

    def __init__(self, tile="white", zoom=1.0):
        self.tile = tile
        self.zoom = zoom
        self.occ = np.zeros((S, S), np.float32)          # where glass lies already
        self.a = np.zeros((S, S), np.float32)            # alpha, for tile None
        if tile is None:
            self.px = np.ones((S, S, 3), np.float32)
            return
        t, b = (rgb(c) for c in TILES[tile])
        f = np.clip(Y * 1.1 - 0.05, 0, 1)[..., None]
        self.px = np.repeat(t[None, None] * (1 - f) + b[None, None] * f, 1, 0).astype(np.float32)

    def _over(self, cov, col):
        c = np.clip(cov, 0, 1)
        if self.tile is None:
            na = c + self.a * (1 - c)
            k = np.where(na > 1e-4, c / np.maximum(na, 1e-4), 0)[..., None]
            self.px = self.px * (1 - k) + col * k
            self.a = na
        else:
            self.px = self.px * (1 - c[..., None]) + col * c[..., None]

    def glass(self, m, c0, c1=None, ang=120, a=0.93, mixing=0.85, shadow=0.34, lift=7, edge=1.0):
        """A sheet of glass in the shape m, from colour c0 to c1 along `ang`
        (degrees, 0 = to the right, 90 = down). a: how solid it is;
        mixing: how much of what lies under it colours the overlap."""
        m = _zoom(m, self.zoom)
        cov = _down(m)
        k0, k1 = rgb(c0), rgb(c1 or c0)
        th = math.radians(ang)
        t = X * math.cos(th) + Y * math.sin(th)
        inside = cov > 0.5
        if not inside.any():
            return self
        lo, hi = t[inside].min(), t[inside].max()
        t = np.clip((t - lo) / max(hi - lo, 1e-3), 0, 1)
        t = t * t * (3 - 2 * t) * 0.6 + t * 0.4
        col = k0 * (1 - t[..., None]) + k1 * t[..., None]
        if shadow:
            sh = _blur(_shift(cov, 0, lift), lift * 1.1)
            tint = k1 * 0.45 if self.tile in ("white", None) else k1 * 0.12
            self._over(sh * (1 - cov) * shadow, tint)
        # where it lies over other glass, the two colours filter each other
        under = self.px
        mult = np.clip(under * col, 0, 1)
        peak = mult.max(2, keepdims=True); want = np.maximum(col.max(2, keepdims=True) * 0.78, 0.25)
        mult = np.clip(mult * np.clip(want / np.maximum(peak, 0.05), 1, 1.6), 0, 1)
        o = (self.occ * mixing)[..., None]
        body = col * (1 - o) + mult * o
        self._over(cov * (a + (1 - a) * self.occ), body)
        # light: a glow falling in from the top left, depth towards the bottom
        deep = np.clip(cov - _blur(cov, 9), 0, 1)
        self._over(cov * np.clip(deep * 1.4, 0, 1) * np.clip(1.15 - (X + Y), 0, 1) * 0.55, np.ones(3, np.float32))
        self._over(cov * np.clip(deep * 1.4, 0, 1) * np.clip((X + Y) - 0.95, 0, 1) * 0.30, k1 * 0.35)
        # the edge: a fine bright line, strongest at the top left, back again at the bottom right
        rim = np.clip(cov - _down(m.filter(ImageFilter.MinFilter(2 * int(1.9 * SS) + 1))), 0, 1)
        fall = np.clip(0.30 + np.abs(X + Y - 1.0) * 0.95, 0, 1) * np.where(X + Y < 1, 1.0, 0.72)
        lit = 1 - (1 - np.maximum(k0, k1)) * 0.38
        self._over(rim * fall * edge, lit)
        self.occ = np.maximum(self.occ, cov)
        return self

    def flat(self, m, c, a=1.0):
        """Plain paint on top: eyes, digits, clock hands."""
        self._over(_down(_zoom(m, self.zoom)) * a, rgb(c))
        return self

    def frost(self, m, a0=0.92, a1=0.55, shadow=0.30):
        """White glass, for the tiles that are coloured themselves."""
        m = _zoom(m, self.zoom)
        cov = _down(m)
        self._over(_blur(_shift(cov, 0, 7), 8) * (1 - cov) * shadow, np.zeros(3, np.float32))
        y0, y1 = np.where(cov.max(1) > 0.5)[0][[0, -1]]
        f = np.clip((Y * (S - 1) - y0) / max(1, y1 - y0), 0, 1)
        self._over(cov * (a0 + (a1 - a0) * f), np.ones(3, np.float32))
        rim = np.clip(cov - _down(m.filter(ImageFilter.MinFilter(2 * int(1.7 * SS) + 1))), 0, 1)
        self._over(rim * np.clip(0.35 + np.abs(X + Y - 1), 0, 1), np.ones(3, np.float32))
        self.occ = np.maximum(self.occ, cov)
        return self

    def image(self):
        if self.tile is None:
            a = self.a
        else:
            m, inner, deep = squircle(238), squircle(233), squircle(206)
            edge = np.clip(m - inner, 0, 1)
            glow = _blur(np.clip(m - deep, 0, 1), 8)
            if self.tile == "white":
                self._over(glow * np.clip(Y - 0.35, 0, 1) * 0.16, rgb("#5a6272"))
                self._over(edge * (0.20 + 0.45 * Y), rgb("#9aa3b2"))
                ln = np.clip(inner - squircle(228), 0, 1)
                self._over(ln * 0.95, np.ones(3, np.float32))
            else:
                self._over(glow * np.clip(0.6 - Y, 0, 1) * 0.40, np.ones(3, np.float32))
                self._over(glow * np.clip(Y - 0.65, 0, 1) * 0.35, np.ones(3, np.float32))
                self._over(edge * np.clip(0.30 + np.abs(X + Y - 1) * 0.9, 0, 0.95), np.ones(3, np.float32))
            a = m
        out = np.dstack([np.clip(self.px, 0, 1), np.clip(a, 0, 1)])
        im = Image.fromarray((out * 255 + 0.5).astype(np.uint8), "RGBA")
        if self.tile:
            base = Image.new("RGBA", (S, S), (0, 0, 0, 0))         # a hair of shade, so white shows on white
            halo = np.clip(_blur(_shift(squircle(238), 0, 2), 2.2), 0, 1) * 0.30
            base.putalpha(Image.fromarray((halo * 255).astype(np.uint8)))
            base.alpha_composite(im)
            im = base
        return im

    def save(self, path):
        self.image().save(path)


# ── the drawings ───────────────────────────────────────────────────────
DRAW = {}


def icon(*names, tile="white", zoom=1.1):
    def deco(fn):
        for n in names:
            DRAW[n] = (fn, tile, 1.0 if tile is None else zoom)
        return fn
    return deco


@icon("shell", tile="ink")
def d_shell(i):
    i.glass(line([(66, 78), (116, 128), (66, 178)], 30), "#5effa1", "#0bbf6a")
    i.glass(line([(118, 180), (194, 180)], 26), "#ffffff", "#b9c6da", a=.9)


@icon("edit")
def d_edit(i):
    for k, (w, a, b) in enumerate(((204, "#5fe0ff", "#1f9bff"), (182, "#3fb1ff", "#1f66ff"), (150, "#4f7dff", "#2a2fe0"))):
        i.glass(rr(52, 56 + k * 48, w, 108 + k * 48, 20), a, b, ang=20)
    i.glass(turn(plus(rr(168, 74, 200, 176, 9), poly([(168, 170), (200, 170), (184, 208)], 5)), 38, 184, 140), "#ffc94a", "#ff6a1f", ang=70, mixing=.25)


@icon("calc")
def d_calc(i):
    i.glass(disc(92, 92, 46), "#aab4c4", "#6b7688")
    i.glass(disc(164, 92, 46), "#c3cbd8", "#808b9d")
    i.glass(disc(92, 164, 46), "#c3cbd8", "#808b9d")
    i.glass(disc(164, 164, 46), "#ffc247", "#ff6f0f", mixing=.3)
    w = "#ffffff"
    i.flat(plus(line([(68, 86), (102, 86)], 9), line([(85, 69), (85, 103)], 9)), w)
    i.flat(line([(154, 86), (188, 86)], 9), w)
    i.flat(plus(line([(73, 160), (97, 184)], 9), line([(97, 160), (73, 184)], 9)), w)
    i.flat(plus(line([(154, 164), (188, 164)], 9), line([(154, 181), (188, 181)], 9)), w)


def folder(i, x0, y0, x1, y1, c, sheet=True):
    w = x1 - x0
    i.glass(plus(rr(x0, y0, x0 + w * .50, y0 + 60, 18), rr(x0, y0 + 22, x1, y1 - 8, 20)), c[0], c[1])
    if sheet:
        i.glass(rr(x0 + 16, y0 + 38, x1 - 16, y1 - 30, 12), "#ffffff", "#dfe8f6", a=.95, mixing=0, shadow=.2)
    i.occ[:] = 0
    i.glass(rr(x0, y0 + 60, x1, y1, 22), c[2], c[3], a=.84, ang=90)


@icon("files", zoom=1.02)
def d_files(i):
    """Kyan: "file manager also an icon that windows and mac has combi off":
    the yellow folder of the one, a friendly face like the other's."""
    folder(i, 42, 46, 214, 206, ("#ffb52e", "#f28a00", "#ffdf5e", "#ffb01f"))
    i.flat(plus(line([(100, 132), (100, 148)], 12), line([(156, 132), (156, 148)], 12)), "#6b3d00")
    i.flat(line(arc_pts(128, 140, 40, 134, 226), 9), "#6b3d00")


@icon("_folder", tile=None)
def d_folder(i):
    folder(i, 16, 28, 240, 230, ("#3fa4ff", "#1463e6", "#8fdcff", "#2f96ff"))


@icon("todo")
def d_todo(i):
    i.glass(disc(118, 132, 74), "#ffcf5a", "#ff7a1a")
    i.glass(line([(84, 134), (112, 164), (190, 72)], 30), "#ff7ac2", "#ff2f5f", ang=0)


@icon("stopwatch")
def d_stopwatch(i):
    i.glass(plus(rr(110, 34, 146, 64, 9), turn(rr(118, 40, 138, 64, 7), 42, 128, 138)), "#8d97a8", "#5d6778")
    i.glass(disc(128, 138, 76), "#ffd05a", "#ff7a1a")
    i.glass(wedge(128, 138, 76, 0, 120), "#ff6a4a", "#ff1f4f")
    i.flat(disc(128, 138, 9), "#ffffff")


@icon("clock")
def d_clock(i):
    i.glass(disc(128, 128, 82), "#6fd2ff", "#2b55ff")
    i.glass(line([(128, 128), (128, 74)], 17), "#ffffff", "#eaf1ff", mixing=0, shadow=.35, lift=4)
    i.glass(line([(128, 128), (166, 150)], 17), "#ffffff", "#eaf1ff", mixing=0, shadow=.35, lift=4)
    i.flat(disc(128, 128, 12), "#ff9f1a")


@icon("_history")
def d_history(i):
    i.glass(line(arc_pts(128, 132, 66, -60, 250), 26), "#8fb4ff", "#4d5bf0")
    i.glass(poly([(44, 62), (112, 74), (58, 122)], 7), "#4d8dff", "#2f3fe0")
    i.glass(line([(128, 96), (128, 134), (156, 152)], 18), "#ffb34a", "#ff6a1f")


@icon("retro")
def d_retro(i):
    i.glass(rr(84, 164, 172, 208, 14), "#cdbf9f", "#97876a")
    i.glass(rr(44, 46, 212, 184, 26), "#f3e8cf", "#cbb892", ang=90)
    i.occ[:] = 0
    i.glass(rr(62, 64, 194, 158, 18), "#2f7d6b", "#0c2f33", ang=60)
    i.glass(line([(84, 92), (100, 108), (84, 124)], 11), "#a8ffcf", "#3bff9a", mixing=0, shadow=0)
    i.glass(line([(114, 126), (140, 126)], 11), "#a8ffcf", "#3bff9a", mixing=0, shadow=0)


@icon("system")
def d_system(i):
    i.glass(rr(54, 122, 102, 204, 18), "#7ff0c1", "#13b981")
    i.glass(rr(88, 84, 136, 204, 18), "#62d5ff", "#1c84ff")
    i.glass(rr(122, 104, 170, 204, 18), "#a58bff", "#5a3bff")
    i.glass(rr(156, 52, 204, 204, 18), "#ff8fd0", "#ff3f7f")


@icon("neofetch", "guide")
def d_info(i, guide=False):
    i.glass(disc(128, 128, 80), "#6fd8ff", "#1f6bff")
    i.flat(plus(disc(128, 86, 14), line([(128, 122), (128, 176)], 24)), "#ffffff")


@icon("guide")
def d_guide(i):
    i.glass(disc(128, 128, 80), "#7fdcff", "#1f5dff")
    i.glass(disc(178, 176, 34), "#ffb0e0", "#d03fff")
    i.flat(text("?", 118, 122, 124), "#ffffff")


def person(x, y, k):
    return plus(disc(x, y - 44 * k, 30 * k), both(disc(x, y + 48 * k, 58 * k, 62 * k), rr(0, 0, 256, y + 46 * k, 12)))


@icon("users")
def d_users(i):
    i.glass(person(158, 132, 1.0), "#c59bff", "#7a3bff")
    i.glass(person(100, 146, 1.12), "#6fd8ff", "#1f78ff")


@icon("_user")
def d_user(i):
    i.glass(disc(128, 90, 40), "#8fe3ff", "#2f9bff")
    i.glass(both(disc(128, 208, 80, 78), rr(0, 0, 256, 204, 16)), "#5fb8ff", "#1f4fff")


@icon("install")
def d_install(i):
    i.glass(rr(48, 142, 208, 208, 24), "#ffb27a", "#ff6a2a")
    i.glass(plus(rr(106, 44, 150, 128, 12), poly([(70, 112), (186, 112), (128, 176)], 9)), "#ff6f8f", "#f0203f", ang=90)


@icon("selftest")
def d_selftest(i):
    shield = poly([(128, 40), (200, 66), (200, 128), (176, 178), (128, 214), (80, 178), (56, 128), (56, 66)], 14)
    i.glass(shield, "#8ff5b0", "#12b25a")
    i.glass(both(shield, rr(128, 0, 256, 256, 0)), "#4fd98a", "#0a8f4a", shadow=0, edge=0)
    i.flat(line([(96, 128), (120, 152), (164, 100)], 17), "#ffffff")


@icon("disk")
def d_disk(i):
    i.glass(disc(128, 128, 82), "#dfe7f2", "#9fadc2")
    i.glass(wedge(128, 128, 82, 0, 140), "#5fd0ff", "#1f6bff", mixing=.3)
    i.glass(wedge(128, 128, 82, 140, 232), "#ffc25a", "#ff7a1f", mixing=.12)
    i.occ[:] = 0
    i.glass(disc(128, 128, 30), "#ffffff", "#e4e9f1", mixing=0)


@icon("_hdd")
def d_hdd(i):
    i.glass(rr(46, 60, 210, 156, 26), "#dbe4f0", "#9aa9bf", ang=90)
    i.glass(rr(46, 116, 210, 200, 26), "#8fa3bf", "#56687f", ang=90)
    i.flat(disc(178, 160, 11), "#4dff9a")
    i.flat(line([(76, 160), (124, 160)], 10), "#ffffff", .85)


@icon("_usbdrive")
def d_usb(i):
    i.glass(rr(94, 38, 162, 100, 10), "#e3eaf4", "#a5b3c8")
    i.flat(plus(rr(110, 56, 122, 72, 3), rr(134, 56, 146, 72, 3)), "#5b6980")
    i.occ[:] = 0
    i.glass(rr(76, 86, 180, 216, 26), "#a79bff", "#4a35f0")
    i.flat(disc(128, 180, 10), "#ffffff")


@icon("events")
def d_events(i):
    i.glass(rr(48, 54, 156, 104, 25), "#ffa3dc", "#ff4f9f", ang=0)
    i.glass(rr(76, 94, 208, 150, 28), "#b79bff", "#6a35ff", ang=0)
    i.glass(rr(54, 140, 172, 194, 27), "#7fd2ff", "#2f6fff", ang=0)


@icon("images", zoom=1.04)
def d_images(i):
    i.glass(disc(172, 84, 32), "#ffe27a", "#ffa41f")
    frame = rr(42, 40, 214, 212, 34)
    i.glass(both(frame, poly([(78, 220), (164, 104), (250, 220)], 12)), "#7ff0b0", "#10a870")
    i.glass(both(frame, poly([(6, 220), (100, 78), (194, 220)], 14)), "#6fd2ff", "#2362ff")


@icon("applib")
def d_applib(i):
    sq = rr(98, 44, 158, 136, 28)
    for k, (a, b) in enumerate((("#ff8f7a", "#ff3b4f"), ("#ffd95a", "#ff9a1f"), ("#8ff09a", "#1fb85f"), ("#7fc8ff", "#2f62ff"))):
        i.glass(turn(sq, 45 + 90 * k), a, b, ang=45 + 90 * k)


@icon("_app")
def d_app(i):
    i.glass(rr(52, 52, 156, 156, 30), "#9fdcff", "#3f8cff")
    i.glass(rr(100, 100, 204, 204, 30), "#c9b0ff", "#7a4fff")


@icon("settings")
def d_settings(i):
    teeth = plus(*[turn(rr(108, 38, 148, 90, 11), a) for a in range(0, 360, 45)])
    i.glass(minus(plus(teeth, disc(128, 128, 68)), disc(128, 128, 30)), "#c5cfdd", "#64728a")
    i.glass(ring(128, 128, 38, 20), "#7fb8ff", "#2f62ff")


@icon("calendar")
def d_calendar(i):
    i.glass(rr(48, 84, 208, 210, 26), "#f4f7fb", "#cfd8e6", mixing=0)
    i.occ[:] = 0
    i.glass(rr(48, 48, 208, 108, 26), "#ff8a6f", "#f5243f", ang=0)
    i.flat(plus(line([(92, 40), (92, 66)], 13), line([(164, 40), (164, 66)], 13)), "#ffffff")
    i.flat(plus(*[rr(70 + c * 33, 124 + r * 38, 90 + c * 33, 144 + r * 38, 7) for r in range(2) for c in range(4)]), "#9aa8bd")
    i.glass(rr(128, 116, 166, 152, 12), "#ffb35a", "#ff6a1f", mixing=0, lift=4)


def chip(i, a, b, c, d):
    pins = plus(*[turn(plus(line([(98, 44), (98, 212)], 12), line([(128, 44), (128, 212)], 12), line([(158, 44), (158, 212)], 12)), t) for t in (0, 90)])
    i.glass(pins, "#b9c4d4", "#7f8da3")
    i.occ[:] = 0
    i.glass(rr(62, 62, 194, 194, 26), a, b)
    i.glass(rr(94, 94, 162, 162, 16), c, d)


@icon("pci")
def d_pci(i):
    chip(i, "#7ff0b0", "#0f9f63", "#5fd0ff", "#1f6bff")


@icon("_cpu")
def d_cpu(i):
    chip(i, "#8fc8ff", "#2459f0", "#ffd05a", "#ff8a1f")


@icon("_mem", zoom=1.04)
def d_mem(i):
    i.glass(plus(*[line([(62 + k * 26.4, 150), (62 + k * 26.4, 186)], 12) for k in range(6)]), "#ffcf6a", "#e8941f")
    i.occ[:] = 0
    i.glass(rr(40, 76, 216, 164, 18), "#7ff0b0", "#0f9f63")
    for k in range(3):
        i.glass(rr(56 + k * 50, 94, 98 + k * 50, 142, 9), "#2fa877", "#0a5f45", mixing=.4, lift=3)


@icon("snake")
def d_snake(i):
    i.glass(line([(66, 188), (150, 188)] + arc_pts(150, 154, 34, 180, 0, 20)[1:] + [(150, 120), (110, 120)] + arc_pts(110, 87, 33, 180, 360, 20)[1:] + [(150, 54)], 32), "#a5f56a", "#11a94f")
    i.flat(disc(152, 50, 6), "#0b4a25")
    i.glass(disc(196, 84, 21), "#ff8a7a", "#f0203f")


@icon("tetris")
def d_tetris(i):
    i.glass(poly([(48, 160), (48, 208), (192, 208), (192, 160), (144, 160), (144, 112), (96, 112), (96, 160)], 9), "#c79bff", "#7a2fff")
    i.glass(poly([(96, 48), (96, 144), (208, 144), (208, 96), (144, 96), (144, 48)], 9), "#ffc95a", "#ff7a1f")


@icon("pong")
def d_pong(i):
    i.glass(rr(46, 48, 88, 158, 21), "#7fd8ff", "#1f6bff")
    i.glass(rr(168, 98, 210, 208, 21), "#ff9fb8", "#ff2f5f")
    i.glass(disc(112, 160, 23), "#e4f79a", "#a8dc2f", a=.45, shadow=.1)
    i.glass(disc(132, 126, 29), "#d8f56a", "#7fc41f")


@icon("mines")
def d_mines(i):
    i.glass(plus(disc(116, 146, 58), *[turn(line([(116, 74), (116, 218)], 17), a, 116, 146) for a in (0, 45, 90, 135)]), "#8b97ab", "#39424f")
    i.glass(plus(line([(136, 44), (136, 132)], 12), poly([(136, 40), (212, 70), (136, 100)], 7)), "#ff8a7a", "#f0203f")


@icon("2048")
def d_2048(i):
    cs = (("#ffe08a", "#ffb52f"), ("#ffc06a", "#ff8a1f"), ("#ff9f6a", "#ff5a2f"), ("#ff8a8a", "#e8203f"))
    for k, ch in enumerate("2048"):
        x, y = 46 + k % 2 * 76, 46 + k // 2 * 76
        i.glass(rr(x, y, x + 88, y + 88, 22), *cs[k])
    for k, ch in enumerate("2048"):
        i.flat(text(ch, 58, 90 + k % 2 * 76 - 3 + k % 2 * 4, 90 + k // 2 * 76 - 3 + k // 2 * 4), "#ffffff")


@icon("breakout")
def d_breakout(i):
    for r, row in enumerate((("#ff8f9f", "#f0204f"), ("#ffd05a", "#ff8a1f"))):
        for c in range(3 - r):
            x = 44 + c * 58 + r * 29
            i.glass(rr(x, 52 + r * 34, x + 52, 80 + r * 34, 10), *row)
    i.glass(disc(150, 144, 19), "#d5e2f5", "#7f93b5")
    i.glass(rr(72, 178, 168, 206, 14), "#7fd0ff", "#1f62ff", ang=0)


@icon("tictactoe")
def d_ttt(i):
    i.glass(ring(158, 158, 40, 26), "#7fd0ff", "#1f5dff")
    i.glass(plus(line([(60, 60), (142, 142)], 27), line([(142, 60), (60, 142)], 27)), "#ff9f8a", "#f5204f")


@icon("memory")
def d_memory(i):
    i.glass(turn(rr(66, 56, 154, 184, 20), -14, 110, 190), "#ffa3d2", "#f53f9f")
    i.glass(turn(rr(102, 62, 192, 192, 20), 12, 148, 196), "#b79bff", "#6a3bff")
    i.flat(turn(poly([(147, 96), (156, 118), (180, 120), (162, 135), (168, 158), (147, 146), (126, 158), (132, 135), (114, 120), (138, 118)], 3), 12, 148, 127), "#ffffff")


@icon("screensvr", tile="night")
def d_moon(i):
    i.glass(minus(disc(118, 134, 76), disc(156, 104, 66)), "#fff1a8", "#ffb52f", shadow=.5)
    star = lambda x, y, r: poly([(x + (r if k % 2 == 0 else r * .36) * math.sin(k * math.pi / 4), y - (r if k % 2 == 0 else r * .36) * math.cos(k * math.pi / 4)) for k in range(8)], 1.5)
    i.frost(star(176, 78, 27)); i.frost(star(188, 150, 16))


@icon("themes")
def d_themes(i):
    i.glass(disc(128, 94, 52), "#ff9f7a", "#ff3b4f")
    i.glass(disc(96, 152, 52), "#7fe0ff", "#1f7dff")
    i.glass(disc(160, 152, 52), "#ffe07a", "#ffa81f")


@icon("wallpapers", zoom=1.04)
def d_wall(i):
    f = rr(42, 42, 214, 214, 34)
    def wave(y, amp, ph):
        return both(f, poly([(0, 256)] + [(x, y + amp * math.sin(x / 40.0 + ph)) for x in range(0, 257, 6)] + [(256, 256)]))
    i.glass(f, "#ffd0b0", "#ff9ac0", ang=90)
    i.glass(wave(112, 18, 0.4), "#ff8ab0", "#d04fff", shadow=.15)
    i.glass(wave(152, 18, 2.4), "#a58bff", "#4a4fff", shadow=.15)


@icon("manual", zoom=1.03)
def d_manual(i):
    i.glass(poly([(128, 74), (40, 52), (40, 184), (128, 206)], 10), "#ffd27a", "#ff8a1f")
    i.glass(poly([(128, 74), (216, 52), (216, 184), (128, 206)], 10), "#ffb05a", "#f5561f", ang=60)
    i.glass(poly([(128, 78), (176, 42), (176, 170), (128, 206)], 7), "#ffffff", "#ffe3bf", a=.80, mixing=.35)


@icon("legal")
def d_legal(i):
    i.glass(rr(58, 42, 182, 208, 22), "#eef3fa", "#b9c6d9")
    i.flat(plus(line([(84, 80), (154, 80)], 11), line([(84, 108), (154, 108)], 11), line([(84, 136), (126, 136)], 11)), "#8593aa")
    i.glass(plus(poly([(148, 170), (142, 218), (166, 204), (190, 218), (184, 170)], 4)), "#5f8fff", "#1f3fd0")
    i.glass(disc(166, 160, 34), "#8fd0ff", "#2f62ff")


@icon("power")
def d_power(i):
    i.glass(line(arc_pts(128, 136, 64, 38, 322), 30), "#ff9f8a", "#f0203f")
    i.glass(line([(128, 52), (128, 122)], 30), "#ffc05a", "#ff6a1f")


@icon("crashtest", zoom=1.02)
def d_crash(i):
    burst = poly([(128 + (92 if k % 2 == 0 else 60) * math.sin(k * math.pi / 9), 128 - (92 if k % 2 == 0 else 60) * math.cos(k * math.pi / 9)) for k in range(18)], 6)
    i.glass(burst, "#ffd95a", "#ff8a1f")
    i.glass(disc(128, 128, 54), "#ff8a6f", "#f0203f")
    i.flat(plus(line([(128, 98), (128, 134)], 17), disc(128, 158, 10)), "#ffffff")


@icon("ring3")
def d_ring3(i):
    """the kernel in the middle, a ring around it, a program outside"""
    i.glass(ring(120, 136, 78, 24), "#7fe0ff", "#1f7bf0")
    i.glass(disc(120, 136, 34), "#ffd05a", "#ff7a1f")
    i.glass(rr(150, 46, 210, 106, 18), "#8dffa8", "#0fae52")


@icon("python")
def d_python(i):
    i.glass(plus(rr(84, 44, 156, 122, 26), rr(46, 88, 138, 156, 26)), "#7fc0ff", "#1f55c8")
    i.glass(plus(rr(100, 134, 172, 212, 26), rr(118, 100, 210, 168, 26)), "#ffe680", "#ffb01f")
    i.flat(disc(108, 68, 8), "#ffffff"); i.flat(disc(148, 188, 8), "#ffffff")


def half_arrow(a):
    cx, cy, r = 128, 128, 58
    head = poly([(cx + r - 40, cy - 2), (cx + r + 40, cy - 2), (cx + r, cy + 48)], 6)
    return turn(plus(line(arc_pts(cx, cy, r, -72, 88), 28), head), a)


@icon("updates", "_restart")
def d_updates(i):
    i.glass(half_arrow(0), "#ffd05a", "#ff7a1f")
    i.glass(half_arrow(180), "#ff8f8a", "#f0203f")


@icon("code", tile="blue")
def d_code(i):
    i.frost(line([(102, 78), (54, 128), (102, 178)], 25))
    i.frost(line([(154, 78), (202, 128), (154, 178)], 25))
    i.glass(line([(144, 70), (112, 186)], 21), "#8ff5ff", "#2fd0ff", shadow=.25)


@icon("_start")
def d_start(i):
    for k, (a, b) in enumerate((("#ff9f7a", "#ff4a2f"), ("#ff8a6a", "#f0302f"), ("#ff8a6a", "#f0302f"), ("#ffb35a", "#ff6a1f"))):
        x, y = 50 + k % 2 * 72, 50 + k // 2 * 72
        i.glass(rr(x, y, x + 84, y + 84, 24), a, b)


@icon("_search")
def d_search(i):
    i.glass(line([(148, 148), (196, 196)], 32), "#7f8fff", "#3f35e0")
    i.glass(disc(112, 112, 62), "#a5e4ff", "#3f9bff", a=.85)
    i.occ[:] = 0
    i.glass(disc(112, 112, 38), "#ffffff", "#dff1ff", a=.85, mixing=0, shadow=0)


@icon("_lock")
def d_lock(i):
    i.glass(line([(90, 130), (90, 90)] + arc_pts(128, 90, 38, -90, 90, 24) + [(166, 130)], 24), "#c5cfdd", "#7a889f")
    i.glass(rr(62, 108, 194, 208, 28), "#ffd46a", "#ff951f")
    i.flat(plus(disc(128, 150, 12), line([(128, 154), (128, 174)], 11)), "#ffffff")


@icon("_bell")
def d_bell(i):
    i.glass(disc(128, 190, 24), "#ff9f6a", "#f0402f")
    i.glass(poly([(128, 42), (166, 58), (180, 96), (186, 146), (208, 180), (48, 180), (70, 146), (76, 96), (90, 58)], 14), "#ffe07a", "#ff9a1f")


@icon("_star")
def d_star(i):
    pts = [(128 + (90 if k % 2 == 0 else 44) * math.sin(k * math.pi / 5), 134 - (90 if k % 2 == 0 else 44) * math.cos(k * math.pi / 5)) for k in range(10)]
    st = poly(pts, 9)
    i.glass(st, "#ffe98a", "#ffa01f")
    i.glass(both(st, rr(128, 0, 256, 256, 0)), "#ffc95a", "#ff7a1f", shadow=0, edge=0, mixing=.3)


@icon("_file", tile=None)
def d_file(i):
    i.glass(poly([(46, 14), (154, 14), (212, 72), (212, 242), (46, 242)], 14), "#ffffff", "#d9e2ef", ang=70)
    i.occ[:] = 0
    i.glass(poly([(150, 14), (212, 76), (150, 76)], 8), "#a9c8f5", "#6f9fe8", shadow=.25, lift=4)
    i.flat(plus(line([(78, 122), (180, 122)], 13), line([(78, 156), (180, 156)], 13), line([(78, 190), (140, 190)], 13)), "#8fa6c8")


@icon("_zip", tile=None)
def d_zip(i):
    """the sheet of _file with a zip down its middle"""
    i.glass(poly([(46, 14), (154, 14), (212, 72), (212, 242), (46, 242)], 14), "#ffe9a8", "#ffb52e", ang=70)
    i.occ[:] = 0
    i.glass(poly([(150, 14), (212, 76), (150, 76)], 8), "#ffd27a", "#e88a10", shadow=.25, lift=4)
    i.flat(plus(*[rr(100 + (k % 2) * 16, 14 + k * 17, 116 + (k % 2) * 16, 28 + k * 17, 3) for k in range(8)]), "#7a4300")
    i.glass(rr(98, 154, 134, 208, 12), "#ffffff", "#c9d3e4", shadow=.3)
    i.flat(rr(110, 180, 122, 198, 5), "#7a4300")


@icon("trash", tile=None)
def d_trash(i):
    i.glass(poly([(50, 66), (206, 66), (188, 240), (68, 240)], 12), "#eaf1fa", "#9fb2cb", ang=20)
    for x0, x1 in ((94, 100), (128, 128), (162, 156)):
        i.flat(line([(x0, 100), (x1, 208)], 11), "#7c90ad", .75)
    i.glass(rr(98, 14, 158, 60, 15), "#c5d3e6", "#8397b5")
    i.glass(rr(30, 38, 226, 78, 19), "#f5f9ff", "#b3c3d9", ang=90, mixing=.4)


@icon("_desktop", zoom=1.05)
def d_desktop(i):
    i.glass(plus(rr(108, 160, 148, 200, 4), rr(80, 188, 176, 210, 11)), "#c5cfdd", "#7a889f")
    sc = rr(40, 50, 216, 176, 24)
    i.glass(sc, "#8fe0ff", "#2f7dff")
    i.glass(both(sc, poly([(0, 200)] + [(x, 128 + 20 * math.sin(x / 34.0)) for x in range(0, 257, 6)] + [(256, 200)])), "#b79bff", "#5a3bff", shadow=.1)


@icon("_bright")
def d_bright(i):
    i.glass(plus(*[turn(line([(128, 42), (128, 62)], 20), a) for a in range(0, 360, 45)]), "#ffd05a", "#ff951f")
    i.glass(disc(128, 128, 50), "#fff08a", "#ffb01f")


@icon("discord")
def d_chat(i):
    i.glass(plus(rr(96, 92, 214, 184, 38), poly([(168, 170), (204, 170), (204, 214)], 6)), "#8ff0dc", "#13b3a5")
    i.glass(plus(rr(42, 48, 178, 154, 42), poly([(60, 138), (104, 146), (58, 190)], 6)), "#a5b0ff", "#4a45f5")
    i.flat(plus(*[disc(78 + k * 32, 101, 10) for k in range(3)]), "#ffffff")


@icon("music")
def d_music(i):
    i.glass(plus(rr(92, 48, 114, 182, 8), rr(170, 40, 192, 164, 8), poly([(92, 56), (192, 38), (192, 80), (92, 98)], 8)), "#ff9fc0", "#f52f6f")
    i.glass(disc(86, 182, 32, 27), "#ffb35a", "#ff5a2f")
    i.glass(disc(164, 166, 32, 27), "#d79bff", "#8a3bff")


@icon("net")
def d_net(i):
    i.glass(line(arc_pts(128, 190, 122, -44, 44), 30), "#9fe4ff", "#3f9bff")
    i.glass(line(arc_pts(128, 190, 74, -44, 44), 30), "#7fb8ff", "#2f62ff")
    i.glass(disc(128, 184, 25), "#a58bff", "#5a2fff")


@icon("notes")
def d_notes(i):
    i.glass(turn(rr(58, 50, 170, 162, 18), -9), "#ffa9c8", "#ff5f9a")
    i.glass(turn(rr(88, 82, 204, 204, 18), 5), "#fff08a", "#ffc01f")
    i.flat(turn(plus(line([(112, 124), (180, 124)], 11), line([(112, 152), (156, 152)], 11)), 5), "#9a6200", .85)


def draw(name):
    fn, tile, zoom = DRAW[name]
    ic = Icon(tile, zoom)
    fn(ic)
    return ic.image()


def main():
    for name in sys.argv[1:] or list(DRAW):
        draw(name).save(os.path.join(OUT, name + ".png"))
    print("made", len(sys.argv[1:] or DRAW), "icons in", OUT)


if __name__ == "__main__":
    main()
