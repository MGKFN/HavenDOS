# Sudoku -- three levels, notes, hints. The game in progress is saved.
import haven
import random
import time
from puzzles import P

LEVELS = ("Easy", "Medium", "Hard")
puz = []
ans = []
cell = []
notes = []
level = 0
sel = 40
pencil = False
done = False
t0 = 0
spent = 0                        # seconds before this sitting
fails = 0


def new(lv):
    # a stored puzzle, turned into one of millions: digits renamed, rows and
    # columns swapped inside their bands -- it keeps exactly one answer
    global puz, ans, cell, notes, level, done, t0, spent, fails, sel
    level = lv
    pool = [p for p in P if p[0] == "emh"[lv]]
    s = pool[random.randint(0, len(pool) - 1)]
    d = list(range(1, 10))
    for i in range(8, 0, -1):
        j = random.randint(0, i)
        d[i], d[j] = d[j], d[i]

    def order():
        o = []
        bands = [0, 1, 2]
        for i in (2, 1):
            j = random.randint(0, i)
            bands[i], bands[j] = bands[j], bands[i]
        for b in bands:
            r = [0, 1, 2]
            for i in (2, 1):
                j = random.randint(0, i)
                r[i], r[j] = r[j], r[i]
            o += [b * 3 + x for x in r]
        return o
    rows, cols = order(), order()
    flip = random.randint(0, 1)
    puz, ans = [], []
    for r in range(9):
        for c in range(9):
            i = rows[c] * 9 + cols[r] if flip else rows[r] * 9 + cols[c]
            v = int(s[1 + i])
            puz.append(d[v - 1] if v else 0)
            ans.append(d[int(s[82 + i]) - 1])
    cell = list(puz)
    notes = [0] * 81
    done = False
    spent = 0
    fails = 0
    sel = 40
    t0 = time.ticks_ms()
    save()


