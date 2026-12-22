# ASCII Art -- type something, get it in big letters, copy it anywhere.
import haven
from letters import F

STYLES = (("Hash", "#", " "), ("Blocks", "@", "."), ("Stars", "*", " "), ("Own letter", None, " "), ("Shadow", "#", "/"))
text = "HAVEN"
focus = True
style = 0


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


while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    haven.clear()
    haven.text(20, 14, "ASCII Art", size=26, bold=True)
    text, focus, entered = haven.textfield(20, 58, w - 40, 38, text, focus, "Type something")
    text = text[:24]
    x = 20
    for i, s in enumerate(STYLES):
        bw = haven.text_w(s[0]) + 32
        if haven.button(x, 108, bw, 34, s[0], i == style):
            style = i
        x += bw + 8
    rows = render(text, style)
    n = max([len(r) for r in rows] + [1])
    haven.panel(20, 156, w - 40, h - 226)
    cw = max(3, min(18, (w - 72) // n))
    ch = cw * 2
    y0 = 156 + (h - 226 - 5 * ch) // 2
    sz = max(7, ch * 8 // 10)
    for r in range(5):
        for i, c in enumerate(rows[r]):
            if c != " ":
                tone = th["muted"] if c in "./" and style in (1, 4) else 0x7FB2FF
                if cw < 7:
                    haven.fill(36 + i * cw, y0 + r * ch, cw, ch - 1, tone)
                else:
                    haven.text(36 + i * cw, y0 + r * ch, c, color=tone, bg=th["panel"], size=sz, bold=True)
    if haven.button(20, h - 54, 130, 38, "Copy", True) or entered:
        haven.copy("\n".join(rows) + "\n")
        haven.toast("Copied. Paste it in the Text Editor or Discord", "success")
    if haven.button(160, h - 54, 170, 38, "Save as banner.txt"):
        haven.write("banner.txt", ("\n".join(rows) + "\n").encode())
        haven.toast("Saved in this app's DATA folder", "success")
    haven.present()
