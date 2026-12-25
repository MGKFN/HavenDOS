#!/usr/bin/env python3
"""cores.py -- the other processor cores (kernel/smp.c), in QEMU.

Boots the ISO's guest desktop with 1, 2 and 4 cores, by interrupt and by
MWAIT (an "Intel" QEMU processor), and with `nosmp`, runs `perf cores` in the
Terminal and reads the kernel's log: how many cores work, and that the
self-test passed (every piece done once, a core that faults is recovered).

  python3 harness/cores.py [havendos.iso] [--port=N]     needs no test key
  64-bit: HAVENDOS_QEMU=qemu-system-x86_64
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import apps_0920 as P
import applib_0919 as A
import qemu as Q
import windows_099 as W9

CASES = [("4 cores", ["-smp", "4"], "", 4), ("6 cores with 2 threads", ["-smp", "12,sockets=1,cores=6,threads=2"], "", 12), ("1 core", ["-smp", "1"], "", 1), ("4 cores, nosmp", ["-smp", "4"], " nosmp", 1)]
if "x86_64" in os.environ.get("HAVENDOS_QEMU", ""):
    CASES.insert(1, ("2 cores, MWAIT", ["-smp", "2", "-cpu", "max,vendor=GenuineIntel"], "", 2))
only = P.opt("only")


def main():
    bad = 0
    W9.COLS, W9.ROWS = A.COLS, A.ROWS
    for n, (name, extra, boot, want) in enumerate(CASES):
        if only and only not in name:
            continue
        with Q.Qemu(iso=A.ISO, mem=512, sock="/tmp/hd_cores_%d_%d.sock" % (A.PORT, n), extra=extra + ["-device", "qemu-xhci"]) as q:
            time.sleep(6)
            q.key("e"); time.sleep(1.0)
            q.key("down"); time.sleep(0.2); q.key("down"); time.sleep(0.2)
            q.key("end"); time.sleep(0.2)
            q.type(" demo" + boot, settle=0.12); time.sleep(0.4)
            q.key("f10"); time.sleep(14)
            W9.open_app(q, "terminal", settle=3.0)
            q.line("perf bench"); time.sleep(12)
            q.line("cls"); q.line("perf cores"); time.sleep(8)
            log = P.klog(q)
            if os.environ.get("SHOTS"):
                from PIL import Image
                f = "/tmp/hd_cores_%d.ppm" % A.PORT
                q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
                Image.open(f).save(os.path.join(os.environ["SHOTS"], "cores-%d.png" % n))
        lines = [l for l in log.split("\n") if l.startswith("smp:")]
        ok = ("smp: %d of %d cores" % (want, want) in log and "self-test passed" in log) if want > 1 else not any("cores work" in l for l in lines)
        ok = ok and "faulted --" not in log
        bad += not ok
        print("  %s %s" % ("ok  " if ok else "FAIL", name))
        for l in lines[:12]:
            print("        " + l)
    print("cores: %s" % ("FAILED" if bad else "passed"))
    sys.exit(bad != 0)


if __name__ == "__main__":
    main()
