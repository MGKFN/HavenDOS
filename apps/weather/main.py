# Weather, for HavenDOS: now, the next 24 hours, and seven days, for the
# places you keep. What the service sends is read in service.py.
import haven
import time
import service as D

DAYS = ("Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday")
OLD = 15 * 60                         # seconds until it is asked again

kept = []                             # (name, where, lat, lon)
cur = 0
fahr = False
now = None                            # the forecast shown
got = 0                               # when it came
trouble = ""
finding = False                       # the page to choose a place
query = ""
found = None
qsel = qtop = 0
qfocus = True
job = None                            # what is asked next frame, after "one moment" was drawn
mx = my = 0
pressed = False


def load():
    global kept, cur, fahr
    try:
        for l in haven.read("places").decode().split("\n"):
            f = l.split("\t")
            if len(f) == 4:
                kept.append(tuple(f))
        v = haven.read("choices").decode().split("\n")
        cur = min(max(int(v[0]), 0), max(len(kept) - 1, 0))
        fahr = v[1] == "F"
    except Exception:
        pass


def save():
    haven.write("places", "\n".join(["\t".join(p) for p in kept]).encode())
    haven.write("choices", ("%d\n%s" % (cur, "F" if fahr else "C")).encode())


def url(s):
    """the service, or the one a test puts in its place"""
    t = haven.read("server")
    if t:
        return t.decode().strip() + s[s.find("/v1/"):]
    return s


def last(p):
    return "last-%s-%s" % (p[2], p[3])


def show_kept():
    """what came last for this place, at once"""
    global now, got, trouble
    now = None
    got = 0
    trouble = ""
    if not kept:
        return
    b = haven.read(last(kept[cur]))
    if b:
        try:
            i = b.find(b"\n")
            now = D.forecast(b[i + 1:].decode())
            got = int(b[:i])
        except Exception:
            now = None


def ask():
    global now, got, trouble
    p = kept[cur]
    try:
        b = haven.get(url(D.FORECAST) + "&latitude=%s&longitude=%s" % (p[2], p[3]))
        now = D.forecast(b.decode())
        got = int(time.time())
        trouble = ""
        haven.write(last(p), str(got).encode() + b"\n" + b)
    except OSError as e:
        trouble = "No connection to the weather service (%s)" % e
    except Exception:
        trouble = "The weather service sent something that can't be read"


def look():
    global found, qsel, qtop, trouble
    qsel = qtop = 0
    trouble = ""
    try:
        found = D.places(haven.get(url(D.PLACES) + D.quote(query.strip())).decode())
    except OSError as e:
        found = None
        trouble = "No connection to the weather service (%s)" % e
    except Exception:
        found = None
        trouble = "The weather service sent something that can't be read"


def choose(i):
    global kept, cur, finding, query, found, job
    p = found[i]
    for k, q in enumerate(kept):
        if q[2:] == p[2:]:
            cur = k
            break
    else:
        kept = (kept + [p])[-8:]
        cur = len(kept) - 1
    finding = False
    query = ""
    found = None
    save()
    show_kept()
    job = ask


# ── drawing ────────────────────────────────────────────────────────

