# HavenDOS v0.9.20.3 "Dionysus" — ring 3, UEFI on an empty disk, and every click counts

Released 24 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

## Ring 3: programs that cannot reach HavenDOS

**With thanks to JSplashh, who wrote the first memory manager and ring 3
code for HavenDOS** ([#70](https://github.com/MGKFN/HavenDOS/pull/70)) and
tests HavenDOS in VMware.

- HavenDOS can run a program in ring 3, the processor's own way to wall it
  off. Such a program can't read or change HavenDOS, the hardware or another
  program. If it tries, the program ends and HavenDOS goes on.
- **New app: Ring 3 Demo** (Start > System). It runs the same small program
  twice, without ring 3 and in ring 3, and shows what happens: changing
  memory, stealing a PIN, stopping the clock, and never stopping. Nothing in
  it harms your PC or your files.
- In the Terminal, `ring3 <file.elf>` runs a ring 3 program of your own and
  `ring3 test` checks the protection. `docs/RING3.md` says how to make one.
- This is the start. The other built-in apps and the apps of the App Library
  don't run in ring 3 yet, so they are not walled off.

## Installing

- **HavenDOS now starts with UEFI after an install on an empty disk**, such
  as a new virtual machine's. The same disk also starts with a BIOS. Disks
  that already hold something are treated as before.
- The boot menu no longer picks Windows on a computer without Windows.
- The ISO starts on 32-bit UEFI too.

## Fixed

- **Python apps from the App Library work again on 64-bit.** Dice, Comets,
  Solitaire, Sudoku and the others stopped with "page fault" as they opened,
  in 0.9.20.2 and only on 64-bit. You don't have to install them again.
- **Self Test passes on 64-bit.** It reported one failure that wasn't one: the
  test measured a record by its 32-bit size.
- Classic look: the score in Memory, Breakout and 2048 stands beside the
  game's name, not over it. The bar over an app from the App Library says
  "Close" and no longer "ESC=Close": those apps use Esc themselves, like
  DOOM for its menu. A click on it closes them, as before.
- Shell only: `neofetch` counts your installed apps. It always said 0.
- **Reading a USB stick could fail on a busy PC with older USB ports**
  (UHCI): `/USB` then said a file wasn't there. It waits for the whole
  answer now.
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
