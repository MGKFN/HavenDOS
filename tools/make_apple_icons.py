#!/usr/bin/env python3
"""make_apple_icons.py -- draws every app icon (v0.9.19, in glass from v0.9.20).

Kyan, 21 Dec: "make all icons like that it's apple like icons"; 22 Dec:
"new icon based on the phots icon so apple design liquids glass like".
All of these are our own drawings; none is a copy of Apple's or
Microsoft's artwork. One family:

  - the squircle: a superellipse (n = 5), 238 px on a 256 canvas
  - a vertical gradient between two colours of the app's own
  - the symbol as pieces of tinted glass lying on it: Material Symbols
    Rounded (the fonts tools/make_icons.py reads), or a small drawing
  - an edge that catches the light at the top left and bottom right

Kyan's own pictures of 7 Dec 2026 are in tools/assets/kyan_icons; the four
in KEEP are still used, under the same glass.

    python3 tools/make_apple_icons.py [id ...]  (writes the PNGs)
    python3 tools/make_color_icons.py           (-> include/icons_color.h)

New apps (the App Library) can use draw_icon(spec) to make theirs.
"""
import functools
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_icons as MI  # noqa: E402

OUT = os.path.join(HERE, "assets", "coloricons")
S = 256            # canvas
BOX = 238          # the squircle, as in Kyan's set (9..247)
SS = 4             # supersampling

# id: (top colour, bottom colour, symbol or drawing, symbol colour)
SPECS = {
    "shell":      ("#3a3f47", "#16181c", "@terminal", "#e8e8e8"),
    "edit":       ("#ffffff", "#e9e9ee", "@page", "#3478f6"),
    "calc":       ("#4a4a4f", "#1f1f22", "@calc", "#ff9f0a"),
    "files":      ("#5ac8fa", "#0a6fe0", "@files", "#ffffff"),
    "todo":       ("#ffffff", "#ececf1", "@reminders", "#ff9500"),
    "stopwatch":  ("#ff9f0a", "#f2650a", "timer", "#ffffff"),
    "retro":      ("#c9c2b2", "#9b9483", "computer", "#3b3a36"),
    "system":     ("#1e2a3a", "#0b1018", "@pulse", "#32d74b"),
    "clock":      ("#2b2b2e", "#0c0c0d", "@clock", "#ffffff"),
    "neofetch":   ("#64d2ff", "#0a84ff", "info", "#ffffff"),
    "users":      ("#8e8e93", "#636366", "group", "#ffffff"),
    "install":    ("#ff6b4a", "#d9381e", "install_desktop", "#ffffff"),
    "selftest":   ("#30d158", "#1a9f3c", "fact_check", "#ffffff"),
    "disk":       ("#dfe4ea", "#9aa3af", "@disk", "#ffffff"),
    "defender":   ("#34d5c1", "#0a7d8c", "@shield", "#ffffff"),   # v0.9.21.6
    "events":     ("#7b6cff", "#3f2fc4", "@events", "#ffffff"),
    "images":     ("#8ad8ff", "#2a8cf0", "@picture", "#ffffff"),
    "applib":     ("#3d9bff", "#0a55e8", "@applib", "#ffffff"),
    "settings":   ("#a3a9b3", "#565c66", "@gear", "#ffffff"),
    "calendar":   ("#ffffff", "#e7e8ee", "@calendar", "#ff453a"),
    "pci":        ("#2fb36a", "#147a43", "developer_board", "#ffffff"),
    "snake":      ("#3ccf6e", "#1f9a4b", "@snake", "#ffffff"),
    "tetris":     ("#1c1c3a", "#0b0b1e", "@blocks", "#ffffff"),
    "pong":       ("#2c2c2e", "#111113", "sports_tennis", "#c6f432"),
    "mines":      ("#d0d4da", "#a4aab3", "flag", "#ff3b30"),
    "2048":       ("#f5c26b", "#ec9a3c", "@2048", "#ffffff"),
    "breakout":   ("#ff375f", "#c8133f", "view_week", "#ffffff"),
    "tictactoe":  ("#ffffff", "#e6e6eb", "tag", "#ff375f"),
    "memory":     ("#ff9fce", "#e7559a", "style", "#ffffff"),
    "screensvr":  ("#3b3f8f", "#14163f", "bedtime", "#ffd60a"),
    "themes":     ("#ff6482", "#7d5cff", "palette", "#ffffff"),
    "guide":      ("#0a84ff", "#0059c7", "help", "#ffffff"),
    "manual":     ("#ff9f0a", "#d96d00", "menu_book", "#ffffff"),
    "legal":      ("#8e8e93", "#5a5a5f", "gavel", "#ffffff"),
    "power":      ("#ff453a", "#c41f17", "power_settings_new", "#ffffff"),
    "crashtest":  ("#ff6b4a", "#d1261a", "plumbing", "#ffffff"),   # v0.9.19.3
    "python":     ("#3d78c8", "#1f4f8f", "@python", "#ffd43b"),
    "updates":    ("#ff5e3a", "#e8361c", "restart_alt", "#ffffff"),
    "code":       ("#2aa1ff", "#0a62d6", "code", "#ffffff"),
    "wallpapers": ("#ff9a8b", "#6a5cff", "wallpaper", "#ffffff"),
    # system names
    "_start":     ("#ff6b4a", "#d9381e", "grid_view", "#ffffff"),
    "_search":    ("#8e8e93", "#636366", "search", "#ffffff"),
    "_lock":      ("#8e8e93", "#636366", "lock", "#ffffff"),
    "_restart":   ("#ff9f0a", "#d96d00", "restart_alt", "#ffffff"),
    "_user":      ("#64d2ff", "#0a84ff", "person", "#ffffff"),
    "_bell":      ("#ff453a", "#c41f17", "notifications", "#ffffff"),
    "_star":      ("#ffd60a", "#ff9f0a", "star", "#ffffff"),
    "_history":   ("#8e8e93", "#636366", "history", "#ffffff"),
    "_file":      ("#ffffff", "#e6e6eb", "@page", "#8e8e93"),
    "_usbdrive":  ("#5e5ce6", "#3634a3", "usb", "#ffffff"),
    "_hdd":       ("#aeb4bd", "#7c838d", "hard_drive", "#ffffff"),
    "_app":       ("#ffffff", "#e6e7ee", "@apps", "#ffffff"),
    "_folder":    ("#7fd0ff", "#1e8ff0", "@folder", None),
    "trash":      ("#ffffff", "#c9d0d9", "@bin", None),
    "_desktop":   ("#64d2ff", "#0a84ff", "desktop_windows", "#ffffff"),
    "_bright":    ("#ffd60a", "#ff9f0a", "brightness_6", "#ffffff"),
    "_mem":       ("#30d158", "#1a9f3c", "memory", "#ffffff"),
    "_cpu":       ("#0a84ff", "#0059c7", "speed", "#ffffff"),
}


