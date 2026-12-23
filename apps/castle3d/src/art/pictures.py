"""pictures.py -- walls, lettering, faces and screens of Castle 3D.

Copyright (C) 2026 Tech Haven Studios. GPL 2 or later, like the game."""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import models as M

RNG = np.random.default_rng(1992)
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
SERIF = "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"


# ── walls, 64 x 64 ────────────────────────────────────────────────────
def noise(n=64, steps=(4, 8, 16, 32), seed=0):
    """Wraps around, so that a wall goes on into the next."""
    r, out = np.random.default_rng(seed), np.zeros((n, n))
    for i, s in enumerate(steps):
        g = r.uniform(-1, 1, (s, s))
        x = np.arange(n) * s / n
        i0, f = x.astype(int) % s, x - np.floor(x)
        f = f * f * (3 - 2 * f); i1 = (i0 + 1) % s
        a = g[i0][:, i0] * (1 - f)[None] + g[i0][:, i1] * f[None]
        b = g[i1][:, i0] * (1 - f)[None] + g[i1][:, i1] * f[None]
        out += (a * (1 - f)[:, None] + b * f[:, None]) / (i + 1.5)
    return out


def blocks(col, rows, seed, rough=.10, joint=.42, vary=.10, bevel=.22):
    """Stones: rows is a list of (height, [widths])."""
    im, r = np.zeros((64, 64, 3)), np.random.default_rng(seed)
    n = noise(seed=seed)
    y = 0
    for h, ws in rows:
        x = r.integers(0, 64) if len(ws) > 1 else 0
        for w in ws:
            v = 1 + r.uniform(-vary, vary); tint = 1 + r.uniform(-.03, .03, 3)
            for j in range(h):
                for i in range(w):
                    edge = joint if j == h - 1 or i == w - 1 else 1 + bevel if j == 0 or i == 0 else 1 - bevel * .7 if j == h - 2 or i == w - 2 else 1
                    yy, xx = (y + j) % 64, (x + i) % 64
                    im[yy, xx] = np.array(col) * tint * v * edge * (1 + rough * n[yy, xx] * 1.6)
            x += w
        y += h
    return im


def stone(col, seed):
    return blocks(col, [(16, [28, 36]), (16, [32, 32]), (16, [24, 40]), (16, [36, 28])], seed)


def brick(col, seed):
    return blocks(col, [(8, [16] * 4)] * 8, seed, .08, .5, .13, .16)


