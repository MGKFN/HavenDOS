#!/usr/bin/env python3
"""office_0920.py -- v0.9.20.2: Writer and Sheets in HavenDOS itself.

The apps' .hap files (python3 sdk/hvbuild.py apps/writer apps/sheets) and
a document go on a USB stick with a partition table; HavenDOS starts on
its guest desktop, installs the apps from the stick with `app add`, and
the steps in STEPS are played. What was saved on the stick is taken off it
afterwards and left in OUT for tests/office/check.py.

  python3 harness/office_0920.py [havendos.iso] [--only=writer] [--port=N]

64-bit: HAVENDOS_QEMU=qemu-system-x86_64 (and the same ISO, made with both
kernels, or the 64-bit one). SHOTS=<dir> keeps the pictures."""
import os
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import apps_0920 as P
import qemu as Q
import windows_099 as W9

A = P.A
opt = P.opt
A.PORT = int(opt("port", "18130"))
OUT = os.environ.get("OUT", "/tmp/hd_office_%d" % A.PORT)
SHOTS = os.environ.get("SHOTS", OUT)
W, H = 1280, 800


def stick(path, files):
    """A 128 MB stick: a partition table and one FAT32 partition."""
    n = (127 << 20) // 512
    mbr = bytearray(512)
    mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0x0C, b"\xfe\xff\xff", 2048, n)
    mbr[510:512] = b"\x55\xaa"
    with open(path, "wb") as f:
        f.write(mbr)
        f.truncate(128 << 20)
    img = path + "@@1M"
    subprocess.run(["mformat", "-i", img, "-F", "-v", "SCHOOL", "-T", str(n), "::"], check=True)
    for f in files:
        subprocess.run(["mcopy", "-i", img, f, "::" + os.path.basename(f)], check=True)
    return img


class Desk:
    """The pointer and the keys, in pixels of the screen."""
    def __init__(self, q, name):
        self.q, self.name, self.n = q, name, 0

    def move(self, x, y):
        self.q.cmd_qmp("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / H)}}])
        time.sleep(0.15)

    def btn(self, down, button="left"):
        self.q.cmd_qmp("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": button}}])
        time.sleep(0.12)

    def click(self, x, y, button="left"):
        self.move(x, y); self.btn(True, button); self.btn(False, button); time.sleep(0.4)

    def drag(self, x, y, x2, y2):
        self.move(x, y); self.btn(True)
        for i in range(1, 9):
            self.move(x + (x2 - x) * i / 8, y + (y2 - y) * i / 8)
        self.btn(False); time.sleep(0.4)

    def shot(self, name=None):
        from PIL import Image
        self.n += 1
        f = "/tmp/hd_office_%d.ppm" % A.PORT
        self.q.cmd_qmp("screendump", filename=f); time.sleep(0.3)
        p = os.path.join(SHOTS, "%s-%s.png" % (self.name, name or "%02d" % self.n))
        Image.open(f).convert("RGB").save(p)
        return p

    def play(self, steps):
        for s in steps:
            if isinstance(s, tuple):
                getattr(self, s[0])(*s[1:])
            elif s.startswith("="):                     # text
                self.q.type(s[1:], settle=0.06)
            elif s.startswith("wait"):
                time.sleep(float(s[4:]))
            else:                                       # a key, or ctrl+s
                self.q.key(*s.split("+")); time.sleep(0.25)


STICK = ("click", 318, 268)                             # in the window of Open and Save As
FIRST = ("click", 450, 238)
OK = ("click", 986, 622)
OPEN = ["ctrl+o", "wait1.5", STICK, "wait1", FIRST, OK, "wait2"]
STEPS = {
    # a new document saved on the stick; then the report is opened, a line
    # and a picture come at its end, and it is saved and exported
    "writer": [
        "=Hello from HavenDOS", "ctrl+s", "wait1.5", STICK, "wait0.5", OK, "wait2", ("shot", "new"),
        "ctrl+o", "wait1.5", STICK, "wait1", ("click", 450, 268), OK, "wait2", ("shot", "opened"),
        "ctrl+end", "ret", "=Added in HavenDOS", "ret", ("click", 323, 145), "wait0.5", ("click", 340, 183), "wait1.5", STICK, "wait1", FIRST, OK, "wait1",
        ("shot", "picture"), "ctrl+s", "wait2", "ctrl+p", "wait1.5", OK, "wait2"],
    # the workbook is opened, a mark changed and a formula made with the
    # mouse; it is saved and exported
    "sheets": OPEN + [
        ("shot", "opened"), ("click", 700, 374), "=9.5", "ret", ("click", 700, 562), "==max(", ("drag", 555, 357, 700, 515), ("shot", "formula"), "ret", "ctrl+s", "wait2",
        "ctrl+p", "wait1", ("click", 795, 440), "wait1.5", OK, "wait2"],
}


