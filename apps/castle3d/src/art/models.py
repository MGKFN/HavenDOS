"""models.py -- the robots, the things and the weapons of Castle 3D, as
small solid models, and the renderer that turns them into 64 x 64 sprites.

Copyright (C) 2026 Tech Haven Studios. GPL 2 or later, like the game.

A model is a list of parts: (shape, numbers, colour, glow). Units: a wall is
1 high, the floor is y = 0, +z is where the model looks."""
import math
import numpy as np

STEEL, DARK, BLACK = (150, 158, 170), (78, 84, 96), (34, 36, 42)
RED, GOLD, WHITE = (190, 36, 30), (226, 170, 40), (226, 228, 232)
EYE, CYAN, FIRE = (255, 70, 40), (90, 230, 255), (255, 214, 90)


# ── shapes ────────────────────────────────────────────────────────────
def ball(x, y, z, r, c, g=0): return ("e", (x, y, z, r, r, r), c, g)
def egg(x, y, z, rx, ry, rz, c, g=0): return ("e", (x, y, z, rx, ry, rz), c, g)
def rod(a, b, r, c, g=0): return ("c", (*a, *b, r), c, g)
def box(x, y, z, hx, hy, hz, c, g=0, r=.012): return ("b", (x, y, z, hx, hy, hz, r), c, g)
def tube(x, y, z, r, h, c, g=0): return ("y", (x, y, z, r, h), c, g)       # upright, h = half
def ring(x, y, z, R, r, c, g=0): return ("t", (x, y, z, R, r), c, g)       # lies flat


def dist(p, part):
    k, n, _, _ = part
    x, y, z = p
    if k == "e":
        a, b, c = (x - n[0]) / n[3], (y - n[1]) / n[4], (z - n[2]) / n[5]
        return (np.sqrt(a * a + b * b + c * c) - 1) * min(n[3:])
    if k == "c":
        ax, ay, az, bx, by, bz, r = n
        dx, dy, dz = bx - ax, by - ay, bz - az
        t = np.clip(((x - ax) * dx + (y - ay) * dy + (z - az) * dz) / (dx * dx + dy * dy + dz * dz + 1e-9), 0, 1)
        return np.sqrt((x - ax - t * dx) ** 2 + (y - ay - t * dy) ** 2 + (z - az - t * dz) ** 2) - r
    if k == "b":
        r = n[6]
        a, b, c = abs(x - n[0]) - n[3] + r, abs(y - n[1]) - n[4] + r, abs(z - n[2]) - n[5] + r
        return np.sqrt(np.maximum(a, 0) ** 2 + np.maximum(b, 0) ** 2 + np.maximum(c, 0) ** 2) + np.minimum(np.maximum(a, np.maximum(b, c)), 0) - r
    if k == "y":
        a, b = np.sqrt((x - n[0]) ** 2 + (z - n[2]) ** 2) - n[3], abs(y - n[1]) - n[4]
        return np.minimum(np.maximum(a, b), 0) + np.sqrt(np.maximum(a, 0) ** 2 + np.maximum(b, 0) ** 2)
    a = np.sqrt((x - n[0]) ** 2 + (z - n[2]) ** 2) - n[3]
    return np.sqrt(a * a + (y - n[1]) ** 2) - n[4]


