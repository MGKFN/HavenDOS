# HavenDOS v0.9.15.10 Beta "Chronos" — bugs from the screenshot tour

The night of 9 December every screen, app and shell command was
photographed in QEMU (235 screenshots). Then the whole source went
through a static checker (cppcheck). This release fixes what that turned
up.

> **Not tested on a real machine.** `make test` passes. The Wi-Fi
> changes are 0.9.15.9's; nothing in the driver changed here.

## Fixed

- **Self Test reported a failure that was not one.** The check
  "http_strerror(TLS)" expected a message starting with "TLS". Since
  0.9.12 that message says *why* the TLS connection failed, so it no
  longer starts that way. The check now asks for a message, not its first
  letter. Self Test is back to 50/50.
- **The crash screen only fitted 80 columns.** At 160x50 the `=` rules
  stopped halfway across and "KERNEL PANIC" sat off-centre. The rules
  now span the screen and the title is centred, at any size.
- **The live session's strip on the pixel desktop.** It showed RAM and
  uptime, which the taskbar's quick panel already shows (0.9.15 meant to
  remove them there). Only the "LIVE - nothing is saved" warning is left.
- A line in the Stopwatch that set a variable to itself is gone (no
  change in behaviour).

## Checked, nothing to fix

cppcheck flagged 31 places. The real ones are above. The rest:

- 16 loops bounded by a string's end, not by its array size;
- the intentional crashes in `crash div` and `crash null`;
- the GRUB stub in `install.c`, which is only read when GRUB is built in;
- the 2048 and Memory games' indexes, which are guarded.

## Known, not fixed yet

- When the desktop redraws, its bottom strip can show through the last
  few pixel rows of a pixel window such as Discord. This needs the
  window compositor to clip the text layer, so it waits for its own
  release.
