# Comets -- fly, shoot, and don't get hit. Arrows or A/D turn, Up or W
# thrusts, Space shoots, P pauses.
import haven
import math
import random
import time

BG = 0x070A14
best = int((haven.read("best") or b"0").decode() or 0)
stars = [(random.randint(0, 999), random.randint(0, 999), random.randint(1, 2)) for _ in range(70)]
ship = None                      # x, y, vx, vy, angle
rocks = []                       # x, y, vx, vy, size 1..3, tone
shots = []                       # x, y, vx, vy, life
bits = []                        # x, y, vx, vy, life, tone
gifts = []                       # x, y, kind, life
wave = 0
score = 0
lives = 0
state = 0                        # 0 title, 1 playing, 2 over
safe = 0
triple = 0
shield = False
cool = 0
paused = False
hold = {}                        # keys repeat, not hold: each one lasts a moment
TONES = (0x8D99AE, 0xA08E7B, 0x7F8FA6, 0x9A8194)
R = (0, 12, 22, 38)


def rock(x, y, s, boost=1.0):
    a = random.random() * 6.28
    v = (1.0 + random.random() * 1.3) * (4 - s) * 0.55 * boost
    rocks.append([x, y, math.cos(a) * v, math.sin(a) * v, s, TONES[random.randint(0, 3)]])


def next_wave(w, h):
    global wave, safe
    wave += 1
    safe = 90
    for _ in range(min(9, 2 + wave)):
        if random.randint(0, 1):
            rock(random.randint(0, w), 0, 3, 1 + wave * 0.06)
        else:
            rock(0, random.randint(0, h), 3, 1 + wave * 0.06)


def begin(w, h):
    global ship, rocks, shots, bits, gifts, wave, score, lives, state, triple, shield
    ship = [w / 2, h / 2, 0.0, 0.0, -1.57]
    rocks, shots, bits, gifts = [], [], [], []
    wave = score = triple = 0
    lives = 3
    shield = False
    state = 1
    next_wave(w, h)


def burst(x, y, n, tone):
    for _ in range(n):
        a = random.random() * 6.28
        v = 0.5 + random.random() * 3
        bits.append([x, y, math.cos(a) * v, math.sin(a) * v, random.randint(12, 34), tone])


def tri(x, y, a, r, c):
    # a filled dart, drawn as a few rows of dots along its length
    ca, sa = math.cos(a), math.sin(a)
    for i in range(-r, r + 1, 2):
        t = (r - i) * 0.42
        px, py = x + ca * i, y + sa * i
        j = -t
        while j <= t:
            haven.fill(int(px - sa * j), int(py + ca * j), 3, 3, c)
            j += 2


