# Solitaire -- Klondike, one card at a time from the stock.
# Drag cards, or double-click one to send it up to its foundation.
import haven
import random
import time

SUITS = "shdc"                   # spades, hearts, diamonds, clubs
RANKS = ("", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K")
FELT = 0x1C6B4A
SLOT = 0x185C40
small = [haven.load_image(c + "16.png") for c in SUITS]
large = [haven.load_image(c + "40.png") for c in SUITS]

# a card is suit * 16 + rank; piles: 0-6 tableau, 7-10 foundations, 11 waste
tab = []
up = []                          # how many cards of each tableau pile are face up
fnd = []
waste = []
stock = []
undo = []
moves = 0
started = 0
won = False
sound_wins = int((haven.read("wins") or b"0").decode() or 0)


def red(c):
    return (c >> 4) in (1, 2)


def deal():
    global tab, up, fnd, waste, stock, undo, moves, started, won
    d = [s * 16 + r for s in range(4) for r in range(1, 14)]
    for i in range(51, 0, -1):
        j = random.randint(0, i)
        d[i], d[j] = d[j], d[i]
    tab = []
    for i in range(7):
        tab.append(d[:i + 1])
        d = d[i + 1:]
    up = [1] * 7
    fnd = [[], [], [], []]
    waste = []
    stock = d
    undo = []
    moves = 0
    started = time.ticks_ms()
    won = False


def snap():
    undo.append(([list(p) for p in tab], list(up), [list(p) for p in fnd], list(waste), list(stock)))
    if len(undo) > 60:
        undo.pop(0)


def back():
    global tab, up, fnd, waste, stock, moves
    if undo and not won:
        tab, up, fnd, waste, stock = undo.pop()
        moves += 1


def draw_stock():
    global stock, waste, moves
    if not stock and not waste:
        return
    snap()
    if stock:
        waste.append(stock.pop())
    else:
        stock = waste[::-1]
        waste = []
    moves += 1


def fits_fnd(c, f):
    r = c & 15
    return (r == 1 and not fnd[f]) or (fnd[f] and fnd[f][-1] == c - 1)


def fits_tab(c, t):
    if not tab[t]:
        return (c & 15) == 13
    b = tab[t][-1]
    return red(b) != red(c) and (b & 15) == (c & 15) + 1


def take(src, n):
    # n cards off the end of a pile; turns up the one below
    if src == 11:
        return [waste.pop()]
    if src >= 7:
        return [fnd[src - 7].pop()]
    got = tab[src][-n:]
    del tab[src][-n:]
    up[src] -= n
    if tab[src] and up[src] < 1:
        up[src] = 1
    return got


def move(src, n, dst):
    global moves
    snap()
    got = take(src, n)
    if dst >= 7:
        fnd[dst - 7].append(got[0])
    else:
        if not tab[dst]:
            up[dst] = 0
        tab[dst].extend(got)
        up[dst] += n
    moves += 1
    check()


def check():
    global won, sound_wins
    if not won and sum([len(f) for f in fnd]) == 52:
        won = True
        sound_wins += 1
        haven.write("wins", str(sound_wins).encode())
        haven.toast("You won in %d moves" % moves, "success")


def send_up(src):
    p = waste if src == 11 else tab[src]
    if not p:
        return False
    for f in range(4):
        if fits_fnd(p[-1], f):
            move(src, 1, 7 + f)
            return True
    return False


# ---- where things are, from the window's size --------------------------
CW = CH = GAP = X0 = Y0 = Y1 = FAN = 0


def layout(w, h):
    global CW, CH, GAP, X0, Y0, Y1, FAN
    CW = max(48, min(104, (w - 32) * 10 // 82))
    CH = CW * 7 // 5
    GAP = CW * 18 // 100
    X0 = (w - 7 * CW - 6 * GAP) // 2
    Y0 = 56
    Y1 = Y0 + CH + 20
    FAN = max(14, CH * 21 // 100)


def col_x(i):
    return X0 + i * (CW + GAP)


def fans(i, h):
    # the step between face-down and face-up cards of a pile that must fit
    p = tab[i]
    dn = len(p) - up[i]
    a = max(5, FAN // 3)
    b = FAN
    room = h - Y1 - CH - 10
    if dn * a + max(0, up[i] - 1) * b > room and up[i] > 1:
        b = max(9, (room - dn * a) // (up[i] - 1))
    return dn, a, b


def card_y(i, k, h):
    dn, a, b = fans(i, h)
    return Y1 + (k * a if k <= dn else dn * a + (k - dn) * b)


def draw_card(x, y, c):
    r = CW // 11
    haven.panel(x, y, CW, CH, 0x9AA39E, r)
    haven.panel(x + 1, y + 1, CW - 2, CH - 2, 0xFBFBF8, r)
    ink = 0xCE2F3B if red(c) else 0x20242B
    s = c >> 4
    size = 17 if CW < 84 else 20
    haven.text(x + 6, y + 2, RANKS[c & 15], color=ink, bg=0xFBFBF8, size=size, bold=True)
    w, h, px = small[s]
    haven.image(x + CW - w - 5, y + 6, w, h, px)
    w, h, px = large[s]
    if CH > 78:
        haven.image(x + (CW - w) // 2, y + CH - h - 10, w, h, px)


def draw_back(x, y):
    r = CW // 11
    haven.panel(x, y, CW, CH, 0xE9EEF5, r)
    haven.panel(x + 3, y + 3, CW - 6, CH - 6, 0x2F62C9, r - 1)
    haven.panel(x + 9, y + 9, CW - 18, CH - 18, 0x4478E2, r - 2)
    haven.circle(x + CW // 2, y + CH // 2, CW // 7, 0x8FB2F5)


def pick(mx, my, h):
    # (pile, how many cards) under the pointer
    for i in range(7):
        x = col_x(i)
        if x <= mx < x + CW:
            if my >= Y1:
                p = tab[i]
                for k in range(len(p) - 1, -1, -1):
                    y = card_y(i, k, h)
                    if y <= my < y + CH:
                        return (i, len(p) - k if k >= len(p) - up[i] else 0)
                return (i, 0)
            if Y0 <= my < Y0 + CH:
                if i == 0:
                    return (12, 0)
                if i == 1:
                    return (11, 1 if waste else 0)
                if i >= 3:
                    return (4 + i, 1 if fnd[i - 3] else 0)
    return (-1, 0)


deal()
drag = None                      # (pile, n, grab dx, grab dy, start x, start y)
while haven.frame():
    w, h = haven.size()
    layout(w, h)
    k = haven.key()
    mx, my, down, pressed, released, inside, dbl, right, wh = haven.mouse()
    if k == 32:
        draw_stock()
    elif k in (ord('u'), haven.KEY_BACKSPACE, 26):
        back()
    elif k == ord('n'):
        deal()

    if dbl and not won:
        s, n = pick(mx, my, h)
        if n == 1 and (s < 7 or s == 11):
            send_up(s)
        elif s == 12:
            draw_stock()
        drag = None
    elif pressed and not won:
        s, n = pick(mx, my, h)
        if s == 12:
            draw_stock()
        elif s >= 0 and n > 0:
            if s < 7:
                x, y = col_x(s), card_y(s, len(tab[s]) - n, h)
            elif s == 11:
                x, y = col_x(1), Y0
            else:
                x, y = col_x(s - 4), Y0
            drag = (s, n, mx - x, my - y, mx, my)
    elif right and not won:
        while True:              # everything that can go up, goes up
            if not (send_up(11) or max([send_up(i) for i in range(7)])):
                break
    if released and drag:
        s, n, dx, dy, sx, sy = drag
        drag = None
        # the pile the dragged card's middle is over
        cx, cy = mx - dx + CW // 2, my - dy + CH // 3
        c = (waste[-1] if s == 11 else fnd[s - 7][-1] if s >= 7 else tab[s][-n])
        best = None
        for i in range(7):
            if col_x(i) - GAP // 2 <= cx < col_x(i) + CW + GAP // 2:
                if cy < Y1 - 10 and i >= 3 and n == 1 and fits_fnd(c, i - 3):
                    best = 4 + i
                elif cy >= Y1 - 30 and i != s and fits_tab(c, i):
                    best = i
        if best is not None and best != s:
            move(s, n, best)

    # ---- drawing
    haven.clear(FELT)
    left = haven.text_w("Solitaire", 22, True)
    haven.text(X0, 14, "Solitaire", color=0xFFFFFF, bg=FELT, size=22, bold=True)
    haven.text(X0 + left + 16, 20, "%d moves   %d won" % (moves, sound_wins), color=0xBFE0CF, bg=FELT)
    bx = X0 + 7 * CW + 6 * GAP
    if haven.button(bx - 84, 12, 84, 32, "New"):
        deal()
        drag = None
    if haven.button(bx - 176, 12, 84, 32, "Undo", False, len(undo) > 0 and not won):
        back()
        drag = None

    hide = drag[1] if drag else 0
    src = drag[0] if drag else -1
    for i in range(7):
        x = col_x(i)
        if i != 2:
            haven.panel(x, Y0, CW, CH, SLOT, CW // 11)
        if i >= 3:
            f = fnd[i - 3]
            n = len(f) - (1 if src == 4 + i else 0)
            if n > 0:
                draw_card(x, Y0, f[n - 1])
            else:
                haven.text(x + CW // 2 - 7, Y0 + CH // 2 - 14, "A", color=0x3B8A67, bg=SLOT, size=22, bold=True)
        haven.panel(x, Y1, CW, CH, SLOT, CW // 11)
        p = tab[i]
        n = len(p) - (hide if src == i else 0)
        for j in range(n):
            y = card_y(i, j, h)
            if j < len(p) - up[i]:
                draw_back(x, y)
            else:
                draw_card(x, y, p[j])
    if stock:
        draw_back(col_x(0), Y0)
    else:
        haven.circle(col_x(0) + CW // 2, Y0 + CH // 2, CW // 4, 0x3B8A67)
        haven.circle(col_x(0) + CW // 2, Y0 + CH // 2, CW // 4 - 5, SLOT)
    n = len(waste) - (1 if src == 11 else 0)
    if n > 0:
        draw_card(col_x(1), Y0, waste[n - 1])
    if drag:
        s, n, dx, dy, sx, sy = drag
        cs = [waste[-1]] if s == 11 else [fnd[s - 7][-1]] if s >= 7 else tab[s][-n:]
        for j, c in enumerate(cs):
            draw_card(mx - dx, my - dy + j * FAN, c)
    if won:
        bw = 320
        haven.panel((w - bw) // 2, h // 2 - 40, bw, 110, None, 14)
        th = haven.theme()
        haven.text((w - haven.text_w("You won!", 28, True)) // 2, h // 2 - 28, "You won!", bg=th["panel"], size=28, bold=True)
        if haven.button(w // 2 - 70, h // 2 + 20, 140, 36, "Play again", True):
            deal()
    haven.present()
