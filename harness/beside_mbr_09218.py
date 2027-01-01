#!/usr/bin/env python3
"""beside_mbr_09218.py -- install beside "Windows" on an old-style (MBR) disk.

v0.9.21.8. The disk is laid out like Code_viberzz's PC (30 Dec 2026): 465.76
GB with System Reserved (active), C:, 32 GB free and Recovery. Windows itself
can't be here, so its start is played by small programs of our own that do what
Windows' do: the MBR moves itself away, finds the active partition in its own
copy of the table and starts that; the partition's first sector then says on
the serial port that it runs, and with which drive number.

  1. the installer adds HavenDOS; every sector that belongs to Windows is
     compared before and after
  2. the disk starts HavenDOS (picture), "Windows" from the menu, and
     "Windows" by itself when nothing is chosen
  3. the HavenDOS partition is deleted: "Windows" still starts
  4. the same disk as the PC's second one, behind a disk with a FAT32 volume of
     somebody's: HavenDOS still finds its own

That HavenDOS runs is read from its log in the machine's memory: lines that are
put together while it runs, so a kernel that is only loaded doesn't have them.

Run:  python3 harness/beside_mbr_09218.py [iso] [--uefi] [--keep] [--x64]
Pictures: /tmp/hd_mbr/*.png. LOOK at them.
"""
import errno
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu import Qemu                                        # noqa: E402

args = [a for a in sys.argv[1:] if not a.startswith("--")]
UEFI, KEEP = "--uefi" in sys.argv, "--keep" in sys.argv
ISO = args[0] if args else os.path.join(os.path.dirname(HERE), "havendos.iso")
W = os.environ.get("HD_WORK", "/tmp/hd_mbr")
IMG = W + "/disk.img"
MENU_INSTALL = 3
DISK, SR, SR_N, C1, C_N = 976773168, 2048, 102400, 104448, 908421120
FREE, FREE_N, REC, REC_N = C1 + C_N, 67108864, C1 + C_N + 67108864, 1118208
fails = []

MBR = r"""
bits 16
org 0x600
  cli
  xor ax,ax
  mov ss,ax
  mov sp,0x7c00
  mov ds,ax
  mov es,ax
  sti
  cld
  mov si,0x7c00
  mov di,0x600
  mov cx,256
  rep movsw
  jmp 0:next
next:
  mov si,0x7be
  mov cx,4
.l: cmp byte [si],0x80
  je .go
  add si,16
  loop .l
  int 0x18
.go:
  mov eax,[si+8]
  mov [dap+8],eax
  push si
  mov si,dap
  mov ah,0x42
  int 0x13
  pop si
  jc $
  jmp 0:0x7c00
dap: db 16,0
  dw 1,0x7c00,0
  dq 0
  db "Invalid partition table",0,"Error loading operating system",0,"Missing operating system",0
times 440-($-$$) db 0
"""
VBR = r"""
bits 16
org 0x7c00
  jmp short s
  nop
  db "NTFS    "
times 0x54-($-$$) db 0
s: xor ax,ax
  mov ds,ax
  mov al,dl
  mov bx,hex
  mov cl,4
  shr al,cl
  xlatb
  mov [dlt],al
  mov al,dl
  and al,15
  xlatb
  mov [dlt+1],al
  mov si,msg
.p: lodsb
  or al,al
  jz $
  mov bl,al
  mov dx,0x3f8
  out dx,al
  mov ah,0x0e
  mov bx,7
  int 0x10
  jmp .p
hex: db "0123456789ABCDEF"
msg: db 13,10,"THE OLD WINDOWS STARTED, DL="
dlt: db "??",13,10,0
  db "BOOTMGR is missing"
times 510-($-$$) db 0
  dw 0xaa55
"""


def check(what, ok, detail=""):
    print("  %-66s %s" % (what, "ok" if ok else "FAIL"))
    if not ok:
        fails.append(what)
        if detail:
            print("      %s" % detail)


def asm(src):
    a, b = W + "/x.asm", W + "/x.bin"
    open(a, "w").write(src)
    subprocess.run(["nasm", "-f", "bin", "-o", b, a], check=True)
    return open(b, "rb").read()


