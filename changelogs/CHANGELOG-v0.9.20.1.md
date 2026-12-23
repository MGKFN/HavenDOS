# HavenDOS v0.9.20.1 "Dionysus" — small repairs

23 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

These came out of taking the 0.9.20 screenshots and testing the repairs.

## Fixed

- **A disk that misses a read while starting no longer looks like a new PC.**
  HavenDOS could show first-time setup on a system that was already installed,
  and finishing it would have replaced your settings and accounts. Now it
  reads again. If the disk still does not answer, it says so, changes nothing
  and offers a restart. It happened once here, on a very busy test machine.
- **Convert in Calculator shows °C, °F and ° again.** They showed as øC, øF
  and ø.
- **Install HavenDOS on an installed system** drew part of an old text box
  past the edge of its window. You could not see it, but Event Log listed it
  as a problem.
- **The 64-bit kernel panic screen** no longer calls 64-bit a beta, and shows
  the address of the crash as one number instead of two.
- **Python** takes slice assignment on a bytearray, `b[1:3] = b"xyz"`, as on a
  PC.
