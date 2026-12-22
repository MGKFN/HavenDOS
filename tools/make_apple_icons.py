#!/usr/bin/env python3
"""make_apple_icons.py -- v0.9.19: every app gets a full-colour icon.

Kyan, 21 Dec: "All icons revamped to the ones I sent. But make all icons
like that it's apple like icons." His 14 icons (tools/assets/coloricons,
7 Dec) are rounded squares 238 px wide on a 256 canvas, mostly flat
colour with a soft top-to-bottom shade and one simple symbol. This draws
the same kind of icon for every app id and system name that has no
picture of his yet, so the desktop, the taskbar, Start and Alt+Tab are
one family:

  - the squircle: a superellipse (n = 5), 238 px, like his
  - a vertical gradient between two colours of the app's own
  - a soft inner highlight at the top and a faint edge
  - the symbol: Material Symbols Rounded (the same subset fonts
    tools/make_icons.py reads), or a small drawing for the apps that
    read better as a picture (Calculator, Clock, Terminal, Notes, Text
    Editor, Reminders, System, Snake, 2048, Python)

His own pictures are never overwritten: a name that already has a PNG
in coloricons/ is skipped unless --force <id> names it.

    python3 tools/make_apple_icons.py          (writes the missing PNGs)
    python3 tools/make_color_icons.py          (-> include/icons_color.h)

New apps (the App Library) can use draw_icon(spec) to make theirs.
"""
import math
import os
import sys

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
    "files":      None,                                      # Kyan's
    "todo":       ("#ffffff", "#ececf1", "@reminders", "#ff9500"),
    "havencode":  ("#5b5fe0", "#3a32b8", "code", "#ffffff"),
    "hex":        ("#5f6b7a", "#38414d", "data_object", "#ffffff"),
    "paint":      ("#ff8a3d", "#f2484f", "brush", "#ffffff"),
    "asciiart":   ("#8e8e93", "#5a5a60", "text_fields", "#ffffff"),
    "notes":      None,                                      # Kyan's
    "stopwatch":  ("#ff9f0a", "#f2650a", "timer", "#ffffff"),
    "convert":    ("#34c7a5", "#119c86", "swap_horiz", "#ffffff"),
    "retro":      ("#c9c2b2", "#9b9483", "computer", "#3b3a36"),
    "system":     ("#1e2a3a", "#0b1018", "@pulse", "#32d74b"),
    "clock":      ("#2b2b2e", "#0c0c0d", "@clock", "#ffffff"),
    "neofetch":   ("#64d2ff", "#0a84ff", "info", "#ffffff"),
    "users":      ("#8e8e93", "#636366", "group", "#ffffff"),
    "audit":      ("#ffd60a", "#f4b400", "receipt_long", "#5a4500"),
    "install":    ("#ff6b4a", "#d9381e", "install_desktop", "#ffffff"),
    "selftest":   ("#30d158", "#1a9f3c", "fact_check", "#ffffff"),
    "disk":       ("#aeb4bd", "#7c838d", "hard_drive", "#ffffff"),
    "pci":        ("#2fb36a", "#147a43", "developer_board", "#ffffff"),
    "usb":        ("#5e5ce6", "#3634a3", "usb", "#ffffff"),
    "bootlog":    ("#636366", "#3a3a3c", "article", "#ffffff"),
    "snake":      ("#3ccf6e", "#1f9a4b", "@snake", "#ffffff"),
    "tetris":     ("#1c1c3a", "#0b0b1e", "@blocks", "#ffffff"),
    "pong":       ("#2c2c2e", "#111113", "sports_tennis", "#c6f432"),
    "quiz":       ("#bf5af2", "#8e2fd0", "quiz", "#ffffff"),
    "mines":      ("#d0d4da", "#a4aab3", "flag", "#ff3b30"),
    "2048":       ("#f5c26b", "#ec9a3c", "@2048", "#ffffff"),
    "breakout":   ("#ff375f", "#c8133f", "view_week", "#ffffff"),
    "tictactoe":  ("#ffffff", "#e6e6eb", "tag", "#ff375f"),
    "memory":     ("#ff9fce", "#e7559a", "style", "#ffffff"),
    "matrix":     ("#0b1a0e", "#000000", "grain", "#32d74b"),
    "pipes":      ("#40c8e0", "#1689b8", "plumbing", "#ffffff"),
    "screensvr":  ("#3b3f8f", "#14163f", "bedtime", "#ffd60a"),
    "hacker":     ("#1a1a1a", "#000000", "security", "#32d74b"),
    "fortune":    ("#ffcc00", "#ff9500", "auto_awesome", "#ffffff"),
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
    "radio":      ("#ff2d55", "#c3002f", "music_note", "#ffffff"),
    # system names
    "_start":     ("#ff6b4a", "#d9381e", "grid_view", "#ffffff"),
    "_search":    ("#8e8e93", "#636366", "search", "#ffffff"),
    "_lock":      ("#8e8e93", "#636366", "lock", "#ffffff"),
    "_logout":    ("#8e8e93", "#636366", "logout", "#ffffff"),
    "_restart":   ("#ff9f0a", "#d96d00", "restart_alt", "#ffffff"),
    "_user":      ("#64d2ff", "#0a84ff", "person", "#ffffff"),
    "_bell":      ("#ff453a", "#c41f17", "notifications", "#ffffff"),
    "_star":      ("#ffd60a", "#ff9f0a", "star", "#ffffff"),
    "_history":   ("#8e8e93", "#636366", "history", "#ffffff"),
    "_file":      ("#ffffff", "#e6e6eb", "@page", "#8e8e93"),
    "_usbdrive":  ("#5e5ce6", "#3634a3", "usb", "#ffffff"),
    "_hdd":       ("#aeb4bd", "#7c838d", "hard_drive", "#ffffff"),
    "_desktop":   ("#64d2ff", "#0a84ff", "desktop_windows", "#ffffff"),
    "_pin":       ("#8e8e93", "#636366", "push_pin", "#ffffff"),
    "_quick":     ("#8e8e93", "#636366", "tune", "#ffffff"),
    "_bright":    ("#ffd60a", "#ff9f0a", "brightness_6", "#ffffff"),
    "_mem":       ("#30d158", "#1a9f3c", "memory", "#ffffff"),
    "_cpu":       ("#0a84ff", "#0059c7", "speed", "#ffffff"),
}


