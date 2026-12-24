# Clock & Calendar, by ITACHI.UCHIHA (Mercury).
#
# An analog and a digital clock, a month calendar, timezones and three
# themes. The original, clockcalendar.py, is a desktop program for Tk;
# this is the same app on HavenDOS's haven module.
import haven
import math
import time
import zones as Z

WEEKDAYS = ("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")
LONGDAYS = ("Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday")
MONTHS = ("January", "February", "March", "April", "May", "June", "July",
          "August", "September", "October", "November", "December")

NAMES = ("Dark", "Light", "Midnight")
THEMES = {
    "Dark": {
        "bg": 0x1E1F22, "panel": 0x202225, "panel2": 0x2B2D31, "fg": 0xDBDEE1, "fg_dim": 0x80848E,
        "accent": 0x5865F2, "today_fg": 0xFFFFFF, "inactive": 0x3A3D42, "border": 0x232428,
        "dial": 0x17181B, "hand": 0xDBDEE1, "hand_sec": 0x5865F2},
    "Light": {
        "bg": 0xE8E9EB, "panel": 0xFFFFFF, "panel2": 0xF0F1F3, "fg": 0x1E1F22, "fg_dim": 0x6A6E76,
        "accent": 0x5865F2, "today_fg": 0xFFFFFF, "inactive": 0xDADCE0, "border": 0xD4D7DC,
        "dial": 0xEEF0F1, "hand": 0x1E1F22, "hand_sec": 0xFF5C8A},
    "Midnight": {
        "bg": 0x0F111A, "panel": 0x141828, "panel2": 0x1D2335, "fg": 0xDFE3F3, "fg_dim": 0x7C86A8,
        "accent": 0x7AA2FF, "today_fg": 0x0F111A, "inactive": 0x29304A, "border": 0x090B12,
        "dial": 0x181C2E, "hand": 0xDFE3F3, "hand_sec": 0x7AA2FF},
}
PC = "PC clock"                   # the time as the PC's own clock has it

theme = "Dark"
T = THEMES[theme]
shown = None                      # the zone on the clock; None: PC clock
home = None                       # the zone the PC's clock is set to, once told
picking = ""                      # "": no list, "zone" or "home"
wanted = None                     # the zone chosen before home was known
psel = 0                          # the list: selected row, first row
ptop = 0
mx = my = 0
pressed = released = down = False
again = True


def load():
    global theme, T, shown, home
    try:
        v = haven.read("config").decode().split("\n")
        if v[0] in THEMES:
            theme = v[0]
            T = THEMES[theme]
        home = Z.find(v[2])
        shown = Z.find(v[1]) if home else None
    except Exception:
        pass


def save():
    haven.write("config", "\n".join([theme, shown[0] if shown else PC, home[0] if home else ""]).encode())


def now():
    """seconds since 1970 as the shown clock reads them"""
    t = int(time.time())
    if shown is None or home is None:
        return t
    u = Z.to_utc(home, t)
    return u + Z.offset(shown, u) * 60


def today():
    return now() // 86400


def long_date(n):
    y, m, d = Z.date(n)
    return "%s, %s %02d, %d" % (LONGDAYS[Z.weekday(n)], MONTHS[m - 1], d, y)


# ── drawing ────────────────────────────────────────────────────────

def hit(x, y, w, h):
    return x <= mx < x + w and y <= my < y + h


