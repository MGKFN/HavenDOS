# HavenDOS v0.9.11.1 Beta "Aegis" — the Updates app's question fixed

Kyan, 1 December, two photos from the HP: in the Updates app, **Roll back**
asked its question and left a mess.

- **Copies of the pointer** were left all over the desktop.
- **Grey blocks** filled the window.
- The question box was **drawn twice**, once in the wrong place.
- A click on **Yes** came out as **no** ("Rollback cancelled").

> **Not tested on a real machine.** Built and tested in QEMU.

## What was wrong

- Updates draws its window into a buffer of its own (a "canvas") and
  then puts it on the screen.
- The question box (a dialog) began drawing **without** that buffer
  switched on. The first box was drawn straight onto the screen, at the
  wrong place, and then left the buffer switched **on** while it waited
  for the click.
- While the buffer was on, everything the system drew went into the
  Updates window's buffer instead of onto the screen: the pointer, and
  the windows repainting.
- Worse, switching it off afterwards put back the wrong clip area, and
  turned off the check of which window owns each pixel. So the pointer
  and the window repaints were drawn over everything. Those were the
  pointer copies and the grey blocks.
- The "no" came from the same state: the click went to the wrong place.

## The fix

- Turning the buffer on twice no longer forgets the screen's real
  settings. Turning it off when it isn't on does nothing.
- Waiting for a key or a click always turns the buffer off first, and on
  again after, so the pointer and the other windows are drawn on the
  screen while an app waits.
- Dialogs and menus switch the buffer on themselves when the caller
  hasn't.

In QEMU the Updates question now shows once and in the right place, with
no marks left behind:

- Yes gives yes (by click and by Enter).
- No gives no.
- Moving the pointer around after the question leaves nothing on the
  screen.

`make test`: all suites pass.
