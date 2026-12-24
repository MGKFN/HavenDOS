#!/usr/bin/env python3
"""discord_09204.py -- v0.9.20.4: Kyan's "Discord with every feature", used
as a person would, in QEMU against harness/discord_mock2.py.

A mention and an emoji typed from the list, a reply, an edit, a reaction, a
deletion; search and the jump to a message far back; pins; a forum post; a
file saved and the same file sent, byte for byte; older messages; the
desktop while Discord is slow; a message that arrives while the Terminal is
in front; friend requests, read marks, the custom status, log out.

What the app asked for and sent is checked, not the pixels: SHOTS=<dir>
keeps pictures for a person. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64.
Two at once: `unshare -nmpf --mount-proc` with its own /tmp and `lo` up.
"""
import os
import re
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
LOGF = "/tmp/discord_mock.log"
if os.path.exists(LOGF):
    os.unlink(LOGF)
import qemu as Q                                    # noqa: E402
import windows_099 as W9                            # noqa: E402
import px_abs as PA                                 # noqa: E402
import discord_mock2 as D2                          # noqa: E402
from mouse_apps import ev                           # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
X64 = "x86_64" in os.environ.get("HAVENDOS_QEMU", "")
ELF = os.path.join(ROOT, "build64/havendos64.elf" if X64 else "havendos.elf")
SYMS = {n: int(a, 16) for a, n in re.findall(r"^([0-9a-f]+) . (\w+)$", subprocess.check_output(["nm", ELF], text=True), re.M)}
BASE = 0xffffffff80000000 if X64 and min(SYMS.values()) > 1 << 40 else 0
bad, total = [], [0]


def check(name, ok, got=""):
    total[0] += 1
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + str(got)[-500:]), flush=True)
    if not ok:
        bad.append(name)


def log():
    try:
        return open(LOGF).read().splitlines()
    except FileNotFoundError:
        return []


class G:
    """The hands: pointer and keys, and a look into the kernel's memory."""
    def __init__(self, q):
        self.q = q

    def move(self, x, y): PA.to(self.q, x, y)

    def btn(self, b, down):
        ev(self.q, [{"type": "btn", "data": {"down": down, "button": b}}])

    def click(self, x, y, b="left", settle=1.0):
        self.move(x, y); self.btn(b, True); time.sleep(0.08); self.btn(b, False); time.sleep(settle)

    def wheel(self, x, y, n):
        self.move(x, y); b = "wheel-down" if n > 0 else "wheel-up"
        for _ in range(abs(n)):
            self.btn(b, True); time.sleep(0.04); self.btn(b, False); time.sleep(0.1)

    def type(self, s): self.q.type(s, settle=0.09)

    def key(self, k, settle=0.5): self.q.key(k); time.sleep(settle)

    def word(self, name):
        f = "/tmp/hd_dc_word.bin"
        self.q.cmd_qmp("pmemsave", val=SYMS[name] - BASE, size=4, filename=f)
        return struct.unpack("<i", open(f, "rb").read(4))[0]

    def shot(self, name):
        d = os.environ.get("SHOTS")
        if d:
            from PIL import Image
            f = "/tmp/hd_dc.ppm"; self.q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
            Image.open(f).convert("RGB").save(os.path.join(d, name + ".png"))


def until(fn, secs=12):
    t = time.time()
    while time.time() - t < secs:
        r = fn()
        if r:
            return r
        time.sleep(0.2)
    return fn()


def sent(ch, start, secs=12):
    return until(lambda: next((p for p in D2.POSTS if p[0] == ch and p[1].startswith(start)), None), secs)


def arrive(who, text, ch, **kw):
    m = D2.msg(who, text, D2.NOW - int(time.time()), **kw)
    D2.M.setdefault(ch, []).append(m); D2.ev("MESSAGE_CREATE", m, ch)


TASK_TERM, TASK_DISCORD = (494, 776), (546, 776)
PLUS, SMILE = (468, 716), (1117, 716)


def row(n):                                         # the channel list: the n-th row of 26 px, "general" is 0
    return (240, 133 + 26 * n)