def centred(x, y, w, s, size, color, bg, bold=False):
    haven.text(x + max(0, (w - haven.text_w(s, size, bold)) // 2), y, s, color=color, bg=bg, size=size, bold=bold, maxw=w)


def fit(s, w, size, least, bold=False):
    """the biggest size, up to `size`, at which s is w wide at most"""
    while size > least and haven.text_w(s, size, bold) > w:
        size -= 1
    return size


def button(x, y, w, h, label, size=14, bold=True, drop=False):
    over = hit(x, y, w, h)
    bg = T["accent"] if over and down else T["inactive"] if over else T["panel2"]
    fg = T["today_fg"] if over and down else T["fg"]
    haven.panel(x, y, w, h, T["inactive"] if theme == "Light" else T["border"], 6)
    haven.panel(x + 1, y + 1, w - 2, h - 2, bg, 5)
    ty = y + (h - haven.line_h(size)) // 2
    if drop:
        haven.text(x + 12, ty, label, color=fg, bg=bg, size=size, bold=bold, maxw=w - 40)
        for i in range(5):
            haven.fill(x + w - 22 + i, y + h // 2 - 2 + i, 9 - 2 * i, 1, T["fg_dim"])
    else:
        centred(x + 4, ty, w - 8, label, size, fg, bg, bold)
    return over and released


def arrow(x, y, w, h, way):
    r = button(x, y, w, h, "")
    c = T["today_fg"] if hit(x, y, w, h) and down else T["fg"]
    for i in range(6):
        px = x + w // 2 + (i - 3 if way < 0 else 2 - i)
        haven.fill(px, y + h // 2 - i, 1, 2 * i + 1, c)
    return r


def stroke(x0, y0, x1, y1, width, color):
    """a line with round ends and smooth edges, as a picture:
    (x, y, w, h, pixels)"""
    hw = width / 2
    left, top = int(min(x0, x1) - hw) - 1, int(min(y0, y1) - hw) - 1
    w, h = int(max(x0, x1) + hw) + 2 - left, int(max(y0, y1) + hw) + 2 - top
    buf = bytearray(w * h * 4)
    r, g, b = color >> 16 & 255, color >> 8 & 255, color & 255
    x0, y0, x1, y1 = x0 - left - 0.5, y0 - top - 0.5, x1 - left - 0.5, y1 - top - 0.5
    dx, dy = x1 - x0, y1 - y0
    l2 = dx * dx + dy * dy
    steep = abs(dy) >= abs(dx)
    span = hw * 1.5 + 2
    for i in range(h if steep else w):
        c = x0 + (i - y0) * dx / dy if steep else y0 + (i - x0) * dy / dx
        for j in range(max(0, int(c - span)), min(w if steep else h, int(c + span) + 2)):
            px, py = (j, i) if steep else (i, j)
            u = ((px - x0) * dx + (py - y0) * dy) / l2
            u = 0 if u < 0 else 1 if u > 1 else u
            ex, ey = px - x0 - u * dx, py - y0 - u * dy
            a = hw + 0.5 - math.sqrt(ex * ex + ey * ey)
            if a > 0:
                o = (py * w + px) * 4
                buf[o] = b
                buf[o + 1] = g
                buf[o + 2] = r
                buf[o + 3] = 255 if a >= 1 else int(a * 255)
    return (left, top, w, h, buf)


def ray(cx, cy, turn, r0, r1, width, color):
    """from r0 to r1 out of the middle; turn 0 to 1, clockwise from 12"""
    a = turn * 2 * math.pi
    s, c = math.sin(a), -math.cos(a)
    return stroke(cx + r0 * s, cy + r0 * c, cx + r1 * s, cy + r1 * c, width, color)


face = []                         # the marks of the dial and what they were made for
face_for = None
hands = []                        # hour and minute hand
hands_for = None


def clock_face(cx, cy, r, secs):
    global face, face_for, hands, hands_for
    k = r / 118                   # the original's dial is 118 across the middle
    if face_for != (cx, cy, r, theme):
        face_for = (cx, cy, r, theme)
        face = []
        for i in range(12):
            big = i % 3 == 0
            face.append(ray(cx, cy, i / 12, r - (26 if big else 24) * k, r - (10 if big else 18) * k,
                            (4 if big else 2) * k, T["fg"] if big else T["fg_dim"]))
    s, m = secs % 60, secs // 60 % 720
    if hands_for != (face_for, m, s // 10):
        hands_for = (face_for, m, s // 10)
        hands = [ray(cx, cy, m / 720, 0, 55 * k, 6 * k, T["hand"]),
                 ray(cx, cy, (m % 60 * 60 + s) / 3600, 0, 82 * k, 4 * k, T["hand"])]
    haven.circle(cx, cy, r, T["inactive"])
    haven.circle(cx, cy, r - 3, T["dial"])
    for p in face:
        haven.image(*p)
    for p in hands:
        haven.image(*p)
    haven.image(*ray(cx, cy, s / 60, 0, 92 * k, max(1.5, 2 * k), T["hand_sec"]))
    haven.circle(cx, cy, max(3, int(5 * k)), T["hand_sec"])


# ── the clock ──────────────────────────────────────────────────────

def clock_panel(x, y, w, h):
    haven.panel(x, y, w, h, T["panel"], 8)
    secs = now()
    r = max(30, min((w - 40) // 2, (h - 208) // 2))
    top = y + max(12, (h - 2 * r - 188) // 2)
    clock_face(x + w // 2, top + r, r, secs)
    ty = top + 2 * r + 12
    s, m, hr = secs % 60, secs // 60 % 60, secs // 3600 % 24
    big = fit("12:00:00 AM", w - 20, 32, 16, True)
    centred(x + 6, ty + (32 - big) // 2, w - 12, "%d:%02d:%02d %s" % ((hr + 11) % 12 + 1, m, s, "PM" if hr >= 12 else "AM"), big, T["fg"], T["panel"], True)
    d = long_date(secs // 86400)
    centred(x + 6, ty + 44, w - 12, d, fit(d, w - 14, 15, 11), T["fg_dim"], T["panel"])
    centred(x + 6, ty + 74, w - 12, "Timezone", 12, T["fg_dim"], T["panel"])
    bw = min(w - 32, 240)
    if button(x + (w - bw) // 2, ty + 92, bw, 32, shown[0] if shown else PC, 14, False, True):
        pick("" if picking == "zone" else "zone")
    if home:
        s = "This PC's clock: " + home[0]
        tw = min(w - 16, haven.text_w(s, 12) + 4)
        bx = x + (w - tw) // 2
        over = hit(bx, ty + 128, tw, 22)
        haven.text(bx, ty + 132, s, color=T["fg"] if over else T["fg_dim"], bg=T["panel"], size=12, maxw=tw)
        if over:
            haven.fill(bx, ty + 149, tw, 1, T["fg_dim"])
            if released:
                pick("" if picking == "home" else "home")


# ── the calendar ───────────────────────────────────────────────────

selected = 0                      # a day number
year, month = 2026, 1


def show(n):
    """the calendar on this day"""
    global selected, year, month
    selected = max(Z.days(1, 1, 1), min(Z.days(9999, 12, 31), n))
    year, month = Z.date(selected)[:2]


def turn_month(by):
    global year, month
    i = max(12, min(9999 * 12 + 11, year * 12 + month - 1 + by))
    year, month = i // 12, i % 12 + 1


def calendar_panel(x, y, w, h):
    global selected
    haven.panel(x, y, w, h, T["panel"], 8)
    pad = 16
    x, y, w, h = x + pad, y + pad, w - 2 * pad, h - 2 * pad
    bx = x + w - 136
    name = "%s %d" % (MONTHS[month - 1], year)
    big = fit(name, w - 146, 21, 16, True)
    if haven.text_w(name, big, True) > w - 146:
        name = "%s %d" % (MONTHS[month - 1][:3], year)
        big = 14
    haven.text(x, y + 1 + (21 - big) // 2, name, color=T["fg"], bg=T["panel"], size=big, bold=True, maxw=w - 142)
    if arrow(bx, y, 32, 30, -1):
        turn_month(-1)
    if button(bx + 36, y, 64, 30, "Today"):
        show(today())
    if arrow(bx + 104, y, 32, 30, 1):
        turn_month(1)
    y += 42
    cw = w // 7
    x += (w - 7 * cw) // 2
    haven.fill(x, y, 7 * cw, 28, T["panel2"])
    for i in range(7):
        centred(x + i * cw, y + 5, cw, WEEKDAYS[i], 13, T["fg_dim"], T["panel2"], True)
    y += 30
    ch = max(18, min(64, (h - 42 - 30 - 30) // 6))
    first = Z.days(year, month, 1)
    col = Z.weekday(first)
    now_day = today()
    size = 15 if ch >= 26 else 13
    ty = (ch - 2 - haven.line_h(size)) // 2
    for i in range(Z.month_len(year, month)):
        n = first + i
        cx, cy = x + (col + i) % 7 * cw, y + (col + i) // 7 * ch
        over = hit(cx, cy, cw, ch)
        lit = n == now_day or n == selected
        bg = T["accent"] if lit else T["inactive"] if over else T["panel2"]
        fg = T["today_fg"] if lit else T["fg"]
        haven.fill(cx + 1, cy + 1, cw - 2, ch - 2, bg)
        centred(cx + 1, cy + 1 + ty, cw - 2, str(i + 1), size, fg, bg, lit)
        if over and pressed:
            selected = n
    s = "Selected: " + long_date(selected)
    haven.text(x, y + 6 * ch + 6, s, color=T["fg_dim"], bg=T["panel"], size=fit(s, 7 * cw - 4, 14, 11), maxw=7 * cw)


# ── the list of timezones ──────────────────────────────────────────

ROW = 28


def rows():
    # the PC's own clock is no answer to "home"
    return Z.ZONES if picking == "home" else [None] + Z.ZONES


def pick(what):
    global picking, psel, ptop, again
    picking = what
    again = True
    if what:
        cur = home if what == "home" else shown
        z = rows()
        psel = z.index(cur) if cur in z else 0
        ptop = max(0, psel - 4)


def choose(z):
    global shown, home, wanted
    if picking == "home":
        home = z
        if wanted:
            shown, wanted = wanted, None
        pick("")
    elif z and not home:
        wanted = z
        pick("home")
        return
    else:
        shown = z
        pick("")
    save()
    show(today())


def zone_panel(x, y, w, h, key, wheel):
    global psel, ptop, wanted
    haven.panel(x, y, w, h, T["panel"], 8)
    x, y, w, h = x + 16, y + 16, w - 32, h - 32
    ask = picking == "home"
    haven.text(x, y + 1, "This PC's clock" if ask else "Timezone", color=T["fg"], bg=T["panel"], size=21, bold=True, maxw=w - 90)
    if button(x + w - 80, y, 80, 30, "Cancel") or key == haven.KEY_ESC:
        wanted = None
        pick("")
        return
    y += 40
    h -= 40
    if ask:
        haven.text(x, y - 2, "Which timezone is this PC's clock set to?", color=T["fg"], bg=T["panel"], size=14, maxw=w)
        haven.text(x, y + 18, "Asked once, to work out the time elsewhere.", color=T["fg_dim"], bg=T["panel"], size=13, maxw=w)
        y += 44
        h -= 44
    z = rows()
    vis = max(1, h // ROW)
    old = psel
    if key == haven.KEY_UP:
        psel -= 1
    elif key == haven.KEY_DOWN:
        psel += 1
    elif key == haven.KEY_HOME:
        psel = 0
    elif key == haven.KEY_END:
        psel = len(z) - 1
    elif key == haven.KEY_ENTER:
        choose(z[psel])
        return
    elif 65 <= key <= 122:            # a letter: the next name that starts with it
        for i in range(1, len(z) + 1):
            q = (psel + i) % len(z)
            if (z[q][0] if z[q] else PC)[0].lower() == chr(key).lower():
                psel = q
                break
    psel = max(0, min(len(z) - 1, psel))
    if psel != old:
        ptop = min(ptop, psel)
        ptop = max(ptop, psel - vis + 1)
    ptop = max(0, min(len(z) - vis, ptop - wheel * 3))
    t = int(time.time())
    u = Z.to_utc(home, t) if home else t
    for i in range(vis):
        n = ptop + i
        if n >= len(z):
            break
        ry = y + i * ROW
        over = hit(x, ry, w - 10, ROW)
        bg = T["accent"] if n == psel else T["inactive"] if over else T["panel"]
        fg = T["today_fg"] if n == psel else T["fg"]
        dim = T["today_fg"] if n == psel else T["fg_dim"]
        haven.panel(x, ry, w - 10, ROW - 2, bg, 5)
        haven.text(x + 10, ry + 4, z[n][0] if z[n] else PC, color=fg, bg=bg, size=14, maxw=w - 110)
        s = "" if not z[n] or "fixed" in z[n][0] else Z.offset_name(Z.offset(z[n], u))
        if s:
            haven.text(x + w - 20 - haven.text_w(s, 13), ry + 5, s, color=dim, bg=bg, size=13)
        if over and released:
            choose(z[n])
            return
    if len(z) > vis:
        full = vis * ROW - 2
        bar = max(20, full * vis // len(z))
        haven.panel(x + w - 5, y, 5, full, T["panel2"], 2)
        haven.panel(x + w - 5, y + (full - bar) * ptop // (len(z) - vis), 5, bar, T["fg_dim"], 2)


# ── the window ─────────────────────────────────────────────────────

def set_theme():
    global theme, T, again
    i = haven.menu(66, max(0, haven.size()[1] - 40), list(NAMES))
    if i >= 0:
        theme = NAMES[i]
        T = THEMES[theme]
        save()
    again = True


def draw(w, h, key, wheel):
    haven.clear(T["bg"])
    body = h - 58
    lw = max(200, min(340, w * 2 // 5))
    clock_panel(10, 10, lw, body)
    if picking:
        zone_panel(lw + 20, 10, w - lw - 30, body, key, wheel)
    else:
        calendar_panel(lw + 20, 10, w - lw - 30, body)
    haven.text(12, h - 33, "Theme", color=T["fg_dim"], bg=T["bg"], size=13)
    return button(66, h - 40, 130, 30, theme, 14, False, True)


load()
show(today())
haven.wheel(True)
last = None
day = today()
while haven.frame(False):
    k = haven.key()
    px, py = mx, my
    mx, my, down, pressed, released, inside, dbl, right, wh = haven.mouse()
    size = haven.size()
    used = k >= 0 or pressed or released or wh != 0
    # nothing touched and the same second: what is on the screen is right
    if not (used or again) and (px, py) == (mx, my) and last == (int(time.time()), size):
        continue
    again = used
    last = (int(time.time()), size)
    if today() != day:                # midnight: the marked day goes along
        if selected == day:
            show(today())
        day = today()
    if not picking:
        if k == haven.KEY_LEFT:
            show(selected - 1)
        elif k == haven.KEY_RIGHT:
            show(selected + 1)
        elif k == haven.KEY_UP:
            show(selected - 7)
        elif k == haven.KEY_DOWN:
            show(selected + 7)
        elif k in (ord(","), ord("<")) or wh > 0:
            turn_month(-1)
        elif k in (ord("."), ord(">")) or wh < 0:
            turn_month(1)
        elif k in (ord("t"), haven.KEY_HOME):
            show(today())
        elif k == ord("z"):
            pick("zone")
            k = -1
    if draw(size[0], size[1], k, wh):
        haven.present()
        set_theme()
    else:
        haven.present()
