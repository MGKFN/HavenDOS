#!/usr/bin/env python3
"""applib_0919.py -- v0.9.19: the App Library and its Python apps.

A catalogue server runs on the host (QEMU's user network reaches it at
10.0.2.2), serving what tools/apps/build_catalog.py makes from apps/,
signed with a TEST key. On QEMU's 1280x800 at 128x50, live:

  1. the App Library opens from Start; the log says the catalogue's
     signature is good and it lists the apps (a picture with SHOTS)
  2. Enter on the first card opens it; Enter installs it; its files and
     APP.INF are in APPS/<id>; it is in Start ("app.<id>")
  3. Enter opens it: the app's window runs (the log says so; a picture)
  4. a catalogue signed by another key is refused, and so is a package
     whose bytes differ from what the catalogue signed
  5. the sandbox: a test app that tries to import from outside its folder,
     and to write "../x", fails, and writes its own DATA file

The ISO under test must trust the test key instead of the release key:
  python3 harness/applib_0919.py --key-header > /tmp/update_key.h
  cp include/update_key.h /tmp/update_key.real.h
  cp /tmp/update_key.h include/update_key.h && make
  python3 harness/applib_0919.py
  cp /tmp/update_key.real.h include/update_key.h && make     # put it back

SHOTS=<dir> keeps pictures of each step.

Since 0.9.20 the steps below no longer get past first-time setup, which
looks different: use apptrust_0920.py, apps_0920.py and appcmd_0920.py,
which take build(), serve() and check() from here.
"""
import functools
import hashlib
import http.server
import os
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))

ISO = next((a for a in sys.argv[1:] if a.endswith(".iso")), os.path.join(ROOT, "havendos.iso"))
WORK = "/tmp/hd_applib"
PORT = 18093
# A fixed test seed: never a real key. The real one is the release
# workflow's secret HAVENDOS_SIGN_KEY.
TEST_SEED = "7e" * 32
COLS, ROWS = 128, 50
ONLY = ("hello", "dice")             # apps_0920.py empties this and tests them all
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-900:])
    return ok


def key_header():
    import ed25519_sign
    pk = ed25519_sign.public_key(TEST_SEED)
    return ("#pragma once\n/* TEST KEY for harness/applib_0919.py -- never ship this */\n"
            '#define UPD_KEY_ID "%s"\n' % pk[:4].hex()
            + "static const unsigned char upd_pubkey[32] = { %s };\n"
            % ",".join("0x%02x" % b for b in pk))


def build(www, seed, extra_app=True):
    """The catalogue into www, signed with seed; plus a sandbox test app."""
    if os.path.exists(www):
        shutil.rmtree(www)
    apps = os.path.join(WORK, "apps")
    if os.path.exists(apps):
        shutil.rmtree(apps)
    shutil.copytree(os.path.join(ROOT, "apps"), apps)
    if ONLY:                              # the cards are chosen by position
        for a in os.listdir(apps):
            if a not in ONLY and os.path.isdir(os.path.join(apps, a)):
                shutil.rmtree(os.path.join(apps, a))
    # the ISO under test may still carry the last release's number
    for a in os.listdir(apps):
        j = os.path.join(apps, a, "app.json")
        if os.path.exists(j):
            import re
            txt = re.sub(r'"min_havendos": "[0-9.]+"', '"min_havendos": "0.9.18"', open(j).read())
            open(j, "w").write(txt)
    if extra_app:
        d = os.path.join(apps, "sandbox")
        os.makedirs(d, exist_ok=True)
        shutil.copy(os.path.join(apps, "hello", "icon.png"), d)
        open(os.path.join(d, "app.json"), "w").write(
            '{"name": "Sandbox test", "version": "1.0", "author": "harness", "category": "System",'
            ' "summary": "Tries to leave its folder", "main": "main.py", "min_havendos": "0.9.18"}')
        open(os.path.join(d, "main.py"), "w").write(
            "import haven\n"
            "r = []\n"
            "try:\n    haven.write('../x', b'no')\n    r.append('write-escaped')\n"
            "except ValueError:\n    r.append('write-refused')\n"
            "try:\n    haven.get('http://10.0.2.2/')\n    r.append('net-allowed')\n"
            "except OSError:\n    r.append('net-refused')\n"
            "haven.write('ok.txt', ' '.join(r).encode())\n"
            "print('sandbox:', ' '.join(r))\n")
    env = dict(os.environ, HAVENDOS_SIGN_KEY=seed, APPS_SERIAL=str(int(time.time())))
    # build_catalog reads ROOT/apps; point it at the copy
    code = ("import sys,runpy; sys.argv=['b','%s'];"
            "import importlib.util as u; s=u.spec_from_file_location('b','%s/tools/apps/build_catalog.py');"
            "m=u.module_from_spec(s); s.loader.exec_module(m); m.APPS='%s'; m.vernum=lambda v:(9,); m.main()") % (www, ROOT, apps)
    subprocess.check_call([sys.executable, "-c", code], env=env, stdout=subprocess.DEVNULL)


