#!/usr/bin/env python3
"""background_09202.py -- v0.9.20.2: something else can be done while an
app downloads.

A catalogue server on the host sends DOOM slowly (--secs, default 45), so
the download is still going while this uses the rest of HavenDOS: it opens
apps, types in a Terminal, loads another file, asks for a second app, and
closes the App Library. Then both apps must be installed, with the right
bytes: the package is only unpacked after its SHA-512 is checked, so a
download that was mixed up with another one would be refused.

  python3 harness/background_09202.py [havendos.iso] [--port=N] [--secs=45]

Needs an ISO that trusts the test key (applib_0919.py says how). 64-bit:
HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir> keeps pictures.
"""
import functools
import http.server
import os
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
if "--port" not in " ".join(sys.argv):
    sys.argv.append("--port=18160")
import apps_0920 as P  # noqa: E402
import qemu as Q  # noqa: E402
import windows_099 as W9  # noqa: E402

A = P.A
A.ONLY = ("doom", "dice", "hello")
W9.COLS, W9.ROWS = A.COLS, A.ROWS
SECS = float(P.opt("secs", "45"))
sent = {}                    # file -> (bytes sent so far, all of it)


class Slow(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def copyfile(self, src, out):
        name = os.path.basename(self.path)
        data = src.read()
        slow = name.startswith("doom-") and name.endswith(".hap")
        step = max(1, int(len(data) / (SECS * 20))) if slow else 65536
        for i in range(0, len(data), step):
            out.write(data[i:i + step])
            sent[name] = (min(len(data), i + step), len(data))
            if slow:
                time.sleep(0.05)


def going():
    """1 while DOOM is being sent"""
    v = [b for n, b in sent.items() if n.startswith("doom-") and n.endswith(".hap")]
    return bool(v) and v[0][0] < v[0][1]


def main():
    os.makedirs(A.WORK, exist_ok=True)
    www = os.path.join(A.WORK, "www")
    A.build(www, A.TEST_SEED, extra_app=False)
    open(os.path.join(www, "page.txt"), "w").write("a page during a download\n")
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", A.PORT), functools.partial(Slow, directory=www))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    with Q.Qemu(iso=A.ISO, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=["-nic", "user,model=e1000"]) as q:
        def keep(name):
            if os.environ.get("SHOTS"):
                from PIL import Image
                f = "/tmp/hd_apps_%d.ppm" % A.PORT
                q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
                Image.open(f).convert("RGB").save(os.path.join(os.environ["SHOTS"], "bg-%s.png" % name))

        def until(text, secs):
            t = time.time()
            while time.time() - t < secs:
                if text in P.klog(q):
                    return True
                time.sleep(0.5)
            return False
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3.0)
        q.line("ifconfig dhcp"); time.sleep(4)
        q.line("mkdir /APPS"); time.sleep(0.6)
        q.line("echo http://10.0.2.2:%d/ > /APPS/SOURCE" % A.PORT); time.sleep(0.6)
        # from the App Library's window: DOOM is found by its name
        W9.open_app(q, "applib", settle=4.0)
        keep("library")
        A.check("the App Library opens and reads the catalogue", until("signature good", 10), P.klog(q)[-400:])
        for k in P.opt("keys", "right+ret").split("+"):      # the second card: Dice, DOOM, Hello
            q.key(k); time.sleep(0.8)
        keep("details")
        q.key("ret")
        t = time.time()
        while not going() and time.time() - t < 10:
            time.sleep(0.2)
        A.check("the download starts", going(), sent)
        time.sleep(1.5); keep("downloading")
        # a second app, while the first one comes
        W9.open_app(q, "terminal", settle=2.0)
        n = P.klog(q).count("signature")
        t = time.time()
        q.line("wget http://10.0.2.2:%d/page.txt /PAGE.TXT" % A.PORT); time.sleep(2.5)
        q.line("cat /PAGE.TXT"); time.sleep(0.8)
        keep("terminal")
        A.check("a Terminal works and loads a file meanwhile", "page.txt" in sent and going(), sent)
        W9.open_app(q, "calculator", settle=2.0)
        q.type("6*7", settle=0.1); q.key("ret"); time.sleep(0.6)
        keep("calculator")
        A.check("and it is still downloading", going(), sent)
        q.key("alt", "f4"); time.sleep(1.0)
        W9.open_app(q, "terminal", settle=1.5)
        q.line("app install dice"); time.sleep(1.5)
        W9.open_app(q, "applib", settle=2.0)
        keep("two")
        A.check("two are asked for, DOOM still downloading", going() and "installed" not in P.klog(q), sent)
        q.key("esc"); time.sleep(0.6); keep("list"); q.key("esc"); time.sleep(1.0)
        keep("closed")
        A.check("doom is installed, with the window closed", until("installed doom", SECS + 40), P.klog(q)[-600:])
        A.check("and then dice", until("installed dice", 20), P.klog(q)[-600:])
        time.sleep(1.5); keep("done")
        log = P.klog(q)
        A.check("nothing crashed", "faulted" not in log and "guard" not in log and "stopped: it" not in log, log[-900:])
        q.line("app open doom"); time.sleep(5); keep("doom")
        A.check("DOOM runs", "run doom" in P.klog(q), P.klog(q)[-400:])
        srv.shutdown()
    print("%d/%d passed" % (sum(A.results), len(A.results)))
    sys.exit(0 if all(A.results) else 1)


if __name__ == "__main__":
    main()
