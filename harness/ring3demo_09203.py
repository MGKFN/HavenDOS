#!/usr/bin/env python3
"""ring3demo_09203.py -- the Ring 3 Demo app, on a booted HavenDOS.

    python3 harness/ring3demo_09203.py <iso> [bits]      32 (default) or 64

Opens the app from Start in a live session, runs each of its four programs,
and reads the results from the guest's memory: without ring 3 the kernel's
eight bytes change, in ring 3 they do not and the CPU stops the program.
Then the desktop has to answer still. SHOTS=<dir> keeps pictures.

<iso> has to start the desktop by itself, with `demo` on its command line.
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
import qemu as Q                       # noqa: E402
from PIL import Image                  # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else sys.exit(__doc__)
BITS = sys.argv[2] if len(sys.argv) > 2 else "32"
ELF = os.path.join(ROOT, "havendos.elf" if BITS == "32" else "build64/havendos64.elf")
SYMS = {n: int(a, 16) for a, n in re.findall(r"^([0-9a-f]+) . (\w+)$", subprocess.check_output(["nm", ELF], text=True), re.M)}
fails = 0


def check(name, ok, got=""):
    global fails
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   " + repr(got)), flush=True)
    fails += not ok


def side(q, name):
    """done, bad, the kernel's bytes, the headline (side_t in shell/ring3demo.c)"""
    f = "/tmp/hd_r3demo_%s.bin" % BITS
    q.cmd_qmp("pmemsave", val=SYMS[name], size=81, filename=f)
    time.sleep(0.2)
    d = open(f, "rb").read()
    done, bad = struct.unpack("<ii", d[:8])
    return done, bad, d[8:17].split(b"\0")[0].decode("latin1"), d[17:81].split(b"\0")[0].decode("latin1")


def shot(q, name):
    if os.environ.get("SHOTS"):
        f = "/tmp/hd_r3demo_%s.ppm" % BITS
        q.shot(f); time.sleep(0.5)
        Image.open(f).convert("RGB").save(os.path.join(os.environ["SHOTS"], "ring3-%s-%s.png" % (BITS, name)))


def run(q):
    q.key("ret"); time.sleep(3)
    for _ in range(20):
        a, b = side(q, "g_r3demo_a"), side(q, "g_r3demo_b")
        if a[0] and b[0]:
            break
        time.sleep(0.5)
    time.sleep(1)
    return a, b


print("Ring 3 Demo on the %s-bit kernel" % BITS)
with Q.Qemu(iso=ISO, mem=1024, sock="/tmp/hd_r3demo_%s.sock" % BITS,
            binary="qemu-system-x86_64" if BITS == "64" else "qemu-system-i386") as q:
    time.sleep(float(os.environ.get("BOOT_WAIT", "30")))
    q.key("meta_l"); time.sleep(2); q.type("ring"); time.sleep(2); shot(q, "start")
    q.key("ret"); time.sleep(5); shot(q, "open")

    a, b = run(q); shot(q, "memory")
    check("without ring 3 the kernel's memory changes", a[:3] == (1, 1, "HACKED!!"), a)
    check("in ring 3 it does not, and the CPU says why", b[:3] == (1, 0, "HAVENDOS") and "exception 14" in b[3], b)
    q.key("right"); time.sleep(1)
    a, b = run(q); shot(q, "pin")
    check("without ring 3 the PIN is read", a[1] == 1 and re.fullmatch(r"PIN:\d{4}", a[2]) and a[3].endswith(a[2][4:]), a)
    check("in ring 3 it is not", b[1] == 0 and "exception 14" in b[3], b)
    q.key("right"); time.sleep(1)
    a, b = run(q); shot(q, "clock")
    check("without ring 3 the interrupts go off", a[1] == 1 and "clock stopped" in a[3], a)
    check("in ring 3 they do not", b[1] == 0 and "exception 13" in b[3], b)
    q.key("right"); time.sleep(1)
    a, b = run(q); shot(q, "loop")
    check("the endless one is not run without ring 3", "Not run" in a[3], a)
    check("in ring 3 it is ended", b[1] == 0 and "1 second" in b[3], b)
    q.key("right"); time.sleep(1)
    a, b = run(q)
    check("and the first one works again", a[1] == 1 and b[1] == 0, (a, b))
    q.key("esc"); time.sleep(2); shot(q, "closed")
print("\n%s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
