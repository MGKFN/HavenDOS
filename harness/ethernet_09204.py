#!/usr/bin/env python3
"""ethernet_09204.py -- every wired card QEMU can imitate, one boot each.

    python3 harness/ethernet_09204.py 32 havendos.iso
    python3 harness/ethernet_09204.py 64 HavenDOS-<ver>-x64.iso
    python3 harness/ethernet_09204.py 32 havendos.iso vmxnet3 igb     (only these)
    python3 harness/ethernet_09204.py 32 havendos.iso cable           (the cable test)

For each card: the boot log names it and says the link is up, DHCP answers,
and a 2 MB download arrives complete, in one connection and without a storm
of repeats -- which is what a driver that damages or drops frames causes.
The cable test boots with two cards, the better one unplugged, and moves
the cable while the system runs.

Four machines run at a time (JOBS=n changes it).
"""
import http.server
import os
import re
import sys
import threading
import time
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
ARCH = sys.argv[1] if len(sys.argv) > 1 else "32"
ISO = sys.argv[2] if len(sys.argv) > 2 else "havendos.iso"
os.environ.setdefault("HAVENDOS_QEMU", "qemu-system-x86_64" if ARCH == "64" else "qemu-system-i386")
import qemu as Q                       # noqa: E402

JOBS = int(os.environ.get("JOBS", "4"))
SHOTS = os.environ.get("SHOTS", "/tmp/ethernet_%s" % ARCH)
BIG = os.urandom(2 * 1024 * 1024)


def dev(model, opts="", machine=None, usb=False):
    a = ["-netdev", "user,id=n0", "-device", "%s,netdev=n0%s" % (model, opts)]
    return a, machine


CARDS = {
    # name: (the word in the boot log, (QEMU's arguments, machine)). The link of
    # "usb" is in another line and that of "igb" comes a moment later.
    "e1000":          ("82540EM", dev("e1000")),
    "e1000-82544gc":  ("82544", dev("e1000-82544gc")),
    "e1000-82545em":  ("82545", dev("e1000-82545em")),
    "e1000e":         ("82574L", dev("e1000e", machine="q35")),
    "igb":            ("82576", dev("igb", machine="q35")),
    "rtl8139":        ("8139", dev("rtl8139")),
    "pcnet":          ("PCnet", dev("pcnet")),
    "vmxnet3":        ("VMXNET3", dev("vmxnet3")),
    "virtio":         ("VirtIO", dev("virtio-net-pci")),
    "virtio-modern":  ("VirtIO", dev("virtio-net-pci", ",disable-legacy=on")),
    "usb":            ("over USB", (["-device", "qemu-xhci,id=x"] + dev("usb-net", ",bus=x.0")[0], None)),
}


class Files(http.server.BaseHTTPRequestHandler):
    asked = {}

    def do_GET(self):
        t0 = time.time()
        self.send_response(200)
        self.send_header("Content-Length", str(len(BIG)))
        self.end_headers()
        try:
            self.wfile.write(BIG)
            self.wfile.flush()
            Files.asked.setdefault(self.path, []).append(time.time() - t0)
        except OSError:
            Files.asked.setdefault(self.path, []).append(None)

    def log_message(self, *a):
        pass


def boot(q):
    """Shell mode, second in GRUB's menu."""
    t0 = time.time()
    while time.time() - t0 < 400:
        if time.time() - t0 < 60:
            q.key("down"); time.sleep(0.3)
            q.key("up"); time.sleep(0.3)
            q.key("down"); time.sleep(0.3)
            q.key("ret")
        time.sleep(3)
        if "admin@havendos" in q.screen():
            time.sleep(1)
            return True
    return False


def ask(q, cmd, needle, timeout=30):
    q.line("cls"); time.sleep(0.5)
    q.line(cmd)
    t0 = time.time()
    s = ""
    while time.time() - t0 < timeout:
        time.sleep(1)
        s = q.screen()
        if re.search(needle, s.replace(cmd, "", 1)):
            return s, True
    return s, False


def serve():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Files)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv.server_address[1]