def render(parts, turn=0, tilt=0, size=64, ss=3, lift=0, down=.10, view=1.0, cx=0., cy=.5):
    """RGBA, size x size x 4. turn: degrees, clockwise from above; tilt:
    falling backwards; down: how much the eye looks down."""
    n = size * ss
    u = (np.arange(n) + .5) / n - .5
    X, Y = np.meshgrid(cx + u * view, cy - u * view)
    X, Y = X.ravel(), Y.ravel()
    t, f = math.radians(turn), math.radians(tilt)
    ct, st, cf, sf = math.cos(t), math.sin(t), math.cos(f), math.sin(f)

    def local(x, y, z):
        y = y - lift
        x, z = x * ct + z * st, -x * st + z * ct
        return x, y * cf - z * sf, y * sf + z * cf          # undo the fall

    def scene(x, y, z):
        q = local(x, y, z)
        best, who = None, None
        for i, p in enumerate(parts):
            d = dist(q, p)
            if best is None:
                best, who = d, np.zeros(len(d), int)
            else:
                m = d < best
                best = np.where(m, d, best); who[m] = i
        return best, who

    Z = np.full(n * n, 1.1)
    live = np.arange(n * n)
    hit = np.full(n * n, -1)
    for _ in range(44):
        x, y, z = X[live], Y[live], Z[live]
        d, who = scene(x, y + z * down, z)
        got = d < .0025
        hit[live[got]] = who[got]
        Z[live] -= np.where(got, 0, d * .9)
        live = live[~got & (Z[live] > -1.1)]
        if not len(live):
            break
    out = np.zeros((n * n, 4))
    k = np.nonzero(hit >= 0)[0]
    if len(k):
        x, y, z = X[k], Y[k] + Z[k] * down, Z[k]
        e = .003
        nrm = np.stack([scene(x + e, y, z)[0] - scene(x - e, y, z)[0], scene(x, y + e, z)[0] - scene(x, y - e, z)[0],
                        scene(x, y, z + e)[0] - scene(x, y, z - e)[0]])
        nrm /= np.sqrt((nrm ** 2).sum(0)) + 1e-9
        L = np.array([-.45, .66, .6]); L /= np.linalg.norm(L)
        H = L + np.array([0, 0, 1.]); H /= np.linalg.norm(H)
        lit = .30 + .78 * np.maximum(L @ nrm, 0) + .10 * np.maximum(nrm[1], 0)
        occ, _ = scene(x + nrm[0] * .05, y + nrm[1] * .05, z + nrm[2] * .05)
        lit *= .55 + .45 * np.clip(occ / .05, 0, 1)
        spec = .55 * np.maximum(H @ nrm, 0) ** 24
        edge = np.clip(nrm[2] * 2.6, .45, 1)
        col = np.array([p[2] for p in parts], float)[hit[k]]
        glow = np.array([p[3] for p in parts], float)[hit[k]][:, None]
        c = col * (lit * edge)[:, None] + 255 * spec[:, None]
        out[k, :3] = np.clip(c * (1 - glow) + col * glow, 0, 255)
        out[k, 3] = 1
    out = out.reshape(size, ss, size, ss, 4).swapaxes(1, 2).reshape(size, size, ss * ss, 4)
    a = out[..., 3].sum(2)
    rgb = out[..., :3].sum(2) / np.maximum(a, 1)[..., None]
    return np.dstack([rgb, np.where(a >= ss * ss * .45, 255, 0)]).astype(np.uint8)


# ── robots ────────────────────────────────────────────────────────────
LOOK = {     # body, trim, eye, width, height, weapon
    "grd": ((132, 116, 92), (84, 72, 58), EYE, 1.0, .74, "pistol"),
    "ofc": ((214, 218, 226), (120, 130, 150), CYAN, .86, .78, "pistol"),
    "ss": ((58, 92, 168), (30, 44, 84), EYE, 1.16, .79, "rifle"),
    "mut": ((92, 140, 74), (48, 72, 44), (210, 110, 255), 1.08, .77, "chest"),
}


def flash(x, y, z, r):
    return [ball(x, y, z, r, (255, 250, 210), 1), egg(x, y, z + r * .4, r * 1.7, r * .55, r, FIRE, 1), egg(x, y, z + r * .4, r * .55, r * 1.7, r, FIRE, 1)]


