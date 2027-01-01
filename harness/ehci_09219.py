#!/usr/bin/env python3
"""ehci_09219.py -- v0.9.21.9: a mouse, a keyboard and a stick on the USB
controllers older than xHCI, in emulated PCs that have no PS/2 at all.

  python3 harness/ehci_09219.py [case ...]     two at a time, about a minute each

  ISO=x.iso ELF=its-kernel.elf ... the same from an ISO, with GRUB and the desktop;
                                   HAVENDOS_QEMU=qemu-system-x86_64 for 64-bit

The kernel is started directly (no GRUB) unless there is an ISO, and what it says and what the
mouse does are read from its memory. What QEMU can NOT show: its USB hub is
a full speed one, so a mouse behind a high speed hub -- split transactions,
every Intel board from 2009 on -- is tests/test_ehci.c's alone.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                             # noqa: E402

ELF = os.environ.get("ELF", os.path.join(ROOT, "havendos.elf"))
SYMS = {}
for _a, _s, _n in re.findall(r"^([0-9a-f]+) ([0-9a-f]+) . (\w+)$", subprocess.check_output(["nm", "-S", ELF], text=True), re.M):
    if int(_s, 16) > SYMS.get(_n, (0, 0))[1]:                # several files have a g_lines: the log is the big one
        SYMS[_n] = (int(_a, 16), int(_s, 16))

ICH9 = ["-device", "ich9-usb-ehci1,id=e,addr=1d.7,multifunction=on",
        "-device", "ich9-usb-uhci1,masterbus=e.0,firstport=0,addr=1d.0,multifunction=on",
        "-device", "ich9-usb-uhci2,masterbus=e.0,firstport=2,addr=1d.1",
        "-device", "ich9-usb-uhci3,masterbus=e.0,firstport=4,addr=1d.2"]
MBOUND = r"USB mouse [0-9A-F]{4}:"             # not "a USB mouse still works", which the PS/2 driver says
MOUSE, KBD = "usb-mouse,id=m,bus=%s,usb_version=%d", "usb-kbd,id=k,bus=%s,usb_version=%d"

# name: devices, controller that must have the mouse, (bus, usb_version) of a late mouse
CASES = {
    "ich9":     (ICH9 + ["-device", MOUSE % ("e.0", 1), "-device", KBD % ("e.0", 1)], "UHCI", None),
    "ich9-late": (ICH9 + ["-device", KBD % ("e.0", 1)], "UHCI", ("e.0", 1)),
    "ehci-hs":  (["-device", "usb-ehci,id=e", "-device", MOUSE % ("e.0", 2), "-device", KBD % ("e.0", 2)], "EHCI", None),
    "ehci-late": (["-device", "usb-ehci,id=e", "-device", KBD % ("e.0", 2)], "EHCI", ("e.0", 2)),
    "ohci":     (["-device", "pci-ohci,id=o", "-device", MOUSE % ("o.0", 1), "-device", KBD % ("o.0", 1)], "OHCI", None),
    "ohci-hub-late": (["-device", "pci-ohci,id=o", "-device", "usb-hub,bus=o.0,port=1", "-device", KBD % ("o.0", 1) + ",port=1.1"],
                      "OHCI", ("o.0", 1, "1.3")),
    "uhci":     (["-device", "piix3-usb-uhci,id=u", "-device", MOUSE % ("u.0", 1), "-device", KBD % ("u.0", 1)], "UHCI", None),
    "xhci":     (["-device", "qemu-xhci,id=x", "-device", MOUSE % ("x.0", 2), "-device", KBD % ("x.0", 2)], "xHCI", None),
    "xhci+ehci": (["-device", "qemu-xhci,id=x", "-device", "usb-ehci,id=e", "-device", KBD % ("x.0", 2), "-device", MOUSE % ("e.0", 2)],
                  "EHCI", None),
    "stick":    (["-device", "usb-ehci,id=e", "-device", MOUSE % ("e.0", 2), "-drive", "if=none,id=st,format=raw,file=%STICK%",
                  "-device", "usb-storage,drive=st,bus=e.0"], "EHCI", None),
}


class PC:
    def __init__(self, name, extra, opts=""):
        self.tmp = tempfile.mkdtemp(prefix="hd_ehci_")
        if any("%STICK%" in e for e in extra):
            st = os.path.join(self.tmp, "stick.img")
            with open(st, "wb") as f:
                f.truncate(64 << 20)
            subprocess.check_call(["mkfs.fat", "-F", "32", "-n", "EHCISTICK", st], stdout=subprocess.DEVNULL)
            extra = [e.replace("%STICK%", st) for e in extra]
        iso = os.environ.get("ISO")
        kern = [] if iso else ["-kernel", ELF, "-append", "havendos.elf mode=shell gfx=text live " + opts]
        self.q = Q.Qemu(iso, mem=512, usb=False, sock=os.path.join(self.tmp, "q"), machine="pc,i8042=off", extra=kern + extra)
        self.q.start()

    def mem(self, sym, size=0):
        f = os.path.join(self.tmp, "m")
        a, s = SYMS[sym]
        self.q.cmd_qmp("pmemsave", val=a, size=size or s, filename=f)
        return open(f, "rb").read()

    def num(self, sym):
        return struct.unpack("<i", self.mem(sym, 4))[0]

    def log(self):
        return [t.decode("latin1") for t in re.findall(rb"[\x20-\x7e]{6,}", self.mem("g_lines"))]

    def wait(self, pat, secs):
        t0 = time.time()
        while time.time() - t0 < secs:
            for l in self.log():
                if re.search(pat, l):
                    return l
            time.sleep(0.5)
        return None

    def at(self):
        return self.num("mouse_x"), self.num("mouse_y")

    def rel(self, dx, dy):
        self.q.cmd_qmp("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": dx}},
                                                   {"type": "rel", "data": {"axis": "y", "value": dy}}])


def run(name):
    extra, hc, late = CASES[name]
    bad, out = [], []

    def ck(what, ok, got=""):
        out.append("  %s %s%s" % ("ok  " if ok else "FAIL", what, "" if ok else "   " + str(got)))
        if not ok:
            bad.append(what)
    pc = PC(name, extra)
    try:
        ck("a USB keyboard or mouse is bound", pc.wait(r"USB (keyboard|mouse) [0-9A-F]{4}:", 100 if os.environ.get("ISO") else 45))
        time.sleep(float(os.environ.get("SETTLE", "12")))
        if late:
            args = dict(driver="usb-mouse", id="m", bus=late[0], usb_version=late[1])
            if len(late) > 2:
                args["port"] = late[2]
            ck("no mouse at first", not [l for l in pc.log() if re.search(MBOUND, l)])
            r = pc.q.cmd_qmp("device_add", **args)
            ck("plugged in", "error" not in r, r)
            ck("and noticed", pc.wait(MBOUND, 14))
        for turn in range(2 if late else 1):
            if turn:
                pc.q.cmd_qmp("device_del", id="m"); time.sleep(3)
                pc.q.cmd_qmp("device_add", **args); time.sleep(5)
            a = pc.at()
            for _ in range(10):
                pc.rel(3, 0); time.sleep(0.05)
            t0 = time.time()
            while pc.at() == a and time.time() - t0 < 3:
                time.sleep(0.1)
            time.sleep(0.5)
            b = pc.at()
            for _ in range(10):
                pc.rel(0, -3); time.sleep(0.05)
            time.sleep(0.5)
            c = pc.at()
            when = " again after unplugging" if turn else ""
            ck("the mouse moves right" + when, b[0] > a[0] and b[1] == a[1], (a, b))
            ck("and up" + when, c[1] < b[1] and c[0] == b[0], (b, c))
        time.sleep(1.5)
        ck("and then it lies still", pc.at() == c, (c, pc.at()))
        if "usb-kbd" in " ".join(extra):
            k0 = pc.mem("kbd_buf"), pc.num("kbd_head")
            for ch in "xyz":
                pc.q.key(ch); time.sleep(0.15)
            time.sleep(0.6)
            k1 = pc.mem("kbd_buf"), pc.num("kbd_head")
            ck("three keys arrive", (k1[1] - k0[1]) % len(k0[0]) == 3 and b"xyz" in k1[0] + k1[0], (k0[1], k1[1], k1[0][:40]))
        log = pc.log()
        ck("on the %s" % hc, [l for l in log if re.match(r"USB %s .*class 03" % hc, l)])
        if "stick" in name:
            ck("the stick is a disk", [l for l in log if re.search(r"(?i)usb.*(disk|storage|MB|sectors)", l)])
        if bad or os.environ.get("LOG"):
            out += ["    | " + l for l in log if re.search(r"(?i)usb|hci|hid|mouse|kbd|keyb", l)]
        if os.environ.get("SHOTS"):
            pc.q.cmd_qmp("screendump", filename=os.path.join(os.environ["SHOTS"], name + ".ppm")); time.sleep(0.3)
    except Exception as e:                                                  # noqa: BLE001
        ck("the test itself ran", False, repr(e))
    finally:
        pc.q.stop()
    return name, bad, out


def main():
    from concurrent.futures import ThreadPoolExecutor
    names = sys.argv[1:] or list(CASES)
    failed = 0
    with ThreadPoolExecutor(2) as ex:
        for name, bad, out in ex.map(run, names):
            print("%s: %s" % (name, "FAILED" if bad else "ok"))
            print("\n".join(out), flush=True)
            failed += bool(bad)
    print("\n%d of %d PCs ok" % (len(names) - failed, len(names)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
