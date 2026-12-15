#!/usr/bin/env python3
"""check_elf64.py -- the 64-bit beta's kernel is loadable by GRUB.

GRUB's Multiboot loader takes an ELF64 only when every loadable segment
lies below 4 GB, and it enters at a 32-bit address in protected mode. A
link that put anything higher would boot to a GRUB error on every machine,
so the build refuses it here.

    python3 tools/check_elf64.py build64/havendos64.elf
"""
import struct
import sys

d = open(sys.argv[1], "rb").read()
if d[:4] != b"\x7fELF" or d[4] != 2 or struct.unpack_from("<H", d, 18)[0] != 0x3E:
    sys.exit("check_elf64: not an x86-64 ELF")
entry, phoff = struct.unpack_from("<QQ", d, 24)
phentsize, phnum = struct.unpack_from("<HH", d, 54)
top = 0
for i in range(phnum):
    p_type, _flags, off, vaddr, paddr, filesz, memsz, _al = struct.unpack_from(
        "<IIQQQQQQ", d, phoff + i * phentsize)
    if p_type == 1:
        top = max(top, paddr + memsz)
        if paddr < 0x100000:
            sys.exit("check_elf64: a segment at 0x%x, below 1 MB" % paddr)
if entry >= 1 << 32 or top > 1 << 32:
    sys.exit("check_elf64: entry 0x%x / top 0x%x not below 4 GB" % (entry, top))
mb = d.find(struct.pack("<I", 0x1BADB002))
if mb < 0 or mb > 8192 - 12:
    sys.exit("check_elf64: no Multiboot header in the first 8 KB")
print("check_elf64: ok, entry 0x%x, image ends at 0x%x (%d KB), Multiboot at +0x%x"
      % (entry, top, (top - 0x100000) // 1024, mb))
