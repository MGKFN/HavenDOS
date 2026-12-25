# Four in a Row -- against HavenDOS or a friend on the same PC.
import haven
import random

W, H = 7, 6
COLS = (0, 0xF2B632, 0xE5484D)   # nobody, you, the other one
BOARD = 0x2F62C9
ORDER = (3, 2, 4, 1, 5, 0, 6)
LEVELS = ("Easy", "Normal", "Hard", "Two players")
LINES = []
for y in range(H):
    for x in range(W):
        for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1)):
            if 0 <= x + 3 * dx < W and 0 <= y + 3 * dy < H:
                LINES.append(tuple([(y + i * dy) * W + x + i * dx for i in range(4)]))
AT = [[l for l in LINES if i in l] for i in range(W * H)]

b = [0] * 42
turn = 1
over = 0                         # who won, 3 for a draw
line = ()
cur = 3
fall = None                      # (column, row, y, speed)
level = 1
score = [0, 0]
first = 1                        # who begins: they take turns
done = []                        # the columns played, for Undo
tip = -1
try:
    v = [int(x) for x in (haven.read("score") or b"").decode().split()]
    if len(v) == 3 and 0 <= v[0] < 4:
        level, score = v[0], v[1:]
except ValueError:
    pass


def spot(x):
    for y in range(H - 1, -1, -1):
        if not b[y * W + x]:
            return y * W + x
    return -1


def wins(i, p):
    for l in AT[i]:
        if b[l[0]] == p and b[l[1]] == p and b[l[2]] == p and b[l[3]] == p:
            return l
    return ()


def save():
    haven.write("score", ("%d %d %d" % (level, score[0], score[1])).encode())


def value():
    # from player 2's side: open twos and threes
    v = 0
    for l in LINES:
        me = you = 0
        for i in l:
            if b[i] == 2:
                me += 1
            elif b[i] == 1:
                you += 1
        if me and not you:
            v += (0, 1, 5, 24, 0)[me]
        elif you and not me:
            v -= (0, 1, 5, 28, 0)[you]
    return v


def search(p, depth, lo, hi):
    any_ = False
    for x in ORDER:
        i = spot(x)
        if i < 0:
            continue
        any_ = True
        b[i] = p
        if wins(i, p):
            v = 10000 + depth
        elif depth <= 0:
            v = value() if p == 2 else -value()
        else:
            v = -search(3 - p, depth - 1, -hi, -lo)
        b[i] = 0
        if v > lo:
            lo = v
        if lo >= hi:
            return lo
    return lo if any_ else 0


def advise():
    # the best column for whoever is to move
    best, bx = -99999, -1
    for x in ORDER:
        i = spot(x)
        if i < 0:
            continue
        b[i] = turn
        v = 10000 if wins(i, turn) else -search(3 - turn, 3, -99999, -best)
        b[i] = 0
        if v > best:
            best, bx = v, x
    return bx


def think():
    if level == 0 and random.randint(0, 2) == 0:
        c = [x for x in ORDER if spot(x) >= 0]
        return c[random.randint(0, len(c) - 1)]
    depth = (0, 2, 4)[level]
    best, bx = -99999, -1
    for x in ORDER:
        i = spot(x)
        if i < 0:
            continue
        b[i] = 2
        v = 10000 if wins(i, 2) else -search(1, depth - 1 if depth else 0, -99999, -best)
        b[i] = 0
        if v > best:
            best, bx = v, x
    return bx


def reset():
    global b, turn, over, line, fall, first, done, tip, wait
    if over:
        first = 3 - first
    b = [0] * 42
    turn = first
    over = 0
    line = ()
    fall = None
    done = []
    tip = -1
    wait = 0


def back():
    # the last disc comes out again; against HavenDOS, up to your own
    global turn, over, line, tip
    if fall or not done:
        return
    if over in (1, 2):
        score[over - 1] = max(0, score[over - 1] - 1)
        save()
    over = 0
    line = ()
    tip = -1
    while done:
        x = done.pop()
        i = spot(x)
        i = x if i < 0 else i + W
        turn = b[i]
        b[i] = 0
        if level == 3 or turn == 1:
            break


