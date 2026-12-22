# Lights Out -- a press flips a light and its neighbours. Turn them all off.
import haven
import random

N = 5
level = max(1, int((haven.read("level") or b"1").decode() or 1))
grid = [0] * 25
start = []
presses = 0
par = 0
cur = 12
won = False


def flip(g, i):
    r, c = i // N, i % N
    for a, b in ((r, c), (r - 1, c), (r + 1, c), (r, c - 1), (r, c + 1)):
        if 0 <= a < N and 0 <= b < N:
            g[a * N + b] ^= 1


def new():
    # made by pressing lights, so it can always be solved; a level is the
    # same puzzle every time
    global grid, start, presses, par, won
    random.seed(level * 7919)
    par = min(15, 2 + level // 2)
    while True:
        grid = [0] * 25
        done = []
        while len(done) < par:
            i = random.randint(0, 24)
            if i not in done:
                done.append(i)
                flip(grid, i)
        if sum(grid) > 2:
            break
    start = list(grid)
    presses = 0
    won = False


def press(i):
    global presses, won
    if won:
        return
    flip(grid, i)
    presses += 1
    if sum(grid) == 0:
        won = True
        haven.write("level", str(level + 1).encode())


def following():
    global level
    level += 1
    new()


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
            following()
        else:
            press(cur)
    c = min((h - 150) // N, (w - 40) // N, 110)
    x0, y0 = (w - N * c) // 2, 84
    if pressed and x0 <= mx < x0 + N * c and y0 <= my < y0 + N * c:
        cur = (my - y0) // c * N + (mx - x0) // c
        press(cur)

    haven.clear()
    haven.text(20, 14, "Lights Out", size=26, bold=True)
    haven.text(20, 48, "Level %d     %d presses, can be done in %d" % (level, presses, par), color=th["muted"])
    if haven.button(w - 120, 18, 104, 34, "Restart", False, presses > 0):
        grid = list(start)
        presses = 0
        won = False
    for i in range(25):
        x, y = x0 + i % N * c, y0 + i // N * c
        if i == cur:
            haven.panel(x + 1, y + 1, c - 2, c - 2, 0x3D7BF0, 16)
        if grid[i]:
            haven.panel(x + 5, y + 5, c - 10, c - 10, 0xF5A623, 13)
            haven.panel(x + 9, y + 9, c - 18, c - 18, 0xFFD25A, 11)
            haven.circle(x + c // 2, y + c // 2, c // 6, 0xFFF3C4)
        else:
            haven.panel(x + 5, y + 5, c - 10, c - 10, th["raised"], 13)
            haven.circle(x + c // 2, y + c // 2, c // 9, th["panel"])
    y = y0 + N * c + 14
    if won:
        s = "All off!" if presses > par else "Perfect!"
        haven.text(x0, y + 6, s, size=20, bold=True)
        if haven.button(x0 + N * c - 140, y, 140, 38, "Next level", True):
            following()
    else:
        haven.text(x0, y + 6, "Click a light: it and its neighbours change.", color=th["muted"])
    haven.present()
