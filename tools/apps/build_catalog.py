#!/usr/bin/env python3
"""tools/apps/build_catalog.py -- the App Library's catalogue (v0.9.19).

Reads every app in apps/<id>/ (app.json, its program, icon.png and any
other files), checks it, and writes into OUT:

    catalog.txt          what the App Library lists (format below)
    catalog.sig          128 hex digits: Ed25519 over
                         b"havendos-apps-v1\\n" + catalog.txt
                         with the release key (HAVENDOS_SIGN_KEY), when set
    catalog.signed       those 128 digits, a newline, then catalog.txt: what
                         HavenDOS reads from 0.9.20 on. GitHub caches every
                         file on its own, so for some minutes after a publish
                         the pair above, which 0.9.19 reads, may not match.
    <id>-<version>.hap   the app's files in one package
    <id>.png             its icon, 128x128

    python3 tools/apps/build_catalog.py OUT [--check]

--check only validates (pull requests): nothing is signed.

Three kinds of package ("kind" in app.json, v0.9.20):
    python     the files as they are; "main" is a .py (the default)
    native     src/ is built here with sdk/hvbuild.py, for 32 and 64-bit;
               src/ itself is not in the package
    firmware   .bin files for a driver, installed into /FIRMWARE

The App Library (shell/applib.c) trusts only a catalogue signed by the key
in include/update_key.h, and only packages and icons whose size and
SHA-512 the catalogue gives. The message starts "havendos-apps-v1", which
no kernel update's signed message does ("havendos-update-v1"), so neither
signature can stand in for the other.

catalog.txt, one "key value" a line:

    havendos-apps 1
    serial 1766331000
    app hello
    name Hello
    version 1.0.0
    author Kyan
    category Apps
    summary One line for the list
    desc A line of the description (repeated)
    perm net
    kind native                       (none: python)
    opens png bmp                     (file types; firmware: its .bin files)
    min 0.9.19
    main main.py
    size 1234
    sha512 <128 hex>
    pkg hello-1.0.0.hap
    icon hello.png
    iconsize 5678
    iconsha <128 hex>
    end

A .hap: "HAP1\\n", then for every file "F <size> <name>\\n" and its bytes,
then "E\\n".
"""
import hashlib
import json
import os
import re
import struct
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
APPS = os.path.join(ROOT, "apps")
sys.path.insert(0, os.path.join(ROOT, "sdk"))

ID_RE = re.compile(r"^[a-z][a-z0-9]{0,7}$")              # a folder name on FAT16 too
FILE_RE = re.compile(r"^[a-z0-9_-]{1,8}(\.[a-z0-9]{1,3})?$")  # 8.3, lower case
VER_RE = re.compile(r"^\d+(\.\d+){0,3}$")
CATS = ("Apps", "Games", "Media", "System", "Drivers")
KINDS = ("python", "native", "firmware")
PERMS = ("net",)
MAX_APP = 40 * 1024 * 1024


class Bad(Exception):
    pass


