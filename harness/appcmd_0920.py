#!/usr/bin/env python3
"""appcmd_0920.py -- the `app` command in QEMU (v0.9.20): search, install,
update to a newer version, remove, and `app add` of a package made with the
SDK that nobody signed. Same ISO as apps_0920.py (built with the harness's
own key).

    python3 harness/appcmd_0920.py [--port=18120]
"""
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
if "--port" not in " ".join(sys.argv):
    sys.argv.append("--port=18120")
import apps_0920 as P  # noqa: E402
A = P.A
A.ONLY = ("hello", "dice", "mtwifi")


def main():
    import qemu as Q
    import windows_099 as W9
    os.makedirs(A.WORK, exist_ok=True)
    www = os.path.join(A.WORK, "www")
    A.build(www, A.TEST_SEED, extra_app=False)
    # a package of our own: the SDK's template, as somebody would make it
    mine = os.path.join(A.WORK, "mine")
    shutil.rmtree(mine, ignore_errors=True)
    subprocess.check_call([sys.executable, os.path.join(ROOT, "sdk", "hvbuild.py"), "new", mine], stdout=subprocess.DEVNULL)
    j = json.load(open(os.path.join(mine, "app.json")))
    j["min_havendos"] = "0.9.18"
    json.dump(j, open(os.path.join(mine, "app.json"), "w"))
    subprocess.check_call([sys.executable, os.path.join(ROOT, "sdk", "hvbuild.py"), mine], stdout=subprocess.DEVNULL)
    hap = open(os.path.join(mine, "build", "mine.hap"), "rb").read()
    open(os.path.join(www, "mine.hap"), "wb").write(hap)
    srv = A.serve(www)
    shots = os.environ.get("SHOTS")
    W9.COLS, W9.ROWS = A.COLS, A.ROWS
    with Q.Qemu(iso=A.ISO, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
                                                                               "-nic", "user,model=e1000"]) as q:
        def keep(name):
            if shots:
                from PIL import Image
                f = "/tmp/hd_apps_%d.ppm" % A.PORT
                q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
                Image.open(f).convert("RGB").save(os.path.join(shots, "cmd-%s.png" % name))

        def until(text, secs=12):
            for _ in range(secs):
                time.sleep(1)
                if text in P.klog(q):
                    return True
            return False
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3.0)
        q.line("resolution %dx%d" % (A.COLS, A.ROWS)); time.sleep(1.5)
        q.key("ret"); time.sleep(0.5)
        q.set_grid(A.COLS, A.ROWS)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        q.line("cls"); q.line("app search dic"); time.sleep(3)
        q.line("app install hello")
        A.check("install", until("installed hello 1.0"), P.klog(q)[-400:])
        # the same app, one version on, in a newer catalogue
        p = os.path.join(ROOT, "apps", "hello", "app.json")
        old = open(p).read()
        # and Wi-Fi firmware the driver has no built-in hash for: a newer one
        fw = os.path.join(ROOT, "apps", "mtwifi", "mt7902pa.bin")
        oldfw = open(fw, "rb").read()
        try:
            open(fw, "wb").write(oldfw + b"new")
            n = json.loads(old); n["version"] = "7.7.7"
            open(p, "w").write(json.dumps(n)); time.sleep(1)
            A.build(www, A.TEST_SEED, extra_app=False)
        finally:
            open(p, "w").write(old)
            open(fw, "wb").write(oldfw)
        open(os.path.join(www, "mine.hap"), "wb").write(hap)
        q.line("app list"); time.sleep(3)
        q.line("app update")
        A.check("update", until("installed hello 7.7.7"), P.klog(q)[-400:])
        q.line("app"); time.sleep(1)
        q.line("app remove hello")
        A.check("remove", until("removed hello"), P.klog(q)[-400:])
        q.line("app remove hello"); time.sleep(0.6)
        keep("list")
        q.line("cls"); q.line("app install mtwifi")
        A.check("firmware", until("installed mtwifi", 25), P.klog(q)[-400:])
        q.line("wifi firmware"); time.sleep(3)         # the driver: "already here, checked"
        keep("fw")
        q.line("app remove mtwifi"); time.sleep(1.5)
        keep("fw2")
        q.line("cls"); q.line("wget http://10.0.2.2:%d/mine.hap /MINE.HAP" % A.PORT); time.sleep(4)
        q.line("app add /MINE.HAP"); time.sleep(2.5)
        q.key("n"); time.sleep(1)
        A.check("add asks first", "installed mine" not in P.klog(q))
        q.line("app add /MINE.HAP"); time.sleep(1.5)
        q.key("y")
        A.check("add", until("installed mine"), P.klog(q)[-400:])
        keep("add")
        q.line("paint"); time.sleep(0.6)               # a word that is an app: where to get it
        q.line("nosuchthing"); time.sleep(0.6)
        keep("words")
        q.line("mine"); time.sleep(4)                  # and one that is installed: it opens
        keep("mine")
        log = P.klog(q)
        A.check("it runs", "run mine" in log and "app mine: app32.hx loaded" in log.replace("app64", "app32") and "faulted" not in log, log[-600:])
        srv.shutdown()
    print("%d/%d passed" % (sum(A.results), len(A.results)))
    sys.exit(0 if all(A.results) else 1)


if __name__ == "__main__":
    main()
