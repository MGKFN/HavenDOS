# HavenDOS v0.9.19.5 "Aphrodite" — the whole OS in the new style

22 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

Kyan: "finish the rest, why didn't you do the whole OS in the new style???"
and "BOOT IDE is the Haven Code now".

## New style

- **Before the desktop:** first-time setup, the sign-in screen, the lock
  screen and the installer, with your wallpaper, on the whole screen.
- **Apps:** Python, Package Manager, User Guide, Manual, Terms and Privacy,
  Install HavenDOS, ASCII Art, Retro PC, Hacker Mode, Screensaver.
- **Screensavers:** Matrix, Starfield and Pipes, in a window or full screen
  when the PC is idle.
- The live desktop's "nothing is saved" line is a small label in the corner.
- The old text screens stay in **Classic look** (last entry of the boot
  menu), now also for Crash Tester and Music.
- Still text, because they are text: the Terminal, Shell and Safe Mode, the
  boot log and the kernel panic screen.

## Haven Code replaces BOOT IDE

- **F5 runs H programs** (`.boot`, `.h`), as it runs Python. Output shows
  below the code, `input` asks in a box, and Esc or Ctrl+C stops a program.
- BOOT IDE is gone from the desktop. It is still there in Classic look.

## Fixed

- **Light mode switches back to Dark.** Settings scrolled its list so that
  the Mode row could not be clicked. Choosing a theme with `theme` now
  changes the wallpaper with it, too.
- **Lock stays locked** on a PC with automatic sign-in. It signed you
  straight back in.
- **A crash in Shell Mode** returns to the prompt instead of stopping the
  PC with a kernel panic.
- Setup no longer waits for the network to add packages that are already
  built in.
- In Settings, a key that a page has no use for no longer empties the page,
  and the headings in Accounts stand over their columns.
- Music's header no longer runs into its buttons.

## Known

- Writing to address 0 is still not caught. Memory protection for apps is
  planned for after 1.0.
- The screensaver starts by itself only while the desktop is in front, as
  before: not while an app's window has the focus.
