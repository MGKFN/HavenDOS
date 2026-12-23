#!/usr/bin/env python3
"""blank_disk_09203.py -- install on an EMPTY disk, start it three ways.

v0.9.20.3. A new virtual machine set to UEFI has a disk with nothing on it.
Until 0.9.20.2 the installer gave it an MBR and a BIOS GRUB, and the firmware
answered "No compatible bootloader found". It now gets a GPT, an EFI partition
and loaders for 64-bit UEFI, 32-bit UEFI and BIOS (fs/install.c,
install_blank()).

The disk is SATA, as VMware's is. One install, then the same disk is started
without the ISO by each firmware, all three at once.

Run:  python3 harness/blank_disk_09203.py [iso] [--install-with u64|u32|bios]

The installer and the desktop are pixels, so nothing here reads the screen:
the disk is judged by sgdisk, fsck and mtools, and the three first starts must
end on the same picture. LOOK at it: /tmp/hd_blank_*.png. It should be
"Welcome to HavenDOS".
"""
import os
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu import Qemu                                        # noqa: E402

args = sys.argv[1:]
HOW = "u64"
if "--install-with" in args:
    i = args.index("--install-with"); HOW = args[i + 1]; del args[i:i + 2]
ISO = args[0] if args else os.path.join(os.path.dirname(HERE), "havendos.iso")
IMG = "/tmp/hd_blank.img"
MENU_INSTALL = 3          # "Install to Disk" in isodir/boot/grub/grub.cfg
OVMF = "/usr/share/OVMF/"
FIRMWARE = {"u64":  ("OVMF_CODE_4M.fd", "OVMF_VARS_4M.fd"),
            "u32":  ("OVMF32_CODE_4M.fd", "OVMF32_VARS_4M.fd"),
            "bios": None}

fails = []


def check(what, ok, detail=""):
    print("  %-62s %s" % (what, "ok" if ok else "FAIL"))
    if not ok:
        fails.append(what)
        if detail:
            print("      %s" % detail)


def sh(*cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def machine(fw, img, iso=None):
    extra = []
    if FIRMWARE[fw]:
        code, varsf = FIRMWARE[fw]
        mine = "/tmp/hd_blank_vars_%s.fd" % fw
        shutil.copyfile(OVMF + varsf, mine)
        extra = ["-drive", "if=pflash,format=raw,unit=0,readonly=on,file=" + OVMF + code,
                 "-drive", "if=pflash,format=raw,unit=1,file=" + mine]
    extra += ["-nic", "none", "-device", "ahci,id=ahci",
              "-drive", "if=none,id=d0,format=raw,file=" + img,
              "-device", "ide-hd,drive=d0,bus=ahci.0"]
    return Qemu(iso=iso, mem=1024, boot="d" if iso else "c", gfx=True,
                binary="qemu-system-x86_64", machine="pc",
                sock="/tmp/hd_blank_%s.sock" % fw, extra=extra)


def install():
    if os.path.exists(IMG):
        os.unlink(IMG)
    with open(IMG, "wb") as f:
        f.truncate(8 << 30)
    with machine(HOW, IMG, ISO) as q:
        time.sleep(20)
        for _ in range(MENU_INSTALL):
            q.key("down"); time.sleep(0.4)
        q.key("ret"); time.sleep(38)
        q.key("ret"); time.sleep(4)              # welcome -> the disk
        q.key("ret"); time.sleep(4)              # the only disk -> confirm
        q.shot("/tmp/hd_blank_confirm.png")
        q.type("YES"); time.sleep(0.5)
        q.key("ret"); time.sleep(22)


def judge():
    r = sh("sgdisk", "-v", "-p", IMG).stdout
    check("sgdisk finds no problem in the table", "No problems found" in r, r[:300])
    rows = [l.split() for l in r.splitlines()]
    rows = [p for p in rows if len(p) >= 6 and p[0].isdigit() and p[1].isdigit()]
    check("BIOS boot, EFI and HavenDOS, in that order",
          len(rows) == 3 and rows[0][5] == "EF02" and rows[1][5] == "EF00"
          and "HavenDOS" in rows[2], r[-400:])
    if fails:
        return
    esp = "/tmp/hd_blank_esp.img"
    a, b = int(rows[1][1]), int(rows[1][2])
    sh("dd", "if=" + IMG, "of=" + esp, "bs=512", "skip=%d" % a,
       "count=%d" % (b - a + 1), "status=none")
    check("fsck accepts the EFI partition", sh("fsck.vfat", "-n", esp).returncode == 0)
    for f in ("BOOTX64.EFI", "BOOTIA32.EFI"):
        check("/EFI/BOOT/%s is there" % f,
              sh("mdir", "-i", esp, "::/EFI/BOOT/" + f).returncode == 0)


def start(fw):
    img = "/tmp/hd_blank_%s.img" % fw
    sh("cp", "--sparse=always", IMG, img)
    with machine(fw, img) as q:
        time.sleep(60)
        q.shot("/tmp/hd_blank_%s.png" % fw)
    os.unlink(img)


def main():
    print("Installing on an empty disk, started with", HOW)
    install()
    judge()
    print("Starting that disk with 64-bit UEFI, 32-bit UEFI and BIOS")
    ts = [threading.Thread(target=start, args=(fw,)) for fw in FIRMWARE]
    for t in ts: t.start()
    for t in ts: t.join()
    try:
        pics = [open("/tmp/hd_blank_%s.png" % fw, "rb").read() for fw in FIRMWARE]
    except OSError as e:
        pics = []; print("     ", e)
    check("all three end on the same picture",
          len(pics) == 3 and pics[0] == pics[1] == pics[2])
    print("\nLook at /tmp/hd_blank_confirm.png and /tmp/hd_blank_{u64,u32,bios}.png")
    print("%d check(s) failed" % len(fails) if fails else "all checks passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
