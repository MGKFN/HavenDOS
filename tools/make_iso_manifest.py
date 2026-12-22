#!/usr/bin/env python3
"""make_iso_manifest.py -- write isodir/update.inf beside the kernel.

From v0.8.4 the CD-ROM update source reads a manifest too, so an update
applied from a disc gets the same checksum verification an update applied
from the EFI System Partition gets.  An ISO built before 0.8.4 has no
/update.inf, and fs/update_src.c synthesises one from /version.txt and the
directory entry instead -- with have_crc left at zero, because there is no
checksum to be had from one of those and saying otherwise would be
inventing output.

The CRC is zlib's, which is the reflected-0xEDB88320 CRC-32 that
fs/gpt.c's gpt_crc32() computes, so the value here can be checked by
anybody with python3 and no HavenDOS source.

    python3 tools/make_iso_manifest.py isodir/boot/havendos.elf \\
                                       include/version.h isodir/update.inf
"""
import os
import re
import sys
import zlib


def read_version(header):
    src = open(header, encoding="utf-8").read()
    m = re.search(r'^#define\s+HAVENDOS_VER_NUM\s+"([^"]+)"', src, re.M)
    if not m:
        sys.exit("make_iso_manifest: no HAVENDOS_VER_NUM in %s" % header)
    return m.group(1)


def main():
    # --x64: the 64-bit kernel (Makefile.x64). Its manifest adds
    # arch=x86_64; the channel is version.h's, as for 32-bit.
    args = sys.argv[1:]
    x64 = "--x64" in args
    args = [a for a in args if a != "--x64"]
    if len(args) != 3:
        sys.exit("usage: make_iso_manifest.py [--x64] <kernel.elf> <version.h> <out.inf>")
    kernel, header, out = args

    data = open(kernel, "rb").read()
    if data[:4] != b"\x7fELF":
        sys.exit("make_iso_manifest: %s is not an ELF -- refusing to describe it"
                 % kernel)

    ver = read_version(header)
    crc = zlib.crc32(data) & 0xFFFFFFFF

    # LF line endings here, CRLF when a person writes one on Windows; the
    # parser tolerates both and tests/test_update.c proves it.
    text = ("HAVENDOS-UPDATE 1\n"
            "# Written by tools/make_iso_manifest.py at build time.\n"
            "version=%s\n"
            "size=%u\n"
            "crc32=%08x\n"
            "kernel=%s\n" % (ver, len(data), crc, os.path.basename(kernel)))
    # v0.9.7, THS-RM-1004: what HavenDOS 1's updaters read. An updater
    # from before 0.9.7 ignores keys it does not know; one from 0.9.7 on
    # refuses an update from a less stable channel than it follows.
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import release_names
    f = release_names.fields(open(header, encoding="utf-8").read())
    if x64:
        if data[4] != 2 or data[18] != 0x3E:
            sys.exit("make_iso_manifest: --x64 but %s is not an x86-64 ELF" % kernel)
        # 0.9.19.8: 64-bit is Stable; the channel is version.h's, as for
        # 32-bit (it was forced to 20, the Beta channel, until 0.9.19.7).
    text += "channel=CH%02d\nlevel=%d\n" % (f["channel"], f["level"])
    if x64:
        # Updaters from before the 64-bit beta ignore this key; later ones
        # refuse it on a CPU without long mode (fs/update.c).
        text += "arch=x86_64\n"
    if f["product"] >= 1:
        text += ("product=%d\nrelease=%s\ncodename=%s\nbuild=%d\nrevision=%d\n"
                 % (f["product"], f["release"], f["codename"], f["build"], f["revision"]))
    # v0.9.11: the signature (include/upd_sig.h). Only where the release
    # key is: the release workflow's secret HAVENDOS_SIGN_KEY (64 hex
    # digits), or a file named by HAVENDOS_SIGN_KEY_FILE. Anywhere else the
    # manifest is unsigned, and HavenDOS asks before installing it.
    seed = os.environ.get("HAVENDOS_SIGN_KEY", "").strip()
    kf = os.environ.get("HAVENDOS_SIGN_KEY_FILE", "")
    if not seed and kf and os.path.exists(kf):
        seed = open(kf).read().strip()
    signed = ""
    if seed:
        import ed25519_sign
        sig = ed25519_sign.sign(seed, ed25519_sign.update_message(ver, data))
        text += "sig=%s\n" % sig.hex()
        signed = ", signed"
    with open(out, "w", encoding="ascii", newline="\n") as f:
        f.write(text)

    print("make_iso_manifest: %s -> v%s, %u bytes, crc32=%08x%s"
          % (out, ver, len(data), crc, signed))


if __name__ == "__main__":
    main()
