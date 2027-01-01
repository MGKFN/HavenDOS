#!/usr/bin/env python3
"""hvbuild.py -- build a native HavenDOS app on a PC (SDK, v0.9.20).

    python3 sdk/hvbuild.py path/to/myapp        # build it, and a package to try
    python3 sdk/hvbuild.py new path/to/myapp    # start one from the template
    python3 sdk/hvbuild.py --check              # which compiler would be used

An app is a folder: app.json, icon.png, the files it needs, and src/ with
its .c files (and headers). This makes, in the folder's build/:

    app32.hx, app64.hx    the program for 32-bit and 64-bit HavenDOS
    <id>.hap              all of it in one file, to try on a real HavenDOS:
                          copy it to a USB stick, then in the Terminal
                          app add /USB/<ID>.HAP

THE COMPILER. Any of these, looked for in this order; it needs to make
code for bare x86, nothing about HavenDOS:

    HAVEN_CC, HAVEN_LD in the environment ("clang", "ld.lld")
    clang and ld.lld                      Linux, macOS, Windows
    Zig: pip install ziglang              the same three; the easiest
    gcc with 32-bit support, and ld       Linux only (gcc-multilib)

In app.json, "build" can hold {"cflags": ["-DX=1"], "sources": ["src/a.c"]};
without "sources" every .c in src/ is built. C++ works too (.cpp), as ports
of games need it: no exceptions, no RTTI and no std:: library.
"""
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys

SDK = os.path.dirname(os.path.abspath(__file__))
ABI = int(re.search(r"#define HAVEN_ABI (\d+)", open(os.path.join(SDK, "include", "haven_abi.h")).read()).group(1))
ARCHS = ("32", "64")
FILE_RE = re.compile(r"^[a-z0-9_-]{1,8}(\.[a-z0-9]{1,3})?$")


class BuildError(Exception):
    pass


def works(cmd):
    try:
        return subprocess.run(cmd, capture_output=True, timeout=120).returncode == 0
    except (OSError, subprocess.TimeoutExpired):
        return False


_found = None


def toolchain():
    """(kind, compiler command, linker command)"""
    global _found
    if _found:
        return _found
    cc, ld = os.environ.get("HAVEN_CC"), os.environ.get("HAVEN_LD")
    if cc and ld:
        kind = "gcc" if "gcc" in os.path.basename(cc) else "zig" if "zig" in cc else "clang"
        _found = (kind, cc.split(), ld.split())
        return _found
    if works(["clang", "--version"]) and works(["ld.lld", "--version"]):
        _found = ("clang", ["clang"], ["ld.lld"])
        return _found
    for zig in (["zig"], [sys.executable, "-m", "ziglang"]):
        if works(zig + ["version"]):
            _found = ("zig", zig + ["cc"], zig + ["ld.lld"])
            return _found
    if sys.platform.startswith("linux") and works(["gcc", "--version"]) and works(["ld", "--version"]):
        _found = ("gcc", ["gcc"], ["ld"])
        return _found
    raise BuildError("No compiler found. The easiest one, on any system:\n    pip install ziglang\nthen run this again.")


def cflags(kind, arch):
    f = ["-ffreestanding", "-fPIE", "-fvisibility=hidden", "-fno-stack-protector",
         "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-fno-common",
         "-ffunction-sections", "-fdata-sections", "-std=gnu11", "-O2", "-Wall",
         "-I" + os.path.join(SDK, "include")]
    libc = os.path.join(SDK, "include", "c")
    if arch == "64":
        f += ["-mno-red-zone"]         # interrupts use the app's own stack
    else:
        f += ["-mno-sse", "-mno-mmx"]  # an old PC may have neither
    if kind == "clang":
        f += ["--target=" + ("x86_64-unknown-none-elf" if arch == "64" else "i686-unknown-none-elf"),
              "-nostdlibinc", "-isystem", libc]
        if arch == "64":
            f += ["-msse2"]            # this target starts without it
    elif kind == "zig":
        f += ["-target", ("x86_64" if arch == "64" else "x86") + "-freestanding-none", "-fno-sanitize=all",
              "-mcpu=" + ("x86_64" if arch == "64" else "i686"), "-nostdlibinc", "-isystem", libc]
        f = [x for x in f if x not in ("-mno-sse", "-mno-mmx")]
    else:
        inc = subprocess.check_output(["gcc", "-print-file-name=include"], text=True).strip()
        f += ["-m" + arch, "-nostdinc", "-isystem", libc, "-isystem", inc]
        if arch == "32":
            f += ["-march=i686"]
    return f


