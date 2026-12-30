#!/usr/bin/env python3
"""defender_09216.py -- HavenDefender in QEMU (v0.9.21.6), with test files only.

  stick    a stick with the EICAR test file, one in a zip, a program called
           holiday.jpg and three innocent files goes in: found by itself
  live     the test file is written, copied and opened: stopped every time,
           with live protection off it is not
  shield   a Python program that scrambles its files is stopped and they are
           put back; one that only writes its own files goes on
  app      the pages of the window
  installed  (--disk=IMG) an installed system: off and on, restart, put back, updates

  python3 harness/defender_09216.py [havendos.iso] [--only=stick,live] [--port=N] [-i]

No malware is used: EICAR is the file every scanner agrees to find, it does
nothing, and it is put together here from two halves so that no scanner stops
this one. 64-bit: HAVENDOS_QEMU=qemu-system-x86_64. SHOTS=<dir>: pictures."""
import os
import subprocess
import sys
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fixes_0922 as F

A, O, P, W9, X = F.A, F.O, F.P, F.W9, F.X
EICAR = "X5O!P%@AP[4\\PZX54(P^)7CC)7}$EIC" + "AR-STANDARD-ANTIVIRUS-TEST-FILE!$H+H*"
TEXT = "Dear diary, today it rained and I stayed inside to work on my own system.\n"

# scrambles whatever text files lie at the top of the disk: what ransomware
# does, on files this harness made, with a "key" anybody can read
SCRAMBLE = """import haven
print("harmless test: scrambles the text files at the top of this disk")
for n in haven.files():
    if n.upper().endswith(".TXT"):
        d = haven.read("/" + n)
        haven.write("/" + n, bytes([(b + i * 37 + 91) & 255 for i, b in enumerate(d)]))
        print("scrambled", n)
print("done")
"""
HONEST = """import haven
for i in range(12):
    haven.write("/OWN%d.DAT" % i, bytes([(j * 37 + 91 + i) & 255 for j in range(500)]))
for i in range(12):
    haven.remove("/OWN%d.DAT" % i)
haven.write("/OWNLOG.TXT", "fine")
print("done")
"""


# the same in two steps: readable first, then noise
SNEAK = SCRAMBLE.replace("        haven.write(", "        haven.write(\"/\" + n, \"still a text\\n\" * 9)\n        haven.write(", 1)

PUT = """import haven
print(haven.write("%s", "%s" + "%s"))
"""


def files():
    d = os.path.join(O.OUT, "in"); os.makedirs(d, exist_ok=True)
    def put(n, b):
        with open(os.path.join(d, n), "wb") as f:
            f.write(b.encode("latin-1") if isinstance(b, str) else b)
        return os.path.join(d, n)
    pe = bytearray(3000); pe[0:2] = b"MZ"; pe[60] = 64; pe[64:66] = b"PE"
    out = [put("EICAR.COM", EICAR), put("HOLIDAY.JPG", bytes(pe)), put("DIARY.TXT", TEXT * 5), put("HOMEWORK.TXT", "Chapter 1\n" * 40),
           put("TEST.PY", SCRAMBLE), put("HONEST.PY", HONEST)]
    out += [put("PUT%d.PY" % i, PUT % (n, EICAR[:31].replace("\\", "\\\\"), EICAR[31:])) for i, n in ((1, "/bad.com"), (2, "/bad2.com"))]
    z = os.path.join(d, "MAIL.ZIP")
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as f:
        f.writestr("readme.txt", "hello " * 50); f.writestr("invoice/eicar.com", EICAR)
    put("SNEAK.PY", SNEAK)
    return out + [z]


def read(img, n):
    return subprocess.run(["mtype", "-i", img, "::" + n], capture_output=True, text=True, errors="replace").stdout


def on_stick(img):
    return subprocess.run(["mdir", "-b", "-i", img, "::"], capture_output=True, text=True).stdout.upper()


def lines(q, *ls):
    for l in ls:
        q.line(l); time.sleep(1.0)


def off(q):                                             # the stick is scanned as it goes in: not in these
    W9.open_app(q, "terminal", settle=3)