def cloud(x, y, s, c):
    """in a square of s at x, y"""
    haven.circle(x + s * 30 // 100, y + s * 58 // 100, s * 17 // 100, c)
    haven.circle(x + s * 50 // 100, y + s * 46 // 100, s * 23 // 100, c)
    haven.circle(x + s * 72 // 100, y + s * 57 // 100, s * 18 // 100, c)
    haven.fill(x + s * 30 // 100, y + s * 56 // 100, s * 42 // 100, s * 19 // 100, c)


def picture(x, y, s, kind, day, bg):
    sun, white, grey, blue = (0xFFB627, 0xE8EEF7, 0xA9B4C4, 0x58A6FF) if dark else (0xF59E0B, 0xB9C6D8, 0x8D9AAD, 0x2F7DE1)
    if kind == "sun" or kind == "few":
        k = s if kind == "sun" else s * 3 // 4
        cx, cy, r = x + s // 2, y + s // 2, k * 26 // 100
        if kind == "few":
            cx, cy = x + s * 62 // 100, y + s * 36 // 100
        if day:
            if kind == "sun" and s > 40:
                for dx, dy in ((0, -10), (7, -7), (10, 0), (7, 7), (0, 10), (-7, 7), (-10, 0), (-7, -7)):
                    haven.circle(cx + dx * k * 42 // 1000, cy + dy * k * 42 // 1000, max(1, k * 4 // 100), sun)
            haven.circle(cx, cy, r, sun)
        else:
            haven.circle(cx, cy, r, 0xE6E2C8 if dark else 0x9AA3BD)
            haven.circle(cx + r // 2, cy - r // 3, r * 8 // 10, bg)
        if kind == "few":
            cloud(x - s * 6 // 100, y + s * 12 // 100, s * 9 // 10, white)
        return
    if kind == "fog":
        for i, (a, b) in enumerate(((22, 60), (12, 76), (26, 58), (16, 62))):
            haven.panel(x + s * a // 100, y + s * (28 + i * 14) // 100, s * b // 100, max(2, s * 7 // 100), grey, max(1, s * 3 // 100))
        return
    up = 0 if kind == "cloud" else s * 14 // 100
    cloud(x, y - up, s, white if kind in ("cloud", "drizzle", "snow") else grey)
    d = max(1, s * 3 // 100)
    if kind == "storm":
        for i in range(max(3, s * 26 // 100)):                    # a bolt, a line at a time
            w = s * 10 // 100
            k = s * 26 // 100
            off = (k // 2 - i) * 2 // 5 if i < k * 55 // 100 else (k - i) * 2 // 5
            haven.fill(x + s // 2 + off, y + s * 62 // 100 + i, max(1, w * (k - i // 2) // k), 1, sun)
        return
    drops = {"drizzle": ((36, 72), (62, 72)), "rain": ((30, 70), (50, 70), (70, 70), (40, 84), (60, 84)),
             "sleet": ((34, 72), (66, 72), (50, 84)), "snow": ((32, 72), (52, 72), (72, 72), (42, 85), (62, 85))}.get(kind, ())
    for i, (a, b) in enumerate(drops):
        px, py = x + s * a // 100, y + s * b // 100
        if kind == "snow" or (kind == "sleet" and i == 2):
            haven.circle(px, py, max(1, s * 4 // 100), white)
        else:
            haven.panel(px - d // 2, py - s * 4 // 100, max(2, d), max(3, s * 11 // 100), blue, max(1, d // 2))


def centred(x, y, w, s, size, color, bg, bold=False):
    haven.text(x + max(0, (w - haven.text_w(s, size, bold)) // 2), y, s, color=color, bg=bg, size=size, bold=bold, maxw=w)


def ago(t):
    n = (int(time.time()) - t) // 60
    if n < 1:
        return "just now"
    if n < 60:
        return "%d minute%s ago" % (n, "" if n == 1 else "s")
    if n < 48 * 60:
        return "%d hour%s ago" % (n // 60, "" if n < 120 else "s")
    return "%d days ago" % (n // 1440)


def page_find(W, H, T):
    global query, qfocus, qsel, qtop, finding, job, kept, cur
    lh = haven.line_h()
    haven.text(24, 20, "Choose a place", size=26, bold=True)
    bh = lh + 16
    query, qfocus, enter = haven.textfield(24, 70, W - 48 - 110, bh, query, qfocus, "A town or a postal code")
    if haven.button(W - 24 - 100, 70, 100, bh, "Search", True, len(query.strip()) > 1) or (enter and len(query.strip()) > 1):
        job = look
    y = 70 + bh + 14
    if kept and haven.button(W - 24 - 100, 18, 100, bh, "Back"):
        finding = False
    if job:
        haven.text(24, y, "One moment...", color=T["muted"])
        return
    if trouble:
        haven.text(24, y, trouble, color=T["danger"], maxw=W - 48)
        return
    if found is None:
        haven.text(24, y, "The places you keep (click one, or its x to remove it)" if kept else "Its name is sent to Open-Meteo.com to find it.", color=T["muted"], maxw=W - 48)
        y += lh + 10
        for i, p in enumerate(kept):
            if y + bh > H - 40:
                break
            haven.panel(24, y, W - 48, bh, T["raised"])
            haven.text(38, y + 8, p[0] + (", " + p[1] if p[1] else ""), bg=T["raised"], maxw=W - 48 - bh - 24)
            if haven.button(W - 24 - bh, y, bh, bh, "x"):
                haven.remove(last(p))
                kept = kept[:i] + kept[i + 1:]
                cur = min(cur, max(0, len(kept) - 1)) if cur >= len(kept) else cur - (1 if i < cur else 0)
                save()
                show_kept()
                return
            if pressed and 24 <= mx < W - 24 - bh and y <= my < y + bh:
                cur = i
                finding = False
                save()
                show_kept()
                job = ask if time.time() - got > OLD else None
                return
            y += bh + 6
        return
    if not found:
        haven.text(24, y, "No place has that name. Try it in English, or a bigger town nearby.", color=T["muted"], maxw=W - 48)
        return
    was = qsel
    qsel, qtop, opened = haven.listbox(24, y, W - 48, H - y - 46, [p[0] + (", " + p[1] if p[1] else "") for p in found], qsel, qtop, not qfocus)
    if pressed and y <= my < H - 46:
        qfocus = False
    first = pressed and qsel == was == qtop and y < my < y + haven.line_h() + 10      # a click on the one that is lit already
    if opened or first or (qsel != was and pressed):
        choose(qsel)


def page_now(W, H, T):
    global fahr, finding, qfocus, job
    lh, p = haven.line_h(), kept[cur]
    bh = lh + 14
    # the buttons
    x = W - 20
    for l in ("Refresh", "\u00b0C" if fahr else "\u00b0F", "Places"):
        w = haven.text_w(l) + 28
        x -= w
        if haven.button(x, 16, w, bh, l):
            if l == "Refresh":
                job = ask
            elif l == "Places":
                finding = qfocus = True
            else:
                fahr = not fahr
                save()
        x -= 8
    haven.text(24, 14, p[0], size=26, bold=True, maxw=x - 40)
    haven.text(24, 48, p[1], color=T["muted"], maxw=x - 40)
    if now is None:
        haven.text(24, 100, "One moment..." if job else trouble, color=T["muted"] if job else T["danger"], maxw=W - 48)
        return
    # now
    big = min(150, max(80, H // 5))
    words, kind = D.words(now["code"])
    picture(20, 76, big, kind, now["day"], T["bg"])
    haven.text(34 + big, 80, D.degrees(now["temp"], fahr), size=min(76, big * 6 // 10), bold=True)
    haven.text(36 + big, 80 + big * 6 // 10 + 14, words, size=20)
    lines = ["Feels like " + D.degrees(now["feels"], fahr)]
    if now["damp"] is not None:
        lines.append("Humidity %d%%" % now["damp"])
    if now["wind"] is not None:
        lines.append("Wind %d %s" % ((now["wind"] * 0.6214 + 0.5, "mph") if fahr else (now["wind"] + 0.5, "km/h")))
    if now["days"]:
        lines.append("Sunrise %s, sunset %s" % (now["days"][0][5], now["days"][0][6]))
    lx = max(36 + big + 190, W // 2)
    for i, l in enumerate(lines):
        haven.text(lx, 86 + i * (lh + 5), l, color=T["muted"], maxw=W - lx - 16)
    # the hours
    y = 76 + big + 16
    hh = lh * 2 + 50
    n = max(4, min(24, (W - 48) // 62))
    cw = (W - 48) // n
    haven.panel(20, y, W - 40, hh, T["panel"])
    for i, h in enumerate(now["hours"][:n]):
        cx = 24 + i * cw
        centred(cx, y + 8, cw, "Now" if i == 0 else h[0], 0, T["muted"], T["panel"])
        picture(cx + (cw - 30) // 2, y + 8 + lh, 30, D.words(h[2])[1], h[4], T["panel"])
        centred(cx, y + 40 + lh, cw, D.degrees(h[1], fahr), 0, T["text"], T["panel"], True)
    y += hh + 12
    # the days, each with the band of its temperatures
    days = now["days"]
    lows = [d[2] for d in days if d[2] is not None]
    highs = [d[3] for d in days if d[3] is not None]
    if lows and highs:
        lo, hi = min(lows), max(highs)
        span = max(1, hi - lo)
        rh = min(44, max(lh + 4, (H - y - lh - 16) // max(1, len(days))))
        bx, bw = W * 56 // 100, W * 30 // 100
        for i, d in enumerate(days):
            if y + rh > H - lh - 8:
                break
            ty = y + (rh - lh) // 2
            haven.text(24, ty, "Today" if i == 0 else DAYS[D.weekday(d[0])], bold=i == 0, maxw=W // 5)
            picture(W * 20 // 100, y + (rh - 30) // 2, 30, D.words(d[1])[1], True, T["bg"])
            haven.text(W * 20 // 100 + 38, ty, "%d%% %s" % (d[4], "snow" if D.words(d[1])[1] == "snow" else "rain") if d[4] else "", color=0x58A6FF if dark else 0x2F7DE1, maxw=W // 6)
            s = D.degrees(d[2], fahr)
            haven.text(bx - 12 - haven.text_w(s), ty, s, color=T["muted"])
            haven.panel(bx, y + rh // 2 - 3, bw, 7, T["raised"], 3)
            if d[2] is not None and d[3] is not None:
                a = int((d[2] - lo) * bw / span)
                haven.panel(bx + a, y + rh // 2 - 3, max(8, int((d[3] - d[2]) * bw / span)), 7, 0xFF9F0A, 3)
            haven.text(bx + bw + 12, ty, D.degrees(d[3], fahr), bold=True)
            y += rh
    s = "One moment..." if job else (trouble + ". " if trouble else "") + "Updated " + ago(got)
    haven.text(24, H - lh - 6, s, color=T["danger"] if trouble and not job else T["muted"], maxw=W - 48 - 210)
    s = "Weather data by Open-Meteo.com"
    haven.text(W - 24 - haven.text_w(s), H - lh - 6, s, color=T["muted"])


load()
show_kept()
if not kept:
    finding = True
elif time.time() - got > OLD or time.time() < got:
    job = ask
dark = True
drawn = False                         # "one moment" is on the screen
while haven.frame(job is None and not drawn):
    W, H = haven.size()
    T = haven.theme()
    dark = (T["bg"] >> 16 & 255) + (T["bg"] >> 8 & 255) + (T["bg"] & 255) < 384
    m = haven.mouse()
    mx, my, pressed = m[0], m[1], m[3]
    k = haven.key()
    todo, drawn = job if drawn else None, False
    if todo:
        job = None
        todo()
        pressed = False
    elif not finding and kept:
        if k in (haven.KEY_LEFT, haven.KEY_RIGHT) and len(kept) > 1:
            cur = (cur + (1 if k == haven.KEY_RIGHT else -1)) % len(kept)
            save()
            show_kept()
            job = ask if time.time() - got > OLD else None
        elif k in (ord("r"), ord("R")):
            job = ask
    haven.clear()
    if finding or not kept:
        finding = True
        page_find(W, H, T)
    else:
        page_now(W, H, T)
    haven.present()
    drawn = job is not None