def walker(kind, step=None, aim=0, fire=0, hurt=0, broken=0):
    """A robot on two legs. step 0..3: walking; aim 0..1: weapon up."""
    body, trim, eye, w, h, gun = LOOK[kind]
    k = h / .78
    P = []
    s = 0 if step is None else math.sin(step * math.pi / 2 + math.pi / 4) * .115
    bob = 0 if step is None else (.012 if step % 2 else 0)
    hip, sh = .34 * k + bob, .60 * k + bob
    lean = .05 * hurt
    for side, d in ((-1, s), (1, -s)):
        x = side * .075 * w
        knee = (x * 1.1, hip * .55, d * .6 + .03)
        foot = (x * 1.15, .035 + max(0, -d) * .25, d)
        P += [rod((x, hip, 0), knee, .034 * w, trim), rod(knee, foot, .030 * w, body), ball(*knee, .040 * w, DARK),
              box(foot[0], .025 + max(0, -d) * .25, foot[2] + .025, .045 * w, .025, .075, DARK)]
    P += [box(0, hip + .015, 0, .095 * w, .035, .065, DARK), egg(0, (hip + sh) / 2 + .035, -lean, .135 * w, .150 * k, .095 * w, body, 0),
          box(0, sh - .03, .055 - lean, .085 * w, .055 * k, .045, trim), box(0, sh - .02, .100 - lean, .040 * w, .012, .012, eye if not broken else BLACK, .85 * (not broken))]
    if kind == "ss":
        P += [ball(side * .175, sh + .045, 0, .072, body) for side in (-1, 1)] + [box(0, sh - .03, -.11, .10, .12, .045, DARK)]
    if kind == "ofc":
        P += [rod((.06, .77 * k + bob, 0), (.075, .90 * k + bob, -.01), .007, STEEL), ball(.075, .905 * k + bob, -.01, .014, RED, .6)]
    hx, hy = .03 * hurt, sh + .125 * k
    P += [tube(0, sh + .055 * k, -lean, .030, .03, DARK), box(hx, hy, -lean + .005, .078 * w, .062, .072, body, 0, .03),
          box(hx, hy + .005, .062 - lean, .064 * w, .026, .022, BLACK)]
    if kind == "mut":
        P += [ball(hx + d, hy + .006, .078 - lean, .015, eye, 1 - broken) for d in (-.036, 0, .036)] + [rod((s2 * .06, hy + .05, 0), (s2 * .10, hy + .12, -.02), .012, trim) for s2 in (-1, 1)]
    elif kind == "ofc":
        P += [ball(hx + d, hy + .006, .078 - lean, .018, eye, 1 - broken) for d in (-.026, .026)]
    else:
        P += [box(hx, hy + .006, .082 - lean, .045 * w, .012, .010, eye, 1 - broken)]
        if kind == "grd":
            P += [egg(hx, hy + .055, -lean, .092, .030, .088, trim)]
    # arms
    swing = 0 if step is None else s * .8
    lsh, rsh = (.155 * w, sh + .02, -lean), (-.155 * w, sh + .02, -lean)
    P += [ball(*lsh, .046 * w, trim), ball(*rsh, .046 * w, trim)]
    if hurt:
        P += [rod(lsh, (.25 * w, sh + .02, .06), .026, body), rod((.25 * w, sh + .02, .06), (.27 * w, sh + .13, .10), .024, trim),
              rod(rsh, (-.24 * w, sh - .08, .05), .026, body), rod((-.24 * w, sh - .08, .05), (-.30 * w, sh - .02, .12), .024, trim)]
        return P
    if gun == "chest":
        y = sh - .06
        P += [rod(lsh, (.20 * w, sh - .12, .05), .026, body), rod((.20 * w, sh - .12, .05), (.16 * w, sh - .14 + .1 * aim, .17), .024, trim),
              rod(rsh, (-.20 * w, sh - .12, .05), .026, body), rod((-.20 * w, sh - .12, .05), (-.16 * w, sh - .14 + .1 * aim, .17), .024, trim)]
        for d in (-.045, .045):
            P += [rod((d, y, .10), (d, y, .19), .017, DARK), rod((d, y, .19), (d, y, .195), .011, BLACK)]
        if fire:
            P += flash((-.045 if fire == 1 else .045), y, .22, .040)
        return P
    y = sh - .10 + .12 * aim
    if gun == "rifle":
        P += [rod(lsh, (.19 * w, sh - .11, .08), .030, body), rod((.19 * w, sh - .11, .08), (.03, y, .20), .026, trim),
              rod(rsh, (-.20 * w, sh - .11, .04), .030, body), rod((-.20 * w, sh - .11, .04), (-.06, y, .13), .026, trim),
              box(-.03, y + .012, .16, .022, .030, .115, BLACK), rod((-.03, y + .018, .26), (-.03, y + .018, .34), .014, STEEL), box(-.03, y - .04, .17, .013, .04, .022, DARK)]
        if fire:
            P += flash(-.03, y + .018, .37, .048)
    else:
        hand = (-.10 * w + .05 * aim, y, .13 + .08 * aim)
        P += [rod(lsh, (.185 * w, sh - .13, -swing), .026, body), rod((.185 * w, sh - .13, -swing), (.17 * w, sh - .25, .04 - swing), .024, trim), ball(.17 * w, sh - .26, .045 - swing, .026, DARK),
              rod(rsh, (-.20 * w, sh - .10, .05), .026, body), rod((-.20 * w, sh - .10, .05), hand, .024, trim), ball(*hand, .028, DARK),
              box(hand[0], hand[1] + .025, hand[2] + .05, .014, .017, .055, BLACK)]
        if fire:
            P += flash(hand[0], hand[1] + .027, hand[2] + .125, .040)
    return P


