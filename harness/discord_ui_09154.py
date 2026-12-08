#!/usr/bin/env python3
"""discord_ui_09154.py -- v0.9.15.4: Kyan's list from 8 Dec, checked.

"I can't scroll in server lists, no profile logout nth, no icons for
servers, no images." Against harness/discord_mock.py (24 servers, 30
channels, icons, avatars, two pictures), with an account, in QEMU:

  1. server icons, avatars and both pictures are fetched -- as PNG, at
     the size shown (the 1280x800 one as 400x250, the 600x900 one as
     200x300), keeping the attachment URL's own query
  2. the wheel over the server rail scrolls it: icons of servers below
     the first screenful are fetched once they come into view
  3. the wheel over the channel list scrolls it, and a channel that was
     out of sight can be clicked
  4. the profile panel's menu sets Idle (gateway op 3)
  5. ... and Log out ends the token at Discord (POST /auth/logout) and
     goes back to the QR code

The pictures are for a person to look at (SHOTS=<dir>); the checks read
the mock's log of what the client asked for.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ.setdefault("GW_START_S", "9999")         # no scripted chatter here
os.environ.setdefault("GW_RECONNECT", "0")
import qemu as Q                                    # noqa: E402
import px_mouse as PM                               # noqa: E402
from mouse_apps import boot_to_shell, ev            # noqa: E402
import windows_099 as W9                            # noqa: E402
import discord_mock as DM                           # noqa: E402

ROOT = os.path.dirname(HERE)
ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
COLS, ROWS = 128, 50
LOGF = "/tmp/discord_mock.log"
FP = 16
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
        PM.shot(q).save(os.path.join(d, "ui09154-%s.png" % name))


def log():
    try:
        return [l.rstrip("\n") for l in open(LOGF)]
    except FileNotFoundError:
        return []


def wheel(q, down, n):
    b = "wheel-down" if down else "wheel-up"
    for _ in range(n):
        ev(q, [{"type": "btn", "data": {"down": True, "button": b}}]); time.sleep(0.05)
        ev(q, [{"type": "btn", "data": {"down": False, "button": b}}]); time.sleep(0.25)


def main():
    if os.path.exists(LOGF):
        os.unlink(LOGF)
    DM.start(); DM.start_gw(); DM.start_ra()
    Q.kill_stale()
    W9.COLS, W9.ROWS = COLS, ROWS
    sec = "s" if os.environ.get("MOCK_TLS") else ""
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
        for l in ["token=usertoken", "kind=user", "guild=100", "channel=12",
                  "api=http%s://10.0.2.2:8765/api/v10" % sec, "gw=ws%s://10.0.2.2:8767/" % sec,
                  "ra=ws%s://10.0.2.2:8766/" % sec, "cdn=http%s://10.0.2.2:8765" % sec]:
            q.line("echo %s >> /DISCORD.CFG" % l); time.sleep(0.9)
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)
        W9.open_app(q, "discord", settle=3.0)
        for _ in range(60):
            if any("IDENTIFY" in l for l in log()):
                break
            time.sleep(0.5)
        time.sleep(20)                                   # pictures, one at a time
        keep(q, "1-pictures")
        L = log()
        imgs = [l for l in L if "'IMG'" in l]
        check("the server icon was fetched as a 64 px PNG",
              any("/icons/100/ths01.png?size=64" in l for l in imgs), imgs[:6])
        check("Kyan's avatar was fetched (the messages on screen are his)",
              any("/avatars/5/avkyan.png?size=64" in l for l in imgs), imgs[:10])
        check("the 1280x800 picture was asked for as a 400x250 PNG, its own query kept",
              any("desktop.png?ex=1&is=2&hm=abc&format=png&width=400&height=250" in l for l in imgs), imgs)
        check("the 600x900 one as 200x300",
              any("photo.jpg?format=png&width=200&height=300" in l for l in imgs), imgs)
        n_icons = len(set(l for l in imgs if "/icons/" in l))

        img = PM.shot(q)
        f = W9.frame(img)
        cx, cy = f[0] + 1, f[3]
        ch = (f[4] if f[4] else img.size[1]) - cy
        print("  (window content at %d,%d, %d px high)" % (cx, cy, ch))

        # 2. the rail
        PM.to(q, cx + 2 * FP, cy + ch // 2)
        wheel(q, True, 16)
        time.sleep(20)
        keep(q, "2-rail-scrolled")
        L = log()
        later = set(l for l in L if "'IMG'" in l and "/icons/" in l)
        check("the rail scrolled: icons further down were fetched (%d -> %d)" % (n_icons, len(later)),
              len(later) > n_icons and any("/icons/3%d/" % k in l for k in (16, 18, 20) for l in later),
              sorted(later))
        wheel(q, False, 30)

        # 3. the channel list: scroll to the bottom, click the last row
        PM.to(q, cx + 4 * FP + 7 * FP, cy + ch // 2)
        wheel(q, True, 12)
        time.sleep(1)
        before = len([l for l in log() if "'GET'" in l and "/messages" in l])
        PM.to(q, cx + 4 * FP + 6 * FP, cy + ch - (3 * FP + FP // 2) - FP - 4)
        PM.click(q, settle=4)
        keep(q, "3-channels-scrolled")
        gets = [l for l in log() if "'GET'" in l and "/messages" in l][before:]
        late = [g for g in gets if any("/channels/%d/" % c in g for c in range(52, 64))]
        check("the channel list scrolled, and a channel out of sight before was opened",
              late, gets)

        # 4. the profile panel: Idle
        PM.to(q, cx + 4 * FP + 5 * FP, cy + ch - (3 * FP + FP // 2) // 2)
        PM.click(q, settle=1.5)
        keep(q, "4-profile-menu")
        check("the menu did not open under the pointer (nothing chosen by the click)",
              not any("auth/logout" in l for l in log()))
        q.key("down"); time.sleep(0.4); q.key("ret"); time.sleep(2)
        keep(q, "5-idle")
        check("Idle went to Discord over the gateway (op 3)",
              any("'GW <-', 'op', 3" in l for l in log()), log()[-8:])

        # 5. Log out
        PM.click(q, settle=1.5)
        for _ in range(5):
            q.key("down"); time.sleep(0.3)
        q.key("ret"); time.sleep(1.5)
        keep(q, "6-logout-ask")
        q.key("ret")
        for _ in range(80):                          # the QR screen makes an RSA key first
            if any("RA origin" in l for l in log()):
                break
            time.sleep(0.5)
        time.sleep(2)
        keep(q, "7-logged-out")
        L = log()
        check("Log out ended the token at Discord (POST /auth/logout)",
              any("'POST', '/api/v10/auth/logout', 'usertoken'" in l for l in L), L[-12:])
        check("... and the QR code came back (the login service was asked)",
              any("RA origin" in l for l in L), L[-12:])
        q.key("esc"); time.sleep(2)

    n = sum(results)
    print("%d/%d" % (n, len(results)))
    return 0 if n == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