def hexc(s, a=255):
    s = s.lstrip("#")
    return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16), a)


@functools.lru_cache(None)
def squircle_mask(size, box, n=5.0):
    """A superellipse |x|^n + |y|^n = 1, box px wide, centred."""
    big = size * SS
    m = Image.new("L", (big, big), 0)
    px = m.load()
    r = box * SS / 2.0
    c = big / 2.0
    for y in range(big):
        dy = abs(y + 0.5 - c) / r
        if dy >= 1:
            continue
        w = (1 - dy ** n) ** (1 / n) * r
        x0 = int(round(c - w)); x1 = int(round(c + w))
        for x in range(max(0, x0), min(big, x1)):
            px[x, y] = 255
    return m.resize((size, size), Image.LANCZOS)


_MASK = None


def mask():
    global _MASK
    if _MASK is None:
        _MASK = squircle_mask(S, BOX)
    return _MASK


def gradient(top, bot):
    t, b = hexc(top), hexc(bot)
    g = Image.new("RGBA", (S, S))
    d = ImageDraw.Draw(g)
    for y in range(S):
        f = y / (S - 1)
        d.line([(0, y), (S, y)], fill=tuple(int(t[i] + (b[i] - t[i]) * f) for i in range(3)) + (255,))
    return g


def symbol_font(sym):
    for path in (MI.FONT, MI.EXTRA, MI.EXTRA2):
        rev = MI.codepoints(path)
        if sym in rev:
            return path, rev[sym]
    raise KeyError(sym)


