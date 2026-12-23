"""floors.py -- the floors of Castle 3D: rooms cut out of a square, joined
by doors, filled, and walked through to be sure that they can be finished.

Copyright (C) 2026 Tech Haven Studios. GPL 2 or later, like the game."""
import collections
import numpy as np

N = 64
AREA = 108                                      # floor: 107 + the room's number
DOOR_V, DOOR_H, GOLD_V, GOLD_H, LIFT = 90, 91, 92, 93, 100
SWITCH, PUSH, EXIT = 21, 98, 99
THEMES = {"grey": (1, 1, 1, 2, 2, 3, 4, 5, 6), "blue": (7, 7, 7, 8, 8, 9, 10), "wood": (11, 11, 11, 12, 13), "red": (14, 14, 14, 15, 15, 16, 17), "steel": (18, 18, 18, 18, 19), "sand": (20, 20, 20, 23, 23, 24, 25)}
STAT = lambda i: 23 + i
FOOD, AID, CLIP, MGUN, CHAIN, DOGFOOD, KEY = STAT(24), STAT(25), STAT(26), STAT(27), STAT(28), STAT(6), STAT(20)
TREASURE = (STAT(29), STAT(30), STAT(31), STAT(32))
ONEUP = STAT(33)
LAMPS, BLOCKS = (STAT(14), STAT(4)), {"grey": (7, 16, 46, 35), "blue": (12, 36, 7, 39), "wood": (13, 2, 11, 12, 45), "red": (45, 35, 1, 13), "steel": (1, 1, 35), "sand": (8, 11, 12, 37)}
FLAT = {"grey": (0, 43, 47), "blue": (0, 47), "wood": (44, 42), "red": (41, 42), "steel": (41, 43), "sand": (47, 0)}
BLOCKING = {STAT(i) for i in (1, 2, 3, 7, 8, 11, 12, 13, 16, 35, 36, 37, 39, 45, 46)}
ENEMY = {"grd": (108, 36), "ofc": (116, 36), "ss": (126, 36), "dog": (134, 36), "mut": (216, 18)}


def floor(seed, themes, robots, size=46, guns=(), least=5):
    """robots: {kind: how many on Hard}. Two planes of 64 x 64."""
    for tries in range(500):
        r = np.random.default_rng(seed * 1000 + tries)
        out = attempt(r, themes, robots, size, guns, least)
        if out is not None: return out
    raise SystemExit("floor %d: no luck" % seed)