def for_cxx(flags):
    """The same flags for a .cpp file."""
    # not freestanding: there main() would get a C++ name
    f = ["-std=gnu++17" if x == "-std=gnu11" else x for x in flags if x != "-ffreestanding"]
    return ["-x", "c++", "-I" + os.path.join(SDK, "include", "cxx")] + f + [
        "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-nostdinc++"]


def compile_all(srcs, out, extra, quiet=False):
    """.c, .cpp and .S to .o, in parallel, only what changed. The .o files."""
    kind, cc, _ = toolchain()
    jobs, objs = [], []
    for src, flags in srcs:
        cmd = cc + (for_cxx(flags) if src.endswith(".cpp") else flags) + extra + ["-c", src]
        key = hashlib.sha1("\0".join(cmd).encode()).hexdigest()[:10]
        o = os.path.join(out, os.path.splitext(os.path.basename(src))[0] + "-" + key + ".o")
        objs.append(o)
        d = o[:-2] + ".d"
        if os.path.exists(o) and os.path.exists(d):
            deps = open(d).read().replace("\\\n", " ").split(": ", 1)[-1]
            deps = [x.replace("\\ ", " ") for x in re.split(r"(?<!\\)\s+", deps.strip()) if x]
            if all(os.path.exists(x) and os.path.getmtime(x) <= os.path.getmtime(o) for x in deps):
                continue
        jobs.append((src, cmd + ["-MMD", "-MF", d, "-o", o]))

    def one(j):
        r = subprocess.run(j[1], capture_output=True, text=True)
        return j[0], r.returncode, r.stderr
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 2) as ex:
        for src, rc, err in ex.map(one, jobs):
            if err.strip() and not (quiet and rc == 0):
                sys.stderr.write(err)
            if rc:
                raise BuildError("%s did not compile" % src)
    return objs


def link(objs, out):
    kind, _, ld = toolchain()
    arch64 = out.endswith("64.elf")
    cmd = ld + ["-m", "elf_x86_64" if arch64 else "elf_i386", "-pie", "--no-dynamic-linker", "-e", "hv_start",
                "--gc-sections", "-s", "-z", "norelro", "-z", "max-page-size=4096", "-z", "noexecstack",
                "-z", "noseparate-code", "--build-id=none", "-o", out] + objs
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        missing = sorted(set(re.findall(r"undefined (?:symbol: |reference to `)([\w.]+)", r.stderr)))
        if missing:
            raise BuildError("nothing in the app or the SDK defines: " + ", ".join(missing))
        raise BuildError("link failed:\n" + r.stderr)


def check_elf(b, name):
    """What kernel/apploader.c will insist on."""
    is64 = b[4] == 2
    phoff, = struct.unpack_from("<Q" if is64 else "<I", b, 32 if is64 else 28)
    phnum, = struct.unpack_from("<H", b, 56 if is64 else 44)
    if struct.unpack_from("<H", b, 16)[0] != 3:
        raise BuildError(name + ": not position independent")
    for i in range(phnum):
        if is64:
            t, _, off, va, _, fs, _, _ = struct.unpack_from("<IIQQQQQQ", b, phoff + 56 * i)
        else:
            t, off, va, _, fs, _, _, _ = struct.unpack_from("<IIIIIIII", b, phoff + 32 * i)
        if t == 7:
            raise BuildError(name + ": has thread-local variables (__thread), which HavenDOS doesn't have: the app would stop at the first one")
        if t != 2:
            continue
        dyn = {}
        for j in range(0, fs, 16 if is64 else 8):
            tag, val = struct.unpack_from("<QQ" if is64 else "<II", b, off + j)
            if not tag:
                break
            dyn[tag] = val
        if 1 in dyn or dyn.get(2):
            raise BuildError(name + ": wants a library from outside")