def one(name):
    # a process of its own: Qemu.screen() keeps one file for each process
    word, (args, machine) = CARDS[name]
    port = serve()
    out = []

    def check(ok, what):
        out.append((bool(ok), what))
        return ok

    sock = "/tmp/hd_eth_%s_%s.sock" % (ARCH, name)
    with Q.Qemu(iso=ISO, mem=512, sock=sock, extra=args, machine=machine) as q:
        if not check(boot(q), "the shell prompt came up"):
            q.shot(os.path.join(SHOTS, name + "_boot.ppm"))
            return name, out, q.screen()
        s, ok = ask(q, "dmesg | grep NIC", r"adapter\(s\)")
        said = "\n".join(s.splitlines()[1:])
        check(ok and word in said and (name in ("usb", "igb") or re.search(r"link\s+up", said)), "the boot log names it with its link up")
        s, ok = ask(q, "ifconfig", r"10\.0\.2\.15")
        check("DHCP" in s, "DHCP answered")
        t0 = time.time()
        path = "/%s_%s.bin" % (ARCH, name)
        s, ok = ask(q, "wget http://10.0.2.2:%d%s /TMP/B.BIN" % (port, path), r"@havendos\S*[^\n]*\n(?:.*\n)*.*@havendos", 60)
        took = time.time() - t0
        got = Files.asked.get(path, [])
        check(ok and got and got[-1] is not None and len(got) == 1, "2 MB came in whole (%.0f s, %d connection(s))" % (took, len(got)))
        said += "\n" + s
        q.shot(os.path.join(SHOTS, name + ".ppm"))
    return name, out, said


def cable(name):
    """Two cards. The Intel one is preferred but has no cable at first."""
    out = []

    def check(ok, what):
        out.append((bool(ok), what))
        return ok

    port = serve()
    args = ["-netdev", "user,id=n0", "-device", "e1000,netdev=n0,id=intel",
            "-netdev", "user,id=n1", "-device", "virtio-net-pci,netdev=n1,id=virt"]
    with Q.Qemu(iso=ISO, mem=512, sock="/tmp/hd_eth_%s_cable.sock" % ARCH, extra=args) as q:
        q.hmp("set_link intel off")
        if not check(boot(q), "the shell prompt came up"):
            return name, out, q.screen()
        s, ok = ask(q, "dmesg | grep NIC", r"adapter\(s\)")
        said = s
        check(re.search(r"82540EM.*link\s+down", s, re.S) and "VirtIO Ethernet, 2 adapter(s)" in s, "the card with the cable is the one in use")
        s, ok = ask(q, "wget http://10.0.2.2:%d/1.bin /TMP/B.BIN" % port, r"Saved 2", 60)
        check(ok, "and a download works over it")
        q.hmp("set_link intel on")
        time.sleep(3)
        s, _ = ask(q, "dmesg | grep net:", r"carrier\s+up")
        check("now using" not in s, "a cable in the better card does not break what works")
        q.hmp("set_link virt off")
        time.sleep(12)
        s, ok = ask(q, "dmesg | grep net:", r"now\s+using\s+Intel")
        said += "\n" + s
        check(ok, "the cable moved: the network moves with it")
        s, ok = ask(q, "ifconfig", r"10\.0\.2\.15")
        check("DHCP" in s, "DHCP answered on the other card")
        s, ok = ask(q, "wget http://10.0.2.2:%d/2.bin /TMP/B.BIN" % port, r"Saved 2", 60)
        said += "\n" + s
        check(ok, "and a download works over that one")
    return name, out, said


def run(name):
    return cable(name) if name == "cable" else one(name)


def main():
    os.makedirs(SHOTS, exist_ok=True)
    want = [a for a in sys.argv[3:]] or list(CARDS) + ["cable"]
    bad = 0
    print("Ethernet cards, %s-bit (%s)" % (ARCH, os.path.basename(ISO)), flush=True)
    with ProcessPoolExecutor(JOBS) as ex:
        for name, out, said in ex.map(run, want):
            for ok, what in out:
                print("  %s  %-14s %s" % ("ok  " if ok else "FAIL", name, what), flush=True)
                bad += not ok
            if not all(ok for ok, _ in out) or os.environ.get("V"):
                print("\n".join("        " + x for x in said.splitlines() if x.strip()), flush=True)
    print("\n%s" % ("all passed" if not bad else "%d FAILED" % bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
