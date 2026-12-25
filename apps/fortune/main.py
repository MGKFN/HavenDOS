# Fortune -- a line of programmer's wisdom. Space for the next one.
import haven
import random
from lines import L

HEART = 0xF2607A
TONES = (0x5B4FD8, 0x2F62C9, 0x1C8C74, 0xB0476B, 0xA8632A)
left = []


def pick():
    # all of them once, before any comes back
    global left
    if not left:
        left = list(range(len(L)))
    return left.pop(random.randint(0, len(left) - 1))


def wrap(s, size, maxw):
    out, line = [], ""
    for word in s.split(" "):
        t = line + " " + word if line else word
        if haven.text_w(t, size, True) > maxw and line:
            out.append(line)
            line = word
        else:
            line = t
    out.append(line)
    return out


def load():
    # the kept lines, as text: a later version may have them in another order
    out = []
    for r in (haven.read("kept") or b"").decode().split("\n"):
        if r in L:
            out.append(L.index(r))
    return out


def keep():
    if cur in kept:
        kept.remove(cur)
    else:
        kept.append(cur)
        haven.toast("Kept", "success")
    haven.write("kept", "\n".join([L[i] for i in kept]).encode())


def heart(x, y, c, bg):
    haven.circle(x + 6, y + 6, 6, c)
    haven.circle(x + 16, y + 6, 6, c)
    for i in range(12):
        haven.fill(x + i, y + 7 + i, 23 - 2 * i, 1, c)


def another():
    global cur
    seen.append(cur)
    if only and kept:
        cur = kept[(kept.index(cur) + 1) % len(kept)] if cur in kept else kept[0]
    else:
        cur = pick()


kept = load()
only = False                     # just the kept ones
seen = []
cur = pick()
while haven.frame():
    w, h = haven.size()
    k = haven.key()
    if k in (32, haven.KEY_ENTER, haven.KEY_RIGHT):
        another()
    if k == ord('k'):
        keep()
    if k == haven.KEY_LEFT and seen:
        cur = seen.pop()
    c = TONES[cur % len(TONES)]
    haven.clear()
    haven.panel(20, 20, w - 40, h - 96, c, 20)
    size = 30 if len(L[cur]) < 90 else 24
    rows = wrap(L[cur], size, w - 140)
    lh = haven.line_h(size) + 4
    y = 20 + (h - 96 - len(rows) * lh) // 2
    for i in range(2):
        haven.circle(56 + i * 22, 56, 8, 0xFFFFFF)
        haven.fill(56 + i * 22 + 2, 56, 6, 12, 0xFFFFFF)
    for r in rows:
        haven.text(70, y, r, color=0xFFFFFF, bg=c, size=size, bold=True)
        y += lh
    if cur in kept:
        heart(w - 72, 44, HEART if c != 0xB0476B else 0xFFFFFF, c)
    if haven.button(w - 170, h - 58, 150, 38, "Another", True):
        another()
    if haven.button(20, h - 58, 110, 38, "Copy"):
        haven.copy(L[cur])
        haven.toast("Copied", "success")
    if haven.button(140, h - 58, 110, 38, "Back", False, len(seen) > 0):
        cur = seen.pop()
    if haven.button(260, h - 58, 110, 38, "Let go" if cur in kept else "Keep"):
        keep()
        if only and not kept:
            only = False
    if haven.button(380, h - 58, 130, 38, "Kept (%d)" % len(kept), only, len(kept) > 0):
        only = not only
        if only and cur not in kept:
            seen.append(cur)
            cur = kept[0]
    haven.present()