def hexc(s, a=255):
    s = s.lstrip("#")
    return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16), a)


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


def put(img, cov, colour, shadow=True):
    """Lay a coverage mask on img in colour, with a faint drop shadow."""
    if shadow:
        sh = cov.filter(ImageFilter.GaussianBlur(4)).point(lambda v: v * 0.22)
        sh_layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        sh_layer.putalpha(sh)
        off = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        off.paste(sh_layer, (0, 4))
        img.alpha_composite(off)
    c = Image.new("RGBA", (S, S), hexc(colour))
    c.putalpha(cov)
    img.alpha_composite(c)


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
    put(img, done(cv), col, shadow=False)
    hdr = canvas(); d = ImageDraw.Draw(hdr)
    d.rounded_rectangle([U(62), U(40), U(150), U(54)], radius=U(7), fill=255)
    put(img, done(hdr), "#1c1c1e", shadow=False)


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
        put(img, done(cv), c, shadow=False)
        cv = canvas(); d = ImageDraw.Draw(cv)
        d.rounded_rectangle([U(100), U(y - 5), U(204), U(y + 5)], radius=U(5), fill=255)
        put(img, done(cv), "#c7c7cc", shadow=False)
    cv = canvas(); d = ImageDraw.Draw(cv)
    d.ellipse([U(57), U(61), U(77), U(81)], fill=255)
    put(img, done(cv), cols[0], shadow=False)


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
    put(img, done(ticks), "#1c1c1e", shadow=False)
    sec = canvas(); d = ImageDraw.Draw(sec)
    d.line([(U(128 - 14 * math.sin(3.6)), U(128 + 14 * math.cos(3.6))),
            (U(128 + 70 * math.sin(3.6)), U(128 - 70 * math.cos(3.6)))], fill=255, width=U(3))
    d.ellipse([U(122), U(122), U(134), U(134)], fill=255)
    put(img, done(sec), "#ff9500", shadow=False)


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


DRAW = {"@terminal": d_terminal, "@page": d_page, "@calc": d_calc, "@reminders": d_reminders,
        "@clock": d_clock, "@pulse": d_pulse, "@snake": d_snake, "@blocks": d_blocks,
        "@2048": d_2048, "@python": d_python}


def draw_icon(spec):
    top, bot, sym, col = spec
    body = gradient(top, bot)
    # a soft highlight on the top third, as on the glass of Kyan's set
    hl = Image.new("L", (S, S), 0)
    ImageDraw.Draw(hl).ellipse([-S // 3, -S * 2 // 3, S + S // 3, S // 3], fill=26)
    hl = hl.filter(ImageFilter.GaussianBlur(18))
    white = Image.new("RGBA", (S, S), (255, 255, 255, 0)); white.putalpha(hl)
    body.alpha_composite(white)
    if sym.startswith("@"):
        DRAW[sym](body, col)
    else:
        draw_symbol(body, sym, col)
    out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    # a faint edge, so a white icon still has a shape on a white menu
    edge = mask().filter(ImageFilter.MaxFilter(3))
    e = Image.new("RGBA", (S, S), (0, 0, 0, 40)); e.putalpha(edge.point(lambda v: v * 40 // 255))
    out.alpha_composite(e)
    body.putalpha(mask())
    out.alpha_composite(body)
    return out


def main():
    force = set(sys.argv[sys.argv.index("--force") + 1:]) if "--force" in sys.argv else set()
    only = [a for a in sys.argv[1:] if not a.startswith("--") and "--force" not in sys.argv]
    made = 0
    for name, spec in SPECS.items():
        if spec is None:
            continue
        if only and name not in only:
            continue
        path = os.path.join(OUT, name + ".png")
        if os.path.exists(path) and name not in force:
            continue
        draw_icon(spec).save(path)
        made += 1
    print("made", made, "icons in", OUT)


if __name__ == "__main__":
    main()