def hound(step=0, jump=0):
    """The dog: low, fast, four legs and a jaw."""
    P, c, d = [], (150, 92, 48), (84, 52, 32)
    y = .23 + jump * .10
    for i, (sx, z) in enumerate(((-1, .13), (1, .13), (-1, -.15), (1, -.15))):
        a = math.sin(step * math.pi / 2 + (0, math.pi, math.pi, 0)[i]) * .07 if not jump else (.13 if z > 0 else -.13)
        hip, foot = (sx * .065, y - .01, z), (sx * .075, .02 + (jump * .15 if z > 0 else jump * .03) + max(0, a) * .2, z + a)
        knee = (sx * .075, (hip[1] + foot[1]) / 2 + .01, (hip[2] + foot[2]) / 2 - .035)
        P += [rod(hip, knee, .024, c), rod(knee, foot, .018, STEEL), ball(*foot, .024, DARK)]
    P += [rod((0, y, -.15), (0, y + .02, .12), .075, c), box(0, y + .07, -.02, .035, .022, .13, d), rod((0, y + .03, -.22), (0, y + .14, -.31), .012, STEEL), ball(0, y + .15, -.315, .018, RED, .5),
          rod((0, y + .03, .15), (0, y + .10, .22), .042, d), box(0, y + .125, .265, .056, .043, .065, c, 0, .025), box(0, y + .115, .345, .038, .016, .045, STEEL),
          box(0, y + .075 - jump * .02, .335, .034, .010, .045, STEEL), ball(-.032, y + .150, .322, .015, EYE, 1), ball(.032, y + .150, .322, .015, EYE, 1),
          rod((-.045, y + .16, .24), (-.06, y + .22, .22), .014, d), rod((.045, y + .16, .24), (.06, y + .22, .22), .014, d)]
    return P


def boss(step=None, aim=0, fire=0, hurt=0):
    """The Castellan: tall, red, two rotary guns."""
    c, d, P = (168, 34, 30), (92, 22, 24), []
    s = 0 if step is None else math.sin(step * math.pi / 2 + math.pi / 4) * .10
    for side, a in ((-1, s), (1, -s)):
        x = side * .12
        P += [rod((x, .37, 0), (x * 1.15, .20, a * .6 + .04), .058, d), rod((x * 1.15, .20, a * .6 + .04), (x * 1.2, .06, a), .050, STEEL), box(x * 1.2, .035, a + .03, .075, .035, .11, DARK), ball(x * 1.15, .20, a * .6 + .05, .055, GOLD)]
    P += [box(0, .39, 0, .15, .05, .10, DARK), egg(0, .57, 0, .22, .20, .15, c), box(0, .61, .10, .13, .085, .06, d), box(0, .62, .165, .075, .040, .01, GOLD), ball(0, .62, .175, .026, CYAN, 1),
          box(0, .83, .01, .085, .065, .08, c, 0, .03), box(0, .84, .08, .066, .020, .02, BLACK), box(0, .84, .10, .050, .010, .01, EYE, 1),
          rod((-.06, .89, 0), (-.13, .96, -.01), .018, GOLD), rod((.06, .89, 0), (.13, .96, -.01), .018, GOLD)]
    for side in (-1, 1):
        y, z = .47 + .11 * aim + hurt * .08 * side, .16
        P += [ball(side * .25, .69, 0, .095, c), ring(side * .25, .69, 0, .085, .016, GOLD), rod((side * .27, .66, 0), (side * .31, .50, .04), .048, d), tube(side * .31, .50, .04, .05, .03, DARK),
              rod((side * .31, y, .05), (side * .30, y, z + .06), .058, DARK)]
        P += [rod((side * .30 + .028 * math.cos(q), y + .028 * math.sin(q), z), (side * .30 + .028 * math.cos(q), y + .028 * math.sin(q), z + .19), .013, STEEL) for q in (.8, 2.4, 3.9, 5.5)]
        if fire and (fire == 3 or (fire == 1) == (side < 0)):
            P += flash(side * .30, y, z + .23, .065)
    return P


