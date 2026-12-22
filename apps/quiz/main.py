# Quiz -- ten questions a round, by subject.
import haven
import random
from bank import Q

SUBJECTS = ["Everything"]
for q in Q:
    if q[0] not in SUBJECTS:
        SUBJECTS.append(q[0])
TONE = {"Everything": 0x6E56CF, "Computers": 0x2F62C9, "Internet": 0x1C8C8C, "Games": 0xC4473F, "Science": 0x3E8E41, "World": 0xB8722A}
best = {}
for line in (haven.read("best") or b"").decode().split("\n"):
    if "=" in line:
        best[line.split("=")[0]] = int(line.split("=")[1])

screen = 0                       # 0 choose, 1 question, 2 the result
subject = ""
todo = []
at = 0
score = 0
picked = -1
answers = []


def shuffle(x):
    for i in range(len(x) - 1, 0, -1):
        j = random.randint(0, i)
        x[i], x[j] = x[j], x[i]
    return x


def begin(s):
    global screen, subject, todo, at, score
    subject = s
    todo = shuffle([q for q in Q if s == "Everything" or q[0] == s])[:10]
    at = score = 0
    screen = 1
    ask()


def ask():
    global answers, picked
    picked = -1
    answers = shuffle(list(todo[at][2:6]))


def answer(i):
    global picked, score
    if picked < 0:
        picked = i
        if answers[i] == todo[at][2]:
            score += 1


def forward():
    global at, screen
    at += 1
    if at < len(todo):
        ask()
        return
    screen = 2
    if score * 10 // len(todo) > best.get(subject, 0):
        best[subject] = score * 10 // len(todo)
        haven.write("best", "\n".join(["%s=%d" % (k, best[k]) for k in best]).encode())
        haven.toast("A new best", "success")


while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    m = haven.mouse()
    haven.clear()
    if screen == 0:
        haven.text(24, 16, "Quiz", size=30, bold=True)
        haven.text(24, 58, "Ten questions. What about?", color=th["muted"])
        cw, ch = (w - 64) // 2, (h - 130) // 3
        for i, s in enumerate(SUBJECTS):
            x, y = 24 + i % 2 * (cw + 16), 92 + i // 2 * (ch + 10)
            over = x <= m[0] < x + cw and y <= m[1] < y + ch
            haven.panel(x, y, cw, ch, TONE[s], 14)
            if over:
                haven.panel(x + cw - 12, y + 12, 4, ch - 24, 0xFFFFFF, 2)
            haven.text(x + 18, y + 14, s, color=0xFFFFFF, bg=TONE[s], size=22, bold=True)
            n = len([1 for q in Q if i == 0 or q[0] == s])
            haven.text(x + 18, y + 46, "%d questions   best %d / 10" % (n, best.get(s, 0)), color=0xFFFFFF, bg=TONE[s])
            if (over and m[4]) or k == 49 + i:
                begin(s)
                break
    elif screen == 1:
        q = todo[at]
        c = TONE[subject]
        haven.panel(20, 16, w - 40, 150, c, 16)
        haven.text(40, 28, "%s   %d of %d" % (q[0], at + 1, len(todo)), color=0xFFFFFF, bg=c)
        s = "Score %d" % score
        haven.text(w - 40 - haven.text_w(s), 28, s, color=0xFFFFFF, bg=c)
        size = 24
        while size > 14 and haven.text_w(q[1], size, True) > w - 90:
            size -= 1
        haven.text(40, 78, q[1], color=0xFFFFFF, bg=c, size=size, bold=True)
        bh = min(62, (h - 260) // 4)
        for i, a in enumerate(answers):
            y = 184 + i * (bh + 8)
            bg = th["panel"]
            ink = th["text"]
            if picked >= 0:
                if a == q[2]:
                    bg, ink = 0x2E7D46, 0xFFFFFF
                elif i == picked:
                    bg, ink = 0xB3372F, 0xFFFFFF
            elif 20 <= m[0] < w - 20 and y <= m[1] < y + bh:
                bg = th["raised"]
            haven.panel(20, y, w - 40, bh, bg, 12)
            haven.text(40, y + (bh - haven.line_h(18)) // 2, "%d   %s" % (i + 1, a), color=ink, bg=bg, size=18, bold=picked >= 0 and a == q[2])
            if (m[4] and 20 <= m[0] < w - 20 and y <= m[1] < y + bh) or k == 49 + i:
                if picked < 0:
                    answer(i)
                    k = -1
                    m = m[:4] + (False,) + m[5:]
        if picked >= 0:
            if haven.button(w - 170, h - 54, 150, 38, "Next", True) or k in (haven.KEY_ENTER, 32):
                forward()
        elif haven.button(20, h - 54, 110, 38, "Stop"):
            screen = 0
    else:
        n = len(todo)
        s = "%d / %d" % (score, n)
        haven.text((w - haven.text_w(s, 72, True)) // 2, h // 2 - 130, s, size=72, bold=True)
        s = "Perfect!" if score == n else "Well done" if score * 10 >= n * 7 else "Not bad" if score * 10 >= n * 4 else "Try once more"
        haven.text((w - haven.text_w(s, 24)) // 2, h // 2 - 26, s, color=th["muted"], size=24)
        if haven.button(w // 2 - 160, h // 2 + 30, 150, 42, "Again", True) or k == haven.KEY_ENTER:
            begin(subject)
        elif haven.button(w // 2 + 10, h // 2 + 30, 150, 42, "Subjects"):
            screen = 0
    haven.present()