def planks(col, seed):
    im, n = np.zeros((64, 64, 3)), noise(steps=(4, 16, 32), seed=seed)
    for x in range(64):
        k = x % 16
        e = .4 if k == 15 else 1.2 if k == 0 else 1
        for y in range(64):
            g = math.sin((x + 3 * n[y // 4 * 4 % 64, x]) * 1.9 + (x // 16) * 2) * .07 + n[y // 3 % 64, x] * .10
            im[y, x] = np.array(col) * e * (1 + g)
    for y0, h in ((0, 5), (59, 5), (38, 3)):
        im[y0:y0 + h] = np.array(col) * .72 * (1 + .1 * n[y0:y0 + h, :, None]); im[y0] = np.array(col) * 1.25; im[y0 + h - 1] = np.array(col) * .4
    return im


def panel(col, seed, rivets=True):
    n = noise(seed=seed)
    im = np.array(col) * (1 + .05 * n[..., None])
    for a in (0, 32):
        im[a] *= 1.3; im[a + 31] *= .45; im[:, a] *= 1.25; im[:, a + 31] *= .5
    if rivets:
        for y in (4, 27, 36, 59):
            for x in (4, 27, 36, 59):
                im[y - 1:y + 2, x - 1:x + 2] *= .7; im[y - 1, x - 1:x + 1] = np.array(col) * 1.5
    return im


def on(im, draw, x=0, y=0):
    """A drawing made at 4 times the size, over a wall."""
    big = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    draw(ImageDraw.Draw(big))
    a = np.asarray(big.resize((64, 64), Image.LANCZOS), float)
    k = a[..., 3:] / 255
    return im * (1 - k) + a[..., :3] * k


def banner(d):
    d.rectangle((68, 14, 188, 26), fill=(120, 84, 30)); d.ellipse((58, 10, 78, 30), fill=(214, 168, 60)); d.ellipse((178, 10, 198, 30), fill=(214, 168, 60))
    d.polygon([(76, 24), (180, 24), (180, 210), (128, 176), (76, 210)], fill=(34, 66, 150)); d.polygon([(84, 24), (172, 24), (172, 192), (128, 164), (84, 192)], outline=(222, 178, 64), width=5)
    d.rectangle((106, 74, 150, 130), fill=(222, 178, 64))                     # a tower, the castle's sign
    for x in (100, 121, 142): d.rectangle((x, 60, x + 14, 80), fill=(222, 178, 64))
    d.rectangle((120, 104, 136, 130), fill=(34, 66, 150))


def painting(d):
    d.rectangle((36, 52, 220, 196), fill=(176, 128, 44)); d.rectangle((44, 60, 212, 188), fill=(104, 70, 24)); d.rectangle((52, 68, 204, 180), fill=(120, 170, 214))
    d.ellipse((160, 78, 186, 104), fill=(255, 236, 170)); d.polygon([(52, 150), (96, 96), (130, 136), (160, 110), (204, 150)], fill=(92, 104, 130)); d.rectangle((52, 146, 204, 180), fill=(66, 122, 56)); d.polygon([(110, 180), (124, 146), (132, 146), (150, 180)], fill=(196, 172, 116))


def window(d):
    d.pieslice((76, 28, 180, 132), 180, 360, fill=(70, 70, 78)); d.rectangle((76, 80, 180, 216), fill=(70, 70, 78)); d.pieslice((86, 38, 170, 122), 180, 360, fill=(26, 38, 84)); d.rectangle((86, 80, 170, 206), fill=(26, 38, 84))
    d.ellipse((132, 62, 158, 88), fill=(238, 234, 200))
    for x, y in ((100, 70), (112, 104), (98, 140), (150, 126)): d.ellipse((x, y, x + 5, y + 5), fill=(230, 230, 255))
    for x in (104, 126, 148): d.rectangle((x, 38, x + 5, 206), fill=(30, 30, 34))
    d.rectangle((86, 124, 170, 130), fill=(30, 30, 34)); d.rectangle((66, 206, 190, 220), fill=(120, 120, 128))


def shield(d):
    d.line((60, 60, 196, 196), fill=(200, 206, 216), width=10); d.line((196, 60, 60, 196), fill=(200, 206, 216), width=10); d.line((60, 196, 82, 174), fill=(140, 96, 40), width=16); d.line((196, 196, 174, 174), fill=(140, 96, 40), width=16)
    d.polygon([(84, 70), (172, 70), (172, 130), (128, 190), (84, 130)], fill=(196, 200, 210)); d.polygon([(94, 80), (162, 80), (162, 126), (128, 174), (94, 126)], fill=(160, 32, 30)); d.polygon([(128, 80), (162, 80), (162, 126), (128, 174)], fill=(214, 170, 60))


def switch(d, up):
    d.rectangle((60, 40, 196, 216), fill=(52, 56, 66)); d.rectangle((68, 48, 188, 208), fill=(112, 118, 130)); d.rectangle((96, 84, 160, 172), fill=(30, 32, 38))
    c = (90, 230, 110) if up else (240, 70, 50)
    d.ellipse((112, 56, 144, 78), fill=c)
    if up: d.line((128, 130, 128, 96), fill=(220, 224, 232), width=16); d.ellipse((112, 82, 144, 112), fill=(60, 200, 90))
    else: d.line((128, 130, 128, 160), fill=(220, 224, 232), width=16); d.ellipse((112, 142, 144, 172), fill=(214, 50, 40))
    d.polygon([(128, 178), (112, 198), (144, 198)], fill=(240, 220, 90))


def rails(d):
    for x in (40, 200): d.rectangle((x, 0, x + 18, 256), fill=(66, 70, 80)); d.rectangle((x, 0, x + 5, 256), fill=(180, 186, 198))
    d.rectangle((58, 122, 200, 140), fill=(150, 156, 168)); d.rectangle((58, 122, 200, 127), fill=(210, 214, 224))


def screens(d):
    for x, y, c in ((24, 40, (30, 120, 60)), (136, 40, (24, 70, 140))):
        d.rectangle((x, y, x + 96, y + 84), fill=(28, 30, 36)); d.rectangle((x + 8, y + 8, x + 88, y + 74), fill=c)
        for k in range(5): d.line((x + 14, y + 18 + 12 * k, x + 34 + 11 * ((k * 7) % 5), y + 18 + 12 * k), fill=(150, 255, 180) if x < 100 else (150, 220, 255), width=5)
    d.rectangle((24, 144, 232, 200), fill=(58, 62, 72))
    for k in range(18): d.rectangle((34 + (k % 9) * 22, 154 + k // 9 * 22, 48 + (k % 9) * 22, 166 + k // 9 * 22), fill=((230, 70, 50), (240, 200, 70), (80, 200, 110), (190, 196, 206))[(k * 5) % 4])


def moss(im, seed):
    n = noise(steps=(4, 8, 16), seed=seed)
    m = np.clip((n + np.linspace(-.7, .55, 64)[:, None]) * 3, 0, .8)[..., None]
    return im * (1 - m) + np.array((54, 104, 44)) * (1 + .3 * n[..., None]) * m


def door(kind):
    if kind == "jamb":
        im = panel((104, 110, 122), 41, False); im[:, 24:40] *= .55; im[:, 30:34] = (24, 26, 30)
        return im
    if kind == "lift":
        im = panel((128, 134, 148), 42, False)
        im[:, 30:34] *= .35
        return on(im, lambda d: [d.rectangle((x, 60, x + 40, 130), fill=(40, 60, 90), outline=(200, 206, 216), width=5) for x in (56, 160)] + [d.rectangle((0, 206, 256, 226), fill=(214, 170, 50))] + [d.polygon([(x, 206), (x + 16, 206), (x + 32, 226), (x + 16, 226)], fill=(30, 30, 30)) for x in range(-16, 256, 32)])
    im = planks((132, 82, 40), 43)
    lock = kind == "lock"
    c = (206, 166, 60) if lock else (92, 98, 110)
    def f(d):
        for y in (28, 116, 208): d.rectangle((0, y, 256, y + 20), fill=c); d.rectangle((0, y, 256, y + 4), fill=tuple(min(255, int(v * 1.35)) for v in c))
        for y in (38, 126, 218):
            for x in (24, 92, 160, 228): d.ellipse((x - 6, y - 6, x + 6, y + 6), fill=(40, 42, 48))
        d.ellipse((196, 142, 232, 178), outline=c if lock else (180, 186, 196), width=8)
        if lock: d.rectangle((100, 140, 156, 196), fill=(230, 190, 70)); d.ellipse((118, 150, 138, 170), fill=(20, 20, 20)); d.rectangle((124, 164, 132, 186), fill=(20, 20, 20))
    return on(im, f)


def walls():
    """The wall's number, from 1: (lit side, dark side)"""
    G, B, R, S = (134, 134, 142), (64, 84, 150), (142, 62, 48), (168, 142, 98)
    g1, g2, b1, r1 = stone(G, 1), stone(G, 2), stone(B, 3), brick(R, 4)
    w1, m1, s1 = planks((142, 90, 44), 5), panel((112, 118, 132), 6), stone(S, 7)
    W = {1: g1, 2: g2, 3: on(g1, banner), 4: on(g2, window), 5: moss(g1, 8), 6: on(g2, shield),
         7: b1, 8: stone(B, 9), 9: on(b1, banner), 10: moss(b1, 10),
         11: w1, 12: on(w1, painting), 13: on(w1, shield),
         14: r1, 15: brick(R, 11), 16: on(r1, painting), 17: on(brick(R, 11), banner),
         18: m1, 19: on(m1, screens), 20: s1, 23: stone(S, 12), 24: on(s1, window), 25: on(s1, shield)}
    out = {k: (v, v * .62) for k, v in W.items()}
    lift = panel((128, 134, 148), 42, False)
    out[21] = (on(lift, rails), on(lift, lambda d: switch(d, 0)) * .9)
    out[22] = (on(lift, rails), on(lift, lambda d: switch(d, 1)) * .9)
    return out


# ── lettering ─────────────────────────────────────────────────────────
def text(s, w, h, size, fg, bg=None, font=FONT, shade=None, align="m", ss=4):
    im = Image.new("RGB", (w * ss, h * ss), bg or (0, 0, 0))
    d, f = ImageDraw.Draw(im), ImageFont.truetype(font, size * ss)
    x = {"m": w * ss / 2, "l": 2 * ss}[align]
    a = align + "m"
    if shade: d.text((x + ss, h * ss / 2 + ss), s, shade, f, a)
    d.text((x, h * ss / 2), s, fg, f, a)
    return np.asarray(im.resize((w, h), Image.LANCZOS), float)


def glyph(ch, w=16, h=16, size=17):
    """The big letters of the end of a floor: gold, on that screen's green blue."""
    m = text(ch, w, h, size, (255, 255, 255))[..., :1] / 255
    grad = np.linspace(1.12, .72, h)[:, None, None]
    sh = np.roll(np.roll(m, 1, 0), 1, 1) * (1 - m)
    return np.array((0, 64, 64)) * (1 - m) * (1 - .8 * sh) + np.array((240, 190, 60)) * grad * m


def heading(s, w, h=40, size=22, bg=(0, 0, 0)):
    im = text(s, w, h, size, (255, 255, 255), font=SERIF)[..., :1] / 255
    grad = np.linspace(1.2, .55, h)[:, None, None]
    return np.array(bg) * (1 - im) + np.clip(np.array((236, 186, 58)) * grad, 0, 255) * im


# ── you ───────────────────────────────────────────────────────────────
def face(hurt=0, look=0, mood="", size=(24, 32), bg=(0, 0, 0)):
    """hurt 0..7; look -1, 0, 1"""
    s = 12
    im = Image.new("RGB", (24 * s, 32 * s), bg)
    d = ImageDraw.Draw(im)
    dead = hurt >= 7
    pale = hurt * 7
    skin, dark = (226 - pale, 172 - pale, 134 - pale), (176 - pale, 122 - pale, 90 - pale)
    o = look * s
    d.rounded_rectangle((4 * s, 25 * s, 20 * s, 34 * s), 3 * s, fill=(206, 108, 30)); d.rectangle((9 * s, 23 * s, 15 * s, 27 * s), fill=dark)
    d.ellipse((4 * s, 6 * s, 20 * s, 27 * s), fill=dark); d.ellipse((4.6 * s, 6 * s, 19 * s, 26.4 * s), fill=skin)
    d.pieslice((2.6 * s, 1.6 * s, 21.4 * s, 22 * s), 180, 360, fill=(120, 126, 140)); d.pieslice((4 * s, 2.4 * s, 17 * s, 18 * s), 190, 300, fill=(168, 174, 188)); d.rectangle((2.6 * s, 10.6 * s, 21.4 * s, 12.8 * s), fill=(74, 80, 94)); d.rectangle((10.5 * s, 3 * s, 13.5 * s, 11 * s), fill=(214, 110, 32))
    for x in (8.4 * s, 15.6 * s):
        if dead or mood == "ouch":
            d.line((x - 1.4 * s, 15 * s, x + 1.4 * s, 17.4 * s), fill=(40, 24, 20), width=s // 2); d.line((x + 1.4 * s, 15 * s, x - 1.4 * s, 17.4 * s), fill=(40, 24, 20), width=s // 2)
        else:
            lid = min(hurt, 5) * .16 * s
            d.ellipse((x - 1.9 * s, 14.6 * s, x + 1.9 * s, 17.8 * s), fill=(244, 244, 244)); d.ellipse((x - .9 * s + o, 15.2 * s, x + .9 * s + o, 17.4 * s), fill=(40, 70, 130)); d.rectangle((x - 2 * s, 14.2 * s, x + 2 * s, 14.8 * s + lid), fill=skin)
        d.line((x - 2 * s, 13.8 * s, x + 2 * s, 13.8 * s), fill=(90, 56, 30), width=int(.7 * s))
    d.polygon([(12 * s + o // 2, 16 * s), (13.6 * s + o // 2, 20.4 * s), (10.6 * s + o // 2, 20.4 * s)], fill=dark)
    if mood == "grin": d.chord((8 * s, 19 * s, 16 * s, 25 * s), 0, 180, fill=(250, 250, 250), outline=(90, 40, 30), width=4)
    elif dead or mood == "ouch": d.ellipse((10 * s, 21.4 * s, 14 * s, 25 * s), fill=(70, 24, 20))
    elif hurt < 3: d.arc((8.6 * s, 19 * s, 15.4 * s, 24 * s), 25, 155, fill=(120, 50, 40), width=int(.7 * s))
    else: d.line((9 * s, 23 * s, 15 * s, 22.6 * s), fill=(110, 46, 38), width=int(.7 * s))
    r = np.random.default_rng(5)
    for i in range(hurt * 2):
        x, y = r.uniform(5, 17) * s, r.uniform(12, 24) * s
        c = ((52, 44, 42), (150, 24, 20))[i % 3 == 0]
        d.line((x, y, x + r.uniform(1, 3) * s, y + r.uniform(-1, 2) * s), fill=c, width=int(.6 * s))
        if i % 2: d.ellipse((x, y, x + 1.6 * s, y + 1.2 * s), fill=c)
    if hurt > 2: d.line((14 * s, 4 * s, 17 * s, 8 * s), fill=(30, 32, 38), width=s // 2); d.line((17 * s, 8 * s, 16 * s, 10 * s), fill=(30, 32, 38), width=s // 2)
    if mood == "gold": im = Image.blend(im, Image.new("RGB", im.size, (255, 210, 80)), .4)
    return np.asarray(im.resize(size, Image.LANCZOS), float)


def model(parts, w, h, bg, turn=0, view=1.0, cy=.5, ss=2, down=.10, tilt=0):
    """A model as a picture of w x h."""
    n = max(w, h)
    a = M.render(parts, turn, tilt, n, ss, down=down, view=view, cy=cy).astype(float)
    y0, x0 = (n - h) // 2, (n - w) // 2
    a = a[y0:y0 + h, x0:x0 + w]
    bg = np.broadcast_to(np.array(bg, float), (h, w, 3)) if np.ndim(bg) == 1 else bg
    k = a[..., 3:] / 255
    return bg * (1 - k) + a[..., :3] * k


# ── whole screens ─────────────────────────────────────────────────────
def night(w=320, h=200):
    y = np.linspace(0, 1, h)[:, None, None]
    im = np.broadcast_to(np.array((8, 12, 40)) * (1 - y) + np.array((96, 58, 92)) * y, (h, w, 3)).copy()
    r = np.random.default_rng(3)
    for _ in range(110):
        im[r.integers(0, h * 2 // 3), r.integers(0, w)] = r.integers(130, 255)
    big = Image.fromarray(im.clip(0, 255).astype(np.uint8)).resize((w * 4, h * 4), 0)
    d = ImageDraw.Draw(big)
    d.ellipse((60, 210, 200, 350), fill=(244, 236, 200)); d.ellipse((96, 246, 124, 274), fill=(222, 212, 176)); d.ellipse((142, 290, 162, 310), fill=(222, 212, 176))
    d.polygon([(0, 800), (0, 610), (240, 560), (640, 590), (1000, 550), (1280, 600), (1280, 800)], fill=(20, 22, 34))
    def tower(x, w2, top, c):
        d.rectangle((x, top, x + w2, 800), fill=c)
        for k in range(0, w2, 24): d.rectangle((x + k, top - 16, x + k + 13, top), fill=c)
        d.rectangle((x + w2 - 10, top, x + w2, 800), fill=tuple(int(v * 1.5) for v in c))
    c1, c2 = (34, 36, 54), (44, 46, 68)
    tower(300, 680, 470, c1); tower(240, 130, 330, c2); tower(910, 130, 350, c2); tower(520, 190, 260, c2); tower(430, 90, 400, c1); tower(730, 90, 390, c1)
    d.polygon([(590, 244), (615, 130), (640, 244)], fill=(120, 36, 36)); d.line((615, 130, 615, 96), fill=(190, 190, 200), width=4); d.polygon([(617, 98), (672, 112), (617, 128)], fill=(224, 170, 50))
    r = np.random.default_rng(8)
    for x, y0, y1, st in ((264, 370, 560, 44), (330, 380, 560, 44), (934, 390, 560, 44), (1000, 390, 560, 44), (560, 310, 520, 46), (650, 310, 520, 46), (605, 330, 520, 46), (460, 440, 560, 40), (764, 430, 560, 40)):
        for y in range(y0, y1, st):
            on_ = r.random() < .6
            d.pieslice((x, y - 8, x + 14, y + 8), 180, 360, fill=(255, 206, 96) if on_ else (18, 18, 28)); d.rectangle((x, y, x + 14, y + 16), fill=(255, 206, 96) if on_ else (18, 18, 28))
    d.pieslice((572, 580, 660, 668), 180, 360, fill=(14, 12, 16)); d.rectangle((572, 624, 660, 800), fill=(14, 12, 16))
    return np.asarray(big.resize((w, h), Image.LANCZOS), float)


def put(im, a, x, y, key=None):
    h, w = a.shape[:2]
    if a.shape[2] == 4:
        k = a[..., 3:] / 255; im[y:y + h, x:x + w] = im[y:y + h, x:x + w] * (1 - k) + a[..., :3] * k
    else: im[y:y + h, x:x + w] = a


def letters(im, s, x, y, size, fg, anchor="mm", font=FONT, edge=None):
    big = Image.fromarray(im.clip(0, 255).astype(np.uint8)).resize((im.shape[1] * 4, im.shape[0] * 4), 0)
    d = ImageDraw.Draw(big)
    d.text((x * 4, y * 4), s, fg, ImageFont.truetype(font, size * 4), anchor, stroke_width=10 if edge else 0, stroke_fill=edge)
    return np.asarray(big.resize((im.shape[1], im.shape[0]), Image.BOX), float)


def title():
    im = night()
    put(im, M.render(M.walker("grd", aim=.4), 25, size=112), -0 + 4, 88)
    put(im, M.render(M.boss(aim=.5), -20, size=136), 184, 64)
    a = Image.new("L", (1280, 800)); d = ImageDraw.Draw(a)
    f = ImageFont.truetype(SERIF, 176)
    d.text((640, 120), "CASTLE 3D", 255, f, "mm")
    m = np.asarray(a.resize((320, 200), Image.LANCZOS), float)[..., None] / 255
    dark = np.asarray(a.filter(ImageFilter.MaxFilter(17)).resize((320, 200), Image.LANCZOS), float)[..., None] / 255
    grad = np.interp(np.arange(200), (12, 29, 30, 48), (1.25, .95, .70, 1.05))[:, None, None]
    im = im * (1 - dark) + np.array((40, 10, 10)) * dark
    return im * (1 - m) + np.clip(np.array((236, 184, 60)) * grad, 0, 255) * m


def credits():
    im = night() * .38
    im = letters(im, "CASTLE 3D", 160, 24, 20, (240, 190, 64), font=SERIF)
    for i, (s, c) in enumerate((("The robots of the old castle stopped listening.", 1), ("Somebody has to go in and switch them off.", 1), ("", 0),
                                ("Floors, robots, pictures and music", 0), ("Tech Haven Studios", 1), ("The engine", 0), ("Wolfenstein 3D by id Software, 1992,", 1), ("Wolf4SDL by Moritz Kroll, and Intenseflow", 1), ("Free software: GPL 2 or later", 0))):
        im = letters(im, s, 160, 50 + i * 15, 9 if c else 8, (232, 234, 240) if c else (150, 170, 210))
    return im
