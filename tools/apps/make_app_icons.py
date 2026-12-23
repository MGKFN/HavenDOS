#!/usr/bin/env python3
"""make_app_icons.py -- the icons of the App Library apps made here.

    python3 tools/apps/make_app_icons.py [id ...]     -> apps/<id>/icon.png

The same rounded square, shade and shadow as the system's own icons
(tools/make_apple_icons.py), with a small drawing in several layers. Only
the ids listed in ICONS; other apps bring their own icon.png.
"""
import math
import os
import sys
from PIL import Image, ImageChops, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import make_apple_icons as M  # noqa: E402

S, SS = M.S, M.SS


class Pen:
    """Shapes in 0..256 units; every call is one layer with its shadow."""

    def __init__(self, img):
        self.img = img

    def layer(self, draw, colour, alpha=255, shadow=True, rot=0):
        cv = Image.new("L", (S * SS, S * SS), 0)
        k = S * SS / 256.0
        draw(ImageDraw.Draw(cv), k)
        if rot:
            cv = cv.rotate(rot, Image.BICUBIC, center=(128 * k, 128 * k))
        cv = cv.resize((S, S), Image.LANCZOS)
        if alpha != 255:
            cv = cv.point(lambda v: v * alpha // 255)
        M.put(self.img, cv, colour, shadow)

    def rr(self, x, y, w, h, r, colour, **kw):
        self.layer(lambda d, k: d.rounded_rectangle([x * k, y * k, (x + w) * k, (y + h) * k], r * k, fill=255), colour, **kw)

    def dot(self, x, y, r, colour, **kw):
        self.layer(lambda d, k: d.ellipse([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], fill=255), colour, **kw)

    def poly(self, pts, colour, **kw):
        self.layer(lambda d, k: d.polygon([(a * k, b * k) for a, b in pts], fill=255), colour, **kw)

    def line(self, pts, w, colour, **kw):
        def f(d, k):
            d.line([(a * k, b * k) for a, b in pts], fill=255, width=int(w * k), joint="curve")
            for a, b in (pts[0], pts[-1]):
                d.ellipse([(a - w / 2) * k, (b - w / 2) * k, (a + w / 2) * k, (b + w / 2) * k], fill=255)
        self.layer(f, colour, **kw)

    def text(self, s, x, y, size, colour, **kw):
        from PIL import ImageFont

        def f(d, k):
            d.text((x * k, y * k), s, fill=255, anchor="mm",
                   font=ImageFont.truetype(os.path.join(ROOT, "tools", "assets", "plexsans-600.ttf"), int(size * k)))
        self.layer(f, colour, **kw)


def heart(d, k, x, y, u):
    d.ellipse([(x - 23 * u) * k, (y - 22 * u) * k, (x + 1 * u) * k, (y + 3 * u) * k], fill=255)
    d.ellipse([(x - 1 * u) * k, (y - 22 * u) * k, (x + 23 * u) * k, (y + 3 * u) * k], fill=255)
    d.polygon([((x + a * u) * k, (y + b * u) * k) for a, b in ((-21.5, -4), (0, 24), (21.5, -4), (0, -10))], fill=255)


def chess(p):
    for i in range(4):
        for j in range(4):
            if (i + j) & 1:
                p.rr(44 + i * 42, 44 + j * 42, 42, 42, 0, "#e9d4ae", shadow=False)
    p.layer(lambda d, k: d.polygon([(a * k * 1.9 + 33 * k, b * k * 1.9 + 28 * k) for a, b in KNIGHT], fill=255), "#ffffff")
    p.rr(82, 180, 112, 20, 8, "#ffffff")
    p.dot(111, 91, 5, "#5a3c28", shadow=False)


def pinball(p):
    p.line([(58, 170), (112, 196)], 26, "#f4f1ea"); p.line([(60, 171), (110, 195)], 12, "#e5483c", shadow=False)
    p.line([(198, 170), (144, 196)], 26, "#f4f1ea"); p.line([(196, 171), (146, 195)], 12, "#e5483c", shadow=False)
    p.dot(84, 88, 34, "#ffffff"); p.dot(84, 88, 26, "#f0b23c", shadow=False); p.dot(84, 88, 13, "#ffffff", shadow=False)
    p.dot(156, 124, 25, "#aab4c6"); p.dot(153, 120, 19, "#d3dae6", shadow=False); p.dot(146, 112, 7, "#ffffff", shadow=False)


def chip(p, colour):
    for i in range(4):
        for x, y, w, h in ((76 + i * 30, 48, 12, 160), (48, 76 + i * 30, 160, 12)):
            p.rr(x, y, w, h, 5, "#dfe6f2", shadow=False)
    p.rr(64, 64, 128, 128, 18, "#ffffff")
    p.rr(76, 76, 104, 104, 10, colour, shadow=False)


def mtwifi(p):
    chip(p, "#1c7a8c")
    for r, w in ((46, 11), (28, 11)):
        p.layer(lambda d, k: d.arc([(128 - r) * k, (152 - r) * k, (128 + r) * k, (152 + r) * k], 222, 318, fill=255, width=int(w * k)), "#ffffff", shadow=False)
    p.dot(128, 150, 8, "#ffffff", shadow=False)


def mtbt(p):
    chip(p, "#2456c4")
    p.line([(110, 110), (146, 146), (128, 164), (128, 92), (146, 110), (110, 146)], 8, "#ffffff", shadow=False)


def doom(p):
    """a gate full of fire, and a skull in it"""
    p.poly([(52, 208), (52, 104), (88, 58), (168, 58), (204, 104), (204, 208)], "#2a0d0a")
    p.poly([(68, 208), (68, 110), (96, 74), (160, 74), (188, 110), (188, 208)], "#ff5a1f", shadow=False)
    p.poly([(84, 208), (84, 120), (106, 92), (150, 92), (172, 120), (172, 208)], "#ffb431", shadow=False)
    p.dot(128, 134, 38, "#fff6e6"); p.rr(106, 154, 44, 36, 8, "#fff6e6", shadow=False)
    p.poly([(100, 128), (122, 136), (118, 150), (102, 148)], "#2a0d0a", shadow=False)
    p.poly([(156, 128), (134, 136), (138, 150), (154, 148)], "#2a0d0a", shadow=False)
    p.poly([(128, 150), (122, 163), (134, 163)], "#2a0d0a", shadow=False)
    for x in (116, 126, 136):
        p.rr(x, 172, 4, 18, 1, "#2a0d0a", shadow=False)


def solitair(p):
    p.rr(92, 62, 84, 118, 12, "#2f62c9", rot=16)
    p.rr(82, 68, 84, 118, 12, "#dfe7f5", rot=4)
    p.rr(76, 72, 84, 118, 12, "#ffffff", rot=-9)
    p.layer(lambda d, k: heart(d, k, 118, 134, 1.25), "#e5383f", rot=-9, shadow=False)


def sudoku(p):
    p.rr(56, 56, 144, 144, 16, "#ffffff")
    for i in range(1, 3):
        p.rr(56 + 48 * i - 2, 62, 4, 132, 2, "#c3cad6", shadow=False)
        p.rr(62, 56 + 48 * i - 2, 132, 4, 2, "#c3cad6", shadow=False)
    p.rr(106, 106, 44, 44, 8, "#3d7bf0", shadow=False)
    for s, x, y, c in (("5", 80, 80, "#20242b"), ("9", 176, 80, "#20242b"), ("7", 128, 128, "#ffffff"), ("2", 80, 176, "#20242b"), ("4", 176, 176, "#3d7bf0")):
        p.text(s, x, y, 38, c, shadow=False)


def four(p):
    p.rr(46, 52, 164, 152, 20, "#ffffff", alpha=60)
    for r in range(3):
        for c in range(4):
            col = {(2, 0): "#ffcc33", (2, 1): "#ff5a52", (1, 1): "#ffcc33", (0, 2): "#ffcc33", (1, 2): "#ff5a52", (2, 2): "#ff5a52", (2, 3): "#ffcc33"}.get((r, c), "#1b4597")
            p.dot(71 + c * 38, 82 + r * 46, 16, col, shadow=col != "#1b4597")


def lights(p):
    for r in range(3):
        for c in range(3):
            on = (r, c) in ((1, 1), (0, 1), (1, 0), (1, 2), (2, 1))
            p.rr(54 + c * 51, 54 + r * 51, 46, 46, 13, "#ffd25a" if on else "#4a4f5c")
            if on:
                p.dot(77 + c * 51, 77 + r * 51, 10, "#fff6d8", shadow=False)


def hangman(p):
    for x, y, c in ((96, 84, "#ff5a52"), (160, 84, "#5bc8f5"), (128, 68, "#ffcc33")):
        p.line([(x, y + 20), (128, 172)], 3, "#ffffff", alpha=200, shadow=False)
        p.dot(x, y, 27, c)
        p.dot(x - 9, y - 9, 6, "#ffffff", alpha=200, shadow=False)
    p.rr(106, 164, 44, 34, 9, "#a8733f")
    p.rr(110, 174, 36, 4, 2, "#7a4f29", shadow=False)
    p.rr(110, 184, 36, 4, 2, "#7a4f29", shadow=False)


def comets(p):
    for x, y, r in ((62, 70, 3), (190, 60, 4), (206, 150, 3), (84, 196, 3), (150, 44, 2)):
        p.dot(x, y, r, "#ffffff", alpha=200, shadow=False)
    p.dot(168, 96, 36, "#a08e7b")
    p.dot(156, 86, 9, "#7d6d5c", shadow=False)
    p.dot(182, 108, 7, "#7d6d5c", shadow=False)
    p.poly([(96, 118), (122, 190), (96, 172), (70, 190)], "#ffffff", rot=-38)
    p.poly([(96, 178), (106, 186), (96, 212), (86, 186)], "#ff9f0a", rot=-38, shadow=False)


def paint(p):
    p.layer(lambda d, k: (d.ellipse([44 * k, 58 * k, 206 * k, 200 * k], fill=255), d.ellipse([146 * k, 146 * k, 184 * k, 180 * k], fill=0)), "#fdf6e9")
    for x, y, c in ((84, 104, "#ff5a52"), (122, 86, "#ffcc33"), (162, 100, "#34c759"), (76, 144, "#3d7bf0"), (108, 170, "#af52de")):
        p.dot(x, y, 14, c, shadow=False)
    p.line([(206, 58), (146, 138)], 13, "#b9793d")
    p.line([(152, 130), (136, 152)], 17, "#30343d")


def quiz(p):
    p.rr(48, 60, 160, 108, 26, "#ffffff")
    p.poly([(88, 160), (128, 160), (92, 200)], "#ffffff", shadow=False)
    p.text("?", 128, 113, 96, "#8e2fd0", shadow=False)


def fortune(p):
    p.layer(lambda d, k: d.pieslice([44 * k, 74 * k, 212 * k, 230 * k], 180, 360, fill=255), "#e7a955")
    p.layer(lambda d, k: d.pieslice([92 * k, 118 * k, 164 * k, 188 * k], 180, 360, fill=255), "#c27f2e", shadow=False)
    p.rr(66, 146, 134, 40, 5, "#ffffff", rot=6)
    for i, w in enumerate((104, 78)):
        p.rr(80, 158 + i * 11, w, 5, 2, "#c9a77a", rot=6, shadow=False)


def hacker(p):
    p.rr(48, 60, 160, 128, 16, "#0f2417")
    for i, (x, w) in enumerate(((64, 70), (76, 96), (76, 58), (64, 40))):
        p.rr(x, 78 + i * 22, w, 9, 4, "#32d74b", shadow=False)
    p.rr(110, 144, 12, 11, 2, "#b7ffc6", shadow=False)
    p.rr(98, 188, 60, 10, 4, "#2b3a31")


def asciiart(p):
    g = (" ### ", "#   #", "#####", "#   #", "#   #")
    for r, row in enumerate(g):
        for c, v in enumerate(row):
            if v == "#":
                p.rr(56 + c * 30, 56 + r * 30, 25, 25, 6, "#ffffff" if (r + c) % 2 else "#ffe3b8")


KNIGHT = [(33, 80), (34, 68), (42, 57), (47, 48), (40, 51), (32, 55), (25, 56), (21, 50), (24, 43), (30, 35), (34, 27), (39, 21), (41, 10),
          (48, 17), (58, 21), (68, 32), (73, 48), (74, 64), (73, 80)]

def tour3d(p):
    """a cube of glass on its shadow"""
    p.poly([(128, 44), (202, 86), (128, 128), (54, 86)], "#ffffff", alpha=240)
    p.poly([(54, 92), (124, 132), (124, 214), (54, 174)], "#bfe3ff", alpha=235)
    p.poly([(202, 92), (132, 132), (132, 214), (202, 174)], "#6fb4ff", alpha=235)
    p.poly([(128, 62), (170, 86), (128, 110), (86, 86)], "#58d6a6", shadow=False)


ICONS = {
    "tour3d": ("#5b6cff", "#2a1f9c", tour3d),
    "chess": ("#b98257", "#7a4a2c", chess),
    "pinball": ("#2b5aa8", "#10214f", pinball),
    "mtwifi": ("#3fb6c9", "#17667a", mtwifi),
    "mtbt": ("#5b8dff", "#1f45a8", mtbt),
    "doom": ("#c2261b", "#5a0c0a", doom),
    "solitair": ("#2fae74", "#12704a", solitair),
    "sudoku": ("#6ea8ff", "#2f62c9", sudoku),
    "four": ("#4b8bff", "#1f56c4", four),
    "lights": ("#3a3f4b", "#16181e", lights),
    "hangman": ("#6cc7f2", "#2a7fc0", hangman),
    "comets": ("#27305c", "#080b1c", comets),
    "paint": ("#ff9d5c", "#e8546b", paint),
    "quiz": ("#c77bff", "#8e2fd0", quiz),
    "fortune": ("#ffe08a", "#f2a93b", fortune),
    "hacker": ("#2c2f33", "#0c0d0f", hacker),
    "asciiart": ("#ff8a4c", "#d9481e", asciiart),
}


def make(aid):
    top, bot, fn = ICONS[aid]
    M.DRAW["@app"] = lambda body, col: fn(Pen(body))
    return M.draw_icon((top, bot, "@app", "#ffffff"))


if __name__ == "__main__":
    for aid in sys.argv[1:] or ICONS:
        make(aid).save(os.path.join(ROOT, "apps", aid, "icon.png"))
        print("icon", aid)