def build(app, out, quiet=False):
    """Builds app/src into out/app32.hx and app64.hx. Their bytes."""
    meta = json.load(open(os.path.join(app, "app.json"), encoding="utf-8"))
    b = meta.get("build", {})
    srcs = b.get("sources")
    if srcs:
        srcs = [os.path.join(app, s) for s in srcs]
    else:
        d = os.path.join(app, "src")
        srcs = sorted(os.path.join(d, f) for f in os.listdir(d) if f.endswith((".c", ".cpp", ".S")))
    if not srcs:
        raise BuildError("no .c or .cpp files in %s/src" % app)
    kind = toolchain()[0]
    res = {}
    for arch in ARCHS:
        od = os.path.join(out, "o" + arch)
        ld = os.path.join(SDK, "build", "lib" + arch)
        os.makedirs(od, exist_ok=True)
        os.makedirs(ld, exist_ok=True)
        base = cflags(kind, arch)
        lib = sorted(os.path.join(SDK, "lib", f) for f in os.listdir(os.path.join(SDK, "lib")) if f.endswith((".c", ".S")))
        objs = compile_all([(s, base + (["-fno-builtin"] if s.endswith("string.c") else [])) for s in lib], ld, [], quiet)
        objs += compile_all([(s, base) for s in srcs], od, ["-I" + os.path.join(app, "src")] + b.get("cflags", []), quiet)
        elf = os.path.join(out, "app%s.elf" % arch)
        link(objs, elf)
        e = open(elf, "rb").read()
        os.unlink(elf)
        check_elf(e, "app%s" % arch)
        at = e.find(b"HVSTACK:")
        stack = struct.unpack_from("<I", e, at + 8)[0] if at >= 0 else 256 * 1024
        need = max([1] + [int(x) for x in re.findall(rb"HVNEED:(\d+)", e)])    # HV_NEEDS() in haven.h
        if need > ABI:
            raise BuildError("the app asks for table %d; this SDK has %d" % (need, ABI))
        hx = struct.pack("<4sIII", b"HVAP", need, stack, 0) + e
        open(os.path.join(out, "app%s.hx" % arch), "wb").write(hx)
        res["app%s.hx" % arch] = hx
    return res


def hap(files):
    out = [b"HAP1\n"]
    for f in sorted(files):
        out += [b"F %d %s\n" % (len(files[f]), f.encode()), files[f]]
    return b"".join(out + [b"E\n"])


def package(app, out, hx):
    """The .hap for `app add`: the App Library's kind, with an app.inf
    inside, since no signed catalogue describes this one."""
    meta = json.load(open(os.path.join(app, "app.json"), encoding="utf-8"))
    files = dict(hx)
    for f in sorted(os.listdir(app)):
        p = os.path.join(app, f)
        if f == "app.json" or os.path.isdir(p):
            continue
        if not FILE_RE.match(f):
            raise BuildError("%s: file names are 8.3, lower case" % f)
        files[f] = open(p, "rb").read()
    aid = os.path.basename(os.path.abspath(app)).lower()
    inf = ["id=" + aid, "name=" + meta["name"], "version=" + meta["version"], "author=" + meta.get("author", "you"),
           "category=" + meta.get("category", "Apps"), "main=app32.hx", "min=" + meta.get("min_havendos", "0.9.20"),
           "net=%d" % ("net" in meta.get("permissions", [])), "kind=native"]
    if meta.get("opens"):
        inf.append("opens=" + " ".join(meta["opens"]))
    files["app.inf"] = ("\n".join(inf) + "\n").encode()
    p = os.path.join(out, aid + ".hap")
    open(p, "wb").write(hap(files))
    return p


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    try:
        if "--check" in sys.argv:
            k, cc, ld = toolchain()
            print("%s: %s, %s" % (k, " ".join(cc), " ".join(ld)))
            return
        if len(args) == 2 and args[0] == "new":
            aid = os.path.basename(os.path.abspath(args[1]))
            if not re.match(r"^[a-z][a-z0-9]{0,7}$", aid):
                raise BuildError("the folder's name is the app's id: 1 to 8 letters and digits, lower case")
            shutil.copytree(os.path.join(SDK, "template"), args[1])
            j = os.path.join(args[1], "app.json")
            t = open(j).read().replace("My App", aid.capitalize())
            open(j, "w").write(t)
            print("%s is ready: change src/main.c, then\n    python3 %s %s" % (args[1], os.path.relpath(__file__), args[1]))
            return
        if len(args) != 1:
            sys.exit(__doc__)
        out = os.path.join(args[0], "build")
        os.makedirs(out, exist_ok=True)
        hx = build(args[0], out)
        p = package(args[0], out, hx)
        print("app32.hx %d KB, app64.hx %d KB" % tuple((len(hx[k]) + 1023) // 1024 for k in ("app32.hx", "app64.hx")))
        print("%s: copy it to a USB stick and run  app add /USB/%s" % (p, os.path.basename(p).upper()))
    except BuildError as e:
        sys.exit("hvbuild: %s" % e)


if __name__ == "__main__":
    main()