def png_size(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise Bad("icon.png is not a PNG")
    return struct.unpack(">II", data[16:24])


def one_line(s, what, n):
    s = str(s).strip()
    if not s or "\n" in s or "\r" in s:
        raise Bad("%s: one line, not empty" % what)
    if len(s) > n:
        raise Bad("%s: %d characters at most" % (what, n))
    if any(ord(c) < 32 or ord(c) > 126 for c in s):
        raise Bad("%s: plain ASCII only for now" % what)
    return s


def icon_128(data):
    """The icon at 128x128 (box filter), as a PNG. Needs Pillow."""
    from PIL import Image
    import io
    im = Image.open(io.BytesIO(data)).convert("RGBA")
    if im.size != (128, 128):
        im = im.resize((128, 128), Image.LANCZOS)
    out = io.BytesIO()
    im.save(out, "PNG")
    return out.getvalue()


def load_app(aid):
    d = os.path.join(APPS, aid)
    if not ID_RE.match(aid):
        raise Bad("folder name: 1-8 letters/digits, lower case, starting with a letter")
    try:
        meta = json.load(open(os.path.join(d, "app.json"), encoding="utf-8"))
    except Exception as e:
        raise Bad("app.json: %s" % e)
    a = {"id": aid}
    a["name"] = one_line(meta.get("name", ""), "name", 24)
    a["version"] = one_line(meta.get("version", ""), "version", 15)
    if not VER_RE.match(a["version"]):
        raise Bad("version: numbers and dots, like 1.0.2")
    a["author"] = one_line(meta.get("author", ""), "author", 32)
    a["category"] = one_line(meta.get("category", "Apps"), "category", 12)
    if a["category"] not in CATS:
        raise Bad("category: one of " + ", ".join(CATS))
    a["summary"] = one_line(meta.get("summary", ""), "summary", 60)
    desc = meta.get("description", "")
    if isinstance(desc, str):
        desc = desc.split("\n")
    a["desc"] = [one_line(l, "description line", 200) for l in desc if str(l).strip()][:20]
    perms = meta.get("permissions", [])
    for p in perms:
        if p not in PERMS:
            raise Bad("permissions: only " + ", ".join(PERMS))
    a["perms"] = sorted(set(perms))
    a["min"] = one_line(meta.get("min_havendos", "0.9.19.1"), "min_havendos", 15)
    a["kind"] = meta.get("kind", "python")
    if a["kind"] not in KINDS:
        raise Bad("kind: one of " + ", ".join(KINDS))
    if (a["kind"] == "firmware") != (a["category"] == "Drivers"):
        raise Bad("category Drivers is for firmware packages, and only them")
    if a["kind"] != "python" and vernum(a["min"]) < (0, 9, 20):
        raise Bad("min_havendos: %s packages need 0.9.20" % a["kind"])
    a["main"] = meta.get("main", "main.py") if a["kind"] == "python" else "app32.hx"
    a["opens"] = meta.get("opens", [])
    if any(not re.match(r"^[a-z0-9]{1,4}$", o) for o in a["opens"]) or len(" ".join(a["opens"])) > 31:
        raise Bad("opens: file endings like [\"png\", \"bmp\"], 31 characters in all")
    files = {}
    for f in sorted(os.listdir(d)):
        p = os.path.join(d, f)
        if f == "app.json":
            continue
        if f in ("src", "build") and os.path.isdir(p) and a["kind"] == "native":
            continue
        if os.path.isdir(p):
            raise Bad("%s: no folders inside an app (yet)" % f)
        if not FILE_RE.match(f):
            raise Bad("%s: file names are 8.3, lower case (like main.py, game.py, tiles.png)" % f)
        if f in ("data", "data.py"):
            # the app's own files go in a folder DATA beside it; on an
            # installed disk (FAT) that is the same name, and "import data"
            # finds the folder
            raise Bad("%s: another name, DATA is the folder for what the app saves" % f)
        files[f] = open(p, "rb").read()
    if a["kind"] == "native":
        import hvbuild
        try:
            files.update(hvbuild.build(d, os.path.join(d, "build"), quiet=True))
        except hvbuild.BuildError as e:
            raise Bad(str(e))
    elif a["kind"] == "firmware":
        fw = sorted(f[:-4] for f in files if f.endswith(".bin"))
        if not fw or len(" ".join(fw)) > 31:
            raise Bad("a firmware package holds one to three .bin files")
        a["opens"], a["main"] = fw, fw[0] + ".bin"
    elif a["main"] not in files or not a["main"].endswith(".py"):
        raise Bad("main %s: no such .py file" % a["main"])
    if "icon.png" not in files:
        raise Bad("icon.png: every app needs one (256x256 PNG)")
    w, h = png_size(files["icon.png"])
    if w != h or w < 64:
        raise Bad("icon.png: square, 64x64 or bigger (256x256 recommended)")
    for f, b in files.items():
        if f.endswith(".py"):
            try:
                compile(b.decode("utf-8"), f, "exec")
            except Exception as e:
                raise Bad("%s: %s" % (f, e))
    if sum(len(b) for b in files.values()) > MAX_APP:
        raise Bad("an app is 40 MB at most")
    if a.get("kind", "python") == "python" and sum(len(b) for b in files.values()) > 4 * 1024 * 1024:
        raise Bad("a Python app is 4 MB at most")
    a["files"] = files
    return a


def vernum(v):
    return tuple(int(x) for x in v.split("."))


def hap(files):
    out = [b"HAP1\n"]
    for f in sorted(files):
        out.append(b"F %d %s\n" % (len(files[f]), f.encode()))
        out.append(files[f])
    out.append(b"E\n")
    return b"".join(out)


def main():
    args = [x for x in sys.argv[1:] if not x.startswith("--")]
    check = "--check" in sys.argv
    if len(args) != 1:
        sys.exit(__doc__)
    out = args[0]
    os.makedirs(out, exist_ok=True)
    apps, bad = [], 0
    for aid in sorted(os.listdir(APPS)):
        if not os.path.isdir(os.path.join(APPS, aid)):
            continue
        try:
            apps.append(load_app(aid))
            print("ok   %s" % aid)
        except Bad as e:
            print("BAD  %s: %s" % (aid, e))
            bad += 1
    if bad:
        sys.exit("%d app(s) need fixing" % bad)

    lines = ["havendos-apps 1", "serial %d" % int(os.environ.get("APPS_SERIAL", time.time()))]
    for a in apps:
        pkg = hap(a["files"])
        pname = "%s-%s.hap" % (a["id"], a["version"])
        open(os.path.join(out, pname), "wb").write(pkg)
        try:
            icon = icon_128(a["files"]["icon.png"])
        except ImportError:
            icon = a["files"]["icon.png"]
        iname = "%s.png" % a["id"]
        open(os.path.join(out, iname), "wb").write(icon)
        lines += ["app " + a["id"], "name " + a["name"], "version " + a["version"],
                  "author " + a["author"], "category " + a["category"], "summary " + a["summary"]]
        lines += ["desc " + l for l in a["desc"]]
        lines += ["perm " + p for p in a["perms"]]
        if a["kind"] != "python":
            lines += ["kind " + a["kind"]]
        if a["opens"]:
            lines += ["opens " + " ".join(a["opens"])]
        lines += ["min " + a["min"], "main " + a["main"],
                  "size %d" % len(pkg), "sha512 " + hashlib.sha512(pkg).hexdigest(), "pkg " + pname,
                  "icon " + iname, "iconsize %d" % len(icon), "iconsha " + hashlib.sha512(icon).hexdigest(),
                  "end"]
    cat = ("\n".join(lines) + "\n").encode()
    open(os.path.join(out, "catalog.txt"), "wb").write(cat)
    print("catalog: %d app(s), %d bytes" % (len(apps), len(cat)))

    seed = os.environ.get("HAVENDOS_SIGN_KEY", "").strip()
    if check or not seed:
        print("not signed" + (" (--check)" if check else " (no HAVENDOS_SIGN_KEY)"))
        return
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import ed25519_sign
    sig = ed25519_sign.sign(seed, b"havendos-apps-v1\n" + cat)
    open(os.path.join(out, "catalog.sig"), "w").write(sig.hex() + "\n")
    open(os.path.join(out, "catalog.signed"), "wb").write(sig.hex().encode() + b"\n" + cat)
    print("signed")


if __name__ == "__main__":
    main()
