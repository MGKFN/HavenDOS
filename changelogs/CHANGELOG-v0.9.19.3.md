# HavenDOS v0.9.19.3 "Aphrodite" — the rest made over

22 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

Kyan: "add the rest of the apps to make over. Kernel panic/crash forcer.
And crash forcing. Of apps", "why is notifications an app in text mode?",
"Power is still an app why?", and a boot option for the old text-style
HavenDOS and for Shell only, also for people who update.

## The rest of the apps, in the new style

- **Reminders**: type and press Enter to add one, then give it a due date
  or leave that empty. Click the circle to tick it off. The due date shows
  on the right in orange, and turns red once it has passed. Same
  `.reminders` file as before.
- **Minefield**: Easy, Medium and Hard tabs, blue tiles, coloured numbers,
  a mine counter and a timer. Click opens, right-click flags. The rules
  are still `shell/mines_model.c` and its 79 checks.
- **Quiz**: one question at a time with a progress bar, four big answers
  (click or 1–4), green for right and red for wrong, a score at the end,
  Play again.
- **Paint**: a real paint program now: 16 colours, 4 brush sizes, Brush,
  Fill and Eraser. Drag to draw, C clears, S saves `drawing.bmp` in your
  home folder (Images opens it).
- **Hex Viewer**: a file name field, offset, hex and text columns, and
  scrolling through files up to 64 KB (it showed 512 bytes before).
- **PCI Devices, USB Devices, Boot Log, Self Test, Login Audit Log,
  Fortune**: the same output, in a card with a fixed-width font, so
  columns line up. OK/PASS is green, FAIL/ERROR red, WARN orange. Wheel to
  scroll, Refresh (or R) runs it again.
- **Neofetch, Disk Info, Network Info, User Manager, Themes** open the
  System app or Settings in the new style.

## Crash Tester (System > Crash Tester)

For testing: each card breaks something on purpose.
- **App crashes** (caught, back to the desktop): divide by zero, null
  pointer, bad instruction, wild pointer, stack overflow.
- **Out of memory**: takes memory 1 MB at a time until none is left, says
  how much it got, and gives it all back.
- **System**: Kernel panic (the KERNEL PANIC screen), Freeze (nothing
  answers; hold the power button), Reboot (straight away). Each asks first.

The Terminal command does the same: `crash div|null|opcode|wild|stack|panic|hang|reboot|memory`.

## Power and Notifications are part of the desktop

Opening Power (from search, a pin or the Terminal's `open power`) shows the
power menu (Lock, Switch user, Sleep, Restart, Shut down) in the middle of
the screen. Notifications opens the bell's panel. Neither is a text window
any more.

## Classic look and Shell only

There never was a "classic" boot option before. Now every boot menu has
two more entries:
- **HavenDOS (Classic look)**: the desktop with every app in the old text
  style, like before 0.9.19.
- **HavenDOS (Shell only)**: straight to the Terminal, no desktop.

They are in the USB/ISO menu (at the end), the UEFI menu of an installed
system, and the BIOS menu of an installed system. A system that **updates**
from 0.9.18 or 0.9.19 gets them too: the UEFI menu is rewritten at the
first boot of 0.9.19.3.

## Fixes from the 0.9.19.2 screenshots

- The installer called a USB stick with a normal FAT32 partition "no
  partition table - WIPES disk". It now says "MBR partitions - WIPES disk".
- Setup: the password field no longer covers its own label; on the
  packages step the highlighted row's description shows.
- Tic-Tac-Toe draws its 3x3 grid again.
- Light to Dark: the Daylight wallpaper is swapped even when memory is
  tight (it fell back silently before).
- The "Night light on" message sits beside the page title instead of on
  top of the Night light row.
- The boot screen no longer says "Stable" and "EARLY ACCESS - BETA
  SOFTWARE" at once: it says "BEFORE 1.0 -- STILL BEING BUILT".
- An installed disk's BIOS boot menu uses the HavenDOS colours.

## Still to do

The sign-in and lock screen keep their own look. BOOT IDE, ASCII Art,
Retro PC and the screensavers (Matrix, Starfield, Pipes, Hacker Mode) are
text on purpose. No virtual desktops yet.