def draw_symbol(img, sym, colour, scale=0.58):
    path, cp = symbol_font(sym)
    size = int(S * scale)
    font = ImageFont.truetype(path, size * SS)
    layer = Image.new("L", (S * SS, S * SS), 0)
    d = ImageDraw.Draw(layer)
    ch = chr(cp)
    bb = d.textbbox((0, 0), ch, font=font)
    w, h = bb[2] - bb[0], bb[3] - bb[1]
    d.text(((S * SS - w) / 2 - bb[0], (S * SS - h) / 2 - bb[1]), ch, font=font, fill=255)
    layer = layer.resize((S, S), Image.LANCZOS)
    put(img, layer, colour)


def arr(im):
    return np.asarray(im, dtype=np.float32) / 255.0


def shift(a, dx, dy):
    """a moved by (dx, dy), empty where it came from."""
    out = np.zeros_like(a)
    h, w = a.shape
    out[max(0, dy):h + min(0, dy), max(0, dx):w + min(0, dx)] = \
        a[max(0, -dy):h - max(0, dy), max(0, -dx):w - max(0, dx)]
    return out


def lay(img, cov, rgb):
    """cov (0..1 floats) of one colour over img."""
    c = Image.new("RGBA", (S, S), tuple(rgb) + (0,))
    c.putalpha(Image.fromarray((np.clip(cov, 0, 1) * 255).astype(np.uint8)))
    img.alpha_composite(c)


def blur(a, r):
    return arr(Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r)))


def put(img, cov, colour, shadow=True, glass=True):
    """v0.9.20: a piece of tinted glass lying on img. It lets a little of
    what is under it through, more towards the bottom; its edge catches
    the light at the top left and again, weaker, at the bottom right;
    and it throws a soft shadow."""
    m = arr(cov)
    rgb = hexc(colour)[:3]
    if shadow:
        lay(img, blur(shift(m, 0, 7), 7) * (1 - m * 0.85) * 0.36, (0, 0, 0))
    if not glass:
        lay(img, m, rgb)
        return
    y = np.linspace(0, 1, S, dtype=np.float32)[:, None]
    lay(img, m * (0.98 - 0.26 * y), rgb)
    lay(img, m * np.clip(0.42 - y, 0, 1) * 0.5, (255, 255, 255))      # lit from above
    lay(img, np.clip(m - shift(m, 3, 4), 0, 1) * 0.75, (255, 255, 255))
    lay(img, np.clip(m - shift(m, -3, -4), 0, 1) * 0.16, (0, 0, 0))
    lay(img, np.clip(m - shift(m, -2, -2), 0, 1) * 0.30, (255, 255, 255))


def canvas():
    return Image.new("L", (S * SS, S * SS), 0)


def done(cv):
    return cv.resize((S, S), Image.LANCZOS)


def U(v):
    return int(v * SS)


# ── drawings ───────────────────────────────────────────────────────────

def d_terminal(img, col):
    font = ImageFont.truetype(os.path.join(HERE, "assets", "plexsans-600.ttf"), U(96))
    cv = canvas(); d = ImageDraw.Draw(cv)
    d.text((U(58), U(70)), ">_", font=font, fill=255)
    put(img, done(cv), col)


def d_page(img, col):
    cv = canvas(); d = ImageDraw.Draw(cv)
    for i, w in enumerate((132, 132, 132, 96, 132, 70)):
        y = 70 + i * 22
        d.rounded_rectangle([U(62), U(y), U(62 + w), U(y + 9)], radius=U(4.5), fill=255)
    put(img, done(cv), col, shadow=False, glass=False)
    hdr = canvas(); d = ImageDraw.Draw(hdr)
    d.rounded_rectangle([U(62), U(40), U(150), U(54)], radius=U(7), fill=255)
    put(img, done(hdr), "#1c1c1e", shadow=False, glass=False)


def d_calc(img, col):
    grey = canvas(); orange = canvas(); light = canvas()
    dg, do, dl = ImageDraw.Draw(grey), ImageDraw.Draw(orange), ImageDraw.Draw(light)
    r = 19
    for row in range(4):
        for c in range(4):
            cx, cy = 62 + c * 44, 66 + row * 44
            box = [U(cx - r), U(cy - r), U(cx + r), U(cy + r)]
            if c == 3:
                do.ellipse(box, fill=255)
            elif row == 0:
                dl.ellipse(box, fill=255)
            else:
                dg.ellipse(box, fill=255)
    put(img, done(grey), "#5c5c60", shadow=False)
    put(img, done(light), "#a5a5aa", shadow=False)
    put(img, done(orange), col, shadow=False)


