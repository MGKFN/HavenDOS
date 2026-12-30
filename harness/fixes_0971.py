#!/usr/bin/env python3
"""fixes_0971.py -- 0.9.7.1: your own images in Retro PC, and `cp` of a big file.

Kyan, 22 Nov: "how do i add my own imgs???". 0.9.7 looked in RETRO on
the HavenDOS disk only, and on the HP nothing could put a file there:
the Shell's `cp` copied 4 KB of anything, and Files cannot see a stick.

  1. `>>` past 4 KB keeps what was there (it overwrote it), and `cp` of
     a file bigger than 4 KB copies all of it

Retro PC's own part went with it to the App Library in 0.9.21.7:
harness/retropc_09217.py.

Run:  python3 harness/fixes_0971.py [path/to.iso]   (foreground)
"""
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
WORK = "/tmp/hd_fixes_0971"
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-1600:].replace("\n", "\n          "))
    return ok


def copied(s, name):
    m = re.findall(r"Copied \S+ -> \S*%s \((\d+) bytes\)" % re.escape(name), s)
    return int(m[-1]) if m else -1


def main():
    if not os.path.exists(ISO):
        sys.exit("missing " + ISO)
    for t in ("mkfs.vfat", "mcopy", "mmd", "dd"):
        if not shutil.which(t):
            sys.exit("needs " + t)
    print("0.9.7.1: `cp` of a big file")
    Q.kill_stale()
    # without the stick: a live session with a FAT32 stick plugged in
    # writes elsewhere, and this is about the Shell, not the stick
    with Q.Qemu(iso=ISO, mem=256) as q:
        boot_to_shell(q)

        line = "x" * 40         # the prompt line stops at the screen's edge
        for i in range(110):
            q.line("echo %03d%s >> BIG.TXT" % (i, line)); time.sleep(0.15)
        q.line("cls"); time.sleep(1.5)
        q.line("wc BIG.TXT"); time.sleep(1.5)
        s = q.screen()
        m = re.findall(r"Lines: (\d+)", s)
        check("`>>` 110 times: all 110 lines (4.8 KB) are in the file", m and m[-1] == "110",
              "\n".join(l for l in s.splitlines() if l.strip())[-500:])
        q.line("cp BIG.TXT BIG2.TXT"); time.sleep(2.0)
        q.line("cp BIG2.TXT BIG3.TXT"); time.sleep(2.0)
        s = q.screen()
        a, b = copied(s, "BIG2.TXT"), copied(s, "BIG3.TXT")
        check("`cp` copies a file over 4 KB whole (%d bytes)" % a, a > 4096, s[-900:])
        check("and a copy of the copy is the same size (%d)" % b, b == a and a > 0, s[-900:])
        q.line("cls"); time.sleep(1.5)


    print("\n%d/%d" % (sum(results), len(results)))
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
