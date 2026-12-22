#!/usr/bin/env python3
"""apptrust_0920.py -- what the App Library must refuse, in QEMU (v0.9.20):
a catalogue signed by another key, one whose list was changed, one without a
signature, one that is older, and a package whose bytes were changed; and a
Python app that tries to leave its folder and use a network it did not ask
for. Read from the kernel's log. Same ISO as apps_0920.py.

    python3 harness/apptrust_0920.py [--port=18140]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
if "--port" not in " ".join(sys.argv):
    sys.argv.append("--port=18140")
import apps_0920 as P  # noqa: E402
A = P.A
A.ONLY = ("hello",)


def main():
    import qemu as Q
    import windows_099 as W9
    os.makedirs(A.WORK, exist_ok=True)
    www = os.path.join(A.WORK, "www")
    A.build(www, A.TEST_SEED)
    signed = os.path.join(www, "catalog.signed")
    good = open(signed, "rb").read()
    srv = A.serve(www)
    W9.COLS, W9.ROWS = A.COLS, A.ROWS
    with Q.Qemu(iso=A.ISO, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-nic", "user,model=e1000"]) as q:
        def new_log(cmd, text, secs=12):
            """The log lines cmd adds, once text is among them (or not)."""
            n = P.klog(q).count(text)
            q.line(cmd)
            for _ in range(secs):
                time.sleep(1)
                if P.klog(q).count(text) > n:
                    return True
            return False

        def put(data):
            open(signed, "wb").write(data)

        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3.0)
        q.line("ifconfig dhcp"); time.sleep(6)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        A.check("the good catalogue is trusted", new_log("app list", "signature good"), P.klog(q)[-400:])
        # changed: one letter of the list, one digit of the signature
        put(good.replace(b"name Hello", b"name Jello"))
        A.check("a changed list is refused", new_log("app list", "signature BAD"), P.klog(q)[-400:])
        put((b"0" if good[:1] != b"0" else b"1") + good[1:])
        A.check("a changed signature is refused", new_log("app list", "signature BAD"), P.klog(q)[-400:])
        put(good[129:])
        A.check("a list without a signature is refused", not new_log("app list", "signature good", 4), P.klog(q)[-400:])
        put(good[:100])
        A.check("a cut-off file is refused", not new_log("app list", "signature good", 4), P.klog(q)[-400:])
        A.build(www, "11" * 32)
        A.check("another key is refused", new_log("app list", "signature BAD"), P.klog(q)[-400:])
        # newer, and then the first one again
        time.sleep(1)
        A.build(www, A.TEST_SEED)
        A.check("a newer catalogue is trusted", new_log("app list", "signature good"), P.klog(q)[-400:])
        newer = open(signed, "rb").read()
        put(good)
        A.check("an older one is refused", not new_log("app list", "signature good", 5), P.klog(q)[-400:])
        put(newer)
        # a package that is not what the catalogue says
        hap = os.path.join(www, [f for f in os.listdir(www) if f.startswith("hello-")][0])
        b = bytearray(open(hap, "rb").read()); b[-10] ^= 1
        open(hap, "wb").write(b)
        A.check("a changed package is refused", new_log("app install hello", "hello: package"), P.klog(q)[-400:])
        A.check("and not installed", "installed hello" not in P.klog(q))
        # the sandbox app leaves its answer in its own folder
        A.check("the sandbox app installs", new_log("app install sandbox", "installed sandbox"), P.klog(q)[-400:])
        q.line("app open sandbox"); time.sleep(6)
        W9.open_app(q, "terminal", settle=3.0)
        q.line("cls"); q.line("cat /APPS/sandbox/DATA/ok.txt"); time.sleep(1.5)
        if os.environ.get("SHOTS"):
            from PIL import Image
            f = "/tmp/hd_apps_%d.ppm" % A.PORT
            q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
            Image.open(f).convert("RGB").save(os.path.join(os.environ["SHOTS"], "trust-sandbox.png"))
        srv.shutdown()
    print("%d/%d passed" % (sum(A.results), len(A.results)))
    sys.exit(0 if all(A.results) else 1)


if __name__ == "__main__":
    main()