def main():
    D2.start_all()
    Q.kill_stale()
    W9.COLS, W9.ROWS = 128, 50
    if os.environ.get("SHOTS"):
        os.makedirs(os.environ["SHOTS"], exist_ok=True)
    with Q.Qemu(iso=ISO, mem=768, extra=["-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
                                         "-nic", "user,model=e1000"]) as q:
        g = G(q)
        PA.desk(q, 128, 50, ["echo %s >> /DISCORD.CFG" % l for l in
                             ["token=usertoken", "kind=user", "guild=100", "channel=11", "api=http://10.0.2.2:8765/api/v10",
                              "gw=ws://10.0.2.2:8767/", "ra=ws://10.0.2.2:8766/", "cdn=http://10.0.2.2:8765"]])
        W9.open_app(q, "discord", settle=2)
        check("signs in and goes live", until(lambda: any("IDENTIFY" in l for l in log()), 40), log()[-5:])
        check("a sticker, a server's emoji and a preview are fetched",
              until(lambda: all(any(w in l for l in log()) for w in ("/stickers/4440.png", "/emojis/5550.png"))), log()[-8:])
        g.click(891, 80, settle=1.5); g.shot("1-open")       # as large as it goes

        g.type("hello @a"); g.key("tab"); g.type("nice :thin"); time.sleep(0.4); g.shot("2-emoji-list"); g.key("tab"); g.key("ret")
        p = sent("11", "hello")
        check("@name and :emoji: from the list arrive as Discord wants them", p and p[1].strip() == "hello <@9> nice \U0001F914", p)

        g.type("one"); q.cmd_qmp("human-monitor-command", **{"command-line": "sendkey shift-ret"}); time.sleep(0.3); g.type("two"); g.key("ret")
        p = sent("11", "one"); check("Shift+Enter makes a new line", p and p[1] == "one\ntwo", p)

        # his last one: answered, changed, deleted
        g.click(700, 640, "right"); g.shot("3-menu"); g.key("esc")
        g.move(700, 650); time.sleep(0.5)
        g.key("up"); g.type("!"); g.key("ret")
        check("Up changes the last message", until(lambda: any("'PATCH'" in l for l in log())) and D2.M["11"][-1]["content"] == "one\ntwo!", D2.M["11"][-1])
        arrive("sam", "did it work?", "11"); time.sleep(1.5)
        g.click(700, 655, "right", settle=0.8); g.key("down"); g.key("ret"); g.type("yes it did"); g.shot("4-reply"); g.key("ret")
        p = sent("11", "yes it did"); check("a reply says what it answers", p and p[2] == next(m["id"] for m in D2.M["11"] if m["content"] == "did it work?"), p)
        time.sleep(1)
        n = len(D2.M["11"]); g.click(700, 655, "right", settle=0.8)
        for _ in range(5):                            # the last line of the menu
            g.key("down", 0.25)
        g.key("ret"); g.shot("5-delete"); g.key("ret")
        check("Delete it, after a question, deletes it", until(lambda: len(D2.M["11"]) == n - 1), D2.M["11"][-1])
        g.click(700, 655, "right", settle=0.8); g.key("ret", 1); g.type("rocket"); time.sleep(0.3); g.shot("6-react"); g.key("ret")
        last = D2.M["11"][-1]
        check("a reaction from the emoji window", until(lambda: any(r["emoji"]["name"] == "\U0001F680" and r["me"] for r in last.get("reactions", []))), last)

        # search, and to a message that is not loaded
        g.click(1117, 56, settle=0.8); g.type("number 20"); g.key("ret", 1.5); g.shot("7-search")
        g.click(1000, 178, settle=2); g.shot("8-jumped")
        check("a search result far back opens there", any("search?content=number%2020" in l for l in log()) and any("around=" in l for l in log()), log()[-4:])
        g.key("esc"); g.key("esc", 1.5)
        g.click(1085, 56, settle=1.5); check("pins are asked for", any("/channels/11/messages/pins" in l for l in log()), log()[-3:]); g.shot("9-pins"); g.key("esc")

        # a channel that is not for him is not in the list: the forum is the fifth
        g.click(*row(4), settle=2); check("hidden channels are left out, and a forum lists its posts", any("/channels/16/threads/search" in l for l in log()), log()[-3:]); g.shot("10-forum")
        g.click(600, 98, settle=1.5); g.type("same here"); g.key("ret"); check("an answer in a forum post", sent("600", "same here"), D2.POSTS[-1:]); g.shot("11-post")

        # a file down, and the same one up
        g.click(*row(0), settle=2)
        g.wheel(700, 400, -3); time.sleep(0.5)
        fy = None
        for y in range(110, 660, 16):                 # its card, wherever it is now: "Save" is at the right of it
            g.click(890, y, settle=0.35)
            if until(lambda: g.word("fp_open"), 0.6):
                fy = y; break
        if fy:
            g.shot("12-save"); g.key("ret")
        check("a file is fetched", fy and until(lambda: any("'FILE'" in l for l in log())), log()[-3:]); time.sleep(1)
        g.click(*PLUS, settle=1.2); g.click(603, 224, settle=0.5); g.shot("13-pick"); g.key("ret", 1); g.type("the log"); g.key("ret")
        p = sent("11", "the log", 20)
        check("... saved, chosen and sent again, byte for byte", p and p[3] and p[3][0][0] == "boot-log.txt" and p[3][0][1] == ("HavenDOS boot log line\n" * 300)[:5210].encode(), p and [(n, len(b)) for n, b in p[3]])

        g.wheel(700, 400, -75)
        check("older messages come by themselves", until(lambda: any("before=" in l for l in log())), log()[-3:]); g.shot("14-older"); g.key("esc")

        # slow Discord, quick desktop
        D2.SLOW[0] = 6; front = g.word("g_front")
        g.type("a slow one"); g.key("ret", 0.8); g.shot("14b-slow"); t = time.time(); g.click(*TASK_TERM, settle=0)
        ok = until(lambda: g.word("g_front") != front, 4); took = time.time() - t
        check("the desktop goes on while Discord takes 6 s", ok and took < 3 and not any(p[1] == "a slow one" for p in D2.POSTS), took)
        D2.SLOW[0] = 0; check("... and the message still goes", sent("11", "a slow one"), D2.POSTS[-1:])

        # behind the Terminal
        n = g.word("notif_unread"); acks = len([l for l in log() if "/ack'" in l])
        arrive("sam", "are you there?", "31"); arrive("sam", "nobody needs a bell for this", "12")
        check("a direct message rings while another app is in front, a plain one does not", until(lambda: g.word("notif_unread") == n + 1) and not time.sleep(1) and g.word("notif_unread") == n + 1, (n, g.word("notif_unread")))
        arrive("ada", "read me later", "11"); time.sleep(3)
        check("nothing is marked read that he has not seen", len([l for l in log() if "/ack'" in l]) == acks, log()[-3:])
        g.shot("15-behind"); g.click(*TASK_DISCORD, settle=3)
        check("... and it is once he looks", until(lambda: len([l for l in log() if "/ack'" in l]) > acks), log()[-3:])

        g.click(*row(1), b="right", settle=0.8); g.key("ret")
        check("Mark as read goes to Discord", until(lambda: any("ack-bulk" in l for l in log())), log()[-3:])
        g.click(160, 64, settle=2); g.shot("16-home"); g.click(250, 141, settle=0.8); g.key("ret")
        check("a friend request accepted", until(lambda: any("'PUT', '/api/v10/users/@me/relationships/9'" in l for l in log())), log()[-3:])
        g.click(300, 724, settle=0.8); g.shot("17-me"); g.key("ret", 0.8); g.type("on HavenDOS"); g.key("ret")
        check("a custom status", until(lambda: any("'GW <-', 'op', 3" in l for l in log())), log()[-3:]); g.shot("18-status")
        g.click(300, 724, settle=0.8)
        for _ in range(6):
            g.key("down", 0.25)
        g.key("ret", 0.8); g.key("ret")
        check("Log out ends the token", until(lambda: any("/auth/logout" in l for l in log())), log()[-3:])
        g.shot("19-out")
    print("%d/%d" % (total[0] - len(bad), total[0]))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
