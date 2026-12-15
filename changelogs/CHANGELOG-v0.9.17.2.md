# HavenDOS v0.9.17.2 "Orpheus"

- **The 64-bit beta uses all of the machine's RAM.** RAM above 4 GB is
  mapped at boot (`kernel/hmem.c`), counted in `mem`, `neofetch` and System,
  and the desktop draws its windows, glyphs and wallpaper there, which leaves
  the memory below 4 GB to drivers and disk and network buffers. The boot
  log says `PMM: N MB above 4 GB, mapped (64-bit)`. Checked in QEMU with
  8 GB: `mem` shows 8 GB, and the desktop and `perf bench` work.
- **Joining or leaving the 64-bit beta is one `update`.** The same version
  built for the other architecture now counts as an update (it used to say
  "Same version already installed"), and `update` says it switches kernels
  before asking. On a 32-bit install with a 64-bit processor:
  `update channel beta`, then `update`. Back: `update channel stable`,
  `update` (or `rollback`).
- The 32-bit kernel is otherwise unchanged, except that the boot log now says how much
  RAM above 4 GB it cannot reach.
- The AHCI driver refuses a buffer above 4 GB instead of sending the
  transfer to the wrong address (nothing gives it one).
