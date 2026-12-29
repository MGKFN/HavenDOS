#!/usr/bin/env python3
"""build_defs.py -- defender/malware.txt and rules.txt into defender/defs.bin.

    python3 tools/defender/build_defs.py            writes defender/defs.bin
    python3 tools/defender/build_defs.py --check    is defs.bin up to date?
    python3 tools/defender/build_defs.py --publish FILE [--serial N]
          the same with a signature in front, for the internet (the "App
          Library catalogue" workflow, with the key in HAVENDOS_SIGN_KEY).
          What is signed begins with "havendos-defs-v1\\n", which neither an
          update's nor the App Library's signed message does.

defs.bin is built into the kernel (shell/defender.c, .incbin). All numbers are
little-endian:

    0  "HDF1"
    4  serial, a date: 2026122901. The kernel takes a newer one, never an older
    8  number of SHA-1s, SHA-256s, names, rules
   24  bytes of names, bytes of rules
   32  the SHA-1s: their first 8 bytes and the name's number (u16), sorted
    .  the SHA-256s, the same
    .  the names, each with a 0 behind it
    .  the rules: level, flags, kinds (u32), name (u16), parts, then each part:
       its length and its bytes, in small letters, each xor 0x5C
"""
import os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
D = os.path.join(HERE, "..", "..", "defender")
# include/hdengine.h has the same list
KINDS = ["pe", "elf", "py", "h", "script", "office", "lnk", "autorun", "boot", "com", "text", "hx", "any"]


def bytes_of(t):
    t = t.replace("~", "")
    return re.sub(rb"\\x([0-9a-fA-F]{2})", lambda m: bytes([int(m.group(1), 16)]), t.encode("latin-1"))


def rules(path):
    for no, line in enumerate(open(path, encoding="utf-8"), 1):
        line = line.rstrip("\n")
        if not line.strip() or line.startswith("#"):
            continue
        head, _, body = line.partition(" : ")
        w = head.split()
        flags, kinds = 0, 0
        for k in w[2:]:
            if k == "at0":
                flags |= 1
                kinds |= 1 << KINDS.index("any")
            else:
                kinds |= 1 << KINDS.index(k)
        parts = []
        for wide, t in re.findall(r'(w?)"([^"]*)"', body):
            b = bytes_of(t).lower()
            if wide:
                b = b"".join(bytes([c, 0]) for c in b)[:-1]
            if not 3 <= len(b) <= 80:
                sys.exit("rules.txt:%d: a part of %d bytes (3 to 80)" % (no, len(b)))
            parts.append(b)
        if w[0] not in "MS" or not kinds or not 1 <= len(parts) <= 8 or len(w[1]) > 40:
            sys.exit("rules.txt:%d: %s" % (no, line))
        yield (2 if w[0] == "M" else 1), flags, kinds, w[1], parts


def build(serial=None):
    names, num = [], {}

    def name(s):
        if s not in num:
            num[s] = len(names)
            names.append(s)
        return num[s]
    h1, h2 = [], []
    for line in open(os.path.join(D, "malware.txt")):
        if line.startswith("#"):
            continue
        h, n = line.split()
        (h1 if len(h) == 40 else h2).append((bytes.fromhex(h)[:8], name(n)))
    if serial is None:
        serial = int(open(os.path.join(D, "SERIAL")).read())
    rb, nr = b"", 0
    for lev, fl, kinds, n, parts in rules(os.path.join(D, "rules.txt")):
        rb += struct.pack("<BBIHB", lev, fl, kinds, name(n), len(parts))
        for p in parts:
            rb += bytes([len(p)]) + bytes(c ^ 0x5C for c in p)
        nr += 1
    nb = b"".join(n.encode() + b"\0" for n in names)
    out = b"HDF1" + struct.pack("<IIIIIII", serial, len(h1), len(h2), len(names), nr, len(nb), len(rb))
    for t in (h1, h2):
        out += b"".join(k + struct.pack("<H", n) for k, n in sorted(t))
    return out + nb + rb, (len(h1), len(h2), nr)


def main():
    f = os.path.join(D, "defs.bin")
    a = sys.argv[1:]
    if a[:1] == ["--publish"]:
        serial = int(a[a.index("--serial") + 1]) if "--serial" in a else None
        b, n = build(serial)
        sys.path.insert(0, os.path.join(HERE, ".."))
        import ed25519_sign
        key = os.environ.get("HAVENDOS_SIGN_KEY", "").strip()
        if not key:
            sys.exit("no HAVENDOS_SIGN_KEY: HavenDOS refuses definitions without a signature")
        sig = ed25519_sign.sign(key, b"havendos-defs-v1\n" + b)
        open(a[1], "wb").write(sig.hex().encode() + b"\n" + b)
        print("signed definitions: %d + %d fingerprints, %d rules" % n)
        return
    b, n = build()
    if a[:1] == ["--check"]:
        if not os.path.exists(f) or open(f, "rb").read() != b:
            sys.exit("defender/defs.bin is not what malware.txt and rules.txt make: run tools/defender/build_defs.py")
        print("defender/defs.bin: ok")
        return
    open(f, "wb").write(b)
    print("defender/defs.bin: %d SHA-1, %d SHA-256, %d rules, %d bytes" % (n + (len(b),)))


if __name__ == "__main__":
    main()
