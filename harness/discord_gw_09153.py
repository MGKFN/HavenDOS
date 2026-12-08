#!/usr/bin/env python3
"""discord_gw_09153.py -- v0.9.15.3: Discord's gateway (live messages).

Against harness/discord_mock.py (REST on :8765, gateway on :8767), with
an account's token, in QEMU at 1280x800, 128x50:

  1. the app signs in over REST, then opens the gateway and IDENTIFIES
     (once, with the token, no intents: an account)
  2. heartbeats go out at the interval HELLO gave (GW_HB_MS=4000 here)
  3. no REST polling of messages while the gateway is live
  4. Sam's message arrives by itself (a picture: SHOTS)
  5. op 7 RECONNECT is answered with RESUME and the session's last seq --
     and what was sent meanwhile is replayed
  6. a message typed and sent appears once, though both the REST answer
     and the gateway's MESSAGE_CREATE carry it
  7. the token refused on the gateway (4004) is final: no reconnect loop

The pictures are for a person to look at (SHOTS=<dir>); the checks read
the mock's log of what the client sent.

MOCK_TLS=/tmp/hd_https runs it all over TLS (https:// and wss://), which
is what discord.com needs: two TLS connections open at once. The ISO must
trust the test authority -- see https_0912.py for the build.
"""
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ.setdefault("GW_HB_MS", "4000")
os.environ.setdefault("GW_STEP_S", "4")
os.environ.setdefault("GW_START_S", "10")
import qemu as Q                                        # noqa: E402
import px_mouse as PM                                   # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402
import windows_099 as W9                                # noqa: E402
import discord_mock as DM                               # noqa: E402

ROOT = os.path.dirname(HERE)
ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
COLS, ROWS = 128, 50
LOGF = "/tmp/discord_mock.log"
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-900:])
    return ok


def keep(q, name):
    d = os.environ.get("SHOTS")
    if d:
        os.makedirs(d, exist_ok=True)
        PM.shot(q).save(os.path.join(d, "gw09153-%s.png" % name))


def log():
    try:
        return [l.rstrip("\n") for l in open(LOGF)]
    except FileNotFoundError:
        return []


def main():
    if os.path.exists(LOGF):
        os.unlink(LOGF)
    DM.start(); DM.start_gw()
    Q.kill_stale()
    W9.COLS, W9.ROWS = COLS, ROWS
    with Q.Qemu(iso=ISO, mem=512, extra=["-device", "qemu-xhci,id=xhci",
                                         "-device", "usb-mouse,bus=xhci.0",
                                         "-nic", "user,model=e1000"]) as q:
        boot_to_shell(q)
        orig = q.line
        q.line = lambda s, settle=0.09, pause=0.35: orig(s, settle=settle, pause=pause)
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        q.line("ifconfig dhcp"); time.sleep(4)
        q.line("echo token=usertoken > /DISCORD.CFG"); time.sleep(1)
        q.line("echo kind=user >> /DISCORD.CFG"); time.sleep(1)
        q.line("echo guild=100 >> /DISCORD.CFG"); time.sleep(1)
        q.line("echo channel=12 >> /DISCORD.CFG"); time.sleep(1)
        sec = "s" if os.environ.get("MOCK_TLS") else ""
        q.line("echo api=http%s://10.0.2.2:8765/api/v10 >> /DISCORD.CFG" % sec); time.sleep(1)
        q.line("echo gw=ws%s://10.0.2.2:8767/ >> /DISCORD.CFG" % sec); time.sleep(1)
        q.line("echo cdn=http%s://10.0.2.2:8765 >> /DISCORD.CFG" % sec); time.sleep(1)
        q.line("cat /DISCORD.CFG"); time.sleep(1.5)
        print(q.screen(COLS, ROWS)[-900:])
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)

        W9.open_app(q, "discord", settle=3.0)
        t_open = time.time()
        # REST sign-in, then the gateway
        for _ in range(60):
            if any("IDENTIFY" in l for l in log()):
                break
            time.sleep(0.5)
        time.sleep(3)
        keep(q, "1-live")
        L = log()
        ids = [l for l in L if "'IDENTIFY'" in l]
        check("the gateway was opened and IDENTIFY sent once", len(ids) == 1, L[-15:])
        check("... with the account's token and no intents", ids and "'usertoken', None" in ids[0], ids)

        # the script: typing at +10 s after READY, then a step every 4 s
        for _ in range(60):
            if any("TYPING_START" in l for l in log()):
                break
            time.sleep(0.25)
        time.sleep(1.0)
        keep(q, "2-typing")
        time.sleep(3)
        keep(q, "3-message")
        time.sleep(4)
        keep(q, "4-edit-delete")
        time.sleep(4)
        keep(q, "5-unread")
        time.sleep(7)
        keep(q, "6-after-resume")

        L = log()
        beats = [l for l in L if "'heartbeat'" in l]
        check("heartbeats went out (every 4 s; %d seen)" % len(beats), len(beats) >= 4, L[-10:])
        res = [l for l in L if "'RESUME'" in l]
        check("op 7 RECONNECT answered with RESUME of the same session", res and "sess-9153" in res[0], L[-20:])
        if res:
            seq = int(res[0].split(",")[-1].strip(" )"))
            check("... carrying the last sequence number seen (%d)" % seq, seq >= 8, res)
        opens = [l for l in L if "'GW open'" in l]
        check("one reconnect, not a loop (%d connections)" % len(opens), len(opens) == 2, opens)
        polls = [l for l in L if "'GET'" in l and "/messages" in l]
        check("no REST polling for messages while live (%d GETs)" % len(polls), len(polls) <= 1, polls)

        # send one: REST answers with it AND the gateway echoes it
        q.type("hello from HavenDOS, live", settle=0.1); time.sleep(0.5)
        q.key("ret"); time.sleep(4)
        keep(q, "7-sent")
        L = log()
        check("the message was POSTed", any("hello from HavenDOS, live" in l for l in L), L[-10:])
        check("... and echoed by the gateway", sum(1 for l in L if "MESSAGE_CREATE" in l) >= 5, L[-10:])

        # Home: friends' dots and the DM marked unread
        f = W9.frame(PM.shot(q))
        if f:
            fp = 16
            PM.to(q, f[0] + 8 + fp // 2 + 20, f[3] + 8 + fp // 2 + 20); PM.click(q); time.sleep(4)
        keep(q, "8-home")
        print("  (window frame: %s; %.0f s since open)" % (f, time.time() - t_open))

        # 4004: the token refused on the gateway is the end of it
        DM.GW["reject"] = True
        DM.gw_send_all({"op": 7, "d": None})
        time.sleep(20)
        keep(q, "9-refused")
        L = log()
        opens = [l for l in L if "'GW open'" in l]
        check("a token refused on the gateway (4004) is final: one try, no loop (%d connections)" % len(opens),
              len(opens) == 3, opens)
        closes = [l for l in L if "'GW closed'" in l]
        check("the client closed with 4000 on op 7, keeping the session", closes and "4000" in closes[0], closes)

        q.key("esc"); time.sleep(3)
        L = log()
        closes = [l for l in L if "'GW closed'" in l]
        check("nothing left open after Esc", len(closes) == len(opens), closes)

    print("\n".join("    " + l for l in log()[-6:]))
    n = sum(results)
    print("%d/%d" % (n, len(results)))
    return 0 if n == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