SAVED = {"writer": ("Document.docx", "report.docx", "report.pdf"), "sheets": ("marks.xlsx", "marks.pdf")}


def check(ids):
    """What came off the stick, read by somebody else's programs."""
    import openpyxl, docx
    if "writer" in ids:
        a = docx.Document(os.path.join(OUT, "Document.docx"))
        A.check("the new document holds what was typed", [p.text for p in a.paragraphs] == ["Hello from HavenDOS"])
        a, b = [docx.Document(os.path.join(d, "report.docx")) for d in (os.path.join(ROOT, "tests", "office"), OUT)]
        ta, tb = [[p.text for p in d.paragraphs] for d in (a, b)]
        A.check("the report kept its text and has the new line", tb[:len(ta)] == ta and "Added in HavenDOS" in tb, tb[-4:])
        A.check("the report has the picture", len(b.inline_shapes) == len(a.inline_shapes) + 1)
        A.check("the report is a PDF", open(os.path.join(OUT, "report.pdf"), "rb").read(5) == b"%PDF-")
    if "sheets" in ids:
        w = openpyxl.load_workbook(os.path.join(OUT, "marks.xlsx"))["Marks"]
        v = openpyxl.load_workbook(os.path.join(OUT, "marks.xlsx"), data_only=True)["Marks"]
        A.check("the mark and the formula are saved", (w["E4"].value, w["E12"].value, v["E12"].value) == (9.5, "=MAX(C3:E10)", 9.5), (w["E4"].value, w["E12"].value, v["E12"].value))
        A.check("what depends on them is worked out", abs(v["F4"].value - 18.8 / 3) < 1e-9 and v["G4"].value == "yes", v["F4"].value)
        A.check("the workbook is a PDF", open(os.path.join(OUT, "marks.pdf"), "rb").read(5) == b"%PDF-")


def run(i):
    """One app, in a HavenDOS of its own: a live one keeps its files in memory, and there isn't room for two."""
    hap = os.path.join(ROOT, "apps", i, "build", i + ".hap")
    docs = [os.path.join(ROOT, "tests", "office", f) for f in ("report.docx", "marks.xlsx", "photo.png")]
    disk = os.path.join(OUT, "stick.img")
    img = stick(disk, [hap] + docs)
    with Q.Qemu(iso=A.ISO, mem=512, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=[
            "-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0",
            "-drive", "if=none,id=stick,format=raw,file=" + disk, "-device", "usb-storage,drive=stick,bus=xhci.0"]) as q:
        P.demo_desktop(q)
        W9.open_app(q, "terminal", settle=3.0)
        q.line("app add /USB/%s.HAP" % i.upper()); time.sleep(4); q.key("y"); time.sleep(0.3); q.key("ret"); time.sleep(5)
        log = P.klog(q)
        A.check("%s installs from the stick" % i, "installed %s " % i in log, log[-500:])
        d = Desk(q, i)
        W9.open_app(q, "terminal", settle=2.0)
        q.line("cls"); q.line("app open " + i); time.sleep(4)
        d.shot("open")
        if "-i" in sys.argv:
            talk(d)
        else:
            d.play(STEPS[i])
        d.shot("end")
        log = P.klog(q)
        A.check("%s runs" % i, "applib: run %s " % i in log and "faulted" not in log and "%s stopped" % i not in log, log[-800:])
        time.sleep(3)
    for f in SAVED[i]:                                     # only what this app wrote: the other one's stick has the documents as they were
        subprocess.run(["mcopy", "-n", "-o", "-i", img, "::" + f, OUT])


def main():
    ids = [i for i in opt("only", "writer,sheets").split(",") if i]
    os.makedirs(OUT, exist_ok=True); os.makedirs(SHOTS, exist_ok=True)
    for i in ids:
        run(i)
    if "-i" not in sys.argv:
        check(ids)
    print("%d/%d passed; files and pictures in %s" % (sum(A.results), len(A.results), OUT))
    sys.exit(0 if all(A.results) else 1)


def talk(d):
    """-i: steps from the file OUT/do, one Python tuple or string a line,
    each time that file appears; "quit" goes on."""
    f = os.path.join(OUT, "do")
    while True:
        if not os.path.exists(f):
            time.sleep(0.3); continue
        time.sleep(0.1)
        lines = [l.strip() for l in open(f) if l.strip()]
        os.rename(f, f + "ne")
        for l in lines:
            if l == "quit":
                return
            d.play([eval(l) if l[0] == "(" else l])
        open(os.path.join(OUT, "ready"), "w").write("ok")


if __name__ == "__main__":
    main()
