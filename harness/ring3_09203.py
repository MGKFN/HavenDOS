#!/usr/bin/env python3
"""ring3_09203.py -- ring 3 programs, on a booted HavenDOS.

    python3 harness/ring3_09203.py HavenDOS-<ver>.iso                    # the 32-bit kernel
    HAVENDOS_QEMU=qemu-system-x86_64 python3 harness/ring3_09203.py <the ISO with both, or x64>

Boots to the shell with a USB stick that has the example (sdk/ring3/hello.c)
and an endless loop on it, and checks: `ring3 test`; the example, whose
last act is to write to the kernel; the other kernel's version of it and a
file that is no program; Ctrl+C on the loop; and that the shell, and the
null pointer guard after an app has run, are as before.
"""
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "sdk", "ring3"))
import build as R3                     # noqa: E402
import qemu as Q                       # noqa: E402
from usb_storage import make_stick     # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else sys.exit(__doc__)
BITS = "64" if "x86_64" in os.environ.get("HAVENDOS_QEMU", "") else "32"
GRUB_WAIT = float(os.environ.get("GRUB_WAIT", "12"))
fails = 0


def check(ok, what, screen=""):
    global fails
    print("  %s  %s" % ("ok  " if ok else "FAIL", what), flush=True)
    if not ok:
        fails += 1
        print(screen)


def stick(tmp):
    img = os.path.join(tmp, "stick.img")
    loop = os.path.join(tmp, "loop.c")
    with open(loop, "w") as f:
        f.write('#include "ring3.h"\nint main(void){ r3_print("looping\\n"); for(;;) __asm__ volatile(""); }\n')
    with open(os.path.join(tmp, "junk"), "wb") as f:
        f.write(b"not a program at all, but long enough to look at" * 4)
    make_stick(img, mb=64, fat=32)
    files = [(os.path.join(tmp, "junk"), "JUNK.ELF")]
    for src, name in ((os.path.join(ROOT, "sdk", "ring3", "hello.c"), "HELLO"), (loop, "LOOP")):
        for arch in ("32", "64"):
            out = os.path.join(tmp, name + arch)
            R3.build([src], arch, out)
            files.append((out, "%s%s.ELF" % (name, arch)))
    for path, name in files:
        subprocess.run(["mcopy", "-i", img + "@@1M", path, "::" + name], check=True)
    return img


def main():
    print("ring 3 on the %s-bit kernel (%s)" % (BITS, os.path.basename(ISO)))
    other = "32" if BITS == "64" else "64"
    with tempfile.TemporaryDirectory() as tmp, \
            Q.Qemu(iso=ISO, mem=1024, usbstick=stick(tmp), sock="/tmp/hd_ring3_%s.sock" % BITS) as q:
        time.sleep(GRUB_WAIT)
        q.key("down"); time.sleep(0.5)          # entry 1: Shell Mode
        q.key("ret")
        if q.wait_for("admin@havendos", 180) is None:
            check(False, "the shell came up", q.screen())
            sys.exit(1)

        def run(cmd, until, limit=20):
            q.line("cls"); time.sleep(0.5)
            q.line(cmd)
            return q.wait_for(until, limit) or q.screen()

        s = run("dmesg | grep ready", "ring 3: ready")
        check("ring 3: ready" in s, "ring 3 is ready after the start", s)
        for when in ("", ", again after an app has run"):
            s = run("ring3 test", "All passed", 40)
            check("All passed" in s and "FAIL" not in s, "ring3 test" + when, s)
            if not when:
                q.line("open calculator"); time.sleep(3)
                q.key("esc"); time.sleep(1)
        s = run("ring3 /USB/HELLO%s.ELF" % BITS, "HavenDOS is fine")
        check("Hello from ring 3" in s and "= 499500" in s, "the example runs", s)
        check("says: written by hello.c" in s, "it writes and reads its file", s)
        check(s.count("refused") == 3 and "it did!" not in s, "it is refused the kernel's memory and others' files", s)
        check("not its own" in s and "should not" not in s, "it is stopped when it writes to the kernel", s)
        s = run("ring3 /USB/HELLO%s.ELF" % other, "made for")
        check("made for %s-bit" % other in s, "the other kernel's program is refused", s)
        s = run("ring3 /USB/JUNK.ELF", "not a ring 3")
        check("not a ring 3 program" in s, "a file that is no program is refused", s)
        s = run("ring3 /USB/LOOP%s.ELF" % BITS, "looping")
        time.sleep(2)
        q.key("ctrl", "c")
        s = q.wait_for("stopped with Ctrl+C", 10) or q.screen()
        check("stopped with Ctrl+C" in s, "Ctrl+C ends a program that never calls the kernel", s)
        s = run("crash null", "admin@havendos", 5); time.sleep(1); s = q.screen()
        check("PANIC" not in s, "the crash guard still works", s)
        s = run("ver", "HavenDOS v")
        check("%s-bit" % BITS in s, "the shell goes on", s)
    print("\n%s" % ("all passed" if not fails else "%d FAILED" % fails))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
