# HavenDOS v0.9.19.6 "Aphrodite" — File Manager, H programs and Shell only

22 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

These came out of taking the 0.9.19.5 screenshots.

## Fixed

- **File Manager opens a folder on a double-click again, and no longer
  freezes.** For every frame it drew, it searched all disks for a memory
  stick and set up every disk controller again: 2.6 seconds each time in
  QEMU. Clicks came late, and two quick ones became one.
- **Double-clicks everywhere** are now recognised where the clicks come in,
  so a busy moment can't merge two clicks into one.
- **The home folder keeps its name** when you sign in again after Lock. It
  became `HOME/kyankyan`, and your files seemed gone. They were not: they are
  in `HOME/kyan`. A leftover folder with the doubled name stays until you
  delete it; look inside first, as files you saved after Lock are in there.
- **Home exists on an installed system** from the first sign-in, with the two
  starter files the live desktop has. It was made in memory only, so `ls /HOME`
  said there was no such folder until you saved something in it.
- **H programs:** `str()`, brackets, comparisons and joining text now work
  everywhere a value can stand. `println "Line " + str(n)` printed "Line 0".
- **Text Editor starts on its own empty page**, dark or light like the
  desktop, and asks for a name when you save. It opened with Haven Code's
  page, and light on a dark desktop.
- After a crash, Shell Mode says you are back at the prompt, not at the
  desktop.
- Reading a CD no longer waits a fixed time before every sector.

## Changed

- **Shell only asks who you are.** On an installed HavenDOS that entry of the
  boot menu opened an administrator prompt for anybody. Now it asks for your
  user name and password, also with automatic sign-in on. Three wrong
  passwords restart the PC.
- **If you forget your password**, start the ISO and choose "Update installed
  system from the ESP". That prompt works on the installed system and does
  not ask. The live desktop and live Shell Mode don't ask either.

## Known

- Somebody at the keyboard who knows how can still edit a boot menu entry, or
  start the PC from a USB stick. The disk is not encrypted.
- Writing to address 0 is still not caught.