def wreck(kind, stage):
    """Falling apart. 0..2 on the way down, 3 on the floor: (parts, tilt)."""
    rng = np.random.default_rng({"grd": 1, "ofc": 2, "ss": 3, "mut": 4, "dog": 5, "boss": 6}[kind])
    if kind == "dog":
        c = (150, 92, 48)
        whole = hound(1)
    elif kind == "boss":
        c = (168, 34, 30)
        whole = boss(hurt=1)
    else:
        c = LOOK[kind][0]
        whole = walker(kind, hurt=1, broken=1)
    big = 1.7 if kind == "boss" else 1
    spark = [ball(*(rng.uniform(-.2, .2) * big, rng.uniform(.25, .7), rng.uniform(.1, .25)), rng.uniform(.012, .03), FIRE, 1) for _ in range(9)]
    if stage == 0: return whole + spark[:5], 16
    if stage == 1: return whole + spark, 42
    pile = [egg(0, .06, 0, .20 * big, .07 * big, .13, c), box(.15 * big, .05, .08, .07 * big, .035, .05, c, 0, .02), box(.15 * big, .055, .128, .045 * big, .010, .008, BLACK),
            rod((-.26 * big, .03, .05), (-.08 * big, .05, .12), .028, DARK), rod((-.20 * big, .03, .14), (-.30 * big, .04, -.04), .024, STEEL),
            rod((.05, .03, .15), (.26 * big, .03, .17), .024, STEEL), ball(-.02, .10 * big, .06, .045 * big, DARK), rod((-.05, .10, .02), (-.09, .21 * big, .0), .010, STEEL)]
    if stage == 2: return pile + [ball(p[1][0], p[1][1] * .55, p[1][2], p[1][3], FIRE, 1) for p in spark[:6]] + [egg(0, .14, 0, .15 * big, .10, .1, c)], 0
    return pile, 0


def hero(step=0, jump=-1):
    """Who you are, seen when the castle is yours."""
    s = math.sin(step * math.pi / 2 + math.pi / 4) * .13 if jump < 0 else .07
    up = (0, .05, .13, .06)[jump] if jump >= 0 else 0
    c, d, skin = (222, 120, 34), (64, 70, 96), (222, 170, 132)
    P = []
    for side, a in ((-1, s), (1, -s)):
        x = side * .065
        P += [rod((x, .36 + up, 0), (x * 1.1, .20 + up, a * .6 + .03), .046, d), rod((x * 1.1, .20 + up, a * .6 + .03), (x * 1.1, .07 + up, a), .038, d), box(x * 1.1, .035 + up, a + .025, .042, .032, .075, BLACK)]
    P += [egg(0, .50 + up, 0, .125, .15, .085, c), box(0, .375 + up, 0, .10, .022, .07, BLACK), egg(0, .74 + up, .012, .066, .078, .068, skin), egg(0, .775 + up, -.008, .080, .070, .080, STEEL), box(0, .762 + up, .062, .056, .016, .022, CYAN, .4)]
    for side in (-1, 1):
        sh = (side * .13, .60 + up, 0)
        if jump >= 0: e, h = (side * .20, .70 + up, .03), (side * .17, .86 + up, .03)
        else: e, h = (side * .18, .48, side * s * .8), (side * .15, .43, side * s * .8 + .11)
        P += [ball(*sh, .048, c), rod(sh, e, .034, c), rod(e, h, .028, c), ball(*h, .034, DARK)]
    return P


# ── things ────────────────────────────────────────────────────────────
WOOD, WOOD2, LEAF = (146, 92, 46), (104, 62, 30), (52, 128, 48)


