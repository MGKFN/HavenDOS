"""haven3d.py -- the haven3d module for tryapp.py: a rough look at 3D on a PC.

The same calls as third_party/micropython/port/modhaven3d.c. Whole triangles
in one colour, the far ones first: a texture shows as its average colour, and
where things cut through each other it is not exact. HavenDOS draws it right.
"""
import math

from PIL import ImageDraw

import haven

_on = False
_meshes, _textures, _tris = {}, {}, []
_next = [1]


def _need():
    if not _on:
        raise ValueError("haven3d: draw between begin() and end()")


def _mul(a, b):
    """a, then b first: b is applied to a point before a (rows of 4)"""
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def _unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return [c / n for c in v] if n else [0, 0, 0]


def _cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _pt(m, p):
    return [m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + m[i][3] for i in range(3)]


def begin(sky=0, fov=60, near=0.1, far=500):
    global _on, _m, _stack, _col, _alpha, _light, _fog, _tex, _sky, _near, _cot
    if not 1 < fov < 179 or near <= 0 or far <= near:
        raise ValueError("begin(sky, fov, near, far)")
    haven._need()
    _on, _m, _stack = True, [[float(i == j) for j in range(4)] for i in range(4)], []
    _col, _alpha, _light, _fog, _tex, _sky, _near = 0xffffff, 1, None, None, None, sky, near
    _cot = 1 / math.tan(math.radians(fov / 2))
    haven.clear(sky)
    _tris.clear()


def end():
    global _on
    if _on:
        d = ImageDraw.Draw(haven.S.img, "RGBA")
        for _, pts, c in sorted(_tris, key=lambda t: -t[0]):
            d.polygon(pts, fill=c)
    _on = False


def camera(ex, ey, ez, x, y, z):
    global _m
    _need()
    f = _unit([x - ex, y - ey, z - ez])
    s = _unit(_cross(f, [0, 1, 0]))
    if s == [0, 0, 0]:
        s = [1, 0, 0]
    u = _cross(s, f)
    _m = [s + [0], u + [0], [-c for c in f] + [0], [0, 0, 0, 1]]
    move(-ex, -ey, -ez)


def push():
    _need()
    if len(_stack) >= 31:
        raise ValueError("push() without pop(): 31 at most")
    _stack.append(_m)


def pop():
    global _m
    _need()
    if not _stack:
        raise ValueError("pop() without push()")
    _m = _stack.pop()


def move(x, y, z):
    global _m
    _need()
    _m = _mul(_m, [[1, 0, 0, x], [0, 1, 0, y], [0, 0, 1, z], [0, 0, 0, 1]])


def turn(degrees, x=0, y=None, z=0):
    global _m
    _need()
    x, y, z = _unit([x, (0 if x else 1) if y is None else y, z])
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    k = 1 - c
    _m = _mul(_m, [[x * x * k + c, x * y * k - z * s, x * z * k + y * s, 0], [y * x * k + z * s, y * y * k + c, y * z * k - x * s, 0],
                   [z * x * k - y * s, z * y * k + x * s, z * z * k + c, 0], [0, 0, 0, 1]])


def scale(x, y=None, z=None):
    global _m
    _need()
    _m = _mul(_m, [[x, 0, 0, 0], [0, x if y is None else y, 0, 0], [0, 0, x if z is None else z, 0], [0, 0, 0, 1]])


def _screen(p):
    w, h = haven.size()
    return (w / 2 + p[0] / -p[2] * _cot * h / 2, h / 2 - p[1] / -p[2] * _cot * h / 2)


def where(x, y, z):
    _need()
    p = _pt(_m, (x, y, z))
    return _screen(p) + (-p[2],) if p[2] < 0 else None


def color(rgb, alpha=1):
    global _col, _alpha
    _need()
    _col, _alpha = rgb & 0xffffff, alpha


def light(*a):
    global _light
    _need()
    _light = (_unit([_m[i][0] * a[0] + _m[i][1] * a[1] + _m[i][2] * a[2] for i in range(3)]), a[3] if len(a) > 3 else 0.3) if len(a) > 2 else None


