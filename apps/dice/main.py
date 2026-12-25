# Dice -- one to six dice, with any number of sides. Click a die to hold it.
import haven
import random

PIPS = {1: [(1, 1)], 2: [(0, 0), (2, 2)], 3: [(0, 0), (1, 1), (2, 2)],
        4: [(0, 0), (2, 0), (0, 2), (2, 2)], 5: [(0, 0), (2, 0), (1, 1), (0, 2), (2, 2)],
        6: [(0, 0), (2, 0), (0, 1), (2, 1), (0, 2), (2, 2)]}
SIDES = (4, 6, 8, 10, 12, 20, 100)
TONE = {4: 0x1C8C74, 8: 0x2F62C9, 10: 0x6E56CF, 12: 0xB0476B, 20: 0xC4473F, 100: 0x3A4256}

count = 2
sides = 6
dice = [6, 6]
held = [False] * 6
rolling = 0
turn = 0                         # rolls since the holds were let go
log = []                         # the last totals
best = {}                        # "2d6" -> the best total


def load():
    global count, sides
    for line in (haven.read("best") or b"").decode().split("\n"):
        p = line.split("=")
        if len(p) == 2 and p[1].isdigit():
            best[p[0]] = int(p[1])
    s = best.pop("last", 2006)   # what was on the table: count * 1000 + sides
    if 1 <= s // 1000 <= 6 and s % 1000 in SIDES:
        count, sides = s // 1000, s % 1000


def save():
    rows = ["%s=%d" % (k, best[k]) for k in best]
    rows.append("last=%d" % (count * 1000 + sides))
    haven.write("best", "\n".join(rows).encode())


def table(c, s):
    # other dice on the table: everything starts again
    global count, sides, dice, held, turn, log
    count, sides = c, s
    dice = [s] * c
    held = [False] * 6
    turn = 0
    log = []
    save()


def roll():
    global rolling, turn
    if all(held[:count]):
        for i in range(6):
            held[i] = False
        turn = 0
    rolling = 14
    turn += 1


def landed():
    total = sum(dice)
    log.append(total)
    if len(log) > 10:
        log.pop(0)
    name = "%dd%d" % (count, sides)
    if turn == 1 and total > best.get(name, 0):
        new = name in best
        best[name] = total
        save()
        if new:
            haven.toast("New best: %d" % total, "success")


def draw_die(x, y, s, v, hold):
    if hold:
        haven.panel(x - 5, y - 5, s + 10, s + 10, 0xF7C948, s // 6 + 4)
    if sides == 6:
        haven.panel(x, y, s, s, 0xFFFFFF, s // 6)
        r = max(3, s // 11)
        for cx, cy in PIPS[v]:
            haven.circle(x + s // 4 + cx * s // 4, y + s // 4 + cy * s // 4, r, 0xD83A4A)
        return
    c = TONE[sides]
    haven.panel(x, y, s, s, c, s // 6)
    t = str(v)
    z = s * 4 // 10
    haven.text(x + (s - haven.text_w(t, z, True)) // 2, y + (s - haven.line_h(z)) // 2, t, color=0xFFFFFF, bg=c, size=z, bold=True)


load()
dice = [sides] * count
while haven.frame(rolling == 0):
    t = haven.theme()
    w, h = haven.size()
    k = haven.key()
    m = haven.mouse()
    if not rolling:
        if k == haven.KEY_RIGHT or k == haven.KEY_UP:
            if count < 6:
                table(count + 1, sides)
        elif k == haven.KEY_LEFT or k == haven.KEY_DOWN:
            if count > 1:
                table(count - 1, sides)
        elif 49 <= k < 49 + count:
            held[k - 49] = not held[k - 49]

    haven.clear()
    haven.text(24, 16, "Dice", size=26, bold=True)
    haven.text(24, 50, "Space rolls. Click a die, or press its number, to hold it.", color=t["muted"])

    # how many, and which
    y = 84
    if haven.button(24, y, 36, 34, "-", False, count > 1 and not rolling):
        table(count - 1, sides)
    s = "%d dice" % count if count > 1 else "1 die"
    haven.text(60 + (76 - haven.text_w(s, 0, True)) // 2, y + 8, s, bold=True)
    if haven.button(136, y, 36, 34, "+", False, count < 6 and not rolling):
        table(count + 1, sides)
    x = 192
    for n in SIDES:
        bw = 54 if n > 99 else 48
        if haven.button(x, y, bw, 34, "d%d" % n, n == sides, not rolling) and n != sides:
            table(count, n)
        x += bw + 6

    s = min(120, (w - 48 - (count - 1) * 18) // count, h - 330)
    s = max(40, s)
    x0 = (w - (count * s + (count - 1) * 18)) // 2
    y0 = 118 + max(16, (h - 118 - 190 - s) // 2)
    if rolling:
        # they stop one after the other
        for i in range(count):
            if not held[i] and rolling > (count - 1 - i) * 2:
                dice[i] = random.randint(1, sides)
        rolling -= 1
        if rolling == 0:
            landed()
    for i in range(count):
        x = x0 + i * (s + 18)
        draw_die(x, y0, s, dice[i], held[i])
        if m[3] and not rolling and x <= m[0] < x + s and y0 <= m[1] < y0 + s:
            held[i] = not held[i]
            draw_die(x, y0, s, dice[i], held[i])

    y = y0 + s + 18
    a = "%d" % sum(dice)
    b = best.get("%dd%d" % (count, sides), 0)
    haven.text((w - haven.text_w(a, 40, True)) // 2, y, a, size=40, bold=True)
    y += haven.line_h(40) + 8
    a = "Roll %d" % turn if turn else "Ready"
    if b:
        a += "     best in one roll %d" % b
    haven.text((w - haven.text_w(a)) // 2, y, a, color=t["muted"])
    y += haven.line_h() + 12
    keep = any(held[:count])
    x = w // 2 - (150 if keep else 70)
    if (haven.button(x, y, 140, 40, "Roll the rest" if keep else "Roll", True, rolling == 0) or k == 32 or k == 10) and rolling == 0:
        roll()
    if keep and haven.button(x + 160, y, 140, 40, "Let go", False, rolling == 0):
        held = [False] * 6
        turn = 0
    y += 52
    if len(log) > 1 and y + haven.line_h() < h:
        a = "Before: " + "  ".join([str(n) for n in log[:-1]])
        haven.text((w - haven.text_w(a)) // 2, y, a, color=t["muted"])
    haven.present()
