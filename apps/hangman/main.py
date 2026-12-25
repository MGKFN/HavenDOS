# Hangman -- guess the word before the last balloon pops. Alone, or a word
# somebody else thinks up.
import haven
import random

WORDS = {
    "Animals": "elephant giraffe penguin dolphin kangaroo hedgehog squirrel crocodile butterfly octopus hamster flamingo leopard tortoise woodpecker porcupine jellyfish reindeer chameleon ostrich",
    "Food": "pancake spaghetti chocolate strawberry cucumber sandwich pineapple cinnamon mushroom broccoli stroopwafel hamburger yoghurt raspberry omelette lasagna cauliflower blueberry popcorn meatball",
    "Computers": "keyboard processor firmware compiler network bluetooth password database algorithm bootloader interrupt filesystem terminal graphics variable debugger encryption download partition browser",
    "World": "windmill volcano lighthouse australia amsterdam mountain waterfall pyramid iceland desert island glacier harbour portugal cathedral rainforest peninsula skyscraper antarctica village",
    "Things": "umbrella telescope bicycle microphone suitcase calendar scissors backpack headphones lantern trampoline compass typewriter hourglass toothbrush skateboard notebook envelope thermometer parachute",
    "Space": "astronaut satellite asteroid telescope galaxy eclipse mercury jupiter saturn gravity spacesuit constellation supernova moonlight crater rocket meteorite universe orbit countdown",
    "Music": "saxophone accordion orchestra trumpet xylophone melody drummer harmonica symphony violin conductor headphones clarinet keyboardist rhythm concert ukulele tambourine songwriter festival",
    "Sports": "basketball badminton gymnastics swimming marathon volleyball snowboard wrestling goalkeeper surfing skating archery referee champion hockey triathlon trampolining climbing football stadium",
}
TOPICS = list(WORDS)
MAX = 7
word = ""
topic = ""
used = set()
streak = 0
best = int((haven.read("best") or b"0").decode() or 0)
state = 0                        # 0 playing, 1 won, 2 lost
want = -1                        # the topic chosen, -1 any
bag = []
friend = False                   # the word is one somebody typed
entry = ""                       # ... and is typing now, in state 3
hinted = False


def new():
    global word, topic, used, state, bag, hinted, entry
    hinted = False
    if friend:
        used = set()
        entry = word = ""
        state = 3
        return
    if not bag:
        for i, t in enumerate(TOPICS):
            if want in (-1, i):
                bag += [(t, x) for x in WORDS[t].split(" ")]
    topic, word = bag.pop(random.randint(0, len(bag) - 1))
    used = set()
    state = 0


def misses():
    return len([c for c in used if c not in word]) + (1 if hinted else 0)


def hint():
    # a letter for a balloon, once a word
    global hinted
    left = [c for c in word if c not in used]
    if state or hinted or misses() >= MAX - 1 or not left:
        return
    hinted = True
    used.add(left[random.randint(0, len(left) - 1)])
    judge()


