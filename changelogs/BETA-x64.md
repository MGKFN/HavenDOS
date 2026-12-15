# HavenDOS 64-bit beta

The same HavenDOS as the Stable release with the same number, built as a
64-bit (x86-64) kernel. It is a **test build**: it is here so the 64-bit
kernel can be tried on real machines long before it becomes the default.

## What is different

- **The kernel runs in 64-bit long mode.** `boot/boot64.S` checks that the
  processor can run 64-bit code, builds 4-level page tables for the low 4 GB
  and switches to long mode before HavenDOS starts. A processor that cannot
  gets a message on screen instead of a reboot loop.
- **Interrupts, task switching and the app guard** have their own 64-bit
  versions (`kernel/idt.c`, `kernel/task.c`, `kernel/appguard.c`). Interrupt
  handlers save the SSE registers, because 64-bit code uses them.
- **Device memory above 4 GB** (the HP's framebuffer, NVMe and Wi-Fi BARs)
  goes through the same window as on 32-bit, now in the long-mode tables.
- `ver`, `neofetch`, the boot screen and the GRUB menu say "64-bit beta".
- Everything else is the same source as the 32-bit kernel.

## What it does not do yet

- **It still uses only the low 4 GB of RAM**, like the 32-bit kernel. Using
  all 16 GB is the next step for the 64-bit line.
- It has been tested in QEMU only. **Not tested on a real machine.**

## How to try it

- **Live, nothing installed:** put the ISO on a Ventoy stick and boot it.
  The installed system on the disk is not touched.
- **Beta channel on an installed HavenDOS:** `update channel beta`, then
  `update`. From the first Stable release after 0.9.17.1, a system on the
  Beta channel with a 64-bit processor takes these 64-bit builds; one on
  Stable never sees them. `update channel stable` and `update` go back to
  the 32-bit Stable release. The previous kernel is kept as
  `/boot/havendos.bak` either way.
