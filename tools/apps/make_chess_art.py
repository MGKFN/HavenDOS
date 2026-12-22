#!/usr/bin/env python3
"""make_chess_art.py -- the pieces of apps/chess, drawn from scratch.

    python3 tools/apps/make_chess_art.py        -> apps/chess/pieces.png

Twelve of them, 128 pixels each: king queen rook bishop knight pawn, white
above black. A silhouette from a few shapes, a rim around it, light from
the upper left, and thin lines for collars and crowns.
"""
import math
import os
from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
N, SS = 128, 4
K = N * SS / 100.0


def curve(pts, n=14):
    """A smooth line through the points (Catmull-Rom)."""
    out = []
    p = [pts[0]] + list(pts) + [pts[-1]]
    for i in range(1, len(p) - 2):
        a, b, c, d = p[i - 1:i + 3]
        for k in range(n):
            t = k / n
            out.append(tuple(0.5 * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * t * t
                                    + (3 * b[j] - a[j] - 3 * c[j] + d[j]) * t ** 3) for j in (0, 1)))
    out.append(pts[-1])
    return out


class Shape:
    def __init__(self):
        self.m = Image.new("L", (N * SS, N * SS), 0)
        self.d = ImageDraw.Draw(self.m)
        self.lines = Image.new("L", self.m.size, 0)
        self.ld = ImageDraw.Draw(self.lines)

    def poly(self, pts, v=255):
        self.d.polygon([(x * K, y * K) for x, y in pts], fill=v)

    def dot(self, x, y, r, v=255):
        self.d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=v)

    def box(self, x0, y0, x1, y1, r=0, v=255):
        self.d.rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], r * K, fill=v)

    def turned(self, side):
        """a shape made on a lathe: the right side, mirrored"""
        s = curve(side)
        self.poly(s + [(100 - x, y) for x, y in reversed(s)])

    def line(self, pts, w=2.2):
        self.ld.line([(x * K, y * K) for x, y in pts], fill=255, width=int(w * K), joint="curve")

    def bow(self, y, half, sag=3.0, w=2.2):
        self.line([(50 + half * t / 10, y + sag * (1 - (t / 10) ** 2)) for t in range(-10, 11)], w)

    def base(self):
        self.box(22, 82, 78, 91, 4)
        self.box(28, 75, 72, 84, 4)
        self.line([(27, 82.6), (73, 82.6)], 1.8)


def king():
    s = Shape(); s.base()
    s.turned([(50, 30), (60, 30), (68, 33), (71, 40), (66, 52), (61, 64), (66, 77)])
    s.box(47, 9, 53, 32, 1.5); s.box(40.5, 14.5, 59.5, 20.5, 1.5)
    s.bow(38, 19); s.bow(66, 12, 2)
    s.line([(50, 41), (50, 64)], 1.8)
    return s


def queen():
    s = Shape(); s.base()
    s.poly([(24, 27), (36, 46), (37, 21), (47, 43), (50, 16), (53, 43), (63, 21), (64, 46), (76, 27), (67, 60), (64, 77), (36, 77), (33, 60)])
    for x, y in ((24, 25), (37, 19), (50, 14), (63, 19), (76, 25)):
        s.dot(x, y, 4.2)
    s.bow(57, 17); s.bow(66, 14, 2)
    return s


def rook():
    s = Shape(); s.base()
    s.poly([(36, 42), (64, 42), (66, 77), (34, 77)])
    s.poly([(28, 20), (72, 20), (70, 37), (64, 43), (36, 43), (30, 37)])
    for x in (38.5, 54.5):
        s.box(x, 16, x + 7, 27, 0, 0)
    s.line([(31, 35), (69, 35)]); s.line([(36, 44), (64, 44)], 1.8); s.line([(35, 70), (65, 70)], 1.8)
    return s


def bishop():
    s = Shape(); s.base()
    s.turned([(50, 20), (56, 25), (65, 38), (66, 48), (59, 58), (58, 64), (66, 77)])
    s.dot(50, 16, 5)
    s.bow(56, 10, 2); s.bow(64, 9, 2)
    s.line([(54, 29), (47, 42)], 2.6)
    return s


def knight():
    s = Shape(); s.base()
    s.poly(curve([(36, 78), (37, 66), (46, 55), (50, 47), (42, 50), (34, 55), (27, 57), (22, 51), (25, 44), (31, 36), (35, 27), (40, 21)])
           + [(41, 11), (48, 18)] + curve([(48, 18), (60, 22), (70, 34), (74, 52), (72, 78)]))
    s.line(curve([(52, 25), (61, 32), (66, 45), (66, 70)]), 2.0)
    s.line(curve([(50, 47), (54, 42), (54, 37)]), 1.8)
    s.ld.ellipse([38 * K, 30 * K, 42.6 * K, 34.6 * K], fill=255)
    s.ld.ellipse([26 * K, 48.5 * K, 28.6 * K, 51 * K], fill=255)
    return s


def pawn():
    s = Shape(); s.base()
    s.turned([(50, 44), (57, 45), (58, 52), (60, 64), (68, 77)])
    s.dot(50, 33, 12.5)
    s.box(38, 43.5, 62, 49.5, 3)
    s.line([(39, 49.6), (61, 49.6)], 1.6)
    return s


def paint(s, top, bottom, rim, ink):
    big = s.m.size
    grown = s.m.filter(ImageFilter.GaussianBlur(1.35 * K)).point(lambda v: 255 if v > 22 else 0).filter(ImageFilter.GaussianBlur(1.2))
    img = Image.new("RGBA", big, rim + (0,))
    img.putalpha(grown)
    ramp = Image.linear_gradient("L").resize(big)
    body = Image.composite(Image.new("RGB", big, bottom), Image.new("RGB", big, top), ramp)
    # light from the upper left: the silhouette against itself, moved
    soft = s.m.filter(ImageFilter.GaussianBlur(2.2 * K))
    lit = ImageChops.subtract(soft, ImageChops.offset(soft, int(2.4 * K), int(2.0 * K)))
    dark = ImageChops.subtract(soft, ImageChops.offset(soft, -int(2.6 * K), -int(1.6 * K)))
    body.paste((255, 255, 255), (0, 0), lit.point(lambda v: min(255, v * 5 // 4)))
    body.paste(rim, (0, 0), dark.point(lambda v: v * 3 // 5))
    body.paste(ink, (0, 0), ImageChops.multiply(s.lines, s.m))
    img.paste(body, (0, 0), s.m)
    return img.resize((N, N), Image.LANCZOS)


def sheet():
    out = Image.new("RGBA", (N * 6, N * 2), (0, 0, 0, 0))
    for i, f in enumerate((king, queen, rook, bishop, knight, pawn)):
        out.paste(paint(f(), (255, 252, 244), (222, 209, 186), (58, 46, 38), (120, 100, 82)), (i * N, 0))
        out.paste(paint(f(), (92, 97, 112), (38, 41, 51), (12, 13, 18), (168, 176, 196)), (i * N, N))
    return out


if __name__ == "__main__":
    sheet().save(os.path.join(ROOT, "apps", "chess", "pieces.png"), optimize=True)
