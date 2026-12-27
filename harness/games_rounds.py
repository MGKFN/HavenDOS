#!/usr/bin/env python3
"""games_rounds.py -- the built-in games: what they keep, and pictures.

  python3 harness/games_rounds.py [havendos.iso] [--only=2048,snake] [--port=N]

For the regular updates (docs/APP-ROUNDS.md). Plays each game a little,
checks what it wrote down (shell/gamekit.c, read from the guest's memory
and from GAMES.TXT with `cat`) and takes pictures: SHOTS=<dir>.
Run it in the tree the ISO was built in. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
"""
import os
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import pointer_09202 as T
import qemu as Q
from mouse_apps import ev

P, W9, check = T.P, T.W9, T.check


class Guest(T.Guest):
    def mem(self, sym, size):
        f = "/tmp/hd_gr_%d.bin" % T.A.PORT
        self.q.cmd_qmp("pmemsave", val=T.SYMS[sym] - T.BASE, size=size, filename=f)
        return open(f, "rb").read(size)

    def kept(self):
        """{name: value}, as the games see it"""
        b, out = self.mem("g_kv", 64 * 20), {}          # char name[12]; uint32_t v; uint8_t mine
        for i in range(self.peek("g_kept")):
            out[b[i * 20:i * 20 + 12].split(b"\0")[0].decode()] = struct.unpack_from("<I", b, i * 20 + 12)[0]
        return out

    def board(self):
        return struct.unpack("<16I", self.mem("t48", 64))

    def keys(self, *ks, wait=0.25):
        for k in ks:
            self.q.key(k); time.sleep(wait)


def g2048(q, g):
    g.keys("n")
    for i in range(24):
        g.keys(("left", "down", "right", "up")[i % 4], wait=0.3)
    a = g.board()
    check("2048: tiles add up", sum(a) > 30, a)
    g.keys("down", "left", wait=0.4); b = g.board()
    if b != a:
        g.keys("u", "u", "u", wait=0.4)
        check("2048: U takes moves back", g.board() != b)
    a = g.board(); g.shot("2048")
    q.key("right")
    for i in range(4):
        g.shot("2048-slide%d" % i)
    time.sleep(0.4); a = g.board()
    g.keys("q", wait=1.5)
    W9.open_app(q, "2048", settle=3)
    check("2048: the game is still there", g.board() == a, (a, g.board()))
    check("2048: the best score is kept", g.kept().get("2048", 0) > 0, g.kept())


def tetris(q, g):
    g.keys("c", "left", "left", "left", "spc", "c", "right", "right", "right", "spc", "up", "spc")
    g.shot("tetris")
    for i in range(16):
        g.keys("spc")
    g.shot("tetris-over"); g.keys("n"); g.shot("tetris-new")


def snake(q, g):
    g.shot("snake")
    g.keys("right"); time.sleep(1); g.keys("up"); time.sleep(0.6); g.keys("p"); g.shot("snake-paused"); g.keys("p"); time.sleep(6)
    g.shot("snake-over")


def memory(q, g):
    g.keys("ret", "right", "ret", wait=0.4); g.shot("memory")


def tictactoe(q, g):
    g.keys("ret", wait=0.5); g.shot("ttt")
    for k in ("up", "left", "ret", "right", "ret", "right", "ret", "down", "ret", "down", "ret", "left", "ret", "left", "ret", "up", "ret"):
        g.keys(k)
    time.sleep(0.5); g.shot("ttt-2")
    k = g.kept()
    check("Tic-Tac-Toe: the result is kept", sum(k.get(n, 0) for n in ("ttt-you", "ttt-pc", "ttt-draws")) >= 1, k)


def breakout(q, g):
    g.shot("breakout"); g.mv(600, 500); g.keys("spc"); time.sleep(2.5); g.shot("breakout-2")
    for _ in range(3):
        time.sleep(5); g.keys("spc")
    time.sleep(6); g.shot("breakout-over")
    check("Breakout: the best score is kept", g.kept().get("breakout", 0) > 0, g.kept())


def pong(q, g):
    g.shot("pong"); g.keys("spc")
    for down in (True, False):                       # held, not pressed again and again
        ev(q, [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "w"}}}]); time.sleep(0.6)
    g.shot("pong-2")


def mines(q, g):
    g.click(640, 420); time.sleep(0.5); g.shot("mines")


GAMES = {"2048": g2048, "tetris": tetris, "snake": snake, "memory": memory, "tictactoe": tictactoe,
         "breakout": breakout, "pong": pong, "mines": mines}
FIND = {"tictactoe": "tic-tac", "mines": "minefield"}


def main():
    only = [a for a in P.opt("only", "").split(",") if a] or list(GAMES)
    iso = next((a for a in sys.argv[1:] if not a.startswith("--")), os.path.join(ROOT, "havendos.iso"))
    with Q.Qemu(iso=iso, mem=512, sock="/tmp/hd_qmp_%d.sock" % T.A.PORT) as q:
        P.demo_desktop(q)
        g = Guest(q)
        for n in only:
            W9.open_app(q, FIND.get(n, n), settle=3)
            GAMES[n](q, g)
            g.keys("q", wait=1.5)
        W9.open_app(q, "terminal", settle=3)
        q.line("cat ~/GAMES.TXT"); time.sleep(1); g.shot("file")
        print("  kept:", g.kept())
        check("nothing crashed", "guard" not in P.klog(q))
    print("games: %s" % ("passed" if not T.bad else "%d FAILED" % len(T.bad)))
    sys.exit(bool(T.bad))


if __name__ == "__main__":
    main()
