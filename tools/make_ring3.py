#!/usr/bin/env python3
"""make_ring3.py -- parts of HavenDOS as ring 3 programs.

    python3 tools/make_ring3.py python 32 ring3/build/python32.hx
    python3 tools/make_ring3.py builtin 64 build64/builtin64.hx

python: MicroPython for Python apps (ring3/pyhost.c). builtin: the built-in
apps that can run in ring 3 (ring3/builtin.c). The same sources as in the
kernel, built as a native app is (sdk/hvbuild.py): position independent, no
library from outside, HVAP header. The kernel carries the results
(shell/nativeapp.c).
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
# the sources of the apps in ring3/builtin.c, and what they need
BUILTIN = ["shell/pxgames.c", "shell/pxmore.c", "shell/gamekit.c", "shell/mines_model.c", "shell/apps2.c", "shell/calc.c", "shell/convert.c",
           "shell/reminders.c", "shell/guide.c", "shell/legal.c", "shell/man.c", "shell/cmddb.c", "shell/pxdoc.c", "shell/pxstage.c", "kernel/string.c"]


def python(base):
    # the compiler's own headers, as in the kernel's build: the SDK's have no alloca.h
    mpy = [f for i, f in enumerate(base) if "-isystem" not in (f, base[i - 1]) and
           f not in ("-nostdinc", "-nostdlibinc", "-std=gnu11", "-O2", "-Wall", "-ffreestanding")] + [
        "-ffreestanding", "-std=gnu99", "-Os", "-DNDEBUG", "-U_FORTIFY_SOURCE", "-D_FORTIFY_SOURCE=0", "-fbuiltin", "-w",
        "-DMICROPY_ROM_TEXT_COMPRESSION=1", "-I" + os.path.join(MPY, "port"), "-I" + MPY]
    libm = mpy + ["-U__FLT_EVAL_METHOD__", "-D__FLT_EVAL_METHOD__=0"]
    names = open(os.path.join(MPY, "SOURCES")).read().split() + ["port/havendos_port.c", "port/lib.c", "port/modhaven.c", "port/modhaven3d.c"]
    # MicroPython brings its own memchr and strrchr
    text = base + ["-fno-builtin", "-Dmemchr=sdk_memchr", "-Dstrrchr=sdk_strrchr"]
    return [(os.path.join(MPY, n), libm if n.startswith("lib/libm/") else mpy) for n in names] + [
        (os.path.join(ROOT, "sdk", "lib", "string.c"), text), (os.path.join(ROOT, "sdk", "lib", "rt.c"), base),
        (os.path.join(ROOT, "kernel", "png.c"), base), (os.path.join(ROOT, "ring3", "pyhost.c"), base)]


def builtin(base):
    f = base + ["-DRING3_APP", "-I" + os.path.join(ROOT, "include")] + (["-DR3TEST"] if os.environ.get("R3TEST") else [])
    return [(os.path.join(ROOT, n), f + (["-fno-builtin"] if n == "kernel/string.c" else [])) for n in BUILTIN] + [
        (os.path.join(ROOT, "sdk", "lib", "rt.c"), base), (os.path.join(ROOT, "ring3", "builtin.c"), f)]


def builtin_needs():
    """for the Makefiles: what the built-in apps' program is made of"""
    return " ".join(BUILTIN + ["shell/pxui.c", "drivers/px_shapes.inc", "ring3/builtin.c", "ring3/host.inc", "ring3/syswire.h", "sdk/lib/rt.c"])


def main():
    if sys.argv[1:] == ["needs"]:
        print(builtin_needs())
        return
    which = {"python": python, "builtin": builtin}
    if len(sys.argv) != 4 or sys.argv[1] not in which or sys.argv[2] not in H.ARCHS:
        sys.exit(__doc__)
    name, arch, out = sys.argv[1], sys.argv[2], os.path.abspath(sys.argv[3])
    srcs = which[name](H.cflags(H.toolchain()[0], arch))
    objs = os.path.join(os.path.dirname(out), name + arch)
    os.makedirs(objs, exist_ok=True)
    elf = os.path.join(objs, name + arch + ".elf")
    # the compiler's own helpers (16-bit floats of struct), as in the kernel
    gcc = subprocess.check_output(H.toolchain()[1] + ["-m" + arch, "-print-libgcc-file-name"], text=True).strip()
    H.link(H.compile_all(srcs, objs, []) + [gcc], elf)
    e = open(elf, "rb").read()
    H.check_elf(e, name + arch)
    at = e.index(b"HVSTACK:")
    stack = struct.unpack_from("<I", e, at + 8)[0]
    open(out, "wb").write(struct.pack("<4sIII", b"HVAP", H.ABI, stack, 0) + e)
    print("ring 3, %s, %s-bit: %d KB" % (name, arch, (len(e) + 1023) // 1024))


if __name__ == "__main__":
    try:
        main()
    except H.BuildError as e:
        sys.exit("make_ring3.py: %s" % e)