while haven.frame(False):
    w, h = haven.size()
    k = haven.key()
    if ord('A') <= k <= ord('Z'):
        k += 32
    if k == ord('p') and state == 1:
        paused = not paused
    if state != 1 and k in (32, haven.KEY_ENTER) or (state != 1 and haven.mouse()[3]):
        begin(w, h)
        k = -1
    if k in (haven.KEY_LEFT, ord('a')):
        hold["l"], hold["r"] = 7, 0
    elif k in (haven.KEY_RIGHT, ord('d')):
        hold["r"], hold["l"] = 7, 0
    elif k in (haven.KEY_UP, ord('w')):
        hold["u"] = 14
    elif k == 32:
        hold["f"] = 3

    if state == 1 and not paused:
        if hold.get("l", 0) > 0:
            ship[4] -= 0.085
        if hold.get("r", 0) > 0:
            ship[4] += 0.085
        if hold.get("u", 0) > 0:
            ship[2] += math.cos(ship[4]) * 0.16
            ship[3] += math.sin(ship[4]) * 0.16
            bits.append([ship[0] - math.cos(ship[4]) * 13, ship[1] - math.sin(ship[4]) * 13,
                         ship[2] - math.cos(ship[4]) * 2, ship[3] - math.sin(ship[4]) * 2, 12, 0xF5862E])
        cool -= 1
        if hold.get("f", 0) > 0 and cool <= 0:
            cool = 9
            for da in ((-0.16, 0, 0.16) if triple > 0 else (0,)):
                a = ship[4] + da
                shots.append([ship[0] + math.cos(a) * 14, ship[1] + math.sin(a) * 14, math.cos(a) * 8 + ship[2], math.sin(a) * 8 + ship[3], 55])
        for q in hold:
            hold[q] -= 1
        triple -= 1
        safe -= 1
        ship[2] *= 0.988
        ship[3] *= 0.988
        for o in (rocks, shots, bits, (ship,)):
            for a in o:
                a[0] = (a[0] + a[2]) % w
                a[1] = (a[1] + a[3]) % h
        for o in (shots, bits):
            for a in o:
                a[4] -= 1
        shots = [a for a in shots if a[4] > 0]
        bits = [a for a in bits if a[4] > 0][-90:]
        for g in gifts:
            g[3] -= 1
            if abs(g[0] - ship[0]) < 24 and abs(g[1] - ship[1]) < 24:
                g[3] = 0
                if g[2]:
                    triple = 600
                else:
                    shield = True
        gifts = [g for g in gifts if g[3] > 0]
        for r in list(rocks):
            rr = R[r[4]]
            hit = False
            for s in shots:
                dx, dy = s[0] - r[0], s[1] - r[1]
                if dx * dx + dy * dy < rr * rr:
                    s[4] = 0
                    hit = True
                    break
            if not hit and safe <= 0:
                dx, dy = ship[0] - r[0], ship[1] - r[1]
                if dx * dx + dy * dy < (rr + 9) * (rr + 9):
                    hit = True
                    if shield:
                        shield = False
                        safe = 60
                    else:
                        lives -= 1
                        safe = 130
                        burst(ship[0], ship[1], 40, 0x5BC8F5)
                        ship[0], ship[1], ship[2], ship[3] = w / 2, h / 2, 0.0, 0.0
                        if lives <= 0:
                            state = 2
                            if score > best:
                                best = score
                                haven.write("best", str(best).encode())
            if hit:
                rocks.remove(r)
                score += (0, 100, 50, 20)[r[4]]
                burst(r[0], r[1], 6 * r[4], r[5])
                if r[4] > 1:
                    rock(r[0], r[1], r[4] - 1, 1 + wave * 0.06)
                    rock(r[0], r[1], r[4] - 1, 1 + wave * 0.06)
                elif random.randint(0, 13) == 0:
                    gifts.append([r[0], r[1], random.randint(0, 1), 500])
        if not rocks and state == 1:
            next_wave(w, h)

    haven.clear(BG)
    for x, y, s in stars:
        haven.fill(x * w // 1000, y * h // 1000, s, s, 0x55607A)
    for a in bits:
        haven.fill(int(a[0]), int(a[1]), 2, 2, a[5])
    for r in rocks:
        x, y, rr = int(r[0]), int(r[1]), R[r[4]]
        haven.circle(x, y, rr, r[5])
        haven.circle(x - rr // 3, y - rr // 4, rr // 4, 0x5D6579)
        haven.circle(x + rr // 3, y + rr // 3, rr // 5, 0x5D6579)
    for g in gifts:
        if g[3] > 100 or g[3] % 10 < 6:
            c = 0xF7C948 if g[2] else 0x5BC8F5
            haven.panel(int(g[0]) - 11, int(g[1]) - 11, 22, 22, c, 6)
            haven.text(int(g[0]) - 5, int(g[1]) - 10, "3" if g[2] else "S", color=0x10131C, bg=c, size=16, bold=True)
    for s in shots:
        haven.fill(int(s[0]) - 1, int(s[1]) - 1, 4, 4, 0xFFF3C4)
    if state == 1:
        if shield:
            haven.circle(int(ship[0]), int(ship[1]), 20, 0x1D4E66)
        if safe <= 0 or safe % 12 < 7:
            tri(ship[0], ship[1], ship[4], 13, 0xE8F1FF)
        haven.text(14, 10, "%d" % score, color=0xFFFFFF, bg=BG, size=24, bold=True)
        s = "Wave %d   Lives %d%s" % (wave, lives, "   Triple" if triple > 0 else "")
        haven.text(w - haven.text_w(s) - 14, 14, s, color=0xB9C7D6, bg=BG)
        if paused:
            haven.text((w - haven.text_w("Paused", 34, True)) // 2, h // 2 - 20, "Paused", color=0xFFFFFF, bg=BG, size=34, bold=True)
    else:
        s = "Comets" if state == 0 else "Game over"
        haven.text((w - haven.text_w(s, 52, True)) // 2, h // 2 - 110, s, color=0xFFFFFF, bg=BG, size=52, bold=True)
        s = "Best %d" % best if state == 0 else "%d points   best %d" % (score, best)
        haven.text((w - haven.text_w(s, 20)) // 2, h // 2 - 36, s, color=0xB9C7D6, bg=BG, size=20)
        s = "Arrows fly and turn, Space shoots, P pauses"
        haven.text((w - haven.text_w(s)) // 2, h // 2 + 4, s, color=0x7C879C, bg=BG)
        s = "Press Space to start"
        haven.text((w - haven.text_w(s, 20, True)) // 2, h // 2 + 44, s, color=0xF7C948, bg=BG, size=20, bold=True)
    haven.present()
