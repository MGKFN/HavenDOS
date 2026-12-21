# Dice -- roll one to five dice. A small App Library game.
import haven
import random
import time

PIPS = {1: [(1, 1)], 2: [(0, 0), (2, 2)], 3: [(0, 0), (1, 1), (2, 2)],
        4: [(0, 0), (2, 0), (0, 2), (2, 2)], 5: [(0, 0), (2, 0), (1, 1), (0, 2), (2, 2)],
        6: [(0, 0), (2, 0), (0, 1), (2, 1), (0, 2), (2, 2)]}

count = 2
dice = [6, 6]
rolling = 0
best = int((haven.read("best") or b"0").decode() or 0)


def draw_die(x, y, s, v):
    haven.panel(x, y, s, s, 0xFFFFFF, s // 6)
    r = max(3, s // 11)
    for cx, cy in PIPS[v]:
        haven.circle(x + s // 4 + cx * s // 4, y + s // 4 + cy * s // 4, r, 0xD83A4A)


while haven.frame(rolling == 0):
    t = haven.theme()
    w, h = haven.size()
    k = haven.key()
    if k == haven.KEY_RIGHT or k == haven.KEY_UP:
        count = min(5, count + 1)
    if k == haven.KEY_LEFT or k == haven.KEY_DOWN:
        count = max(1, count - 1)
    while len(dice) < count:
        dice.append(1)
    dice = dice[:count]

    haven.clear()
    haven.text(24, 20, "Dice", size=t["size"] * 2, bold=True)
    haven.text(24, 20 + haven.line_h(t["size"] * 2) + 4,
               "%d dice  -  arrows change it, Space rolls" % count, color=t["muted"])

    s = min(120, (w - 48 - (count - 1) * 16) // count)
    x0 = (w - (count * s + (count - 1) * 16)) // 2
    y0 = max(110, (h - s) // 2 - 20)
    if rolling:
        dice = [random.randint(1, 6) for _ in dice]
        rolling -= 1
        if rolling == 0:
            total = sum(dice)
            if total > best:
                best = total
                haven.write("best", str(best).encode())
                haven.toast("New best: %d" % best, "success")
    for i, v in enumerate(dice):
        draw_die(x0 + i * (s + 16), y0, s, v)
    haven.text(x0, y0 + s + 20, "Total %d    Best %d" % (sum(dice), best))
    if (haven.button(w // 2 - 70, y0 + s + 60, 140, 40, "Roll", True, rolling == 0) or k == 32) and rolling == 0:
        rolling = 12
    haven.present()