def make_disk():
    mbr = bytearray(512)
    mbr[:440] = asm(MBR)
    mbr[440:444] = b"\x0d\xf0\xde\xc0"
    for i, (act, ty, first, n) in enumerate([(0x80, 7, SR, SR_N), (0, 7, C1, C_N), (0, 0x27, REC, REC_N)]):
        struct.pack_into("<B3sB3sII", mbr, 446 + 16 * i, act, b"\xfe\xff\xff", ty, b"\xfe\xff\xff", first, n)
    mbr[510:] = b"\x55\xaa"
    vbr = asm(VBR)
    with open(IMG, "wb") as f:
        f.truncate(DISK * 512)
        f.seek(0); f.write(mbr)
        f.write(os.urandom(512 * 60))                 # somebody else's, sectors 1 to 60
        for first, n in ((SR, SR_N), (C1, C_N), (REC, REC_N)):
            for at in (0, n // 3, n - 256):
                f.seek((first + at) * 512); f.write(os.urandom(512 * 256))
            f.seek(first * 512); f.write(vbr)
    return bytes(mbr)


def windows_hash():
    """Everything outside sector 0, 1024 to 2047 and the free space."""
    h = hashlib.sha256()
    with open(IMG, "rb") as f:
        fd = f.fileno()
        for a, b in ((1, 1024), (2048, FREE), (REC, DISK)):
            pos, end = a * 512, b * 512
            while pos < end:
                try:
                    pos = os.lseek(fd, pos, os.SEEK_DATA)
                except OSError as e:
                    if e.errno != errno.ENXIO:         # ENXIO: only a hole from here on
                        raise
                    break
                if pos >= end:
                    break
                hole = min(os.lseek(fd, pos, os.SEEK_HOLE), end)
                while pos < hole:
                    d = os.pread(fd, min(1 << 20, hole - pos), pos)
                    for i in range(0, len(d), 4096):   # a block of zeroes counts as a hole
                        if d[i:i + 4096].strip(b"\0"):
                            h.update(struct.pack("<Q", pos + i)); h.update(d[i:i + 4096])
                    pos += len(d)
    return h.hexdigest()


def machine(name, img, iso=None, first=None):
    extra = ["-nic", "none", "-serial", "file:%s/%s.txt" % (W, name), "-device", "ahci,id=ahci",
             "-drive", "if=none,id=d0,format=raw,file=" + img,
             "-device", "ide-hd,drive=d0,bus=ahci.%d%s" % (1 if first else 0, ",bootindex=1" if first else "")]
    if first:
        extra += ["-drive", "if=none,id=d1,format=raw,file=" + first, "-device", "ide-hd,drive=d1,bus=ahci.0"]
    if UEFI and iso:
        shutil.copyfile("/usr/share/OVMF/OVMF_VARS_4M.fd", W + "/vars.fd")
        extra += ["-drive", "if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
                  "-drive", "if=pflash,format=raw,unit=1,file=" + W + "/vars.fd"]
    return Qemu(iso=iso, mem=1024, boot="d" if iso else "c", gfx=True, binary="qemu-system-x86_64",
                machine="pc", sock="%s/%s.sock" % (W, name), extra=extra)


def shot(q, name):
    p = "%s/%s.ppm" % (W, name)
    q.shot(p); time.sleep(0.6)
    subprocess.run(["python3", "-c", "import sys;from PIL import Image;Image.open(sys.argv[1]).save(sys.argv[2])",
                    p, p[:-3] + "png"])
    if os.path.exists(p[:-3] + "png"):
        os.unlink(p)


def install():
    with machine("install", IMG, ISO) as q:
        time.sleep(20 if UEFI else 9)
        for _ in range(MENU_INSTALL):
            q.key("down"); time.sleep(0.3)
        q.key("ret"); time.sleep(38 if UEFI else 30)
        shot(q, "1-welcome"); q.key("ret"); time.sleep(3)
        shot(q, "2-disk");    q.key("ret"); time.sleep(3)
        shot(q, "3-keep");    q.key("ret"); time.sleep(3)
        shot(q, "4-plan");    q.key("pgdn"); time.sleep(2)
        shot(q, "4-plan-end"); q.key("ret"); time.sleep(3)
        q.key("ret"); time.sleep(2)                     # without YES: says what to do
        shot(q, "5-confirm")
        q.type("YES"); time.sleep(0.5); q.key("ret")
        for _ in range(60):
            time.sleep(3)
            with open(IMG, "rb") as f:
                if f.read(512)[446 + 48 + 4] == 0x1C:
                    break
        time.sleep(3); shot(q, "6-done")


def serial(name):
    try:
        return open("%s/%s.txt" % (W, name), "rb").read().decode("latin1")
    except OSError:
        return ""


logs = {}


def start(*a):
    try:
        start_(*a)
    except Exception as e:                             # a thread's own error is seen by nobody
        check("the PC of %s ran" % a[0], False, repr(e))


def start_(name, keys, secs, img, before=5, first=None):
    if os.path.exists("%s/%s.txt" % (W, name)):
        os.unlink("%s/%s.txt" % (W, name))             # of a run before this one
    with machine(name, img, first=first) as q:
        time.sleep(before)
        shot(q, name + "-menu")
        for k in keys:
            q.key(k); time.sleep(0.4)
        time.sleep(secs)
        shot(q, name)
        if name.startswith("7"):
            p = "%s/%s.mem" % (W, name)
            q.cmd_qmp("pmemsave", val=0, size=1 << 30, filename=p)
            with open(p, "rb") as f:
                logs[name] = sorted(set(re.findall(rb"(?:boot menu: the boot disk has|vfs: the system is on disk [0-9])[ -~]*", f.read())))
            os.unlink(p)


def data_disk(path):
    """A disk with one FAT32 volume that has nothing to do with HavenDOS."""
    with open(path, "wb") as f:
        f.truncate(200 << 20)
        f.seek(446); f.write(struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0x0C, b"\xfe\xff\xff", 2048, 407552))
        f.seek(510); f.write(b"\x55\xaa")
    subprocess.run(["mkfs.fat", "-F", "32", "-n", "PHOTOS", "--offset=2048", path, "203776"], check=True, stdout=subprocess.DEVNULL)


