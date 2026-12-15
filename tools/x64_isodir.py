#!/usr/bin/env python3
"""x64_isodir.py -- the 64-bit beta's ISO tree, from the 32-bit one.

    python3 tools/x64_isodir.py isodir build64/isodir build64/havendos64.elf

Copies isodir/ (menu, theme, version.txt) to the destination, puts the
64-bit kernel at /boot/havendos.elf -- the path every menu entry, the
installer and the updater already use -- and marks every menu title
"64-bit beta", so the menu on screen says which kernel it boots. The
order and the number of entries are unchanged (harnesses count on them).
"""
import os
import shutil
import sys


def main():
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
            line = line.replace('menuentry "HavenDOS', 'menuentry "HavenDOS 64-bit beta', 1)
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
            make_grub_theme.background("THS-BOOT   64-BIT x86-64 BETA   BIOS + UEFI").save(bg)
        except Exception as e:
            print("x64_isodir: menu background kept as it is (%s)" % e)
    print("x64_isodir: %s, %d menu entries marked 64-bit beta" % (out, n))


if __name__ == "__main__":
    main()