def think_up(w, h, k, th):
    # one player types, the other one looks away
    global entry, word, topic, state
    y = h // 2 - 110
    a = "Think of a word, and don't let the other one see it"
    haven.text((w - haven.text_w(a, 20, True)) // 2, y, a, size=20, bold=True)
    a = "3 to 14 letters, a to z"
    haven.text((w - haven.text_w(a)) // 2, y + 34, a, color=th["muted"])
    shown, f, entered = haven.textfield(w // 2 - 160, y + 70, 320, 40, entry, True, "Your word")
    entry = "".join([c for c in shown.lower() if "a" <= c <= "z"])[:14]
    ok = len(entry) >= 3
    if (haven.button(w // 2 - 75, y + 126, 150, 40, "Hide it and play", True, ok) or entered) and ok:
        word = entry
        topic = "A friend's word"
        state = 0

def guess(c):
    global state, streak, best
    if state or c in used:
        return
    used.add(c)
    judge()


def judge():
    global state, streak, best
    if misses() >= MAX:
        state = 2
        if not friend:
            streak = 0
    elif all([x in used for x in word]):
        state = 1
        if friend:
            return
        streak += 1
        if streak > best:
            best = streak
            haven.write("best", str(best).encode())


def line(x0, y0, x1, y1, c, t=2):
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(0, n + 1, 1):
        haven.fill(x0 + (x1 - x0) * i // n, y0 + (y1 - y0) * i // n, t, t, c)


BALLOONS = ((-62, 40, 0xE5484D), (-30, 12, 0xF5862E), (0, 44, 0xF7C948), (30, 10, 0x6CC24A), (62, 42, 0x5BC8F5), (-16, 74, 0x6E56CF), (20, 78, 0xE05FA8))
new()
while haven.frame():
    th = haven.theme()
    w, h = haven.size()
    k = haven.key()
    if ord('A') <= k <= ord('Z'):
        k += 32
    if state == 3:
        pass
    elif ord('a') <= k <= ord('z'):
        guess(chr(k))
    elif k in (haven.KEY_ENTER, 32) and state in (1, 2):
        new()
    haven.clear()
    haven.text(20, 14, "Hangman", size=26, bold=True)
    haven.text(20, 48, "%s     streak %d   best %d" % (topic, streak, best), color=th["muted"])
    if haven.button(w - 190, 16, 170, 34, "A friend's word" if friend else "Any subject" if want < 0 else TOPICS[want]):
        i = haven.menu(w - 190, 52, ["Any subject"] + TOPICS + ["A friend's word"])
        if i >= 0:
            friend = i == len(TOPICS) + 1
            want = -1 if friend else i - 1
            bag = []
            new()
    if state == 3:
        think_up(w, h, k, th)
        haven.present()
        continue
    if haven.button(w - 290, 16, 90, 34, "Hint", False, not state and not hinted and misses() < MAX - 1):
        hint()

    # the basket under seven balloons; every miss pops one
    n = misses()
    sky = 0x18324F
    ph = min(230, h - 310)
    haven.panel(20, 80, w - 40, ph, sky, 14)
    cx = w // 2
    drop = min(ph - 184, n * 8) if state != 2 else ph - 184
    top = 92 + max(0, drop)
    bx, by = cx - 16, top + 138
    for i, (dx, dy, c) in enumerate(BALLOONS):
        if i >= n and state != 2:
            line(cx + dx, top + dy + 18, cx, by, 0xB9C7D6, 1)
    for i, (dx, dy, c) in enumerate(BALLOONS):
        if i >= n and state != 2:
            haven.circle(cx + dx, top + dy, 19, c)
            haven.circle(cx + dx - 6, top + dy - 7, 4, 0xFFFFFF)
    haven.circle(cx, by - 4, 9, 0xF2C9A0)
    haven.panel(bx, by, 32, 24, 0x9C6B3C, 6)
    haven.fill(bx + 3, by + 7, 26, 3, 0x7A4F29)
    haven.fill(bx + 3, by + 14, 26, 3, 0x7A4F29)
    haven.text(36, 90, "%d left" % (MAX - n), color=0xFFFFFF, bg=sky)

    # the word
    y = 80 + ph + 16
    cw = min(46, (w - 60) // len(word))
    x = (w - cw * len(word)) // 2
    for c in word:
        show = c in used or state == 2
        haven.panel(x + 2, y, cw - 4, 50, th["panel"], 8)
        if show:
            ink = 0xFF7A70 if c not in used else 0x7BE08C if state == 1 else th["text"]
            haven.text(x + (cw - haven.text_w(c.upper(), 28, True)) // 2, y + 6, c.upper(), color=ink, bg=th["panel"], size=28, bold=True)
        x += cw
    y += 62
    # the letters
    if state:
        s = "You got it!" if state == 1 else "The word was " + word
        haven.text((w - haven.text_w(s, 22, True)) // 2, y, s, size=22, bold=True)
        if haven.button(w // 2 - 75, y + 40, 150, 40, "Next word", True):
            new()
    else:
        bw = min(48, (w - 40) // 13)
        x0 = (w - 13 * bw) // 2
        for i in range(26):
            c = chr(97 + i)
            if haven.button(x0 + i % 13 * bw + 2, y + i // 13 * 42, bw - 4, 38, c.upper(), False, c not in used):
                guess(c)
    haven.present()