def attempt(r, themes, robots, size, guns, least):
    walls, info = np.ones((N, N), int), np.zeros((N, N), int)
    x0 = y0 = (N - size) // 2
    # rooms: halve until small
    rooms, todo = [], [(x0, y0, size, size)]           # with their left and upper wall
    while todo:
        x, y, w, h = todo.pop()
        big = max(w, h)
        if big > 17 or (big > 2 * least + 3 and r.random() < .55):
            if (w > h * 1.2) or (h <= w * 1.2 and r.random() < .5):
                if w < 2 * least + 2: rooms.append((x, y, w, h)); continue
                c = int(r.integers(least + 1, w - least)); todo += [(x, y, c, h), (x + c, y, w - c, h)]
            else:
                if h < 2 * least + 2: rooms.append((x, y, w, h)); continue
                c = int(r.integers(least + 1, h - least)); todo += [(x, y, w, c), (x, y + c, w, h - c)]
        else: rooms.append((x, y, w, h))
    if not 13 <= len(rooms) <= 30: return None
    look = [themes[int(r.integers(len(themes)))] for _ in rooms]
    who = np.full((N, N), -1)
    for i, (x, y, w, h) in enumerate(rooms): who[y + 1:y + h, x + 1:x + w] = i
    for y in range(N):
        for x in range(N):
            if who[y, x] >= 0: walls[y, x] = AREA + who[y, x]; continue
            near = [who[b, a] for a, b in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1), (x + 1, y + 1), (x - 1, y - 1)) if 0 <= a < N and 0 <= b < N and who[b, a] >= 0]
            t = THEMES[look[near[0]]] if near else THEMES["grey"]
            walls[y, x] = t[int(r.integers(len(t)))]
    # where two rooms share a wall
    links = collections.defaultdict(list)
    for y in range(1, N - 1):
        for x in range(1, N - 1):
            if who[y, x] >= 0: continue
            for a, b, c, d, v in ((x - 1, y, x + 1, y, 1), (x, y - 1, x, y + 1, 0)):
                i, j = who[b, a], who[d, c]
                if i >= 0 and j >= 0 and i != j and (who[y - 1, x] < 0 and who[y + 1, x] < 0 if v else who[y, x - 1] < 0 and who[y, x + 1] < 0): links[min(i, j), max(i, j)].append((x, y, v))
    near = collections.defaultdict(set)
    for i, j in links: near[i].add(j); near[j].add(i)
    area = lambda i: (rooms[i][2] - 1) * (rooms[i][3] - 1)
    # the way in, and a tree from there
    start = int(min(range(len(rooms)), key=lambda i: area(i) + r.uniform(0, 30)))
    # hidden rooms: small, never on the way
    secret = []
    for i in sorted(range(len(rooms)), key=area):
        if len(secret) < 3 and i != start and min(rooms[i][2:]) >= 5 and not near[i] & set(secret): secret.append(i)
    depth, tree, q = {start: 0}, [], [start]
    while q:
        i = q.pop(int(r.integers(len(q))) if r.random() < .5 else 0)
        for j in r.permutation(sorted(near[i])):
            j = int(j)
            if j not in depth and j not in secret: depth[j] = depth[i] + 1; tree.append((i, j)); q.append(j)
    if len(depth) != len(rooms) - len(secret): return None
    # the lift: in the far left or right wall, as far as it gets
    side = [i for i in depth if i != start and (rooms[i][0] == x0 or rooms[i][0] + rooms[i][2] == x0 + size)]
    if not side: return None
    last = max(side, key=lambda i: depth[i])
    if depth[last] < 4: return None
    up = {j: i for i, j in tree}
    path = [last]
    while path[-1] != start: path.append(up[path[-1]])
    gate = path[int(r.integers(0, len(path) // 2))]                     # the gold door leads into this room
    behind = {gate}
    for i, j in tree:
        if i in behind: behind.add(j)
    front = [i for i in depth if i not in behind and i != start]
    if len(front) < 5: return None
    doors, taken = {}, set()
    def put_door(i, j, kind):
        spots = [s for s in links[min(i, j), max(i, j)] if all(abs(s[0] - a) + abs(s[1] - b) > 1 for a, b in taken)]
        if not spots: return False
        x, y, v = spots[len(spots) // 2] if r.random() < .5 else spots[int(r.integers(len(spots)))]
        walls[y, x] = {"door": (DOOR_H, DOOR_V), "gold": (GOLD_H, GOLD_V)}[kind][v]; taken.add((x, y)); doors[x, y] = (i, j, kind)
        return True
    for i, j in tree:
        if not put_door(i, j, "gold" if j == gate else "door"): return None
    extra = [(i, j) for i, j in links if i in depth and j in depth and (i, j) not in tree and (j, i) not in tree and (i in behind) == (j in behind)]
    for k in r.permutation(len(extra))[:4]: put_door(*extra[int(k)], "door")
    # secrets open by pushing: there must be room for the wall to slide in
    found = 0
    for s in secret:
        for (i, j), spots in sorted(links.items()):
            if s not in (i, j) or found > secret.index(s): continue
            o = i if j == s else j
            if o not in depth: continue
            for x, y, v in spots:
                dx, dy = ((1, 0) if who[y, x + 1] == s else (-1, 0)) if v else ((0, 1) if who[y + 1, x] == s else (0, -1))
                if all(who[y + dy * k, x + dx * k] == s for k in (1, 2, 3)) and all(abs(x - a) + abs(y - b) > 1 for a, b in taken):
                    info[y, x] = PUSH; walls[y, x] = {1: 3, 7: 9, 11: 12, 14: 16, 18: 19, 20: 25}[THEMES[look[o]][0]]; taken.add((x, y)); found += 1
                    break
    if found < 1: return None
    secret = [s for s in secret if any(info[y, x] == PUSH and s in [who[b, a] for a, b in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))] for x, y in taken)]
    # the lift itself
    x, y, w, h = rooms[last]
    left = x == x0
    ys = [k for k in range(y + 2, y + h - 1) if (x if left else x + w, k) not in taken]
    if not ys: return None
    ly, wx, d = ys[len(ys) // 2], x if left else x + w, -1 if left else 1
    walls[ly, wx] = LIFT
    walls[ly - 1:ly + 2, min(wx + d, wx + 3 * d):max(wx + d, wx + 3 * d) + 1] = SWITCH
    walls[ly, wx + d] = walls[ly, wx + 2 * d] = AREA + len(rooms)
    taken.add((wx, ly))

    # ── what is in the rooms ──
    def cells(i, edge=None):
        x, y, w, h = rooms[i]
        out = []
        for b in range(y + 1, y + h):
            for a in range(x + 1, x + w):
                rim = a in (x + 1, x + w - 1) or b in (y + 1, y + h - 1)
                if info[b, a] or (edge is not None and rim != edge): continue
                if any(abs(a - p) + abs(b - q) <= 2 for p, q in taken): continue
                out.append((a, b))
        return [out[int(k)] for k in r.permutation(len(out))]
    cx, cy = rooms[start][0] + rooms[start][2] // 2, rooms[start][1] + rooms[start][3] // 2
    sx, sy, _ = next((a, b, 0) for a, b in doors if start in doors[a, b][:2])
    ang = (0 if sy < cy else 2) if abs(sy - cy) > abs(sx - cx) else (1 if sx > cx else 3)
    info[cy, cx] = 19 + ang
    for i in depth:                                                 # lamps and furniture
        x, y, w, h = rooms[i]
        for b in range(y + 3, y + h - 1, 4):
            for a in range(x + 3, x + w - 1, 4):
                if not info[b, a]: info[b, a] = LAMPS[look[i] in ("blue", "wood")]
        c, kinds = cells(i, True), BLOCKS[look[i]]
        for a, b in c[:max(1, area(i) // 16)]: info[b, a] = STAT(kinds[int(r.integers(len(kinds)))])
        for a, b in cells(i)[:area(i) // 40]: info[b, a] = STAT(FLAT[look[i]][int(r.integers(len(FLAT[look[i]])))])
    def place(i, what, edge=None):
        c = cells(i, edge)
        if c: info[c[0][1], c[0][0]] = what
        return bool(c)
    far = [i for i in front if depth[i] >= 2 and up.get(i) is not None and i not in up.values()] or front
    if not place(max(far, key=lambda i: depth[i] + r.random()), KEY, False) : return None
    for g in guns: place(front[int(r.integers(len(front)))], g)
    where = [i for i in depth if i != start]
    weight = np.array([area(i) * (1 + .12 * depth[i]) for i in where], float); weight /= weight.sum()
    total = 0
    for kind, n in robots.items():
        base, step = ENEMY[kind]
        for k in range(n):
            i = where[int(r.choice(len(where), p=weight))]
            c = cells(i)
            if not c: continue
            a, b = c[0]
            level = 0 if k < n * .45 else 1 if k < n * .72 else 2
            info[b, a] = base + step * level + int(r.integers(4)); total += 1
    for what, n in ((CLIP, total // 2 + 4), (FOOD, 5), (AID, 3), (DOGFOOD, 2)):
        for _ in range(n): place(where[int(r.integers(len(where)))], what)
    for _ in range(9): place(where[int(r.integers(len(where)))], TREASURE[int(r.integers(4))])
    for k, s in enumerate(secret):
        x, y, w, h = rooms[s]
        for j, (a, b) in enumerate(cells(s)[:7]): info[b, a] = ((ONEUP,) if k == 0 else (AID,))[0] if j == 0 else (CLIP if j == 1 else TREASURE[int(r.integers(4))])
    return (walls, info) if check(walls, info) else None


def walk(walls, info, at, keys, push):
    seen, q = {at}, [at]
    while q:
        x, y = q.pop()
        for a, b in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            t = walls[b, a]
            ok = t >= 107 or t in (DOOR_V, DOOR_H, LIFT) or (keys and t in (GOLD_V, GOLD_H)) or (push and info[b, a] == PUSH)
            if ok and (a, b) not in seen and info[b, a] not in BLOCKING: seen.add((a, b)); q.append((a, b))
    return seen


def check(walls, info):
    """The key without the gold door, the lift with it, the rest by pushing."""
    y, x = np.argwhere((info >= 19) & (info <= 22))[0]
    a = walk(walls, info, (x, y), False, False); b = walk(walls, info, (x, y), True, False); c = walk(walls, info, (x, y), True, True)
    key = {(int(q), int(p)) for p, q in np.argwhere(info == KEY)}
    lift = {(int(q), int(p)) for p, q in np.argwhere(walls == LIFT)}
    things = {(int(q), int(p)) for p, q in np.argwhere((info > 22) & (info != PUSH)) if info[p, q] not in BLOCKING}
    return bool(key) and key <= a and not lift & a and lift <= b and things <= c


BOSS = """
################################
##############.....#############
#############%.....%############
#############%.....%############
##############.....#############
#############%.....%############
##############..E..#############
##############.....#############
################G###############
#####...........l...........####
####..T..................T...###
####......p....p....p........###
####.........................###
####....l.......B.......l....###
####.........................###
####......p....p....p........###
####..T..................T...###
#####...........l...........####
################|###############
###########...........##########
###########.c.l.a.l.c.##########
###########.M.........##########
###########...........##########
################|###############
##############.....#############
##############..l..#############
##############.....#############
##############..^..#############
################################
""".strip().split("\n")


def lair():
    walls, info = np.full((N, N), 14), np.zeros((N, N), int)
    r = np.random.default_rng(4)
    for y in range(N):
        for x in range(N): walls[y, x] = (14, 14, 15, 15, 17)[int(r.integers(5))]
    room = lambda y: 0 if y < 8 else 1 if y < 18 else 2 if y < 23 else 3
    code = {"T": STAT(7), "p": STAT(7), "l": LAMPS[1], "B": 214, "c": CLIP, "a": AID, "M": CHAIN, "E": EXIT, "^": 19}
    for j, line in enumerate(BOSS):
        for i, ch in enumerate(line):
            y, x = j + 16, i + 16
            if ch == "#": continue
            if ch == "%": walls[y, x] = 9; continue
            if ch in "|G": walls[y, x] = DOOR_H if ch == "|" else GOLD_H; continue
            walls[y, x] = AREA + room(j)
            if ch in code: info[y, x] = code[ch]
    for x, y in ((21, 28), (21, 30), (43, 28), (43, 30), (29, 36), (34, 36), (30, 38), (33, 38)): info[y, x] = info[y, x] or CLIP
    for x, y in ((21, 29), (43, 29), (36, 36)): info[y, x] = info[y, x] or AID
    return walls, info


def floors():
    out = {0: floor(1, ("grey", "grey", "blue"), {"grd": 16, "dog": 4}, 40),
           1: floor(2, ("wood", "sand", "grey"), {"grd": 18, "dog": 6, "ofc": 3, "ss": 2}, 44, (MGUN,)),
           2: floor(3, ("blue", "steel", "wood"), {"grd": 14, "ss": 9, "dog": 5, "ofc": 5}, 46, (MGUN,)),
           3: floor(4, ("red", "steel", "sand"), {"grd": 10, "ss": 10, "mut": 10, "ofc": 6}, 48, (MGUN, CHAIN)),
           8: lair()}
    for k in (4, 5, 6, 7, 9): out[k] = out[0]
    return out


def show(walls, info):
    for y in range(N):
        s = ""
        for x in range(N):
            t, i = walls[y, x], info[y, x]
            s += "?" if i == PUSH else "K" if i == KEY else "@" if 19 <= i <= 22 else "+" if t in (90, 91) else "G" if t in (92, 93) else "L" if t == LIFT else "!" if t == 21 else "#" if t < 90 else "o" if i in BLOCKING else "e" if i >= 108 else "*" if i in TREASURE else "." if not i else ","
        if set(s) != {"#"}: print(s)


if __name__ == "__main__":
    F = floors()
    for k in (0, 1, 2, 3, 8): print("floor", k); show(*F[k])
