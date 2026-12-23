"""haven.py -- the haven module on a PC, for trying a Python app before
sending it to the App Library. sdk/tryapp.py starts it; an app never
notices the difference. Needs Pillow; a window needs Tk as well.

It copies third_party/micropython/port/modhaven.c: the same calls, the same
return values, close enough colours and sizes. It is not HavenDOS: this is
ordinary Python, so an app that uses f-strings or a module MicroPython does
not have works here and stops there. tryapp.py warns about the common ones.
"""
import os
import sys
import time as _time
from PIL import Image, ImageDraw, ImageFont, ImageChops

KEY_ESC, KEY_ENTER, KEY_BACKSPACE, KEY_TAB = 0x1B, 10, 8, 9
KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT = 0x148, 0x150, 0x14B, 0x14D
KEY_HOME, KEY_END, KEY_DELETE = 0x147, 0x14F, 0x153

_HERE = os.path.dirname(os.path.abspath(__file__))
_FONTS = os.path.join(_HERE, "..", "..", "tools", "assets")
_THEME = {"bg": 0x1F232A, "panel": 0x2A2D34, "raised": 0x363940, "field": 0x1B1E25,
          "text": 0xE8E4DC, "muted": 0x9A9CA1, "border": 0x4A4D54, "accent": 0x2B3A52,
          "on_accent": 0xFFFFFF, "sel": 0x2B3A52, "sel_text": 0xFFFFFF, "danger": 0xD0453A,
          "size": 16, "radius": 6}


class _State:
    w, h = 716, 540
    app = "."               # the app's folder
    data = None             # its DATA folder
    net = False
    img = None
    events = []             # headless: what happens, one a frame
    window = None           # a tkapp._Window, or None
    open = False
    again = True
    last = 0.0
    clip = ""
    inp = None
    log = []


S = _State


class _In:
    def __init__(self):
        self.mx = self.my = 0
        self.down = self.pressed = self.released = self.dbl = self.right = False
        self.inside = True
        self.wheel = 0
        self.key = -1


S.inp = _In()


def _rgb(c):
    c = int(c)
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255)


_fonts = {}


def _font(px, bold):
    k = (px, bool(bold))
    if k not in _fonts:
        _fonts[k] = ImageFont.truetype(os.path.join(_FONTS, "plexsans-600.ttf" if bold else "plexsans-400.ttf"), px)
    return _fonts[k]


def _need():
    if not S.open:
        raise RuntimeError("call haven.frame() first")


def frame(wait=True):
    prev = S.inp
    i = _In()
    i.mx, i.my, i.down = prev.mx, prev.my, prev.down
    if S.window:
        if not S.window.poll(i, wait and not S.again):
            return False
    else:
        if S.events:
            e = S.events.pop(0)
            if e(i) is False:
                return False
        elif not (wait and S.again):
            return False
    if not wait and S.window:
        el = _time.time() - S.last
        if el < 0.016:
            _time.sleep(0.016 - el)
        S.last = _time.time()
    S.inp = i
    S.again = i.key >= 0 or i.pressed or i.released or bool(i.wheel) or i.right
    if S.img is None or S.img.size != (S.w, S.h):
        S.img = Image.new("RGB", (S.w, S.h), _rgb(_THEME["bg"]))
    S.open = True
    return True


def present():
    _need()
    if S.window:
        S.window.show(S.img)


def size():
    return (S.w, S.h)


def key():
    return S.inp.key


def mouse():
    i = S.inp
    return (i.mx, i.my, i.down, i.pressed, i.released, i.inside, i.dbl, i.right, i.wheel)


def wheel(on):
    pass


def pointer(kind):
    if kind not in ("arrow", "hidden", "text", "ew", "ns", "nwse", "nesw"):
        raise ValueError("pointer: arrow, hidden, text, ew, ns, nwse or nesw")


def theme():
    return dict(_THEME)


def clear(color=None):
    _need()
    S.img.paste(_rgb(_THEME["bg"] if color is None else color), (0, 0, S.w, S.h))


