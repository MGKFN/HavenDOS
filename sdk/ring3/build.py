#!/usr/bin/env python3
"""build.py -- build a ring 3 program for HavenDOS.

    python3 sdk/ring3/build.py hello.c [more.c ...]

makes hello32.elf and hello64.elf next to the first file. Copy the one for
your HavenDOS to a USB stick and run it: ring3 /USB/HELLO64.ELF

Needs gcc with 32-bit support (gcc-multilib) and ld, on Linux; or set
HAVEN_CC and HAVEN_LD. docs/RING3.md is the guide.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
# USER_BASE of include/vmm.h
ARCH = {"32": ("0x40000000", "elf_i386", ["-mno-sse", "-mno-mmx", "-march=i686"]),
        "64": ("0x8000000000", "elf_x86_64", [])}
CC = os.environ.get("HAVEN_CC", "gcc").split()
LD = os.environ.get("HAVEN_LD", "ld").split()


def build(srcs, arch, out):
    base, emul, extra = ARCH[arch]
    with tempfile.TemporaryDirectory() as tmp:
        objs = []
        for i, src in enumerate(srcs):
            objs.append(os.path.join(tmp, "%d.o" % i))
            # -fPIE: 64-bit code this high has to address by distance
            subprocess.run(CC + ["-m" + arch, "-ffreestanding", "-fPIE", "-fvisibility=hidden", "-fno-stack-protector",
                                 "-fno-asynchronous-unwind-tables", "-fcf-protection=none", "-O2", "-Wall", "-std=gnu11",
                                 "-I" + HERE] + extra + (["-DRING3_NO_START"] if i else []) + ["-c", src, "-o", objs[-1]], check=True)
        subprocess.run(LD + ["-m", emul, "-static", "-no-pie", "-z", "noexecstack", "-z", "max-page-size=4096", "--build-id=none",
                             "-Ttext-segment=" + base, "-e", "_start", "-s", "-o", out] + objs, check=True)


def main():
    if len(sys.argv) < 2 or sys.argv[1].startswith("-"):
        sys.exit(__doc__)
    for arch in ARCH:
        out = os.path.splitext(sys.argv[1])[0] + arch + ".elf"
        build(sys.argv[1:], arch, out)
        print("%s  (%d bytes)" % (out, os.path.getsize(out)))


if __name__ == "__main__":
    main()
