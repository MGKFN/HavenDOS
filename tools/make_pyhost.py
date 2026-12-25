#!/usr/bin/env python3
"""make_pyhost.py -- MicroPython as a ring 3 program (ring3/pyhost.c).

    python3 tools/make_pyhost.py 32 ring3/build/python32.hx
    python3 tools/make_pyhost.py 64 build64/python64.hx

The sources of the kernel's own MicroPython (third_party/micropython), built
as a native app is (sdk/hvbuild.py): position independent, no library from
outside, HVAP header. The kernel carries the result (shell/nativeapp.c).
"""
import os
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "sdk"))
os.environ.setdefault("HAVEN_CC", os.environ.get("CC", "gcc"))      # the kernel's compiler
os.environ.setdefault("HAVEN_LD", os.environ.get("LD", "ld"))
import hvbuild as H     # noqa: E402

MPY = os.path.join(ROOT, "third_party", "micropython")


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in H.ARCHS:
        sys.exit(__doc__)
    arch, out = sys.argv[1], os.path.abspath(sys.argv[2])
    kind = H.toolchain()[0]
    base = H.cflags(kind, arch)
    # the compiler's own headers, as in the kernel's build: the SDK's have no alloca.h
    mpy = [f for i, f in enumerate(base) if "-isystem" not in (f, base[i - 1]) and
           f not in ("-nostdinc", "-nostdlibinc", "-std=gnu11", "-O2", "-Wall", "-ffreestanding")] + [
        "-ffreestanding", "-std=gnu99", "-Os", "-DNDEBUG", "-U_FORTIFY_SOURCE", "-D_FORTIFY_SOURCE=0", "-fbuiltin", "-w", "-DMICROPY_ROM_TEXT_COMPRESSION=1",
        "-I" + os.path.join(MPY, "port"), "-I" + MPY]
    libm = mpy + ["-U__FLT_EVAL_METHOD__", "-D__FLT_EVAL_METHOD__=0"]
    names = open(os.path.join(MPY, "SOURCES")).read().split() + ["port/havendos_port.c", "port/lib.c", "port/modhaven.c", "port/modhaven3d.c"]
    srcs = [(os.path.join(MPY, n), libm if n.startswith("lib/libm/") else mpy) for n in names]
    # MicroPython brings its own memchr and strrchr
    text = base + ["-fno-builtin", "-Dmemchr=sdk_memchr", "-Dstrrchr=sdk_strrchr"]
    srcs += [(os.path.join(ROOT, "sdk", "lib", "string.c"), text), (os.path.join(ROOT, "sdk", "lib", "rt.c"), base),
             (os.path.join(ROOT, "kernel", "png.c"), base), (os.path.join(ROOT, "ring3", "pyhost.c"), base)]
    objs = os.path.join(os.path.dirname(out), "pyhost" + arch)
    os.makedirs(objs, exist_ok=True)
    elf = os.path.join(objs, "python%s.elf" % arch)
    # the compiler's own helpers (16-bit floats of struct), as in the kernel
    gcc = subprocess.check_output(H.toolchain()[1] + ["-m" + arch, "-print-libgcc-file-name"], text=True).strip()
    H.link(H.compile_all(srcs, objs, []) + [gcc], elf)
    e = open(elf, "rb").read()
    H.check_elf(e, "python" + arch)
    at = e.index(b"HVSTACK:")
    stack = struct.unpack_from("<I", e, at + 8)[0]
    open(out, "wb").write(struct.pack("<4sIII", b"HVAP", H.ABI, stack, 0) + e)
    print("ring 3's Python, %s-bit: %d KB" % (arch, (len(e) + 1023) // 1024))


if __name__ == "__main__":
    try:
        main()
    except H.BuildError as e:
        sys.exit("make_pyhost.py: %s" % e)