def main():
    os.makedirs(W, exist_ok=True)
    old = make_disk()
    h0 = windows_hash()
    start("0-before", [], 3, IMG)
    check("the stand-in for Windows starts before anything is done", "STARTED, DL=80" in serial("0-before"))
    install()
    s0 = open(IMG, "rb").read(2048 * 512)
    check("the partition is in the table", s0[446 + 48 + 4] == 0x1C)
    check("Windows' three entries and its disk signature are the same", s0[440:446 + 48] == old[440:446 + 48])
    check("the old sector 0 is in sector 2046", s0[2046 * 512:2047 * 512] == old)
    check("every sector of Windows is the same", windows_hash() == h0)
    if fails:
        return 1
    first, n = struct.unpack_from("<II", s0, 446 + 48 + 8)
    check("and HavenDOS is inside the free space", first >= FREE and first + n <= REC, "%d %d" % (first, n))
    gone = W + "/gone.img"
    subprocess.run(["cp", "--sparse=always", IMG, gone], check=True)
    with open(gone, "r+b") as f:
        f.seek(446 + 48); f.write(bytes(16))           # what Disk Management does
        f.seek(first * 512); f.write(bytes(512 * 64))
    imgs = {}
    for k in ("7-haven", "7-second", "8-windows", "9-nothing"):
        imgs[k] = W + "/" + k + ".img"
        subprocess.run(["cp", "--sparse=always", IMG, imgs[k]], check=True)
    photos = W + "/photos.img"
    data_disk(photos)
    h1 = hashlib.sha256(open(photos, "rb").read()).digest()
    ts = [threading.Thread(target=start, args=a) for a in (
        ("7-haven", ["up", "ret"], 60, imgs["7-haven"]), ("7-second", ["up", "ret"], 60, imgs["7-second"], 5, photos), ("8-windows", ["down", "up", "ret"], 5, imgs["8-windows"]),
        ("9-nothing", [], 14, imgs["9-nothing"]), ("10-deleted", [], 8, gone))]
    for t in ts: t.start()
    for t in ts: t.join()
    check("chosen in the menu, Windows starts from the right drive", "STARTED, DL=80" in serial("8-windows"), serial("8-windows"))
    check("with nothing chosen it starts by itself", "STARTED, DL=80" in serial("9-nothing"), serial("9-nothing"))
    check("with the HavenDOS partition deleted it starts too", "STARTED, DL=80" in serial("10-deleted"), serial("10-deleted"))
    check("and starting HavenDOS doesn't start Windows", "STARTED" not in serial("7-haven"))
    check("HavenDOS runs, from its own volume", any(b"boot menu: the boot disk has" in x for x in logs.get("7-haven", [])), logs.get("7-haven"))
    got = logs.get("7-second", [])
    check("as the second disk it runs from its own volume too", any(b"boot menu: the boot disk has" in x for x in got)
          and any(b"is on disk 1, not on disk 0" in x for x in got), got)
    check("and the first disk is what it was", hashlib.sha256(open(photos, "rb").read()).digest() == h1)
    os.unlink(photos)
    for f in list(imgs.values()) + [gone] + ([] if KEEP else [IMG]):
        os.unlink(f)
    print("\nLook at %s/*.png\n%s" % (W, "%d check(s) failed" % len(fails) if fails else "all checks passed"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
