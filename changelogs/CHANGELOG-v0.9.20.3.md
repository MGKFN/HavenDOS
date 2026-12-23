# HavenDOS v0.9.20.3 "Dionysus" — starts everywhere, hears every click

Released 24 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

## Installing

- **HavenDOS now starts with UEFI after an install on an empty disk**, such
  as a new virtual machine's. The same disk also starts with a BIOS. Disks
  that already hold something are treated as before.
- The boot menu no longer picks Windows on a computer without Windows.
- The ISO starts on 32-bit UEFI too.

## Fixed

- **Short clicks got lost in apps that take long to draw**: a button in 3D
  Tour often did nothing on a slow PC. Every click arrives now, where you
  made it, also when the pointer has moved on.
- A button could miss a click while another app was at work behind it, such
  as a download in the App Library.
- **A click on the lower part of a title bar** behind another window did
  nothing: the edge you resize the front window with lay over it. A plain
  click there brings the window you see forward. Dragging still resizes.
- **A live session (without installing) has room for more apps.** It could
  hold 64 files in all, and after three or four apps the App Library said the
  disk was full. An install that fails gives its space back.