def stick():
    img, vm = X.boot("stick", files=files())
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "stick")
        time.sleep(6)
        d.shot("alert")
        if "-i" in sys.argv:
            O.talk(d)
        else:
            d.play(["esc", "wait1.5"])
            off(q)
            lines(q, "defender", "defender quarantine", "defender quarantine > /USB/Q.TXT", "defender history > /USB/H.TXT")
            d.shot("terminal")
        log = P.klog(q)
    A.check("the stick was looked at by itself", "Memory stick:" in log or "Memory stick" in log, log[-600:])
    left = on_stick(img)
    A.check("the test file and the zip with it are gone from it", "EICAR.COM" not in left and "MAIL.ZIP" not in left, left)
    A.check("what is only suspicious, and what is innocent, stays", all(n in left for n in ("HOLIDAY.JPG", "DIARY.TXT", "HOMEWORK.TXT")), left)
    q_ = read(img, "Q.TXT")
    A.check("both are in quarantine", q_.count("EICAR-Test-File") == 2, q_)
    A.check("nothing crashed", "guard" not in log)


def live():
    img, vm = X.boot("live", files=files())
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "live")
        time.sleep(5); d.play(["esc", "wait1"])
        W9.open_app(q, "terminal", settle=3)
        if "-i" in sys.argv:
            O.talk(d)
        else:
            q.line("python /USB/PUT1.PY"); time.sleep(3); d.shot("written"); d.play(["esc", "wait1"])
            q.line("write /good.txt just some words"); time.sleep(1)
            # the demo's account is a guest: it can't turn anything off, or put anything back
            lines(q, "defender off", "python /USB/PUT2.PY"); time.sleep(2); d.play(["esc", "wait1"])
            lines(q, "defender restore 3", "ls / > /USB/L2.TXT", "defender > /USB/S.TXT", "defender quarantine > /USB/Q1.TXT")
            d.shot("guest")
        log = P.klog(q)
    l2 = read(img, "L2.TXT").upper()
    A.check("the test file is not written, words are", "BAD.COM" not in l2 and "GOOD.TXT" in l2, l2)
    A.check("a guest can't turn the protection off", "BAD2.COM" not in l2 and read(img, "S.TXT").count("  on") == 3, read(img, "S.TXT"))
    A.check("both are in quarantine, and stay there", read(img, "Q1.TXT").count("EICAR-Test-File") == 4, read(img, "Q1.TXT"))
    A.check("nothing crashed", "guard" not in log)


