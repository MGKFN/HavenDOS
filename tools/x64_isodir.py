#!/usr/bin/env python3
"""x64_isodir.py -- the 64-bit ISO tree, from the 32-bit one.

    python3 tools/x64_isodir.py isodir build64/isodir build64/havendos64.elf
    python3 tools/x64_isodir.py --dual isodir build64/dualdir build64/havendos64.elf build64/upd64.inf

--dual (0.9.19.8, the Stable ISO): BOTH kernels. The 32-bit one stays at
/boot/havendos.elf with /update.inf; the 64-bit one goes to
/boot/hdos64.elf with /upd64.inf (8.3 names: a plain ISO 9660 reader must
not mangle the two into one). GRUB's `cpuid -l` picks: 64-bit where the
processor has long mode, 32-bit everywhere else. The installer copies the
kernel that is running, so an install from this ISO is 64-bit on a 64-bit
PC and 32-bit on any other. Menu titles and their count are unchanged.

Without --dual (the 64-bit-only ISO the 64-bit workflow smoke-tests):

Copies isodir/ (menu, theme, version.txt) to the destination, puts the
64-bit kernel at /boot/havendos.elf -- the path every menu entry, the
installer and the updater already use -- and marks every menu title
"64-bit beta", so the menu on screen says which kernel it boots. The
order and the number of entries are unchanged (harnesses count on them).
"""
import os
import shutil
import sys


DUAL_HEAD = """
# 0.9.19.8: one ISO, both kernels (tools/x64_isodir.py --dual). The 64-bit
# kernel where the processor can run it, the 32-bit one everywhere else.
insmod cpuid
set hdk=/boot/havendos.elf
if cpuid -l ; then set hdk=/boot/hdos64.elf ; fi
"""


def dual(src, out, kernel, manifest):
    data = open(kernel, "rb").read()
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[18] != 0x3E:
        sys.exit("x64_isodir: %s is not an x86-64 ELF" % kernel)
    k32 = open(os.path.join(src, "boot", "havendos.elf"), "rb").read()
    if k32[:4] != b"\x7fELF" or k32[4] != 1:
        sys.exit("x64_isodir: %s/boot/havendos.elf is not the 32-bit kernel" % src)
    if "arch=x86_64" not in open(manifest, encoding="utf-8").read():
        sys.exit("x64_isodir: %s is not a 64-bit manifest" % manifest)
    if os.path.isdir(out):
        shutil.rmtree(out)
    shutil.copytree(src, out)
    shutil.copyfile(kernel, os.path.join(out, "boot", "hdos64.elf"))
    shutil.copyfile(manifest, os.path.join(out, "upd64.inf"))
    cfg = os.path.join(out, "boot", "grub", "grub.cfg")
    text = open(cfg, encoding="utf-8").read()
    n = text.count("multiboot /boot/havendos.elf")
    if n == 0:
        sys.exit("x64_isodir: no multiboot lines in %s" % cfg)
    text = text.replace("multiboot /boot/havendos.elf", "multiboot $hdk")
    # before the first menu entry, after the modules and the theme
    at = text.index("menuentry ")
    at = text.rfind("\n", 0, at) + 1
    text = text[:at] + DUAL_HEAD.lstrip("\n") + "\n" + text[at:]
    open(cfg, "w", encoding="utf-8").write(text)
    print("x64_isodir: %s, both kernels, %d entries pick by processor" % (out, n))


def main():
    if len(sys.argv) == 6 and sys.argv[1] == "--dual":
        return dual(*sys.argv[2:])
    if len(sys.argv) != 4:
        sys.exit("usage: x64_isodir.py <isodir> <out> <kernel64.elf>")
    src, out, kernel = sys.argv[1:]
    data = open(kernel, "rb").read()
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[18] != 0x3E:
        sys.exit("x64_isodir: %s is not an x86-64 ELF" % kernel)
    if os.path.isdir(out):
        shutil.rmtree(out)
    shutil.copytree(src, out)
    shutil.copyfile(kernel, os.path.join(out, "boot", "havendos.elf"))
    cfg = os.path.join(out, "boot", "grub", "grub.cfg")
    text = open(cfg, encoding="utf-8").read()
    n = 0
    lines = []
    for line in text.splitlines(keepends=True):
        s = line.lstrip()
        if s.startswith('menuentry "HavenDOS'):
            line = line.replace('menuentry "HavenDOS', 'menuentry "HavenDOS 64-bit', 1)
            n += 1
        lines.append(line)
    if n == 0:
        sys.exit("x64_isodir: no HavenDOS menu entries in %s" % cfg)
    open(cfg, "w", encoding="utf-8").write("".join(lines))
    # the menu's background says which kernel too (tools/make_grub_theme.py)
    bg = os.path.join(out, "boot", "grub", "themes", "havendos", "bg.png")
    if os.path.exists(bg):
        try:   # needs PIL and the theme's fonts; the 32-bit picture is kept without them
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import make_grub_theme
            make_grub_theme.background("THS-BOOT   64-BIT x86-64   BIOS + UEFI").save(bg)
        except Exception as e:
            print("x64_isodir: menu background kept as it is (%s)" % e)
    print("x64_isodir: %s, %d menu entries marked 64-bit" % (out, n))


if __name__ == "__main__":
    main()