def drop(x):
    global fall, tip
    tip = -1
    i = spot(x)
    if i >= 0 and not over and not fall:
        fall = [x, i // W, -1.0, 0.0]


wait = 0
while haven.frame(fall is None and not (turn == 2 and level < 3 and not over)):
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    mx, my, down, pressed, released, inside, dbl, right, wh = haven.mouse()
    c = min((w - 40) // W, (h - 130) // (H + 1))
    x0, y0 = (w - c * W) // 2, 70 + c
    mine = turn == 1 or level == 3
    if inside and x0 <= mx < x0 + W * c and my > 60:
        cur = (mx - x0) // c
    if mine:
        if k == haven.KEY_LEFT:
            cur = max(0, cur - 1)
        if k == haven.KEY_RIGHT:
            cur = min(W - 1, cur + 1)
        if k in (haven.KEY_ENTER, haven.KEY_DOWN, 32) or (pressed and x0 <= mx < x0 + W * c and my > 60):
            if over:
                reset()
            else:
                drop(cur)
        if 49 <= k <= 55:
            drop(k - 49)
        if k == ord('h') and not over and not fall:
            tip = advise()
    if k in (ord('u'), haven.KEY_BACKSPACE, 26):
        back()
    if fall:
        fall[3] += 0.03
        fall[2] += fall[3]
        if fall[2] >= fall[1]:
            i = fall[1] * W + fall[0]
            b[i] = turn
            done.append(fall[0])
            fall = None
            line = wins(i, turn)
            if line:
                over = turn
                score[turn - 1] += 1
                save()
            elif 0 not in b:
                over = 3
            else:
                turn = 3 - turn
            wait = 0
    elif turn == 2 and level < 3 and not over:
        wait += 1
        if wait == 6:            # the board is drawn first, then it thinks
            drop(think())

    haven.clear()
    haven.text(20, 14, "Four in a Row", size=26, bold=True)
    two = level == 3
    if over:
        s = "A draw" if over == 3 else ("Yellow wins" if over == 1 else "Red wins") if two else ("You win!" if over == 1 else "HavenDOS wins")
    else:
        s = ("Yellow's turn" if turn == 1 else "Red's turn") if two else ("Your turn" if turn == 1 else "Thinking...")
    haven.text(20, 48, "%s     %d - %d" % (s, score[0], score[1]), color=th["muted"])
    if haven.button(w - 110, 16, 94, 34, "New", over > 0):
        reset()
    if haven.button(w - 250, 16, 132, 34, LEVELS[level]):
        i = haven.menu(w - 250, 52, list(LEVELS))
        if i >= 0 and i != level:
            level = i
            score = [0, 0]
            over = 0
            first = 1
            reset()
            save()
    mineago = len(done) - (1 if level < 3 and first == 2 else 0)
    if haven.button(w - 342, 16, 84, 34, "Undo", False, mineago > 0 and not fall and (mine or over > 0)):
        back()
    if haven.button(w - 434, 16, 84, 34, "Hint", False, mine and not over and not fall):
        tip = advise()
    r = c * 40 // 100
    if not over and not fall and mine:
        if tip >= 0:
            haven.panel(x0 + tip * c + 2, y0 - c + 2, c - 4, c - 6, 0x35B26A, 12)
        haven.circle(x0 + cur * c + c // 2, y0 - c // 2, r, COLS[turn])
    haven.panel(x0 - 8, y0 - 6, W * c + 16, H * c + 12, BOARD, 16)
    for i in range(42):
        x, y = x0 + i % W * c + c // 2, y0 + i // W * c + c // 2
        haven.circle(x, y, r, COLS[b[i]] if b[i] else th["bg"])
        if b[i] and i in line:
            haven.circle(x, y, r // 2, 0xFFFFFF)
    if fall:
        fy = int(fall[2] * c) + y0 + c // 2
        haven.circle(x0 + fall[0] * c + c // 2, fy, r, COLS[turn])
    haven.present()