def fog(*a):
    global _fog
    _need()
    _fog = a if len(a) > 1 else None


def texture(w, h, pixels, smooth=True):
    if w < 1 or h < 1 or w > 2048 or h > 2048 or len(pixels) < w * h * 4:
        raise ValueError("pixels: w*h*4 bytes")
    b = bytes(pixels[:w * h * 4])
    _textures[_next[0]] = [sum(b[k::4]) / (w * h) / 255 for k in (2, 1, 0)]
    _next[0] += 1
    return _next[0] - 1


def use(t):
    global _tex
    _need()
    if t is not None and t not in _textures:
        raise ValueError("no such texture")
    _tex = None if t is None else _textures[t]


def _draw(points, colors):
    for i in range(0, len(points) // 9 * 9, 9):
        p = [_pt(_m, points[i + k:i + k + 3]) for k in (0, 3, 6)]
        if any(-q[2] < _near for q in p):
            continue
        c = [colors[i // 3 + k] for k in range(3)] if colors else [_col] * 3
        c = [sum(v >> s & 255 for v in c) / 3 for s in (16, 8, 0)]
        if _tex:
            c = [a * b for a, b in zip(c, _tex)]
        if _light:
            n = _unit(_cross([p[1][k] - p[0][k] for k in range(3)], [p[2][k] - p[0][k] for k in range(3)]))
            if sum(a * b for a, b in zip(n, p[0])) > 0:
                n = [-v for v in n]
            k = min(1, _light[1] + (1 - _light[1]) * max(0, sum(a * b for a, b in zip(n, _light[0]))))
            c = [v * k for v in c]
        far = -sum(q[2] for q in p) / 3
        if _fog:
            k = max(0, min(1, (_fog[1] - far) / (_fog[1] - _fog[0])))
            c = [v * k + (_sky >> s & 255) * (1 - k) for v, s in zip(c, (16, 8, 0))]
        _tris.append((far, [_screen(q) for q in p], tuple(int(v) for v in c) + (int(255 * _alpha),)))


def _check(points, colors, uvs, normals):
    n = len(points) // 3
    if (colors is not None and len(colors) < n) or (uvs is not None and len(uvs) < 2 * n) or (normals is not None and len(normals) < 3 * n):
        raise ValueError("every corner needs its color, uv and normal")
    return [float(v) for v in points], colors and list(colors)


def triangles(points, colors=None, uvs=None, normals=None):
    _need()
    _draw(*_check(points, colors, uvs, normals))


def mesh(points, colors=None, uvs=None, normals=None):
    _meshes[_next[0]] = _check(points, colors, uvs, normals)
    _next[0] += 1
    return _next[0] - 1


def draw(m):
    _need()
    if m not in _meshes:
        raise ValueError("no such mesh")
    _draw(*_meshes[m])


def free_mesh(m):
    _meshes.pop(m, None)


def free_texture(t):
    _textures.pop(t, None)


def _quad(a, b, c, d):
    _draw([v for q in (a, b, c, a, c, d) for v in q], None)


def cube(size=1):
    _need()
    s = size / 2
    for k in range(3):
        for e in (-s, s):
            _quad(*[[(e, a, b)[(j - k) % 3] for j in range(3)] for a, b in ((-s, -s), (s, -s), (s, s), (-s, s))])


def ball(radius=0.5, parts=16):
    _need()
    k = max(4, min(64, parts))

    def p(i, j):
        t, o = math.pi * j / (k // 2), 2 * math.pi * i / k
        return radius * math.sin(t) * math.sin(o), radius * math.cos(t), radius * math.sin(t) * math.cos(o)
    for j in range(k // 2):
        for i in range(k):
            _quad(p(i, j), p(i, j + 1), p(i + 1, j + 1), p(i + 1, j))


def plane(size=10, tiles=1):
    """in pieces, so that some of it stays when it reaches behind you"""
    _need()
    s = size / 12
    for i in range(-6, 6):
        for j in range(-6, 6):
            _quad((i * s, 0, j * s), (i * s, 0, j * s + s), (i * s + s, 0, j * s + s), (i * s + s, 0, j * s))
