# ASCII Art -- type something, get it in big letters, copy it anywhere.
import haven
from letters import F

STYLES = (("Hash", "#", " "), ("Blocks", "@", "."), ("Stars", "*", " "), ("Own letter", None, " "), ("Shadow", "#", "/"))
BOXES = (("No box", None), ("Plain box", "+-|"), ("Star box", "***"), ("Hash box", "###"))
text = ["HAVEN", ""]
focus = 0                        # the line being typed
style = 0
box = 0
wide = False                     # every dot two by two


def render(s, st):
    name, on, off = STYLES[st]
    rows = []
    for r in range(5):
        line = ""
        for c in s.upper():
            g = F.get(c)
            if not g:
                continue
            wd = max([len(x) for x in g]) or 3
            bits = g[r] + " " * (wd - len(g[r]))
            for i in range(wd):
                if bits[i] == "#":
                    line += on or c
                elif name == "Shadow" and i and bits[i - 1] == "#":
                    line += "/"
                else:
                    line += off if name == "Blocks" else " "
            line += "  "
        rows.append(line)
    return rows


def picture():
    # both lines, centred over each other, big or not, in their box
    out = []
    for t in text:
        if not t.strip():
            continue
        if out:
            out.append("")
        for r in render(t, style):
            if wide:
                r = "".join([c + c for c in r])
                out.append(r)
            out.append(r)
    n = max([len(r) for r in out] + [1])
    pad = "." if STYLES[style][0] == "Blocks" else " "
    out = [pad * ((n - len(r)) // 2) + r for r in out]
    out = [r + pad * (n - len(r)) for r in out]
    b = BOXES[box][1]
    if b and out:
        edge = b[0] + b[1] * (n + 2) + b[0]
        out = [edge] + [b[2] + " " + r + " " + b[2] for r in out] + [edge]
    return out


while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    haven.clear()
    haven.text(20, 14, "ASCII Art", size=26, bold=True)
    if k in (haven.KEY_TAB, haven.KEY_DOWN, haven.KEY_UP):
        focus = 1 - focus
    half = (w - 48) // 2
    done = False
    for i in range(2):
        t, f, e = haven.textfield(20 + i * (half + 8), 58, half, 38, text[i], focus == i, ("Type something", "A second line")[i])
        text[i] = t[:24]
        if f:
            focus = i
        done = done or e
    x = 20
    for i, s in enumerate(STYLES):
        bw = haven.text_w(s[0]) + 28
        if haven.button(x, 108, bw, 34, s[0], i == style):
            style = i
        x += bw + 6
    bw = haven.text_w("Hash box") + 28
    if haven.button(w - 20 - bw, 108, bw, 34, BOXES[box][0], box > 0):
        box = (box + 1) % len(BOXES)
    if haven.button(w - 26 - bw - 60, 108, 60, 34, "Big", wide):
        wide = not wide
    rows = picture()
    n = max([len(r) for r in rows] + [1])
    ph = h - 226
    haven.panel(20, 156, w - 40, ph)
    ch = max(4, min(36, (w - 72) // n * 2, (ph - 20) // max(1, len(rows))))
    cw = max(2, ch // 2)
    x0 = 20 + (w - 40 - n * cw) // 2
    y0 = 156 + (ph - len(rows) * ch) // 2
    sz = max(7, ch * 8 // 10)
    for r in range(len(rows)):
        for i, c in enumerate(rows[r]):
            if c != " ":
                tone = th["muted"] if c in "./" and style in (1, 4) else 0x7FB2FF
                if cw < 7:
                    haven.fill(x0 + i * cw, y0 + r * ch, cw, ch - 1, tone)
                else:
                    haven.text(x0 + i * cw, y0 + r * ch, c, color=tone, bg=th["panel"], size=sz, bold=True)
    if (haven.button(20, h - 54, 130, 38, "Copy", True, len(rows) > 0) or done) and rows:
        haven.copy("\n".join(rows) + "\n")
        haven.toast("Copied. Paste it in the Text Editor or Discord", "success")
    if haven.button(160, h - 54, 130, 38, "Save", False, len(rows) > 0):
        i = 1
        while haven.exists("banner%d.txt" % i):
            i += 1
        haven.write("banner%d.txt" % i, ("\n".join(rows) + "\n").encode())
        haven.toast("Saved as banner%d.txt in APPS/asciiart/DATA" % i, "success")
    haven.text(306, h - 46, "%d by %d letters" % (n if rows else 0, len(rows)), color=th["muted"])
    haven.present()
