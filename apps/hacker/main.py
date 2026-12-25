# Hacker Mode -- mash the keyboard and look like a film. Nothing is real.
import haven
import random

W1 = ("trace", "decrypt", "inject", "spoof", "tunnel", "scan", "patch", "overclock", "bounce", "unlock")
W2 = ("satellite", "mainframe", "firewall", "toaster", "vending machine", "coffee maker", "proxy", "handshake", "kernel", "moon base")
CODE = """static int breach(struct node *n, u32 key)
{
    for (int hop = 0; hop < n->hops; hop++) {
        u32 k = rotl(key ^ n->salt[hop], hop & 31);
        if (!probe(n->port + hop, k))
            continue;
        n->state = OPEN;
        log("node %x: door is open", n->id);
        return handshake(n, k);
    }
    return -EWALL;
}

void sweep(struct grid *g)
{
    lock(&g->mutex);
    while (g->alive--) {
        struct node *n = next(g);
        if (breach(n, entropy()) < 0)
            bounce(n, g->relay[rnd() % RELAYS]);
        else
            siphon(n->mem, n->size, g->sink);
    }
    unlock(&g->mutex);
}
"""
CODE2 = """; stage two: sit still and listen
listen:
    mov   edx, [relay + ecx*4]
    test  edx, edx
    jz    .quiet
    in    al, dx
    xor   al, [mask + ecx]
    stosb
    call  hide_footprints
.quiet:
    inc   ecx
    and   ecx, 15
    cmp   byte [alarm], 0
    je    listen
    jmp   coffee_break

hide_footprints:
    push  ecx
    mov   ecx, 64
    rep   movsd
    pop   ecx
    ret
"""
CODE3 = """def unlock(door, tries=9000):
    seen = set()
    for n in range(tries):
        key = mix(n, door.serial) & 0xffff
        if key in seen:
            continue
        seen.add(key)
        echo = door.knock(key)
        if echo.delay > 0.031:
            print('warm', hex(key), echo.delay)
        if echo.open:
            return key
    raise StillLocked(door)


for floor in tower.floors():
    for door in floor.doors:
        with quiet_shoes():
            keys[door.name] = unlock(door)
"""
CODES = (CODE, CODE2, CODE3)
# the bright one, the dim one, behind everything, the panel, an empty bar
LOOKS = (("Green", 0x4BE37A, 0x1F7A3E, 0x07100A, 0x0C1A11, 0x12301C),
         ("Amber", 0xFFB640, 0x8F6420, 0x120C04, 0x1E1508, 0x3A2A0E),
         ("Ice", 0x6FD3FF, 0x2B6C8C, 0x050D14, 0x0B1924, 0x113044),
         ("Alarm", 0xFF6257, 0x8C2F2A, 0x140606, 0x230C0C, 0x421717))
look = 0
try:
    look = int((haven.read("look") or b"0").decode()) % len(LOOKS)
except ValueError:
    pass
job = 0                          # which code is being typed
opened = 0
pos = 0
out = []
left = ""
bars = [0] * 4
granted = 0
auto = False
tick = 0


def say(s):
    out.append(s)
    while len(out) > 60:
        out.pop(0)


def typed(n):
    global pos, left, granted
    text = CODES[job]
    for _ in range(n):
        c = text[pos % len(text)]
        pos += 1
        if c == "\n":
            say(left)
            left = ""
        else:
            left += c
    if random.randint(0, 5) == 0:
        i = random.randint(0, 3)
        bars[i] = min(100, bars[i] + random.randint(3, 14))
        if min(bars) == 100 and not granted:
            granted = 150


while haven.frame(False):
    w, h = haven.size()
    k = haven.key()
    m = haven.mouse()
    tick += 1
    if k in (haven.KEY_LEFT, haven.KEY_RIGHT):
        look = (look + (1 if k == haven.KEY_RIGHT else -1)) % len(LOOKS)
        haven.write("look", str(look).encode())
    name, GREEN, DIM, BG, BOX, EMPTY = LOOKS[look]
    if k == haven.KEY_TAB:
        auto = not auto
    elif (k >= 32 or k in (8, 10)) and not granted:
        typed(3)
    if auto and not granted:
        typed(1)
    if granted:
        granted -= 1
        if granted == 0:
            bars = [0] * 4
            opened += 1
            job = (job + 1) % len(CODES)
            pos = 0
            left = ""
            say("")
            say("> new target: " + W2[random.randint(0, 9)])
    haven.clear(BG)
    rw = 230
    lh = haven.line_h(15)
    rows = (h - 60) // lh
    y = 12
    show = out[-(rows - 1):] + [left + ("_" if tick % 40 < 20 else "")]
    for s in show:
        ind = len(s) - len(s.lstrip(" "))
        haven.text(16 + ind * 7, y, s.lstrip(" "), color=GREEN, bg=BG, size=15, maxw=w - rw - 40)
        y += lh
    x = w - rw - 12
    haven.panel(x, 12, rw, h - 56, BOX, 10)
    haven.text(x + 14, 22, "TARGET %d" % (opened + 1), color=DIM, bg=BOX, size=14, bold=True)
    for i in range(4):
        yy = 52 + i * 50
        haven.text(x + 14, yy, "%s %s" % (W1[(i * 3 + pos // 600) % 10], W2[(i * 7 + pos // 600) % 10]), color=GREEN, bg=BOX, size=14, maxw=rw - 28)
        haven.fill(x + 14, yy + 24, rw - 28, 8, EMPTY)
        haven.fill(x + 14, yy + 24, (rw - 28) * bars[i] // 100, 8, GREEN)
    yy = 262
    n = 0
    while yy + 18 < h - 60:
        v = (pos * 2654435 + n * 40503) & 0xFFFFFF
        haven.text(x + 14, yy, "%06x  %04x  %02x" % (v, (v * 7) & 0xFFFF, (v >> 9) & 255), color=DIM, bg=BOX, size=14)
        yy += 19
        n += 1
    if granted and granted % 30 > 8:
        bw = 380
        haven.panel((w - bw) // 2, h // 2 - 45, bw, 90, GREEN, 8)
        haven.panel((w - bw) // 2 + 3, h // 2 - 42, bw - 6, 84, BG, 6)
        s = "ACCESS GRANTED"
        haven.text((w - haven.text_w(s, 34, True)) // 2, h // 2 - 22, s, color=GREEN, bg=BG, size=34, bold=True)
    haven.text(16, h - 30, "Type anything.  Tab: types by itself%s.  Left and Right: colours.  Nothing here is real." % (" (on)" if auto else ""), color=DIM, bg=BG, size=14)
    haven.present()
