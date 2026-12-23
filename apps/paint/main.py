# Paint -- draw with the mouse; your pictures are kept in the app's folder.
import haven

W, H = 192, 120                  # the picture, in its own pixels
PAL = (0x000000, 0x4A4A4A, 0x9B9B9B, 0xFFFFFF, 0x7A1F1F, 0xE5484D, 0xF5862E, 0xF7C948,
       0x2E7D32, 0x6CC24A, 0x1C8C8C, 0x5BC8F5, 0x2F62C9, 0x6E56CF, 0xE05FA8, 0x8B5A2B)
TOOLS = ("Pen", "Line", "Box", "Oval", "Fill", "Pick")
pic = [bytes(W)] * H             # a row each, a palette index a pixel
undo = []
tool = 0
ink = 0
brush = 2
start = None
last = None
scale = 1
line = [b""] * H                 # what is shown (rebuilt by rows)
dirty = set()


def blank():
    pic[:] = [b"\x03" * W] * H


def keep():
    undo.append(list(pic))       # rows are never changed, only replaced
    if len(undo) > 12:
        undo.pop(0)


def dot(x, y, r):
    o = r // 2
    a, b = max(0, x - o), min(W, x - o + r)
    if a < b:
        run = bytes([ink]) * (b - a)
        for yy in range(max(0, y - o), min(H, y - o + r)):
            pic[yy] = pic[yy][:a] + run + pic[yy][b:]
            dirty.add(yy)


def seg(x0, y0, x1, y1):
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(n + 1):
        dot(x0 + (x1 - x0) * i // n, y0 + (y1 - y0) * i // n, brush)


def shape(t, a, b):
    if t == 1:
        seg(a[0], a[1], b[0], b[1])
    elif t == 2:
        seg(a[0], a[1], b[0], a[1])
        seg(b[0], a[1], b[0], b[1])
        seg(b[0], b[1], a[0], b[1])
        seg(a[0], b[1], a[0], a[1])
    elif t == 3:
        import math
        cx, cy = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
        rx, ry = abs(b[0] - a[0]) / 2, abs(b[1] - a[1]) / 2
        n = int(6 * max(rx, ry)) + 8
        for i in range(n):
            q = 6.2832 * i / n
            dot(int(cx + rx * math.cos(q) + 0.5), int(cy + ry * math.sin(q) + 0.5), brush)


def flood(x, y):
    old = pic[y][x]
    if old == ink:
        return
    st = [(x, y)]
    while st:
        x, y = st.pop()
        r = pic[y]
        if r[x] != old:
            continue
        a = x
        while a > 0 and r[a - 1] == old:
            a -= 1
        b = x
        while b < W - 1 and r[b + 1] == old:
            b += 1
        pic[y] = r[:a] + bytes([ink]) * (b + 1 - a) + r[b + 1:]
        dirty.add(y)
        for yy in (y - 1, y + 1):
            if 0 <= yy < H:
                q = pic[yy]
                i = a
                while i <= b:
                    if q[i] == old:
                        st.append((i, yy))
                        while i <= b and q[i] == old:
                            i += 1
                    i += 1


def rows(x, y):
    # one line of pixels is kept for each row of the picture, and drawn
    # scale times: a whole big picture would not fit in the memory
    for r in dirty:
        line[r] = b"".join([QUAD[v] for v in pic[r]])
    dirty.clear()
    n = W * scale
    for r in range(H):
        t = line[r]
        for k in range(scale):
            haven.image(x, y, n, 1, t)
            y += 1


def bmp():
    # a 24-bit BMP, which Images opens
    n = W * H * 3
    head = b"BM" + (54 + n).to_bytes(4, "little") + bytes(4) + (54).to_bytes(4, "little") + (40).to_bytes(4, "little")
    head += W.to_bytes(4, "little") + H.to_bytes(4, "little") + b"\x01\x00\x18\x00" + bytes(4) + n.to_bytes(4, "little") + bytes(16)
    t = [bytes([c & 255, c >> 8 & 255, c >> 16]) for c in PAL]
    return head + b"".join([b"".join([t[v] for v in pic[y]]) for y in range(H - 1, -1, -1)])


def save():
    haven.write("picture.pic", b"".join(pic))


old = haven.read("picture.pic")
if old and len(old) == W * H and max(old) < 16:
    pic = [old[y * W:y * W + W] for y in range(H)]
else:
    blank()
QUAD = []
last_scale = 0
while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    mx, my, down, pressed, released, inside, dbl, right, wh = haven.mouse()
    scale = max(1, min((w - 124) // W, (h - 120) // H))
    if scale != last_scale:
        last_scale = scale
        QUAD = [bytes([c & 255, c >> 8 & 255, c >> 16, 255]) * scale for c in PAL]
        dirty.update(range(H))
    x0, y0 = 112 + (w - 112 - W * scale) // 2, 56 + (h - 116 - H * scale) // 2
    px, py = (mx - x0) // scale, (my - y0) // scale
    on = 0 <= px < W and 0 <= py < H
    if k in (ord('u'), 26) and undo:
        pic = undo.pop()
        dirty.update(range(H))
        save()
    if k == ord('['):
        brush = max(1, brush - 1)
    if k == ord(']'):
        brush = min(16, brush + 1)
    if pressed and on:
        if tool == 5:
            ink = pic[py][px]
        else:
            keep()
            if tool == 4:
                flood(px, py)
            elif tool == 0:
                dot(px, py, brush)
                last = (px, py)
            start = (px, py)
    elif start and (down or released):
        cx, cy = max(0, min(W - 1, px)), max(0, min(H - 1, py))
        if tool == 0:
            seg(last[0], last[1], cx, cy)
            last = (cx, cy)
        elif 1 <= tool <= 3:
            pic = list(undo[-1])
            dirty.update(range(H))
            shape(tool, start, (cx, cy))
        if released:
            start = None
            save()

    haven.clear()
    haven.text(16, 12, "Paint", size=26, bold=True)
    haven.fill(x0 - 1, y0 - 1, W * scale + 2, H * scale + 2, th["border"])
    rows(x0, y0)
    for i, t in enumerate(TOOLS):
        if haven.button(12, 56 + i * 38, 88, 32, t, i == tool):
            tool = i
    y = 56 + 6 * 38 + 4
    haven.text(14, y, "Size %d" % brush, color=th["muted"])
    if haven.button(12, y + 24, 42, 30, "-"):
        brush = max(1, brush - 1)
    if haven.button(58, y + 24, 42, 30, "+"):
        brush = min(16, brush + 1)
    if haven.button(w - 296, 12, 84, 32, "Undo", False, len(undo) > 0):
        pic = undo.pop()
        dirty.update(range(H))
        save()
    if haven.button(w - 204, 12, 84, 32, "Clear"):
        keep()
        blank()
        dirty.update(range(H))
        save()
    if haven.button(w - 112, 12, 96, 32, "Save BMP", True):
        n = 1
        while haven.exists("paint%d.bmp" % n):
            n += 1
        haven.write("paint%d.bmp" % n, bmp())
        haven.toast("Saved as paint%d.bmp in APPS/paint/DATA" % n, "success")
    s = min(34, (w - 140) // 16)
    for i, c in enumerate(PAL):
        x = 116 + i * s
        if i == ink:
            haven.panel(x - 2, h - 46, s, s, 0x3D7BF0, 8)
        haven.panel(x + 1, h - 43, s - 6, s - 6, th["muted"], 6)
        haven.panel(x + 2, h - 42, s - 8, s - 8, c, 5)
        if released and x <= mx < x + s and my > h - 50 and not start:
            ink = i
    haven.present()
