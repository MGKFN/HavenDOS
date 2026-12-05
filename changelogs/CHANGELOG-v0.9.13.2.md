# HavenDOS v0.9.13.2 Beta "Metis" — the Tech Haven Studios mark at startup

Kyan, 5 December: "the THS logo on startup", and a version to try the
online update with: no USB stick, just Updates > Check for updates.

> **Not tested on a real machine.** Booted in QEMU and photographed; `make
> test` passes; `harness/hcode_0913.py` 10/10.

## The studio mark

- **Before HavenDOS's own loading screen**, the Tech Haven Studios mark
  fades in on the graphite background, holds for about a second and fades
  out. It adds about 1.4 seconds to a boot; any key skips it.
- **It is the mark from the studio's website:** "TH" in IBM Plex Mono,
  white on the oxide square, with "Tech Haven Studios" beside it, also in
  Plex Mono. HavenDOS already carries Plex Mono (the Terminal's font), so
  it is drawn from that.
- **A small copy stays at the foot of the loading screen.** The "press any
  key for the boot log" and early-access lines moved up to make room.
- A machine without a framebuffer (real VGA text mode) shows the old
  character loading screen, without the mark.

## Fixed on the way

- The ident ignores keys in its first 300 ms, and the loading screen's
  "ignore GRUB's Enter" quarter second now starts after the ident. Without
  that, GRUB's leftover Enter arrived during the mark and switched the
  loading screen to the boot log.

## Updating online

This is the first release meant to arrive with **Updates > Check for
updates** alone:

- **From 0.9.13.1:** the download uses 0.9.13.1's new TCP and resuming, so
  it should finish on the hotspot.
- **From 0.9.13 or 0.9.12.2:** the download still uses the old code that
  stalled. Use the stick once, or try more than once.
