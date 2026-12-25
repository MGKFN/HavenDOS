# Lights Out -- a press flips a light and its neighbours. Turn them all off.
import haven
import random

N = 5
top = max(1, int((haven.read("level") or b"1").decode() or 1))      # the newest level reached
stars = [int(c) for c in (haven.read("stars") or b"").decode() if c in "0123"]
level = top
grid = [0] * 25
start = []
presses = 0
par = 0
cur = 12
won = False
undo = []
hint = -1
helped = False


def flip(g, i):
    r, c = i // N, i % N
    for a, b in ((r, c), (r - 1, c), (r + 1, c), (r, c - 1), (r, c + 1)):
        if 0 <= a < N and 0 <= b < N:
            g[a * N + b] ^= 1


def solve(g):
    # The top row decides everything: whatever is still on in a row can only
    # be put out from the row below. So try all 32 top rows and keep the
    # shortest way.
    best = None
    for first in range(32):
        t = list(g)
        p = []
        for c in range(N):
            if first >> c & 1:
                p.append(c)
                flip(t, c)
        for i in range(N, 25):
            if t[i - N]:
                p.append(i)
                flip(t, i)
        if not any(t[20:]) and (best is None or len(p) < len(best)):
            best = p
    return best or []


def new():
    # made by pressing lights, so it can always be solved; a level is the
    # same puzzle every time
    global grid, start, presses, par, won, undo, hint, helped
    random.seed(level * 7919)
    n = min(15, 2 + level // 2)
    while True:
        grid = [0] * 25
        done = []
        while len(done) < n:
            i = random.randint(0, 24)
            if i not in done:
                done.append(i)
                flip(grid, i)
        if sum(grid) > 2:
            break
    start = list(grid)
    par = len(solve(grid))
    again()


def again():
    global grid, presses, won, undo, hint, helped
    grid = list(start)
    presses = 0
    won = False
    undo = []
    hint = -1
    helped = False


def earned():
    if helped:
        return 1
    return 3 if presses <= par else 2 if presses <= par + 4 else 1


def press(i):
    global presses, won, top, hint
    if won:
        return
    flip(grid, i)
    undo.append(i)
    presses += 1
    hint = -1
    if sum(grid) == 0:
        won = True
        while len(stars) < level:
            stars.append(0)
        if earned() > stars[level - 1]:
            stars[level - 1] = earned()
            haven.write("stars", "".join([str(s) for s in stars]).encode())
        if level == top:
            top += 1
            haven.write("level", str(top).encode())


def back():
    global presses, hint
    if undo and not won:
        flip(grid, undo.pop())
        presses -= 1
        hint = -1


def go(n):
    global level
    if 1 <= n <= top:
        level = n
        new()


def star(x, y, r, on):
    # five points, as rows of dots from the top down
    c = 0xF7C948 if on else haven.theme()["raised"]
    rows = (1, 2, 3, 10, 8, 6, 6, 7, 5)
    for i, half in enumerate(rows):
        a = max(1, half * r // 10)
        haven.fill(x - a, y - r + i * 2 * r // 9, a * 2, 2 * r // 9 + 1, c)


new()
while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    mx, my, down, pressed, released, inside, dbl, right, wh = haven.mouse()
    if k == haven.KEY_UP:
        cur = (cur - N) % 25
    elif k == haven.KEY_DOWN:
        cur = (cur + N) % 25
    elif k == haven.KEY_LEFT:
        cur = cur - 1 if cur % N else cur + N - 1
    elif k == haven.KEY_RIGHT:
        cur = cur + 1 if cur % N < N - 1 else cur - N + 1
    elif k in (32, haven.KEY_ENTER):
        if won:
            go(level + 1)
        else:
            press(cur)
    elif k in (ord('u'), haven.KEY_BACKSPACE, 26):
        back()
    c = min((h - 176) // N, (w - 40) // N, 110)
    x0, y0 = (w - N * c) // 2, 92
    if pressed and x0 <= mx < x0 + N * c and y0 <= my < y0 + N * c:
        cur = (my - y0) // c * N + (mx - x0) // c
        press(cur)

    haven.clear()
    haven.text(20, 14, "Lights Out", size=26, bold=True)
    s = "%d press%s, can be done in %d" % (presses, "" if presses == 1 else "es", par)
    haven.text(20, 50, s, color=th["muted"])
    # the level, and the ones before it
    s = "Level %d" % level
    x = w - 200
    if haven.button(x, 14, 34, 34, "<", False, level > 1):
        go(level - 1)
    haven.text(x + 34 + (112 - haven.text_w(s, 0, True)) // 2, 22, s, bold=True)
    if haven.button(x + 146, 14, 34, 34, ">", False, level < top):
        go(level + 1)
    n = stars[level - 1] if level <= len(stars) else 0
    for i in range(3):
        star(x + 64 + i * 26, 64, 9, i < n)
    for i in range(25):
        x, y = x0 + i % N * c, y0 + i // N * c
        if i == hint:
            haven.panel(x + 1, y + 1, c - 2, c - 2, 0x35B26A, 16)
        elif i == cur:
            haven.panel(x + 1, y + 1, c - 2, c - 2, 0x3D7BF0, 16)
        if grid[i]:
            haven.panel(x + 5, y + 5, c - 10, c - 10, 0xF5A623, 13)
            haven.panel(x + 9, y + 9, c - 18, c - 18, 0xFFD25A, 11)
            haven.circle(x + c // 2, y + c // 2, c // 6, 0xFFF3C4)
        else:
            haven.panel(x + 5, y + 5, c - 10, c - 10, th["raised"], 13)
            haven.circle(x + c // 2, y + c // 2, c // 9, th["panel"])
    y = y0 + N * c + 16
    if won:
        n = earned()
        s = ("", "All off!", "Well done!", "Perfect!")[n]
        haven.text(x0, y + 6, s, size=20, bold=True)
        if haven.button(x0 + N * c - 140, y, 140, 38, "Next level", True):
            go(level + 1)
    else:
        bw = (N * c - 16) // 3
        if haven.button(x0, y, bw, 38, "Undo", False, len(undo) > 0):
            back()
        if haven.button(x0 + bw + 8, y, bw, 38, "Hint"):
            hint = solve(grid)[0]
            helped = True
        if haven.button(x0 + 2 * bw + 16, y, bw, 38, "Restart", False, presses > 0):
            again()
    haven.present()
