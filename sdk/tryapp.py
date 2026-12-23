#!/usr/bin/env python3
"""tryapp.py -- run a HavenDOS Python app on a PC (Windows, Linux, macOS).

    python sdk/tryapp.py apps/hello              a window (needs Tk)
    python sdk/tryapp.py apps/hello --size 900x600
    python sdk/tryapp.py apps/hello --do "click 100 80; key a; shot out.png"

--do needs no window: it plays the steps and stops. Steps: click X Y,
rclick X Y, move X Y, drag X Y X2 Y2, key K (a letter, or up down left right enter esc
space tab back home end del), type TEXT, wait N (frames), shot FILE.png.

Needs Pillow (pip install pillow). What an app saves goes to
<app>/../../.tryapp/<id>/ so the app's folder stays clean.
"""
import ast
import json
import os
import re
import runpy
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "preview"))
import haven  # noqa: E402

KEYS = {"up": haven.KEY_UP, "down": haven.KEY_DOWN, "left": haven.KEY_LEFT, "right": haven.KEY_RIGHT,
        "enter": 10, "esc": 27, "space": 32, "tab": 9, "back": 8, "home": haven.KEY_HOME, "end": haven.KEY_END,
        "del": haven.KEY_DELETE}


def lint(path):
    """What MicroPython on HavenDOS does not have, and people reach for."""
    for f in sorted(os.listdir(path)):
        if not f.endswith(".py"):
            continue
        text = open(os.path.join(path, f), encoding="utf-8").read()
        for n in ast.walk(ast.parse(text, f)):
            if isinstance(n, ast.JoinedStr):
                print("warning: %s:%d: f-strings do not work on HavenDOS, use %%" % (f, n.lineno))
            if isinstance(n, (ast.Assign, ast.AugAssign)):
                for t in n.targets if isinstance(n, ast.Assign) else [n.target]:
                    if isinstance(t, ast.Subscript) and isinstance(t.slice, ast.Slice):
                        print("warning: %s:%d: a[x:y] = ... works on lists; on a bytearray HavenDOS 0.9.20 stops with a TypeError" % (f, n.lineno))
        for n, line in enumerate(text.split("\n"), 1):
            m = re.match(r"\s*(?:import|from)\s+(\w+)", line)
            if m and m.group(1) not in ("haven", "haven3d", "math", "random", "time", "sys", "gc", "array", "struct", "collections", "micropython") \
                    and not os.path.exists(os.path.join(path, m.group(1) + ".py")):
                print("warning: %s:%d: HavenDOS has no module %s" % (f, n, m.group(1)))


def script(text):
    ev = [lambda i: None]

    def at(x, y, **kw):
        def f(i):
            i.mx, i.my = x, y
            for k, v in kw.items():
                setattr(i, k, v)
        return f

    def keyev(k):
        def f(i):
            i.key = k
        return f

    for step in text.split(";"):
        w = step.split()
        if not w:
            continue
        if w[0] == "click":
            x, y = int(w[1]), int(w[2])
            ev += [at(x, y), at(x, y, down=True, pressed=True), at(x, y, down=False, released=True), at(x, y)]
        elif w[0] == "rclick":
            ev += [at(int(w[1]), int(w[2]), right=True), at(int(w[1]), int(w[2]))]
        elif w[0] == "move":
            ev.append(at(int(w[1]), int(w[2])))
        elif w[0] == "drag":
            x, y, x2, y2 = map(int, w[1:5])
            ev += [at(x, y, down=True, pressed=True), at((x + x2) // 2, (y + y2) // 2, down=True),
                   at(x2, y2, down=True), at(x2, y2, down=False, released=True), at(x2, y2)]
        elif w[0] == "key":
            ev += [keyev(KEYS[w[1]] if w[1] in KEYS else ord(w[1])), lambda i: None]
        elif w[0] == "type":
            ev += [keyev(ord(c)) for c in step.strip()[5:]]
        elif w[0] == "wait":
            ev += [lambda i: None] * int(w[1])
        elif w[0] == "shot":
            def shot(i, name=w[1]):
                haven.S.img.save(name)
            ev += [lambda i: None, shot]
        else:
            sys.exit("unknown step: " + step)
    return ev


def main():
    a = sys.argv[1:]
    if not a or a[0].startswith("-"):
        sys.exit(__doc__)
    app = os.path.abspath(a[0])
    S = haven.S
    if "--size" in a:
        S.w, S.h = map(int, a[a.index("--size") + 1].split("x"))
    meta = {}
    if os.path.exists(os.path.join(app, "app.json")):
        meta = json.load(open(os.path.join(app, "app.json"), encoding="utf-8"))
    S.app = app
    S.data = os.path.join(app, "..", "..", ".tryapp", os.path.basename(app))
    S.net = "net" in meta.get("permissions", [])
    lint(app)
    time_shim()
    if "--do" in a:
        S.events = script(a[a.index("--do") + 1])
    else:
        import tkapp
        S.window = tkapp.Window(S, meta.get("name", os.path.basename(app)))
    sys.path.insert(0, app)
    sys.dont_write_bytecode = True
    try:
        runpy.run_path(os.path.join(app, meta.get("main", "main.py")), run_name="__main__")
    except SystemExit:
        pass
    for line in S.log:
        print(line)


def time_shim():
    """MicroPython's extra clock calls."""
    import time
    if not hasattr(time, "ticks_ms"):
        time.ticks_ms = lambda: int(time.monotonic() * 1000) & 0x3FFFFFFF
        time.ticks_diff = lambda x, y: x - y
        time.ticks_add = lambda x, y: x + y
        time.sleep_ms = lambda n: time.sleep(n / 1000)


if __name__ == "__main__":
    main()