def d_reminders(img, col):
    cols = ("#ff9500", "#0a84ff", "#ff3b30")
    for i, c in enumerate(cols):
        y = 76 + i * 52
        cv = canvas(); d = ImageDraw.Draw(cv)
        d.ellipse([U(52), U(y - 15), U(82), U(y + 15)], outline=255, width=U(6))
        put(img, done(cv), c, shadow=False, glass=False)
        cv = canvas(); d = ImageDraw.Draw(cv)
        d.rounded_rectangle([U(100), U(y - 5), U(204), U(y + 5)], radius=U(5), fill=255)
        put(img, done(cv), "#c7c7cc", shadow=False, glass=False)
    cv = canvas(); d = ImageDraw.Draw(cv)
    d.ellipse([U(57), U(61), U(77), U(81)], fill=255)
    put(img, done(cv), cols[0], shadow=False, glass=False)


def d_clock(img, col):
    face = canvas(); d = ImageDraw.Draw(face)
    d.ellipse([U(38), U(38), U(218), U(218)], fill=255)
    put(img, done(face), "#ffffff")
    ticks = canvas(); d = ImageDraw.Draw(ticks)
    for i in range(12):
        a = i * math.pi / 6
        r0, r1 = (68, 80) if i % 3 else (62, 80)
        d.line([(U(128 + r0 * math.sin(a)), U(128 - r0 * math.cos(a))),
                (U(128 + r1 * math.sin(a)), U(128 - r1 * math.cos(a)))], fill=255, width=U(5 if i % 3 == 0 else 3))
    d.line([(U(128), U(128)), (U(128 + 42 * math.sin(5.4)), U(128 - 42 * math.cos(5.4)))], fill=255, width=U(9))
    d.line([(U(128), U(128)), (U(128 + 62 * math.sin(1.1)), U(128 - 62 * math.cos(1.1)))], fill=255, width=U(7))
    put(img, done(ticks), "#1c1c1e", shadow=False, glass=False)
    sec = canvas(); d = ImageDraw.Draw(sec)
    d.line([(U(128 - 14 * math.sin(3.6)), U(128 + 14 * math.cos(3.6))),
            (U(128 + 70 * math.sin(3.6)), U(128 - 70 * math.cos(3.6)))], fill=255, width=U(3))
    d.ellipse([U(122), U(122), U(134), U(134)], fill=255)
    put(img, done(sec), "#ff9500", shadow=False, glass=False)


def d_pulse(img, col):
    cv = canvas(); d = ImageDraw.Draw(cv)
    pts = [(40, 140), (88, 140), (104, 96), (124, 184), (146, 72), (164, 140), (216, 140)]
    d.line([(U(x), U(y)) for x, y in pts], fill=255, width=U(12), joint="curve")
    for x, y in (pts[0], pts[-1]):
        d.ellipse([U(x - 6), U(y - 6), U(x + 6), U(y + 6)], fill=255)
    put(img, done(cv), col)


def d_snake(img, col):
    cv = canvas(); d = ImageDraw.Draw(cv)
    path = [(64, 176), (64, 128), (128, 128), (128, 80), (192, 80)]
    d.line([(U(x), U(y)) for x, y in path], fill=255, width=U(30), joint="curve")
    for x, y in path[:1]:
        d.ellipse([U(x - 15), U(y - 15), U(x + 15), U(y + 15)], fill=255)
    d.ellipse([U(177), U(65), U(207), U(95)], fill=255)
    put(img, done(cv), col)
    apple = canvas(); d = ImageDraw.Draw(apple)
    d.ellipse([U(164), U(156), U(196), U(188)], fill=255)
    put(img, done(apple), "#ff3b30")


def d_blocks(img, col):
    blocks = [("#ff453a", [(0, 0), (1, 0), (1, 1), (2, 1)]), ("#0a84ff", [(0, 2), (0, 3), (1, 3), (2, 3)]),
              ("#ffd60a", [(2, 2), (3, 2), (3, 3), (3, 1)])]
    for c, cells in blocks:
        cv = canvas(); d = ImageDraw.Draw(cv)
        for cx, cy in cells:
            x, y = 50 + cx * 40, 50 + cy * 40
            d.rounded_rectangle([U(x + 2), U(y + 2), U(x + 38), U(y + 38)], radius=U(7), fill=255)
        put(img, done(cv), c)


