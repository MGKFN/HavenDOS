# HavenDOS v0.9.18.1 "Hypnos"

- **Fixed: on the HP everything crawled, and only moved when a key was
  pressed.** Switching ACPI on (new in 0.9.18) makes the HP's firmware
  stop the old PC timer (the 8254 PIT) that gives HavenDOS its 1 ms tick,
  because Windows and Linux do not use it. With no tick, a resting
  processor only woke up for a key. HavenDOS now checks that the PIT still
  ticks after ACPI starts, and if it does not, the processor's own APIC
  timer takes over the tick, measured against the processor's clock.
  `irq` says which timer gives the tick; `dmesg | grep timer` says when
  it switched. (Booting with `noacpi` was the workaround.)
- **Fixed: Bluetooth read the card's answers one behind.** On the HP an
  answer was already waiting before the first firmware command, so every
  `bt start` took the answer to the question before ("the card did not
  answer (-5)", or "already in the card" for the wrong section). Anything
  waiting is now dropped before a command, an answer to another command is
  skipped, and each answer is written to the log (`dmesg | grep bt`).
- Updating from 0.9.17 or 0.9.17.1: their updater mistakes the 64-bit
  beta's release for a newer version and refuses it as Beta. Stage the
  update from Windows with the bundle's `update/Update-HavenDOS.cmd`, then
  run `update`. 0.9.17.2 and later are not affected.

Tested in QEMU with the PIT stopped on purpose (`pitstop` on the boot
line): the APIC timer takes over and `harness/power_0918.py` passes 10/10.
`test_bt` now starts with an event already waiting (37 checks).
