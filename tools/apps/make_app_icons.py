#!/usr/bin/env python3
"""make_app_icons.py -- the icons of the App Library apps made here.

    python3 tools/apps/make_app_icons.py [id ...]     -> apps/<id>/icon.png

Glass, like the system's own icons (tools/glass_icons.py, which explains how
to draw one for an app of your own). Only the ids drawn here; other apps
bring their own icon.png.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from glass_icons import Icon, both, disc, line, minus, plus, poly, ring, rr, soften, text, turn, wedge  # noqa: E402

DRAW = {}


def icon(name, tile="white", zoom=1.1):
    def deco(fn):
        DRAW[name] = (fn, tile, zoom)
        return fn
    return deco


KNIGHT = [(33, 80), (34, 68), (42, 57), (47, 48), (40, 51), (32, 55), (25, 56), (21, 50), (24, 43), (30, 35), (34, 27), (39, 21), (41, 10),
          (48, 17), (58, 21), (68, 32), (73, 48), (74, 64), (73, 80)]


def heart(x, y, u):
    return soften(plus(disc(x - 17 * u, y - 10 * u, 20 * u), disc(x + 17 * u, y - 10 * u, 20 * u),
                       poly([(x - 35 * u, y - 1 * u), (x, y + 38 * u), (x + 35 * u, y - 1 * u), (x, y - 16 * u)])), 3)


@icon("castle3d")
def castle3d(i):
    """two towers and a wall between them, and a way in"""
    def tower(x, y0, w, y1, n):
        s = w / (2 * n - 1)
        return plus(rr(x, y0 + 14, x + w, y1, 5), *[rr(x + 2 * k * s, y0, x + (2 * k + 1) * s, y0 + 24, 3) for k in range(n)])
    i.glass(tower(82, 96, 92, 206, 4), "#a9c4ff", "#4a63d8")
    i.glass(tower(46, 62, 56, 206, 3), "#7fd0ff", "#1f5dff")
    i.glass(tower(154, 62, 56, 206, 3), "#b79bff", "#6a3bff")
    i.glass(plus(disc(128, 164, 21), rr(107, 164, 149, 206, 3)), "#ffd05a", "#ff7a1f", shadow=.15)
    for x in (74, 182):
        i.flat(plus(disc(x, 106, 7), rr(x - 7, 106, x + 7, 122, 2)), "#fff2c0")


@icon("cube")
def cube(i):
    """three blocks: two side by side and one on top of them"""
    def block(x, y, top, left, right):
        w, h, d = 42, 23, 48
        i.glass(poly([(x - w, y), (x, y + h), (x, y + h + d), (x - w, y + d)], 4), *left)
        i.glass(poly([(x + w, y), (x, y + h), (x, y + h + d), (x + w, y + d)], 4), *right)
        i.glass(poly([(x, y - h), (x + w, y), (x, y + h), (x - w, y)], 4), *top, a=.94)
    block(84, 136, ("#ffe08a", "#ffb02e"), ("#ffc04d", "#e07a12"), ("#f0a030", "#c05e08"))
    block(172, 136, ("#a5d8ff", "#4a9dff"), ("#6db4ff", "#2468e8"), ("#4a90f0", "#1a48b8"))
    block(128, 66, ("#c0f59a", "#3ccb6a"), ("#7be08a", "#1fa85a"), ("#4fc977", "#128a4a"))


@icon("gbplayer")
def gbplayer(i):
    i.glass(rr(72, 40, 184, 216, 22), "#c3cde0", "#7d8cab")
    i.glass(rr(86, 56, 170, 122, 10), "#c6f06a", "#4fa92a", shadow=.15)
    i.glass(plus(line([(104, 142), (104, 178)], 14), line([(86, 160), (122, 160)], 14)), "#59647a", "#262d3a", shadow=.2)
    i.glass(disc(161, 148, 12), "#ff8fb4", "#e5206a", shadow=.2)
    i.glass(disc(140, 168, 12), "#ff8fb4", "#e5206a", shadow=.2)
    i.flat(line([(100, 200), (118, 200)], 5), "#ffffff", .8); i.flat(line([(136, 200), (154, 200)], 5), "#ffffff", .8)


@icon("tour3d")
def tour3d(i):
    i.glass(poly([(56, 88), (126, 128), (126, 212), (56, 172)], 5), "#7fd8ff", "#1f6bff")
    i.glass(poly([(200, 88), (130, 128), (130, 212), (200, 172)], 5), "#b79bff", "#5a2fff")
    i.glass(poly([(128, 42), (202, 84), (128, 126), (54, 84)], 5), "#a5f59a", "#14b86a", a=.88)


@icon("chess")
def chess(i):
    i.glass(rr(48, 48, 128, 128, 14), "#ffd59a", "#f09a3f"); i.glass(rr(128, 128, 208, 208, 14), "#ffd59a", "#f09a3f")
    i.glass(plus(poly([(a * 2.05 + 24, b * 2.05 + 18) for a, b in KNIGHT], 4), rr(76, 180, 192, 206, 10)), "#8f7a6a", "#3a2a22", a=.9)
    i.flat(disc(108, 87, 5), "#ffffff", .9)


@icon("pinball")
def pinball(i):
    i.glass(ring(92, 88, 27, 20), "#ffd05a", "#ff8a1f")
    i.glass(disc(164, 116, 25), "#e6edf8", "#8194b4")
    i.glass(line([(54, 164), (116, 198)], 27), "#ff9f8a", "#f5204f")
    i.glass(line([(202, 164), (140, 198)], 27), "#7fd0ff", "#1f5dff")


def chip(i, c0, c1):
    for k in range(4):
        i.glass(plus(rr(74 + k * 32, 44, 86 + k * 32, 212, 5), rr(44, 74 + k * 32, 212, 86 + k * 32, 5)), "#c5cedd", "#8c99b0", shadow=.1)
    i.glass(rr(62, 62, 194, 194, 24), c0, c1, a=.97, mixing=.2)


@icon("mtwifi")
def mtwifi(i):
    chip(i, "#5fe0e6", "#0a8aa8")
    for r in (56, 32):
        i.flat(both(ring(128, 158, r, 14), poly([(128, 158), (58, 80), (198, 80)])), "#ffffff", .95)
    i.flat(disc(128, 156, 10), "#ffffff")


@icon("mtbt")
def mtbt(i):
    chip(i, "#7fb4ff", "#1f4fe0")
    i.flat(line([(104, 106), (150, 148), (128, 170), (128, 86), (150, 108), (104, 150)], 11), "#ffffff")


@icon("doom", tile="ink")
def doom(i):
    """a gate full of fire, and a skull in it"""
    i.glass(poly([(52, 208), (52, 104), (90, 50), (166, 50), (204, 104), (204, 208)], 6), "#ff7a4a", "#b3101a")
    i.glass(poly([(78, 208), (78, 118), (104, 80), (152, 80), (178, 118), (178, 208)], 6), "#ffe07a", "#ff7a1f", mixing=.3)
    i.glass(plus(disc(128, 138, 38), rr(106, 160, 150, 194, 8)), "#ffffff", "#f3dcc4", mixing=0)
    for s in (1, -1):
        i.flat(poly([(128 - 29 * s, 131), (128 - 6 * s, 140), (128 - 10 * s, 156), (128 - 27 * s, 152)], 2), "#4a0d10")
    i.flat(poly([(128, 154), (121, 168), (135, 168)], 1), "#4a0d10")
    for x in (118, 128, 138):
        i.flat(rr(x - 2, 176, x + 2, 194, 1), "#4a0d10")


@icon("solitair")
def solitair(i):
    i.glass(turn(rr(98, 58, 184, 180, 18), 16, 120, 200), "#7fb4ff", "#1f55f0")
    i.glass(turn(rr(72, 62, 158, 184, 18), -9, 120, 200), "#ffffff", "#dfe5f2", mixing=.35)
    i.glass(turn(heart(115, 122, 1.0), -9, 120, 200), "#ff8a8a", "#e8103f", shadow=.15)


@icon("sudoku")
def sudoku(i):
    cs = {(1, 1): ("#7fb4ff", "#1f55f0"), (0, 2): ("#ffc06a", "#ff7a1f"), (2, 0): ("#8df0a6", "#0fa95a")}
    for r in range(3):
        for c in range(3):
            i.glass(rr(48 + c * 55, 48 + r * 55, 98 + c * 55, 98 + r * 55, 13), *cs.get((r, c), ("#d3dbe9", "#a3b0c8")), shadow=.2)
    for s, r, c in (("5", 0, 0), ("9", 0, 2), ("7", 1, 1), ("3", 2, 0), ("4", 2, 2)):
        i.flat(text(s, 40, 73 + c * 55, 73 + r * 55), "#ffffff")


@icon("four", tile="blue")
def four(i):
    red, gold = ("#ff9f8a", "#f5203f"), ("#ffe37a", "#ffa51f")
    board = {(2, 0): gold, (2, 1): red, (1, 1): red, (0, 2): red, (1, 2): gold, (2, 2): gold}
    for r in range(3):
        for c in range(3):
            m = disc(74 + c * 54, 74 + r * 54, 23)
            if (r, c) in board: i.glass(m, *board[r, c])
            else: i.flat(m, "#0c2f9c", .45)


@icon("lights", tile="ink")
def lights(i):
    for r in range(3):
        for c in range(3):
            m = rr(49 + c * 55, 49 + r * 55, 97 + c * 55, 97 + r * 55, 14)
            if r == 1 or c == 1: i.glass(m, "#fff0a8", "#ffae1f")
            else: i.flat(m, "#ffffff", .13)


@icon("hangman")
def hangman(i):
    for x, y in ((92, 88), (164, 88), (128, 74)):
        i.flat(line([(x, y + 24), (128, 184)], 3), "#8c99b0")
    i.glass(disc(92, 88, 34, 39), "#ff9f8a", "#f5204f")
    i.glass(disc(164, 88, 34, 39), "#7fd0ff", "#1f5dff")
    i.glass(disc(128, 78, 34, 39), "#ffe07a", "#ff9a1f", a=.85)
    i.glass(rr(102, 176, 154, 212, 11), "#d9a066", "#96602c")


@icon("comets", tile="night")
def comets(i):
    for x, y, r in ((60, 66, 4), (112, 48, 3), (204, 172, 4), (72, 122, 3)):
        i.flat(disc(x, y, r), "#ffffff", .85)
    i.glass(disc(162, 92, 40), "#ffd59a", "#c9702f")
    i.flat(disc(150, 80, 9), "#8a4517", .5); i.flat(disc(178, 104, 7), "#8a4517", .5)
    i.glass(turn(poly([(96, 172), (110, 190), (96, 222), (82, 190)], 3), 42, 96, 160), "#ffe07a", "#ff6a1f")
    i.glass(turn(poly([(96, 104), (128, 190), (96, 174), (64, 190)], 5), 42, 96, 160), "#d9f1ff", "#5aa8ff")


@icon("paint")
def paint(i):
    i.glass(minus(disc(120, 132, 78, 72), disc(154, 164, 17)), "#ffe3bd", "#f0a65f")
    for x, y, c in ((78, 116, ("#ff9f8a", "#f5203f")), (114, 88, ("#ffe37a", "#ffa51f")), (152, 98, ("#8df0a6", "#0fa95a")), (84, 156, ("#7fb4ff", "#1f55f0")), (116, 176, ("#d3a3ff", "#8a2fff"))):
        i.glass(disc(x, y, 16), *c, shadow=.15, mixing=.1)
    i.glass(line([(210, 48), (150, 132)], 15), "#7fd8ff", "#1f6bff", ang=130)


@icon("quiz")
def quiz(i):
    i.glass(plus(rr(86, 92, 210, 180, 28), poly([(150, 170), (190, 170), (190, 208)], 5)), "#ffc06a", "#ff6a2f")
    i.glass(plus(rr(46, 50, 170, 146, 30), poly([(68, 136), (108, 136), (68, 178)], 5)), "#d3a3ff", "#7a2fff")
    i.flat(text("?", 78, 108, 98), "#ffffff")


@icon("fortune")
def fortune(i):
    i.glass(soften(minus(wedge(118, 158, 78, -90, 90, 0), disc(118, 164, 30)), 9), "#ffd98a", "#f08f2f")
    i.glass(turn(rr(84, 140, 212, 184, 9), -9, 148, 162), "#ffffff", "#dfe5f2", mixing=.5)
    for k, w in enumerate((96, 66)):
        i.flat(turn(rr(98, 153 + k * 13, 98 + w, 159 + k * 13, 3), -9, 148, 162), "#ff5a4a" if not k else "#9aa6bb")


@icon("hacker", tile="ink")
def hacker(i):
    for k, (x, w) in enumerate(((52, 104), (76, 126), (76, 78), (52, 56))):
        i.glass(rr(x, 58 + k * 38, x + w, 82 + k * 38, 12), "#a5f56a", "#0fa94f", ang=0)
    i.glass(rr(122, 172, 146, 196, 6), "#ffffff", "#c8ffd6")


@icon("asciiart")
def asciiart(i):
    for r, row in enumerate((".##.", "#..#", "####", "#..#")):
        for c, v in enumerate(row):
            if v == "#":
                i.glass(disc(68 + c * 40, 68 + r * 40, 21), *(("#ff9f8a", "#f5204f"), ("#ffd05a", "#ff8a1f"), ("#d3a3ff", "#8a2fff"), ("#7fb4ff", "#1f55f0"))[r], shadow=.2)


@icon("dice")
def dice(i):
    i.glass(turn(rr(98, 44, 202, 148, 24), 14, 150, 96), "#7fb4ff", "#1f55f0")
    i.glass(turn(rr(50, 92, 166, 208, 27), -8, 108, 150), "#ff9f8a", "#f0203f")
    for x, y in ((80, 122), (136, 122), (108, 150), (80, 178), (136, 178)):
        i.flat(turn(disc(x, y, 10), -8, 108, 150), "#ffffff")


@icon("hello")
def hello(i):
    i.glass(plus(rr(46, 58, 210, 170, 36), poly([(80, 156), (130, 156), (80, 208)], 6)), "#8df0a6", "#0fa95a")
    for x in (92, 128, 164):
        i.flat(disc(x, 114, 11), "#ffffff")


@icon("clockcal")
def clockcal(i):
    """a calendar page, and a clock over its corner"""
    i.glass(rr(46, 56, 182, 190, 24), "#ffffff", "#dfe5f2", mixing=.35)
    i.glass(minus(rr(46, 56, 182, 190, 24), rr(40, 98, 190, 200, 0)), "#a9b4ff", "#5865f2", shadow=.15)
    for x in (82, 146):
        i.flat(rr(x - 5, 44, x + 5, 72, 5), "#59647a")
    for r in range(3):
        for c in range(4):
            i.flat(rr(64 + c * 27, 112 + r * 25, 80 + c * 27, 127 + r * 25, 5), "#5865f2" if (r, c) == (0, 2) else "#a3b0c8", 1 if (r, c) == (0, 2) else .6)
    i.glass(disc(158, 158, 54), "#7fb4ff", "#2a3df0", a=.95, mixing=.2)
    i.flat(ring(158, 158, 45, 4), "#ffffff", .55)
    i.flat(line([(158, 126), (158, 158), (180, 171)], 9), "#ffffff")


@icon("slides", zoom=.92)
def slides(i):
    """a slide on its stand, with a title and three bars"""
    i.glass(plus(line([(128, 172), (94, 216)], 12), line([(128, 172), (162, 216)], 12)), "#ffc27a", "#e8711a", shadow=.2)
    i.glass(rr(34, 54, 222, 178, 18), "#ffb26b", "#ff5a1f")
    i.glass(rr(26, 42, 230, 64, 11), "#ffe0b0", "#ff9a3d", shadow=.2)
    i.flat(rr(58, 82, 142, 95, 6), "#ffffff")
    i.flat(rr(58, 106, 116, 115, 4), "#ffe6cf")
    i.flat(rr(58, 124, 124, 133, 4), "#ffe6cf")
    i.flat(rr(58, 142, 108, 151, 4), "#ffe6cf")
    for x, y in ((150, 124), (171, 104), (192, 84)):
        i.flat(rr(x, y, x + 13, 156, 4), "#ffffff")


@icon("weather", zoom=.92)
def weather(i):
    """the sun behind a cloud"""
    rays = [line([(94, 42), (94, 28)], 11)]
    i.glass(plus(*[turn(r, a, 94, 92) for r in rays for a in range(0, 360, 45)]), "#ffe27a", "#ffab1f", shadow=.1)
    i.glass(disc(94, 92, 38), "#ffe98a", "#ff9d1f")
    i.glass(plus(disc(104, 158, 34), disc(148, 134, 46), disc(190, 160, 32), rr(72, 158, 220, 192, 17)), "#ffffff", "#86bdff", a=.93)


@icon("video", zoom=.92)
def video(i):
    """a strip of film with a play button"""
    holes = [rr(x, y, x + 17, y + 13, 4) for x in (45, 77, 109, 141, 173, 202) for y in (62, 181)]
    i.glass(minus(rr(34, 50, 222, 206, 20), plus(*holes)), "#c79bff", "#5b2be8")
    i.flat(rr(34, 88, 222, 168, 4), "#2a1569", a=.55)
    i.flat(poly([(106, 98), (106, 158), (158, 128)], 7), "#ffffff")


@icon("camera", zoom=.92)
def camera(i):
    i.glass(plus(rr(34, 80, 222, 204, 26), rr(88, 56, 168, 110, 16)), "#e3e9f5", "#8a97b5")
    i.glass(disc(128, 142, 48), "#5b6785", "#1c2438", shadow=.25)
    i.glass(disc(128, 142, 33), "#7fd6ff", "#1f5dff", shadow=.1)
    i.flat(disc(116, 130, 9), "#e8f8ff", a=.9)
    i.flat(disc(196, 106, 8), "#ff5470")


def make(aid):
    fn, tile, zoom = DRAW[aid]
    i = Icon(tile, zoom)
    fn(i)
    return i.image()


if __name__ == "__main__":
    for aid in sys.argv[1:] or DRAW:
        make(aid).save(os.path.join(ROOT, "apps", aid, "icon.png"))
        print("icon", aid)
