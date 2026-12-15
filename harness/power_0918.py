#!/usr/bin/env python3
"""power_0918.py -- 0.9.18: battery, lid, power key, sleep, interrupts.

QEMU has no battery and no lid, so this hands it an SSDT (-acpitable)
with a PNP0C0A battery (6000 mWh full, 4200 left, 1000 mW draw), an
ACPI0003 charger that says "unplugged" and a PNP0C0D lid that says
"open". uACPI loads QEMU's own DSDT and that table together, the way it
loads the HP's DSDT and its SSDTs.

  1. `irq` -- the local APIC is on and the xHCI controller signals by MSI
     (a USB tablet on qemu-xhci makes it interrupt at least once)
  2. `battery` -- 70%, on battery, about 4 h 12 min left
  3. `power` -- the lid is open, no charger, the settings
  4. `sleep` -- the screen goes black; a key wakes it, and it says so
  5. the power key (QEMU `system_powerdown`, the ACPI fixed power button)
     puts it to sleep too, and a key wakes it again
  6. idle: QEMU's own CPU time while HavenDOS sits at the prompt, which
     drops when the processor halts between ticks

Run:  python3 harness/power_0918.py [iso]
      HAVENDOS_QEMU=qemu-system-x86_64 python3 harness/power_0918.py build64/havendos-x64.iso
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu as Q                                        # noqa: E402
from mouse_apps import boot_to_shell                    # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "havendos.iso")
WORK = "/tmp/hd_pwr0918"
results = []

ASL = r'''
DefinitionBlock ("", "SSDT", 2, "HAVEN", "PWRTEST", 1)
{
    Scope (\_SB)
    {
        Device (BAT0)
        {
            Name (_HID, EisaId ("PNP0C0A"))
            Name (_UID, 1)
            Method (_STA, 0) { Return (0x1F) }
            Method (_BIF, 0)
            {
                Return (Package () { 1, 6000, 6000, 1, 12000, 600, 300, 10, 10,
                                     "TEST BAT", "0001", "LION", "HavenDOS" })
            }
            Method (_BST, 0) { Return (Package () { 1, 1000, 4200, 12000 }) }
        }
        Device (ADP1)
        {
            Name (_HID, "ACPI0003")
            Method (_PSR, 0) { Return (0) }
            Method (_STA, 0) { Return (0x0F) }
        }
        Device (LID0)
        {
            Name (_HID, EisaId ("PNP0C0D"))
            Method (_LID, 0) { Return (1) }
            Method (_STA, 0) { Return (0x0F) }
        }
    }
}
'''


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-1500:].replace("\n", "\n          "))
    return ok


def ssdt():
    os.makedirs(WORK, exist_ok=True)
    src = os.path.join(WORK, "pwr.asl")
    open(src, "w").write(ASL)
    subprocess.run(["iasl", "-p", os.path.join(WORK, "pwr"), src], check=True, capture_output=True)
    return os.path.join(WORK, "pwr.aml")


def dark(q):
    """True when the screen is (all but) black."""
    p = os.path.join(WORK, "dark.ppm")
    q.shot(p); time.sleep(0.4)
    d = open(p, "rb").read()
    # P6 header: three lines, then the pixels
    off = 0
    for _ in range(3):
        off = d.index(b"\n", off) + 1
    px = d[off:]
    lit = sum(1 for i in range(0, len(px), 97) if px[i] > 40)
    return lit < len(px) // 97 // 200


def cpu_seconds(q):
    with open("/proc/%d/stat" % q.proc.pid) as f:
        v = f.read().rsplit(")", 1)[1].split()
    return (int(v[11]) + int(v[12])) / os.sysconf("SC_CLK_TCK")


def main():
    if not shutil_which("iasl"):
        sys.exit("needs iasl (acpica-tools)")
    print("0.9.18: battery, lid, power key, sleep, MSI (QEMU + a test SSDT)")
    aml = ssdt()
    Q.kill_stale()
    extra = ["-acpitable", "file=" + aml,
             "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0"]
    with Q.Qemu(iso=ISO, mem=512, extra=extra) as q:
        boot_to_shell(q)

        q.line("cls"); time.sleep(1)
        q.line("irq"); time.sleep(2)
        s = q.screen()
        check("`irq`: the local APIC is on", "local APIC    on" in s, s)
        xl = [l for l in s.splitlines() if "xHCI" in l and "vector" in l]
        n = int(xl[0].split()[3]) if xl and xl[0].split()[3].isdigit() else -1
        check("... and xHCI interrupts by MSI (%d so far)" % n, n > 0, s)

        q.line("cls"); time.sleep(1)
        q.line("battery"); time.sleep(3)
        s = q.screen()
        check("`battery`: 70%, on battery", "Battery 70%, on battery" in s, s)
        check("... about 4 h 12 min left", "4 h 12 min" in s, s)

        q.line("cls"); time.sleep(1)
        q.line("power"); time.sleep(3)
        s = q.screen()
        print("          " + "\n          ".join(l.rstrip() for l in s.splitlines() if l.strip())[:1500])
        check("`power`: the lid is open", "lid" in s.lower() and "open" in s.lower(), s)

        q.line("cls"); time.sleep(1)
        q.line("sleep"); time.sleep(4)
        check("`sleep`: the screen goes black", dark(q))
        time.sleep(2)
        q.key("spc"); time.sleep(4)
        s = q.screen()
        check("... a key wakes it", not dark(q) and ("Awake" in s or "password" in s.lower()), s)
        if "password" in s.lower():
            q.line("Admin@123"); time.sleep(3)

        q.line("cls"); time.sleep(1)
        q.hmp("system_powerdown"); time.sleep(4)
        check("the power key puts it to sleep", dark(q))
        q.key("spc"); time.sleep(4)
        s = q.screen()
        check("... and a key wakes it again", not dark(q), s)
        if "password" in s.lower():
            q.line("Admin@123"); time.sleep(3)

        q.line("cls"); time.sleep(3)
        c0 = cpu_seconds(q); time.sleep(10); c1 = cpu_seconds(q)
        print("          idle at the prompt: QEMU used %.1f s of CPU in 10 s" % (c1 - c0))
        q.line("power"); time.sleep(2)
        s = q.screen()
        check("it counted the sleeps", "2 time(s)" in s, s)

    print("\n%d/%d passed" % (sum(results), len(results)))
    return 0 if all(results) else 1


def shutil_which(x):
    import shutil
    return shutil.which(x)


if __name__ == "__main__":
    sys.exit(main())
