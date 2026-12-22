#!/usr/bin/env python3
"""arch_switch_0920.py -- a 32-bit install moves to the 64-bit kernel and
keeps its apps.

    python3 harness/arch_switch_0920.py <disk.img> <HavenDOS-<ver>.iso> [shots/]

<disk.img> is an installed 32-bit HavenDOS that has been through first-run
setup with an account `tester` and no password (the pixel installer and
setup take a person's clicks, so this harness starts after them). The ISO
is the one with both kernels (`make -f Makefile.x64 dual`).

What it does, on qemu-system-x86_64 (a processor with long mode):
  1. puts the App Library's example app into APPS/hello on the disk, with
     a file in its DATA folder, as an App Library install leaves it;
  2. boots the disk with the ISO in the CD drive, signs in, and runs
     `update arch 64` and `update` in the Terminal: the disc's 64-bit
     kernel is offered as a switch and installed;
  3. checks the disk: /boot/havendos.elf is now an ELF64, /boot/arch.inf
     says 64, /boot/havendos.bak is the old 32-bit one, and APPS/hello is
     byte for byte what it was;
  4. boots again and opens Hello from Start, and saves screenshots of the
     app and of `ver` for a person to look at.

Checks 3 are automatic; 4 is for the eye (App Library windows draw in
pixels, which fbtext cannot read). A local build is not signed, so the
update asks once more ("Install it anyway"); the harness answers yes.
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
os.environ.setdefault("HAVENDOS_QEMU", "qemu-system-x86_64")
import qemu as Q                       # noqa: E402

if len(sys.argv) < 3:
    sys.exit(__doc__)
SRC, ISO = sys.argv[1], sys.argv[2]
OUT = sys.argv[3] if len(sys.argv) > 3 else "/tmp/arch_switch"
os.makedirs(OUT, exist_ok=True)
DISK = os.path.join(OUT, "disk.img")
subprocess.run(["cp", SRC, DISK], check=True)
ENV = dict(os.environ, MTOOLS_SKIP_CHECK="1")


def part_offset(img):
    with open(img, "rb") as f:
        mbr = f.read(512)
    for i in range(4):
        e = mbr[446 + 16 * i:462 + 16 * i]
        if e[4] in (0x06, 0x0B, 0x0C, 0x0E):
            return int.from_bytes(e[8:12], "little") * 512
    sys.exit("arch_switch: no FAT partition on " + img)


OFF = part_offset(DISK)


def m(*args, capture=False):
    a = list(args)
    a.insert(1, "-i"); a.insert(2, "%s@@%d" % (DISK, OFF))
    r = subprocess.run(a, env=ENV, capture_output=True)
    if r.returncode and not capture:
        sys.exit("arch_switch: %s failed: %s" % (" ".join(args), r.stderr.decode()))
    return r


def get(path):
    dst = os.path.join(OUT, "got.bin")
    if m("mcopy", "-o", "::" + path, dst, capture=True).returncode:
        return None
    with open(dst, "rb") as f:
        return f.read()


# ── 1. an installed app ──
app = os.path.join(ROOT, "apps", "hello")
inf = os.path.join(OUT, "APP.INF")
with open(inf, "w") as f:
    f.write("name=Hello\nversion=1.0.0\nauthor=Tech Haven Studios\n"
            "category=Apps\nmain=main.py\nmin=0.9.19.1\nnet=0\n")
name = os.path.join(OUT, "name.txt")
with open(name, "w") as f:
    f.write("Kyan")
m("mmd", "::APPS", capture=True)
m("mmd", "::APPS/hello")
m("mmd", "::APPS/hello/DATA")
m("mcopy", inf, "::APPS/hello/APP.INF")
m("mcopy", os.path.join(app, "main.py"), "::APPS/hello/main.py")
m("mcopy", os.path.join(app, "icon.png"), "::APPS/hello/icon.png")
m("mcopy", name, "::APPS/hello/DATA/name.txt")
before = {p: get(p) for p in ("APPS/hello/APP.INF", "APPS/hello/main.py",
                              "APPS/hello/icon.png", "APPS/hello/DATA/name.txt")}
k32 = get("boot/havendos.elf")
if not k32 or k32[4] != 1:
    sys.exit("arch_switch: the disk's kernel is not a 32-bit ELF to start from")

shots = []


def shot(q, tag):
    p = os.path.join(OUT, tag + ".ppm")
    q.shot(p)
    shots.append(p)


def terminal(q):
    q.key("meta_l"); time.sleep(3)
    q.type("terminal"); time.sleep(2)
    q.key("ret"); time.sleep(6)


Q.kill_stale()
# ── 2. the switch ──
with Q.Qemu(iso=ISO, disk=DISK, mem=1024, boot="c", extra=["-no-reboot"]) as q:
    time.sleep(70); q.key("ret"); time.sleep(8)          # sign in
    terminal(q)
    q.type("update arch 64\n"); time.sleep(3)
    q.type("update\n"); time.sleep(25)
    q.type("y\n"); time.sleep(40)                         # Switch kernels
    q.type("y\n"); time.sleep(40)                         # not signed: anyway
    shot(q, "1-update")

# ── 3. the disk ──
fails = 0


def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


k = get("boot/havendos.elf")
check(bool(k) and k[:4] == b"\x7fELF" and k[4] == 2, "/boot/havendos.elf is an ELF64")
bak = get("boot/havendos.bak")
check(bak == k32, "/boot/havendos.bak is the old 32-bit kernel")
a = get("boot/arch.inf") or b""
check(b"64" in a, "/boot/arch.inf asks for 64-bit")
for p, d in before.items():
    check(get(p) == d, p + " kept")

# ── 4. the 64-bit system opens the app ──
with Q.Qemu(iso=ISO, disk=DISK, mem=2048, boot="c") as q:
    time.sleep(80); q.key("ret"); time.sleep(8)
    q.key("meta_l"); time.sleep(3); q.type("hello"); time.sleep(2)
    q.key("ret"); time.sleep(10)
    shot(q, "2-hello-on-64-bit")
    q.key("alt", "f4"); time.sleep(3)
    terminal(q)
    q.type("ver\n"); time.sleep(2)
    q.type("dir /APPS/hello\n"); time.sleep(2)
    shot(q, "3-ver")

print("screenshots:", " ".join(shots))
print("arch_switch: %s" % ("all checks passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
