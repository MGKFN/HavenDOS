#!/usr/bin/env python3
"""x64_smoke.py -- the 64-bit kernel boots to a shell and says it is 64-bit.

    python3 harness/x64_smoke.py HavenDOS-<ver>-x64.iso (or the ISO with both kernels)

The gate the Beta workflow (.github/workflows/beta-x64.yml) puts in front
of a publish: GRUB loads the ELF64, boot/boot64.S reaches long mode, the
boot log completes, the shell answers, interrupts and the clock run (the
prompt would not come back without them), and `ver` names the 64-bit
build. Any harness runs against the beta the same way with
HAVENDOS_QEMU=qemu-system-x86_64; this one sets it itself.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ.setdefault("HAVENDOS_QEMU", "qemu-system-x86_64")
import qemu as Q                       # noqa: E402

# GRUB's menu waits a minute; a GitHub runner with no KVM takes far longer
# than a workstation to show it, and keys sent before it is up are lost.
GRUB_WAIT = float(os.environ.get("GRUB_WAIT", "25"))


def boot_to_shell(q):
    time.sleep(GRUB_WAIT)
    q.key("down"); time.sleep(0.5)          # entry 1: Shell Mode
    q.key("ret")
    if q.wait_any(["System ready", "@havendos"], 420)[0] is None:
        raise RuntimeError("the boot log never completed")
    if q.wait_for("admin@havendos", 180) is None:
        q.key("ret")
        if q.wait_for("admin@havendos", 120) is None:
            raise RuntimeError("no shell prompt")
    time.sleep(1.0)

ISO = sys.argv[1] if len(sys.argv) > 1 else "build64/havendos64.iso"
fails = 0


def check(ok, what):
    global fails
    print("  %s  %s" % ("ok  " if ok else "FAIL", what))
    if not ok:
        fails += 1


def main():
    print("the 64-bit kernel in QEMU (%s)" % os.path.basename(ISO))
    Q.kill_stale()
    shots = os.environ.get("SHOTS", "/tmp/x64_smoke")
    os.makedirs(shots, exist_ok=True)
    with Q.Qemu(iso=ISO, mem=1024) as q:
        try:
            boot_to_shell(q)
        except Exception as e:
            # what the screen showed, for the workflow's artifact and log
            q.shot(os.path.join(shots, "boot_failed.ppm"))
            try:
                print(q.screen())
            except Exception as e2:
                print("(screen unreadable: %s)" % e2)
            check(False, "the shell prompt came up (%s)" % e)
            print("\n1 FAILED")
            sys.exit(1)
        check(True, "GRUB loaded the ELF64 and the shell prompt came up")
        q.line("ver"); time.sleep(3)
        s = q.screen()
        check("64-bit x86-64" in s, "`ver` names the 64-bit kernel")
        q.line("cls"); time.sleep(1)
        q.line("dmesg | grep GDT"); time.sleep(3)
        s = q.screen()
        check("64-bit long mode" in s, "the boot log says long mode")
        q.line("cls"); time.sleep(1)
        q.line("mem"); time.sleep(3)
        s = q.screen()
        check("Free:" in s, "`mem` answers")
    print("\n%s" % ("all passed" if not fails else "%d FAILED" % fails))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