def d_2048(img, col):
    font = ImageFont.truetype(os.path.join(HERE, "assets", "plexsans-600.ttf"), U(76))
    cv = canvas(); d = ImageDraw.Draw(cv)
    bb = d.textbbox((0, 0), "2048", font=font)
    d.text(((U(256) - (bb[2] - bb[0])) / 2 - bb[0], (U(256) - (bb[3] - bb[1])) / 2 - bb[1]), "2048", font=font, fill=255)
    put(img, done(cv), col)


def d_python(img, col):
    blue = canvas(); yel = canvas()
    db, dy = ImageDraw.Draw(blue), ImageDraw.Draw(yel)
    db.rounded_rectangle([U(70), U(50), U(150), U(130)], radius=U(26), fill=255)
    db.rounded_rectangle([U(50), U(96), U(132), U(150)], radius=U(20), fill=255)
    dy.rounded_rectangle([U(106), U(126), U(186), U(206)], radius=U(26), fill=255)
    dy.rounded_rectangle([U(124), U(106), U(206), U(160)], radius=U(20), fill=255)
    put(img, done(blue), "#ffffff")
    put(img, done(yel), col)
    eyes = canvas(); d = ImageDraw.Draw(eyes)
    d.ellipse([U(90), U(64), U(104), U(78)], fill=255)
    put(img, done(eyes), "#3d78c8", shadow=False)
    eyes = canvas(); d = ImageDraw.Draw(eyes)
    d.ellipse([U(152), U(178), U(166), U(192)], fill=255)
    put(img, done(eyes), "#3d78c8", shadow=False)


def shape(fn):
    """One layer: fn draws on it in 256ths."""
    cv = canvas()
    fn(ImageDraw.Draw(cv))
    return done(cv)


def rr(x0, y0, x1, y1, r):
    return lambda d: d.rounded_rectangle([U(x0), U(y0), U(x1), U(y1)], radius=U(r), fill=255)


def folder(img, x0, y0, x1, y1, back, front):
    """A folder: the back with its tab, a sheet, the front leaf."""
    w = x1 - x0
    def b(d):
        rr(x0, y0, x0 + w * 0.46, y0 + 50, 14)(d)
        rr(x0, y0 + 18, x1, y1, 16)(d)
    put(img, shape(b), back)
    put(img, shape(rr(x0 + 14, y0 + 32, x1 - 14, y1 - 20, 8)), "#ffffff", shadow=False)
    put(img, shape(rr(x0, y0 + 48, x1, y1, 18)), front)


def d_files(img, col):
    """Kyan: "file manager also an icon that windows and mac has combi
    off": a yellow folder as on Windows, with a friendly face as on a Mac
    -- the face is the one of Kyan's own File Manager picture."""
    folder(img, 40, 48, 216, 208, "#f0a020", "#ffcc3e")
    eyes = shape(lambda d: [d.rounded_rectangle([U(x - 7), U(118), U(x + 7), U(146)], radius=U(7), fill=255) for x in (92, 164)])
    put(img, eyes, "#5a3a00", shadow=False, glass=False)
    smile = shape(lambda d: d.arc([U(92), U(118), U(172), U(184)], 28, 120, fill=255, width=U(8)))
    put(img, smile, "#5a3a00", shadow=False, glass=False)


def d_folder(img, col):
    folder(img, 14, 30, 242, 226, "#1f86dd", "#62c0fb")


def d_disk(img, col):
    """A drive seen from the front, with its platter looking through."""
    put(img, shape(rr(46, 46, 210, 210, 26)), "#6c7684")
    put(img, shape(lambda d: d.ellipse([U(62), U(56), U(194), U(188)], fill=255)), "#eef2f6")
    put(img, shape(lambda d: d.ellipse([U(108), U(102), U(148), U(142)], fill=255)), "#8d97a5")
    put(img, shape(lambda d: d.line([(U(186), U(186)), (U(142), U(136))], fill=255, width=U(12))), "#3c4450")
    put(img, shape(lambda d: d.ellipse([U(172), U(172), U(198), U(198)], fill=255)), "#ff9f0a")