def things():
    """statinfo's number: parts"""
    T = {}
    T[0] = [egg(0, .012, .1, .22, .010, .13, (60, 110, 170)), egg(.14, .012, .16, .10, .009, .06, (60, 110, 170))]
    for i, c in ((1, (62, 122, 58)), (35, WOOD)):
        T[i] = [egg(0, .20, 0, .165, .27, .165, c), tube(0, .20, 0, .145, .19, c)] + [ring(0, y, 0, r, .012, DARK if i == 1 else BLACK) for y, r in ((.06, .152), (.20, .165), (.34, .152))]
    leg = lambda x, z, h, c: rod((x, .01, z), (x, h, z), .017, c)
    T[13] = [box(0, .30, 0, .27, .020, .17, WOOD)] + [leg(x, z, .29, WOOD2) for x in (-.23, .23) for z in (-.13, .13)]
    T[2] = T[13] + [box(sx * .36, .19, 0, .07, .014, .07, WOOD) for sx in (-1, 1)] + [box(sx * .425, .30, 0, .012, .11, .07, WOOD) for sx in (-1, 1)] + [leg(sx * q, z, .18, WOOD2) for sx in (-1, 1) for q in (.30, .42) for z in (-.05, .05)] + [ball(.05, .35, .02, .035, STEEL)]
    T[3] = [tube(0, .02, 0, .10, .02, DARK), rod((0, .03, 0), (0, .62, 0), .014, STEEL), tube(0, .70, 0, .075, .055, (255, 240, 170), .85), ball(0, .77, 0, .02, STEEL)]
    T[4] = [rod((0, .99, 0), (0, .88, 0), .010, GOLD), ring(0, .84, 0, .17, .014, GOLD), ball(0, .86, 0, .03, GOLD)] + [q for a in range(6) for q in (rod((0, .87, 0), (.17 * math.cos(a * 1.047), .84, .17 * math.sin(a * 1.047)), .008, GOLD), ball(.17 * math.cos(a * 1.047), .885, .17 * math.sin(a * 1.047), .022, (255, 240, 170), 1))]
    T[14] = [tube(0, .985, 0, .09, .015, DARK), egg(0, .965, 0, .075, .035, .075, (255, 250, 220), 1)]
    T[6] = [tube(0, .025, .1, .085, .022, STEEL), egg(0, .045, .1, .07, .025, .07, (120, 84, 40))]
    T[7] = [tube(0, .04, 0, .14, .04, (150, 150, 156)), tube(0, .5, 0, .095, .42, (150, 40, 34)), tube(0, .96, 0, .14, .04, (150, 150, 156)), ring(0, .10, 0, .10, .018, GOLD), ring(0, .90, 0, .10, .018, GOLD)]
    T[8] = [tube(0, .07, 0, .11, .07, (164, 92, 54)), rod((0, .1, 0), (.01, .40, 0), .020, WOOD2)] + [egg(x, y, z, r, r * .9, r, c) for x, y, z, r, c in ((0, .66, 0, .17, LEAF), (-.12, .55, .05, .12, (44, 108, 40)), (.12, .56, .04, .13, (60, 140, 54)), (0, .80, 0, .11, (70, 150, 60)), (.03, .50, .10, .10, LEAF))]
    T[11] = [tube(0, .09, 0, .09, .09, (180, 100, 58)), ring(0, .18, 0, .09, .015, (180, 100, 58))] + [rod((0, .17, 0), (.20 * math.cos(a), .38 + .08 * math.sin(a * 3), .16 * math.sin(a)), .020, (52 + 8 * i, 120 + 6 * i, 46)) for i, a in enumerate(np.arange(0, 6.2, .7))] + [rod((0, .17, 0), (.02, .50, 0), .02, LEAF)]
    T[12] = [tube(0, .03, 0, .07, .03, (56, 92, 160)), egg(0, .22, 0, .13, .17, .13, (56, 92, 160)), tube(0, .40, 0, .05, .05, (56, 92, 160)), ring(0, .45, 0, .06, .016, GOLD), ring(0, .24, 0, .127, .012, GOLD)]
    T[16] = [box(0, .03, 0, .15, .03, .13, DARK)] + [rod((s * .06, .06, 0), (s * .065, .38, 0), .040, STEEL) for s in (-1, 1)] + [egg(0, .53, 0, .13, .17, .09, STEEL), box(0, .40, 0, .11, .02, .08, GOLD), egg(0, .79, 0, .072, .09, .075, STEEL), box(0, .80, .068, .055, .008, .012, BLACK), box(0, .77, .072, .006, .04, .012, DARK), rod((0, .87, 0), (0, .95, -.05), .022, RED)] + [q for s in (-1, 1) for q in (ball(s * .155, .65, 0, .055, STEEL), rod((s * .165, .63, 0), (s * .18, .45, .03), .032, STEEL), rod((s * .18, .45, .03), (s * .06, .40, .12), .030, STEEL))] + [rod((0, .10, .14), (0, .48, .13), .012, WHITE), box(0, .46, .13, .06, .010, .012, GOLD)]
    key = lambda c: [ring(0, .17, .1, .0, .0, c)] + [rod((-.05 + .045 * math.cos(a), .16 + .045 * math.sin(a), .1), (-.05 + .045 * math.cos(a + .6), .16 + .045 * math.sin(a + .6), .1), .014, c) for a in np.arange(0, 6.2, .6)] + [rod((-.005, .16, .1), (.13, .16, .1), .013, c), rod((.12, .16, .1), (.12, .11, .1), .012, c), rod((.085, .16, .1), (.085, .12, .1), .012, c)]
    T[20], T[21] = key(GOLD), key((200, 208, 220))
    T[24] = [tube(0, .02, .1, .12, .012, WHITE), egg(-.02, .065, .1, .07, .045, .05, (170, 92, 40)), rod((.04, .07, .1), (.10, .09, .1), .012, WHITE), ball(.075, .045, .14, .024, (200, 50, 40)), ball(-.08, .04, .15, .02, LEAF)]
    T[25] = [box(0, .07, .1, .12, .07, .06, WHITE, 0, .02), box(0, .07, .163, .045, .014, .004, RED), box(0, .07, .163, .014, .045, .004, RED), rod((-.04, .15, .1), (.04, .15, .1), .010, DARK)]
    T[26] = [box(0, .055, .1, .038, .055, .022, DARK)] + [rod((-.02 + i * .013, .10, .1), (-.02 + i * .013, .135, .1), .007, GOLD) for i in range(4)]
    T[27] = [box(0, .08, .1, .13, .022, .02, BLACK), rod((.12, .085, .1), (.22, .085, .1), .011, STEEL), box(.02, .035, .1, .015, .04, .014, DARK), box(-.08, .045, .1, .017, .03, .014, WOOD), box(-.17, .07, .1, .05, .025, .016, WOOD)]
    T[28] = [box(-.08, .09, .1, .08, .045, .04, DARK)] + [rod((-.01, .09 + .024 * math.cos(q), .1 + .024 * math.sin(q)), (.22, .09 + .024 * math.cos(q), .1 + .024 * math.sin(q)), .012, STEEL) for q in (0, 1.57, 3.14, 4.71)] + [tube(-.08, .03, .1, .04, .03, GOLD), rod((-.14, .13, .1), (-.03, .16, .1), .012, BLACK), ring(.12, .09, .1, .0, .0, DARK)]
    T[29] = [box(0, .10, .1, .022, .10, .018, GOLD), box(0, .13, .1, .065, .020, .018, GOLD), ball(0, .13, .12, .016, RED, .5)]
    T[30] = [tube(0, .012, .1, .05, .012, GOLD), rod((0, .02, .1), (0, .08, .1), .013, GOLD), egg(0, .135, .1, .062, .055, .062, GOLD), ring(0, .165, .1, .052, .010, (255, 220, 110)), ball(0, .13, .16, .012, (80, 160, 255), .5)]
    T[31] = [box(0, .05, .1, .11, .05, .07, WOOD), rod((-.10, .10, .1), (.10, .10, .1), .055, WOOD), box(0, .075, .17, .018, .025, .008, GOLD), box(-.08, .07, .1, .010, .075, .076, GOLD), box(.08, .07, .1, .010, .075, .076, GOLD)]
    T[32] = [ring(0, .06, .1, .08, .018, GOLD), tube(0, .055, .1, .082, .020, GOLD)] + [q for a in np.arange(.3, 6.3, 1.047) for q in (rod((.08 * math.cos(a), .07, .1 + .08 * math.sin(a)), (.09 * math.cos(a), .13, .1 + .09 * math.sin(a)), .012, GOLD), ball(.09 * math.cos(a), .14, .1 + .09 * math.sin(a), .014, RED, .4))]
    T[33] = [egg(0, .16, .1, .10, .10, .10, (70, 170, 255), .45), box(0, .16, .195, .055, .016, .012, WHITE, 1), box(0, .16, .195, .016, .055, .012, WHITE, 1), ring(0, .05, .1, .07, .012, STEEL)]
    T[36] = [tube(0, .13, 0, .19, .13, (138, 138, 146)), tube(0, .262, 0, .15, .004, (50, 110, 190), .3), ring(0, .26, 0, .175, .028, (160, 160, 168))]
    T[37] = [tube(0, .13, 0, .19, .13, (138, 138, 146)), tube(0, .262, 0, .15, .004, BLACK), ring(0, .26, 0, .175, .028, (160, 160, 168))]
    T[39] = [tube(0, .02, 0, .09, .02, DARK), rod((0, .02, 0), (0, .95, 0), .012, GOLD), ball(0, .96, 0, .022, GOLD), box(.12, .76, 0, .115, .15, .010, (40, 84, 170)), box(.12, .76, .012, .035, .06, .004, GOLD), box(.12, .85, .012, .055, .014, .004, GOLD)]
    T[45] = [box(0, .20, 0, .16, .20, .13, DARK), box(0, .17, .132, .09, .07, .006, (255, 140, 40), .8), tube(.0, .70, -.02, .045, .30, BLACK)] + [box(0, y, .14, .10, .006, .006, BLACK) for y in (.12, .17, .22)]
    T[46] = [box(0, .04, 0, .12, .04, .08, WOOD2)] + [rod((x, .05, 0), (x * 1.6, .85, 0), .011, WOOD) for x in (-.08, 0, .08)] + [egg(x * 1.62, .90, 0, .020, .055, .010, STEEL) for x in (-.08, 0, .08)]
    T[41] = [box(.05, .03, .1, .06, .02, .03, DARK), rod((-.12, .02, .14), (.0, .03, .08), .012, STEEL), ball(-.05, .03, .16, .025, WOOD2)]
    T[42] = [rod((-.1, .02, .1), (.1, .02, .16), .010, STEEL), box(-.05, .025, .15, .03, .022, .03, WOOD)]
    T[43] = [egg(0, .02, .1, .10, .02, .06, (120, 112, 100)), box(.08, .02, .15, .025, .018, .02, (100, 94, 84))]
    T[44] = [rod((x, .93, 0), (x, .84, 0), .006, DARK) for x in (-.15, 0, .15)] + [tube(x, .79, 0, .055, .04, c) for x, c in ((-.15, (176, 96, 50)), (0, STEEL), (.15, (176, 96, 50)))] + [rod((-.24, .94, 0), (.24, .94, 0), .012, DARK)]
    T[47] = [rod((x, 1.0, 0), (x + .03 * math.sin(i * 2), 1 - l, .02), .016, (44, 108 + 9 * (i % 3), 40)) for i, (x, l) in enumerate(zip(np.linspace(-.4, .4, 11), (.3, .5, .38, .62, .28, .45, .58, .33, .52, .4, .26)))] + [ball(x, 1 - q, .02, .026, LEAF) for x, q in ((-.24, .3), (-.16, .5), (0, .3), (.08, .5), (.24, .4), (-.32, .35), (.32, .25))]
    return T


