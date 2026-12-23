# HavenDOS v0.9.20.2 "Dionysus" — the big one

Not released yet. Stable. Tested in QEMU, **not tested on a real machine**.

## Games and the pointer

- **The mouse pointer is gone in games that don't use it.** DOOM takes the
  mouse while you play: the pointer is hidden and no longer stops at the edge
  of the screen when you turn. Esc or the Windows key gives it back; a click
  in the window, or any key, and DOOM has it again. The DOOM you installed
  does this without an update.
- Tetris, Snake, Breakout and Pong hide it while you play. It is there on
  title bars, the taskbar, in menus, and when a game is paused or over.

## App Library

- **The list scrolls smoothly** instead of jumping a card at a time, and has a
  scrollbar you can drag. Page Up and Page Down work too.

## 3D

- **HavenDOS draws 3D by itself now**, with the processor, so it works on
  every PC and needs no graphics driver. Any app can use it.
- **3D Tour**, new in the App Library: walk over an island, turn chrome shapes
  around above a mirror, or fly past planets. It shows how many pictures a
  second your PC draws; R halves the detail if that is too few.
- **The Pipes screensaver is real 3D**, with light, depth and joints.

## For people who make apps

- C: `hv_pointer(HV_PTR_HIDDEN)`; Python: `haven.pointer("hidden")`.
- 3D: OpenGL 1 in C (`<GL/gl.h>` between `hv_gl_begin()` and `hv_gl_end()`,
  see sdk/README.md) and the `haven3d` module in Python (apps/README.md).
- An app is now stamped with the oldest HavenDOS it can run on, not with the
  one it was built for, so rebuilding it no longer shuts out older versions.