def installed():
    """--disk=<an installed HavenDOS, account demo, password demo1234>. With
    --testkey its kernel trusts the test key (applib_0919.py --key-header), and
    new definitions come from a server here."""
    import applib_0919 as L
    sys.path.insert(0, os.path.join(F.O.ROOT, "tools", "defender"))
    disk = "/tmp/hd_def_%d.img" % A.PORT
    subprocess.check_call(["cp", "--sparse=always", O.opt("disk"), disk])
    subprocess.check_call(["mcopy", "-D", "o", "-i", disk + "@@1M", O.opt("kernel", os.path.join(O.ROOT, "havendos.elf")), "::/BOOT/HAVENDOS.ELF"])
    www = "/tmp/hd_def_www_%d" % A.PORT; os.makedirs(www, exist_ok=True)
    def publish(seed, serial):
        subprocess.check_call([sys.executable, os.path.join(O.ROOT, "tools/defender/build_defs.py"), "--publish", os.path.join(www, "defender.signed"),
                               "--serial", str(serial)], env=dict(os.environ, HAVENDOS_SIGN_KEY=seed), stdout=subprocess.DEVNULL)
    L.PORT = A.PORT + 500; L.serve(www)
    stick_ = os.path.join(O.OUT, "installed.img"); img = O.stick(stick_, files())

    def start(q):
        d = O.Desk(q, "start")
        def signin():                                    # the purple circle with the D
            from PIL import Image
            return Image.open(d.shot("signin")).getpixel((640, 320)) == (191, 90, 242)
        t = time.time()
        while not signin() and time.time() - t < 120: time.sleep(2)
        print("  the sign-in screen after %d s" % (time.time() - t))
        time.sleep(3); q.type("demo1234", settle=0.12); q.key("ret"); time.sleep(9)
        A.check("signed in", not signin())
    vm = F.O.Q.Qemu(iso=None, disk=disk, boot="c", mem=1024, sock="/tmp/hd_qmp_%d.sock" % A.PORT, extra=[
        "-device", "qemu-xhci,id=xhci", "-device", "usb-mouse,bus=xhci.0", "-nic", "user,model=e1000",
        "-drive", "if=none,id=stick,format=raw,file=" + stick_, "-device", "usb-storage,drive=stick,bus=xhci.0"])
    with vm as q:
        start(q); d = O.Desk(q, "installed"); d.shot("desktop")
        d.play(["esc", "wait1"]); W9.open_app(q, "terminal", settle=3)
        lines(q, "defender off", "python /USB/PUT2.PY", "defender on", "cp /bad2.com /bad3.com"); time.sleep(1); d.shot("copied"); d.play(["esc", "wait1"])
        lines(q, "ls / > /USB/L1.TXT", "defender scan /bad2.com"); time.sleep(2); d.play(["esc", "wait1"]); d.shot("scanned")
        lines(q, "ls / > /USB/L2.TXT", "defender quarantine > /USB/Q1.TXT")
        if "--testkey" in sys.argv:
            lines(q, "ifconfig dhcp"); time.sleep(5)
            lines(q, "mkdir /APPS", "echo http://10.0.2.2:%d/ > /APPS/SOURCE" % L.PORT)
            publish("55" * 32, 2027010101); lines(q, "defender update > /USB/U1.TXT"); time.sleep(3)
            publish(L.TEST_SEED, 2025010101); lines(q, "defender update > /USB/U2.TXT"); time.sleep(3)
            publish(L.TEST_SEED, 2027010102); lines(q, "defender update > /USB/U3.TXT"); time.sleep(3)
            d.shot("updated")
        time.sleep(2); q.cmd_qmp("system_reset"); start(q); d.play(["esc", "wait1"]); W9.open_app(q, "terminal", settle=3)
        lines(q, "defender > /USB/S.TXT", "defender quarantine > /USB/Q2.TXT", "defender quarantine")
        n = read(img, "Q1.TXT").count("EICAR-Test-File")
        lines(q, "defender restore %d" % n, "ls / > /USB/L3.TXT", "cat /bad2.com > /USB/BACK.TXT", "defender scan /bad2.com"); time.sleep(2); d.shot("restored")
        lines(q, "ls / > /USB/L4.TXT", "defender delete 1", "defender quarantine > /USB/Q3.TXT", "defender scan full"); time.sleep(30); d.shot("full"); d.play(["esc", "wait1"])
        lines(q, "defender > /USB/S2.TXT")
        log = P.klog(q)
    l1, l2, l3, l4 = (read(img, "L%d.TXT" % i).upper() for i in (1, 2, 3, 4)); q1, q2, q3 = (read(img, "Q%d.TXT" % i) for i in (1, 2, 3))
    A.check("off, the test file is written; on again, a copy of it is not", "BAD2.COM" in l1 and "BAD3.COM" not in l1, l1)
    A.check("a scan of it puts it in quarantine", "BAD2.COM" not in l2 and "bad2.com" in q1, (l2, q1))
    A.check("the quarantine is the same after a restart", q1 and q1 == q2, (q1, q2))
    A.check("put back it is there again, as it was, and allowed", "BAD2.COM" in l3 and "BAD2.COM" in l4 and EICAR in read(img, "BACK.TXT"), (l3, l4, read(img, "BACK.TXT")))
    A.check("deleted for good, it is out of the list", q3.count("-Test-File") == q2.count("-Test-File") - 2, q3)
    A.check("the full scan finds only the stick's HOLIDAY.JPG, a program", " 0 threats, 1 susp" in read(img, "S2.TXT"), read(img, "S2.TXT"))
    print(read(img, "S2.TXT"))
    if "--testkey" in sys.argv:
        A.check("definitions signed by somebody else are refused", "not signed" in read(img, "U1.TXT"), read(img, "U1.TXT"))
        A.check("older ones are not taken", "have the newest" in read(img, "U2.TXT"), read(img, "U2.TXT"))
        A.check("newer ones are", "New definitions" in read(img, "U3.TXT"), read(img, "U3.TXT"))
        A.check("... and are still there after a restart", "2 Jan 2027".replace("2 Jan", "1 Jan") in read(img, "S.TXT"), read(img, "S.TXT"))
    A.check("nothing crashed", "guard" not in log)


