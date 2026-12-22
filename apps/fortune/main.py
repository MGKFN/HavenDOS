# Fortune -- a line of programmer's wisdom. Space for the next one.
import haven
import random
from lines import L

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


seen = []
cur = pick()
while haven.frame():
    w, h = haven.size()
    k = haven.key()
    if k in (32, haven.KEY_ENTER, haven.KEY_RIGHT):
        seen.append(cur)
        cur = pick()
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
    if haven.button(w - 170, h - 58, 150, 38, "Another", True):
        seen.append(cur)
        cur = pick()
    if haven.button(20, h - 58, 110, 38, "Copy"):
        haven.copy(L[cur])
        haven.toast("Copied", "success")
    if haven.button(140, h - 58, 110, 38, "Back", False, len(seen) > 0):
        cur = seen.pop()
    haven.present()
