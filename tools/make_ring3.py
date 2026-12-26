#!/usr/bin/env python3
"""make_ring3.py -- parts of HavenDOS as ring 3 programs.

    python3 tools/make_ring3.py python 32 ring3/build/python32.hx
    python3 tools/make_ring3.py builtin 64 build64/builtin64.hx

python: MicroPython for Python apps (ring3/pyhost.c). builtin: the built-in
apps that can run in ring 3 (ring3/builtin.c), with a MicroPython of their own
for Haven Code and the Python prompt. The same sources as in the
kernel, built as a native app is (sdk/hvbuild.py): position independent, no
library from outside, HVAP header. The kernel carries the results
(shell/nativeapp.c).
"""
import glob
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
           "shell/reminders.c", "shell/guide.c", "shell/legal.c", "shell/man.c", "shell/cmddb.c", "shell/pxdoc.c", "shell/pxstage.c",
           "shell/images.c", "shell/photoedit.c", "kernel/png.c", "kernel/jpeg.c", "shell/events.c", "shell/music.c", "shell/hcode.c", "shell/boot_lang.c", "shell/pxcon.c",
           "kernel/klog.c", "kernel/string.c"]


def own_headers(flags):
    """the compiler's own headers, as in the kernel's build: the SDK's have no alloca.h, and no limits.h for gcc"""
    return [f for i, f in enumerate(flags) if "-isystem" not in (f, flags[i - 1]) and f not in ("-nostdinc", "-nostdlibinc")]


def micropython(base):
    mpy = [f for f in own_headers(base) if f not in ("-std=gnu11", "-O2", "-Wall", "-ffreestanding")] + [
        "-ffreestanding", "-std=gnu99", "-Os", "-DNDEBUG", "-U_FORTIFY_SOURCE", "-D_FORTIFY_SOURCE=0", "-fbuiltin", "-w",
        "-DMICROPY_ROM_TEXT_COMPRESSION=1", "-I" + os.path.join(MPY, "port"), "-I" + MPY]
    libm = mpy + ["-U__FLT_EVAL_METHOD__", "-D__FLT_EVAL_METHOD__=0"]
    names = open(os.path.join(MPY, "SOURCES")).read().split() + ["port/havendos_port.c", "port/lib.c", "port/modhaven.c", "port/modhaven3d.c"]
    return [(os.path.join(MPY, n), libm if n.startswith("lib/libm/") else mpy) for n in names]


def python(base):
    # MicroPython brings its own memchr and strrchr
    text = base + ["-fno-builtin", "-Dmemchr=sdk_memchr", "-Dstrrchr=sdk_strrchr"]
    return micropython(base) + [
        (os.path.join(ROOT, "sdk", "lib", "string.c"), text), (os.path.join(ROOT, "sdk", "lib", "rt.c"), base),
        (os.path.join(ROOT, "kernel", "png.c"), base), (os.path.join(ROOT, "ring3", "pyhost.c"), base)]


def builtin(base):
    f = base + ["-DRING3_APP", "-I" + os.path.join(ROOT, "include")] + (["-DR3TEST"] if os.environ.get("R3TEST") else [])
    return micropython(base) + [(os.path.join(ROOT, n), own_headers(f) if n == "kernel/jpeg.c" else f + (["-fno-builtin"] if n == "kernel/string.c" else [])) for n in BUILTIN] + [
        (os.path.join(ROOT, "sdk", "lib", "rt.c"), base), (os.path.join(ROOT, "ring3", "builtin.c"), f)]


def builtin_needs():
    """for the Makefiles: what the built-in apps' program is made of"""
    port = [os.path.relpath(f, ROOT) for d in ("port", "genhdr") for f in sorted(glob.glob(os.path.join(MPY, d, "*.[ch]")))]
    return " ".join(BUILTIN + port + ["shell/pxui.c", "drivers/px_shapes.inc", "ring3/builtin.c", "ring3/host.inc", "ring3/syswire.h", "ring3/pywire.h", "sdk/lib/rt.c"])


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