def shield():
    img, vm = X.boot("shield", files=files()[2:6] + [os.path.join(O.OUT, "in", "SNEAK.PY")])
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "shield")
        W9.open_app(q, "terminal", settle=3)
        lines(q, *["cp /USB/DIARY.TXT /ONE.TXT", "cp /USB/HOMEWORK.TXT /TWO.TXT", "cp /USB/DIARY.TXT /THREE.TXT", "cp /USB/HOMEWORK.TXT /FOUR.TXT",
                   "cp /USB/TEST.PY /TEST.PY", "cp /USB/HONEST.PY /HONEST.PY", "cls"])
        if "-i" in sys.argv:
            O.talk(d)
        else:
            q.line("python /TEST.PY"); time.sleep(5); d.shot("stopped"); d.play(["esc", "wait1"]); d.shot("terminal")
            lines(q, *["cp /%s.TXT /USB/%s.TXT" % (n, n) for n in ("ONE", "TWO", "THREE", "FOUR")])
            lines(q, "ls / > /USB/L1.TXT", "python /HONEST.PY > /USB/HON.TXT", "cls", "python /HONEST.PY")
            time.sleep(3); d.shot("honest")
            lines(q, "ls / > /USB/L2.TXT", "defender quarantine > /USB/Q.TXT")
            lines(q, "cp /USB/SNEAK.PY /SNEAK.PY", "python /SNEAK.PY"); time.sleep(4); d.shot("sneak"); d.play(["esc", "wait1"])
            lines(q, *["cp /%s.TXT /USB/%s2.TXT" % (n, n) for n in ("ONE", "TWO", "THREE", "FOUR")])
        log = P.klog(q)
    A.check("the shield stopped it", "Ransomware shield stopped" in log, log[-600:])
    A.check("the four files are as they were", [read(img, n + ".TXT") for n in ("ONE", "TWO", "THREE", "FOUR")] == [TEXT * 5, "Chapter 1\n" * 40] * 2,
            [read(img, n + ".TXT")[:40] for n in ("ONE", "TWO", "THREE", "FOUR")])
    A.check("the program is in quarantine", "TEST.PY" not in read(img, "L1.TXT").upper(), read(img, "L1.TXT"))
    A.check("in two steps it is stopped too", [read(img, n + "2.TXT") for n in ("ONE", "TWO", "THREE", "FOUR")] == [TEXT * 5, "Chapter 1\n" * 40] * 2,
            [read(img, n + "2.TXT")[:40] for n in ("ONE", "TWO", "THREE", "FOUR")])
    A.check("the quarantine says what and why", "TEST.PY" in read(img, "Q.TXT").upper() and "Behaviour/Ransomware" in read(img, "Q.TXT"), read(img, "Q.TXT"))
    A.check("a program with files of its own goes on", "OWNLOG.TXT" in read(img, "L2.TXT").upper() and log.count("Ransomware shield") == 2, read(img, "L2.TXT"))
    A.check("nothing crashed", "guard" not in log)


def app():
    img, vm = X.boot("app", files=files())
    with vm as q:
        P.demo_desktop(q); d = O.Desk(q, "app")
        time.sleep(6); d.play(["esc", "wait1"])
        W9.open_app(q, "havendefender", settle=3)
        if "-i" in sys.argv:
            O.talk(d)
        else:
            for n in ("scan", "quarantine", "protection", "history", "overview"):
                d.shot(n); d.play(["tab", "wait0.7"])
        log = P.klog(q)
    A.check("nothing crashed", "guard" not in log)


ALL = {"stick": stick, "live": live, "shield": shield, "app": app, "installed": installed}

if __name__ == "__main__":
    os.makedirs(O.OUT, exist_ok=True); os.makedirs(O.SHOTS, exist_ok=True)
    for n in O.opt("only", "stick,live,shield,app").split(","):
        ALL[n]()
    print("%d/%d passed; pictures in %s" % (sum(A.results), len(A.results), O.SHOTS))
    sys.exit(0 if all(A.results) else 1)