def d_events(img, col):
    """What happened, in order: a line of time with its moments."""
    put(img, shape(rr(71, 48, 79, 208, 4)), "#ffffff", shadow=False)
    for i, (c, w) in enumerate((("#34d158", 104), ("#ffd60a", 80), ("#ff5a4f", 94))):
        y = 72 + i * 56
        put(img, shape(lambda d: d.ellipse([U(57), U(y - 18), U(93), U(y + 18)], fill=255)), c)
        put(img, shape(rr(110, y - 11, 110 + w, y + 11, 11)), "#ffffff")


def d_shield(img, col):
    """HavenDefender: a shield, one half in the shade, with a tick."""
    def outline(k):                                  # k: how far inside the edge
        pts = []
        for i in range(41):                          # the right side, top to bottom
            t = i / 40.0
            x = 74 if t < 0.42 else 74 * max(0.0, math.cos((t - 0.42) / 0.58 * math.pi / 2)) ** 0.8
            pts.append((max(0.0, x - k), 62 + k + t * (150 - 2 * k)))
        top = [(0, 40 + k), (30, 56 + k)]
        right = top + pts
        return [(128 + x, y) for x, y in right] + [(128 - x, y) for x, y in reversed(right)]
    put(img, shape(lambda d: d.polygon([(U(x), U(y)) for x, y in outline(0)], fill=255)), col)
    inner = outline(12)
    put(img, shape(lambda d: d.polygon([(U(x), U(y)) for x, y in inner], fill=255)), "#16a3a0", shadow=False)
    half = [(x, y) for x, y in inner if x >= 128]
    put(img, shape(lambda d: d.polygon([(U(x), U(y)) for x, y in [(128, 52)] + half + [(128, 200)]], fill=255)), "#0c7f88", shadow=False)
    put(img, shape(lambda d: d.line([(U(94), U(126)), (U(120), U(152)), (U(166), U(100))], fill=255, width=U(18), joint="curve")), "#ffffff")


def d_picture(img, col):
    put(img, shape(lambda d: d.ellipse([U(150), U(48), U(198), U(96)], fill=255)), "#ffd60a")
    put(img, shape(lambda d: d.polygon([(U(96), U(212)), (U(176), U(104)), (U(262), U(212)), (U(262), U(262)), (U(96), U(262))], fill=255)), "#2fb36a")
    put(img, shape(lambda d: d.polygon([(U(-10), U(222)), (U(88), U(92)), (U(190), U(222)), (U(190), U(262)), (U(-10), U(262))], fill=255)), "#ffffff")


def d_gear(img, col):
    def g(d):
        c = 128
        for i in range(8):
            a = i * math.pi / 4
            p = []
            for r, t in ((60, -.30), (90, -.19), (90, .19), (60, .30)):
                p.append((U(c + r * math.cos(a + t)), U(c + r * math.sin(a + t))))
            d.polygon(p, fill=255)
        d.ellipse([U(c - 68), U(c - 68), U(c + 68), U(c + 68)], fill=255)
        d.ellipse([U(c - 32), U(c - 32), U(c + 32), U(c + 32)], fill=0)
    put(img, shape(g), col)
    put(img, shape(lambda d: d.ellipse([U(112), U(112), U(144), U(144)], fill=255)), "#ff9f0a")


def d_calendar(img, col):
    put(img, shape(lambda d: d.rectangle([0, 0, U(256), U(82)], fill=255)), col, shadow=False)
    for x in (84, 172):
        put(img, shape(rr(x - 7, 26, x + 7, 60, 7)), "#ffffff")
    for r in range(3):
        for c in range(4):
            on = (r, c) == (1, 2)
            x, y = 48 + c * 43, 102 + r * 40
            put(img, shape(rr(x, y, x + 31, y + 28, 9)), col if on else "#b9bec9", shadow=on)


def d_apps(img, col):
    cols = ("#ff453a", "#ff9f0a", "#34c759", "#0a84ff")
    for i, c in enumerate(cols):
        x, y = 52 + i % 2 * 80, 52 + i // 2 * 80
        put(img, shape(rr(x, y, x + 72, y + 72, 20)), c)


def d_applib(img, col):
    for x, y in ((56, 56), (134, 56), (56, 134)):
        put(img, shape(rr(x, y, x + 66, y + 66, 18)), col)
    def plus(d):
        rr(160, 138, 174, 196, 7)(d)
        rr(138, 160, 196, 174, 7)(d)
    put(img, shape(plus), col)