def fill(x, y, w, h, color):
    _need()
    x, y, w, h = _ints(x, y, w, h)
    if w > 0 and h > 0:
        S.img.paste(_rgb(color), (x, y, x + w, y + h))


def _ints(*a):
    for v in a:
        if isinstance(v, float):
            raise TypeError("can't convert float to int (use //)")
    return a


_masks = {}


def _round(x, y, w, h, r, c):
    if w <= 0 or h <= 0:
        return
    r = max(0, min(r, w // 2, h // 2))
    k = (w, h, r)
    m = _masks.get(k)
    if m is None:
        big = Image.new("L", (w * 4, h * 4), 0)
        ImageDraw.Draw(big).rounded_rectangle([0, 0, w * 4 - 1, h * 4 - 1], r * 4, fill=255)
        m = big.resize((w, h), Image.BOX)
        if len(_masks) > 400:
            _masks.clear()
        _masks[k] = m
    S.img.paste(_rgb(c), (x, y, x + w, y + h), m)


def panel(x, y, w, h, color=None, radius=None):
    _need()
    _ints(x, y, w, h)
    _round(x, y, w, h, _THEME["radius"] if radius is None else radius, _THEME["panel"] if color is None else color)


def circle(cx, cy, r, color):
    _need()
    _ints(cx, cy, r)
    _round(cx - r, cy - r, 2 * r, 2 * r, r, color)


def text(x, y, s, color=None, bg=None, size=0, bold=False, maxw=0):
    _need()
    _ints(x, y, size, maxw)
    s = str(s)
    px = size if size > 0 else _THEME["size"]
    f = _font(min(px, 200), bold)
    maxw = maxw if maxw > 0 else S.w - x
    if f.getlength(s) > maxw:
        while s and f.getlength(s + "...") > maxw:
            s = s[:-1]
        s += "..."
    ImageDraw.Draw(S.img).text((x, y + line_h(px) * 78 // 100), s, font=f, fill=_rgb(_THEME["text"] if color is None else color), anchor="ls")


def text_w(s, size=0, bold=False):
    return int(_font(size if size > 0 else _THEME["size"], bold).getlength(s) + 0.5)


def line_h(size=0):
    return (size if size > 0 else _THEME["size"]) * 13 // 10


def load_image(name):
    p = os.path.join(S.app, name)
    im = Image.open(p).convert("RGBA")
    r, g, b, a = im.split()
    return (im.width, im.height, bytearray(Image.merge("RGBA", (b, g, r, a)).tobytes()))


def image(x, y, w, h, pixels):
    _need()
    if len(pixels) * getattr(pixels, "itemsize", 1) < w * h * 4:
        raise ValueError("pixels: w*h*4 bytes")
    im = Image.frombytes("RGBA", (w, h), bytes(pixels)[:w * h * 4])
    b, g, r, a = im.split()
    S.img.paste(Image.merge("RGB", (r, g, b)), (x, y), a)


def _hit(x, y, w, h):
    return x <= S.inp.mx < x + w and y <= S.inp.my < y + h


def button(x, y, w, h, label, primary=False, enabled=True):
    _need()
    _ints(x, y, w, h)
    t = _THEME
    c = t["accent"] if primary else t["raised"]
    if not enabled:
        c = t["panel"]
    _round(x, y, w, h, t["radius"], t["border"])
    _round(x + 1, y + 1, w - 2, h - 2, t["radius"], c)
    tw = text_w(label, 0, primary)
    text(x + max(4, (w - tw) // 2), y + (h - line_h()) // 2, label, t["text"] if enabled else t["muted"], bold=primary, maxw=w - 4)
    return bool(enabled and S.inp.released and _hit(x, y, w, h))


def toggle(x, y, w, h, label, on):
    _need()
    text(x, y + (h - line_h()) // 2, label)
    _round(x + w - 44, y + h // 2 - 12, 44, 24, 12, 0x3D7BF0 if on else _THEME["raised"])
    circle(x + w - (12 if on else 32), y + h // 2, 9, 0xFFFFFF)
    return (not on) if S.inp.released and _hit(x, y, w, h) else bool(on)


def checkbox(x, y, w, h, label, on):
    _need()
    _round(x, y + h // 2 - 9, 18, 18, 4, 0x3D7BF0 if on else _THEME["raised"])
    text(x + 28, y + (h - line_h()) // 2, label)
    return (not on) if S.inp.released and _hit(x, y, w, h) else bool(on)


def textfield(x, y, w, h, text_, focused, hint=""):
    _need()
    entered = False
    if S.inp.pressed:
        focused = _hit(x, y, w, h)
    if focused:
        k = S.inp.key
        if k == KEY_ENTER:
            entered = True
        elif k == KEY_BACKSPACE:
            text_ = text_[:-1]
        elif 32 <= k < 127 and len(text_) < 255:
            text_ += chr(k)
    _round(x, y, w, h, _THEME["radius"], 0x3D7BF0 if focused else _THEME["border"])
    _round(x + 1, y + 1, w - 2, h - 2, _THEME["radius"], _THEME["field"])
    text(x + 8, y + (h - line_h()) // 2, text_ + ("|" if focused else "") if text_ or focused else hint,
         _THEME["text"] if text_ or focused else _THEME["muted"], maxw=w - 16)
    return (text_, bool(focused), entered)


def listbox(x, y, w, h, items, sel, top, focused=True):
    _need()
    rh = line_h() + 8
    vis = max(1, h // rh)
    opened = False
    if focused and items:
        if S.inp.key == KEY_UP:
            sel = max(0, sel - 1)
        if S.inp.key == KEY_DOWN:
            sel = min(len(items) - 1, sel + 1)
        if S.inp.key == KEY_ENTER:
            opened = True
    if S.inp.pressed and _hit(x, y, w, h):
        i = top + (S.inp.my - y) // rh
        if i < len(items):
            opened = S.inp.dbl
            sel = i
    top = min(top, max(0, sel))
    top = max(top, sel - vis + 1, 0)
    _round(x, y, w, h, _THEME["radius"], _THEME["field"])
    for r in range(vis):
        i = top + r
        if i >= len(items):
            break
        if i == sel:
            fill(x + 2, y + r * rh, w - 4, rh, _THEME["sel"])
        text(x + 10, y + r * rh + 4, items[i], maxw=w - 20)
    return (sel, top, opened)


def progress(x, y, w, h, percent):
    _need()
    _round(x, y, w, h, h // 2, _THEME["raised"])
    p = max(0, min(100, percent))
    _round(x, y, w * p // 100, h, h // 2, 0x3D7BF0)


def menu(x, y, items):
    S.log.append("menu %r" % (items,))
    return S.window.menu(x, y, items) if S.window else -1


def dialog(title, message, buttons=["OK"]):
    S.log.append("dialog %s: %s %r" % (title, message, list(buttons)))
    return S.window.dialog(title, message, buttons) if S.window else 0


def toast(message, kind="info"):
    S.log.append("toast [%s] %s" % (kind, message))
    if S.window:
        S.window.toast(message)
    if kind not in ("info", "success", "warning", "error"):
        raise ValueError("toast kind")


def copy(text_):
    S.clip = text_


def paste():
    return S.clip


def _path(name):
    if not name or name[0] in "./" or "/" in name or ".." in name or len(name) >= 40:
        raise ValueError("file names: letters, digits, . _ - only")
    return os.path.join(S.data, name)


def read(name):
    try:
        with open(_path(name), "rb") as f:
            return f.read()
    except OSError:
        return None


def write(name, data):
    if isinstance(data, str):
        data = data.encode()
    os.makedirs(S.data, exist_ok=True)
    with open(_path(name), "wb") as f:
        f.write(data)
    return True


def exists(name):
    return os.path.exists(_path(name))


def remove(name):
    try:
        os.remove(_path(name))
        return True
    except OSError:
        return False


def files():
    return sorted(os.listdir(S.data)) if S.data and os.path.isdir(S.data) else []


def get(url):
    if not S.net:
        raise OSError("this app did not ask for the network (app.json, permissions)")
    import urllib.request
    return urllib.request.urlopen(url, timeout=20).read(512 * 1024)