def seconds():
    return spent + (0 if done else time.ticks_diff(time.ticks_ms(), t0) // 1000)


def save():
    haven.write("game", "\n".join(["".join([str(v) for v in x]) for x in (puz, ans, cell)] +
                                  [",".join([str(n) for n in notes]), "%d %d %d %d" % (level, seconds(), fails, done)]).encode())


def load():
    global puz, ans, cell, notes, level, spent, fails, done, t0
    b = haven.read("game")
    try:
        x = b.decode().split("\n")
        a = [[int(c) for c in x[i]] for i in range(3)]
        n = [int(v) for v in x[3].split(",")]
        m = [int(v) for v in x[4].split()]
        if [len(q) for q in a] != [81, 81, 81] or len(n) != 81:
            return False
        puz, ans, cell = a
        notes = n
        level, spent, fails, done = m[0], m[1], m[2], m[3] == 1
        t0 = time.ticks_ms()
        return True
    except Exception:
        return False


def sees(i, j):
    return i // 9 == j // 9 or i % 9 == j % 9 or (i // 27 == j // 27 and i % 9 // 3 == j % 9 // 3)


def put(v):
    global done, spent, fails
    if done or puz[sel]:
        return
    if v == 0:
        cell[sel] = 0
        notes[sel] = 0
    elif pencil:
        cell[sel] = 0
        notes[sel] ^= 1 << v
    else:
        cell[sel] = 0 if cell[sel] == v else v
        notes[sel] = 0
        if cell[sel] and cell[sel] != ans[sel]:
            fails += 1
        if cell[sel]:
            for j in range(81):
                if sees(sel, j):
                    notes[j] &= ~(1 << v)
        if cell == ans:
            spent = seconds()
            done = True
            haven.toast("Solved in %d:%02d" % (spent // 60, spent % 60), "success")
    save()


if not load():
    new(0)
while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    mx, my, down, pressed, released, inside, dbl, right, wh = haven.mouse()
    if k == haven.KEY_UP:
        sel = (sel - 9) % 81
    elif k == haven.KEY_DOWN:
        sel = (sel + 9) % 81
    elif k == haven.KEY_LEFT:
        sel = sel - 1 if sel % 9 else sel + 8
    elif k == haven.KEY_RIGHT:
        sel = sel + 1 if sel % 9 < 8 else sel - 8
    elif 49 <= k <= 57:
        put(k - 48)
    elif k in (48, haven.KEY_BACKSPACE, haven.KEY_DELETE):
        put(0)
    elif k in (ord('n'), 32):
        pencil = not pencil

    c = max(24, min((h - 32) // 9, (w - 236) // 9))
    x0, y0 = 16, (h - c * 9) // 2
    if pressed and x0 <= mx < x0 + 9 * c and y0 <= my < y0 + 9 * c:
        sel = (my - y0) // c * 9 + (mx - x0) // c

    haven.clear()
    haven.fill(x0 - 2, y0 - 2, 9 * c + 4, 9 * c + 4, th["muted"])
    same = cell[sel]
    size = c * 6 // 10
    for i in range(81):
        r, q = i // 9, i % 9
        x, y = x0 + q * c, y0 + r * c
        bg = th["panel"]
        if sees(sel, i):
            bg = th["raised"]
        if same and cell[i] == same:
            bg = 0x2C5AA8
        if i == sel:
            bg = 0x3D7BF0
        gx = 2 if q % 3 == 0 and q else 0
        gy = 2 if r % 3 == 0 and r else 0
        haven.fill(x, y, c, c, th["border"])
        if gx:
            haven.fill(x - 1, y, 2, c, th["muted"])
        if gy:
            haven.fill(x, y - 1, c, 2, th["muted"])
        haven.fill(x + 1, y + 1, c - 1, c - 1, bg)
        v = cell[i]
        lit = bg in (0x2C5AA8, 0x3D7BF0)
        if v:
            ink = 0xFFFFFF if lit else th["text"]
            if not puz[i]:
                ink = 0xFF7A70 if v != ans[i] else (0xFFFFFF if lit else 0x7FB2FF)
            s = str(v)
            haven.text(x + (c - haven.text_w(s, size, puz[i] > 0)) // 2, y + (c - haven.line_h(size)) // 2, s, color=ink, bg=bg, size=size, bold=puz[i] > 0)
        elif notes[i]:
            n = max(9, c // 4)
            for v in range(1, 10):
                if notes[i] & (1 << v):
                    haven.text(x + 4 + (v - 1) % 3 * (c - 6) // 3, y + 1 + (v - 1) // 3 * (c - 4) // 3, str(v), color=0xFFFFFF if lit else th["muted"], bg=bg, size=n)

    x = x0 + 9 * c + 20
    pw = w - x - 16
    haven.text(x, y0, "Sudoku", size=26, bold=True)
    s = seconds()
    haven.text(x, y0 + 36, "%s   %d:%02d" % (LEVELS[level], s // 60, s % 60), color=th["muted"])
    haven.text(x, y0 + 58, "Solved!" if done else "%d wrong" % fails, color=th["muted"])
    b = (pw - 12) // 3
    bh = min(44, (h - 250) // 5)
    y = y0 + 90
    for v in range(1, 10):
        left = 9 - cell.count(v)
        if haven.button(x + (v - 1) % 3 * (b + 6), y + (v - 1) // 3 * (bh + 6), b, bh, str(v), False, left > 0 or pencil):
            put(v)
    y += 3 * (bh + 6) + 4
    pencil = haven.toggle(x, y, pw, 32, "Notes", pencil)
    y += 38
    if haven.button(x, y, (pw - 6) // 2, 34, "Erase"):
        put(0)
    if haven.button(x + (pw + 6) // 2, y, (pw - 6) // 2, 34, "Hint", False, not done and not puz[sel] and cell[sel] != ans[sel]):
        p, pencil = pencil, False
        cell[sel] = 0
        put(ans[sel])
        pencil = p
    y += 42
    if haven.button(x, y, pw, 34, "New game", True):
        i = haven.menu(x, y, list(LEVELS))
        if i >= 0:
            new(i)
    haven.present()