def d_bin(img, col):
    body = shape(lambda d: d.polygon([(U(48), U(66)), (U(208), U(66)), (U(190), U(238)), (U(66), U(238))], fill=255))
    body = body.filter(ImageFilter.GaussianBlur(5)).point(lambda v: 255 if v > 150 else 0 if v < 105 else (v - 105) * 255 // 45)
    put(img, body, "#b9c4d2")
    for x0, x1 in ((90, 97), (128, 128), (166, 159)):
        put(img, shape(lambda d: d.line([(U(x0), U(96)), (U(x1), U(210))], fill=255, width=U(10))), "#7f8b9b", shadow=False)
    put(img, shape(rr(102, 18, 154, 50, 12)), "#93a0b1")
    put(img, shape(rr(34, 38, 222, 70, 16)), "#dbe2ea")


DRAW = {"@terminal": d_terminal, "@page": d_page, "@calc": d_calc, "@reminders": d_reminders,
        "@clock": d_clock, "@pulse": d_pulse, "@snake": d_snake, "@blocks": d_blocks,
        "@2048": d_2048, "@python": d_python, "@files": d_files, "@folder": d_folder, "@disk": d_disk,
        "@events": d_events, "@shield": d_shield, "@picture": d_picture, "@gear": d_gear, "@calendar": d_calendar,
        "@apps": d_apps, "@applib": d_applib, "@bin": d_bin}
FREE = ("_folder", "trash")          # their own outline, no squircle behind them
KYAN = os.path.join(HERE, "assets", "kyan_icons")
KEEP = ("discord", "music", "net", "notes")   # Kyan's pictures, under the same glass


def rim(body):
    """The edge of the glass: bright where the light comes in (top left) and
    where it leaves (bottom right), and a glow along the bottom."""
    m = arr(mask())
    y, x = np.mgrid[0:S, 0:S].astype(np.float32) / (S - 1)
    inner = arr(squircle_mask(S, BOX - 9))
    edge = blur(np.clip(m - inner, 0, 1), 0.8)
    d = (x + y) - 1                                     # -1 top left .. 1 bottom right
    lay(body, edge * np.clip(0.18 + np.where(d < 0, -d * 1.05, d * 0.75), 0, 0.95), (255, 255, 255))
    deep = blur(np.clip(m - arr(squircle_mask(S, BOX - 40)), 0, 1), 9)
    lay(body, deep * np.clip(y - 0.55, 0, 1) * 0.55, (255, 255, 255))
    lay(body, deep * np.clip(0.45 - y, 0, 1) * 0.35, (255, 255, 255))


def sheen(body):
    hl = Image.new("L", (S, S), 0)
    ImageDraw.Draw(hl).ellipse([-S // 3, -S * 2 // 3, S + S // 3, S // 3], fill=40)
    lay(body, blur(arr(hl), 14), (255, 255, 255))


def finish(body):
    rim(body)
    out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    # a faint edge, so a white icon still has a shape on a white menu
    edge = mask().filter(ImageFilter.MaxFilter(3))
    e = Image.new("RGBA", (S, S), (0, 0, 0, 40)); e.putalpha(edge.point(lambda v: v * 40 // 255))
    out.alpha_composite(e)
    body.putalpha(mask())
    out.alpha_composite(body)
    return out


def draw_icon(spec, free=False):
    top, bot, sym, col = spec
    body = Image.new("RGBA", (S, S), (0, 0, 0, 0)) if free else gradient(top, bot)
    if not free:
        sheen(body)
    if sym.startswith("@"):
        DRAW[sym](body, col)
    else:
        draw_symbol(body, sym, col)
    return body if free else finish(body)


def kyan_icon(name):
    """One of Kyan's own pictures, cut to the same outline."""
    im = Image.open(os.path.join(KYAN, name + ".png")).convert("RGBA")
    bg = im.getpixel((S // 2, 20))[:3] + (255,)
    body = Image.new("RGBA", (S, S), bg)
    body.alpha_composite(im)
    sheen(body)
    return finish(body)


def main():
    only = sys.argv[1:]
    made = 0
    for name in list(SPECS) + list(KEEP):
        if only and name not in only:
            continue
        im = kyan_icon(name) if name in KEEP else draw_icon(SPECS[name], name in FREE)
        im.save(os.path.join(OUT, name + ".png"))
        made += 1
    print("made", made, "icons in", OUT)


if __name__ == "__main__":
    main()