# ── what you hold ─────────────────────────────────────────────────────
def held(kind, frame):
    """0: ready, 1..4: in use. Seen from behind, at the bottom of the view."""
    G, D = (222, 120, 34), (60, 64, 78)
    kick = (0, .0, .035, .02, .0)[frame]
    if kind == "knife":
        dx, dy = ((0, 0), (-.03, .05), (-.13, .13), (-.10, .09), (-.03, .03))[frame]
        x, y = .12 + dx, .10 + dy
        return [rod((x + .16, -.08, .3), (x + .02, y, .1), .050, G), ball(x, y + .01, .08, .055, D), rod((x, y, .06), (x - .02, y + .07, .02), .022, BLACK),
                box(x - .024, y + .085, .015, .045, .010, .012, GOLD), rod((x - .03, y + .09, .0), (x - .06, y + .25, -.15), .017, (214, 222, 232)), rod((x - .045, y + .16, -.07), (x - .065, y + .265, -.17), .010, WHITE)]
    y = .11 - kick
    if kind == "pistol":
        P = [rod((.12, -.10, .35), (.03, y - .03, .15), .055, G), rod((-.12, -.10, .35), (-.03, y - .04, .15), .055, G), ball(.022, y - .01, .12, .050, D), ball(-.026, y - .015, .12, .047, D),
             box(0, y + .045, .02, .024, .028, .14, (62, 66, 78)), box(0, y + .075, .02, .016, .006, .13, STEEL), box(0, y + .088, -.10, .005, .009, .008, GOLD), box(-.012, y + .088, .13, .004, .008, .008, BLACK), box(.012, y + .088, .13, .004, .008, .008, BLACK)]
        return P + (flash(0, y + .11, -.2, .055) if frame == 2 else [])
    if kind == "machine":
        P = [rod((.18, -.10, .35), (.05, y - .03, .18), .058, G), rod((-.20, -.08, .30), (-.05, y, -.02), .055, G), ball(.03, y - .01, .16, .052, D), ball(-.045, y + .005, -.03, .050, D),
             box(0, y + .05, .10, .038, .040, .13, (56, 58, 68)), rod((0, y + .06, .0), (0, y + .06, -.24), .024, STEEL), rod((0, y + .06, -.1), (0, y + .06, -.19), .032, DARK), box(0, y + .10, .10, .012, .012, .05, BLACK), box(-.052, y + .035, .10, .018, .022, .05, WOOD2), box(0, y + .095, -.22, .005, .014, .008, GOLD)]
        return P + (flash(0, y + .10, -.3, .065) if frame in (2, 3) else [])
    spin = frame * .5
    P = [rod((.24, -.10, .32), (.11, y + .01, .14), .058, G), rod((-.24, -.10, .32), (-.11, y + .01, .14), .058, G), ball(.10, y + .02, .12, .050, D), ball(-.10, y + .02, .12, .050, D),
         rod((0, y + .04, .20), (0, y + .04, .04), .085, (62, 66, 78)), rod((0, y + .04, .04), (0, y + .04, .0), .094, GOLD), box(0, y + .135, .12, .055, .014, .018, BLACK)]
    P += [rod((.052 * math.cos(spin + q), y + .05 + .052 * math.sin(spin + q), .0), (.045 * math.cos(spin + q), y + .06 + .045 * math.sin(spin + q), -.26), .021, STEEL) for q in np.arange(0, 6.2, 1.047)]
    return P + (flash(0, y + .16, -.34, .085) if frame in (2, 3) else [])