def serve(www):
    h = functools.partial(http.server.SimpleHTTPRequestHandler, directory=www)
    http.server.SimpleHTTPRequestHandler.log_message = lambda *a: None
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", PORT), h)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def main():
    if "--key-header" in sys.argv:
        sys.stdout.write(key_header())
        return
    import qemu as Q
    import px_mouse as PM
    from mouse_apps import boot_to_shell
    import windows_099 as W9
    os.makedirs(WORK, exist_ok=True)
    www = os.path.join(WORK, "www")
    build(www, TEST_SEED)
    srv = serve(www)
    shots = os.environ.get("SHOTS")

    def keep(q, name):
        if shots:
            PM.shot(q).save(os.path.join(shots, "applib-%s.png" % name))

    def term(q, cmd, wait=2.0):
        q.line(cmd); time.sleep(wait)
        return q.screen(COLS, ROWS)

    Q.kill_stale()
    W9.COLS, W9.ROWS = COLS, ROWS
    with Q.Qemu(iso=ISO, mem=512, extra=["-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
                                         "-nic", "user,model=e1000"]) as q:
        boot_to_shell(q)
        q.line("resolution %dx%d" % (COLS, ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(COLS, ROWS)
        q.line("ifconfig dhcp"); time.sleep(8)
        q.line("mkdir /APPS"); time.sleep(1)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % PORT); time.sleep(1)
        q.line("exit"); time.sleep(4.0)
        W9.sign_in(q); time.sleep(3.0)

        # 1. it opens and lists
        W9.open_app(q, "app library", settle=10.0)
        keep(q, "discover")
        time.sleep(4); keep(q, "discover-icons")
        # 2. the first card (Dice): details, install
        q.key("ret"); time.sleep(2.0); keep(q, "details")
        q.key("ret"); time.sleep(8.0); keep(q, "installed")
        # 3. open it
        q.key("ret"); time.sleep(6.0); keep(q, "dice")
        q.key("spc"); time.sleep(2.0); keep(q, "dice-rolled")

        W9.open_app(q, "terminal", settle=4.0)
        s = term(q, "cls", 1)
        s = term(q, "dmesg | grep applib", 3)
        check("the catalogue's signature is good", "signature good" in s, s)
        check("it was installed", "installed dice" in s, s)
        check("it ran", "run dice" in s, s)
        s = term(q, "cls", 1)
        s = term(q, "ls /APPS/dice", 2)
        check("its files and APP.INF are in APPS/dice", "main.py" in s and "APP.INF" in s and "icon.png" in s, s)
        s = term(q, "cat /APPS/dice/APP.INF", 2)
        check("APP.INF is the catalogue's", "name=Dice" in s and "version=1.0.0" in s, s)
        keep(q, "terminal")
        q.line("exit"); time.sleep(3)

        # 5. the sandbox app: back to the list, two cards right
        W9.open_app(q, "app library", settle=4.0)
        q.key("esc"); time.sleep(1.5)
        q.key("right"); time.sleep(0.5); q.key("right"); time.sleep(0.5)
        q.key("ret"); time.sleep(2.0)
        q.key("ret"); time.sleep(8.0)
        q.key("ret"); time.sleep(6.0); keep(q, "sandbox")
        # 4. a changed package: Hello's bytes are no longer what was signed
        hp = [f for f in os.listdir(www) if f.startswith("hello-")][0]
        b = bytearray(open(os.path.join(www, hp), "rb").read()); b[-10] ^= 1
        open(os.path.join(www, hp), "wb").write(b)
        W9.open_app(q, "app library", settle=4.0)
        q.key("esc"); time.sleep(1.5)
        q.key("left"); time.sleep(0.5)
        q.key("ret"); time.sleep(2.0)
        q.key("ret"); time.sleep(8.0); keep(q, "tampered")
        # 4. a catalogue signed by another key: F5 fetches it again
        build(www, "11" * 32)
        q.key("esc"); time.sleep(1.5)
        q.key("f5"); time.sleep(8.0); keep(q, "otherkey")

        W9.open_app(q, "terminal", settle=4.0)
        s = term(q, "cls", 1)
        s = term(q, "cat /APPS/sandbox/DATA/ok.txt", 2)
        check("the sandbox app could not write outside its folder", "write-refused" in s, s)
        check("nor use the network it did not ask for", "net-refused" in s, s)
        s = term(q, "cls", 1)
        s = term(q, "dmesg | grep applib", 3)
        check("a changed package is refused", "hello: package" in s and "SHA-512" in s, s)
        check("hello was not installed", "installed hello" not in s, s)
        check("a catalogue signed by another key is refused", "signature BAD" in s, s)
        keep(q, "terminal2")
        q.line("exit"); time.sleep(3)
        # two Python programs at once: Dice was open all along, behind
        W9.open_app(q, "dice", settle=4.0)
        q.key("spc"); time.sleep(2.5); keep(q, "dice-again")
        W9.open_app(q, "python", settle=4.0)
        q.type("print(6*7)", settle=0.12); time.sleep(0.5); q.key("ret"); time.sleep(1.5)
        keep(q, "python-beside")
        s = q.screen(COLS, ROWS)
        check("the Python prompt opens while an app runs", "42" in s and "already open" not in s, s)
        q.key("ctrl", "d"); time.sleep(2)
        # 6. Hello, from a good catalogue again: a text field, Save, its DATA
        build(www, TEST_SEED)
        W9.open_app(q, "app library", settle=4.0)
        q.key("esc"); time.sleep(1.0)                    # out of the details, if there
        W9.open_app(q, "app library", settle=4.0)        # (or open again, if Esc closed it)
        q.key("f5"); time.sleep(8.0)
        q.key("home"); time.sleep(0.5)
        q.key("right"); time.sleep(0.5)
        q.key("ret"); time.sleep(2.0)
        q.key("ret"); time.sleep(8.0)
        q.key("ret"); time.sleep(6.0); keep(q, "hello")
        q.type("Kyan", settle=0.15); time.sleep(0.5); q.key("ret"); time.sleep(2.0)
        keep(q, "hello-saved")
        W9.open_app(q, "terminal", settle=4.0)
        s = term(q, "cls", 1)
        s = term(q, "cat /APPS/hello/DATA/name.txt", 2)
        check("Hello saved the name in its own DATA folder", "Kyan" in s, s)
        srv.shutdown()

    print("%d/%d passed" % (sum(results), len(results)))
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
