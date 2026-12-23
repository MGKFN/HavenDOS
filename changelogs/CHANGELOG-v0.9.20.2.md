# HavenDOS v0.9.20.2 "Dionysus" — the big one

Released 23 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

## Do something else meanwhile

- **Updates, app downloads, Wi-Fi and Bluetooth no longer stop everything
  else.** Turning them on, scanning, joining a network, checking for an
  update and installing one all run in the background now. Open an app, type,
  play, or close the window it was started from: it goes on, and a
  notification says when an update or an app is done.
- **Several apps at once in the App Library**: press Get on one after the
  other and they install in turn. The button shows how far each one is.
- In a Terminal, `update`, `app install`, `wifi` and `bt` still show what
  happens, and the other windows work while they run. Ctrl+C gives you the
  prompt back and leaves the job running.
- While an update or an app is being written to the disk, a restart, power
  off or sleep waits until that is done.
- An update on a FAT32 system keeps the old version whole until the new one is
  written completely.
- App icons in the App Library's detail page are no longer cut off at the top.

## Games and the pointer

- **The mouse pointer is gone in games that don't use it.** DOOM takes the
  mouse while you play: the pointer is hidden and no longer stops at the edge
  of the screen when you turn. Esc or the Windows key gives it back; a click
  in the window, or any key, and DOOM has it again. The DOOM you installed
  does this without an update.
- Tetris, Snake, Breakout and Pong hide it while you play. It is there on
  title bars, the taskbar, in menus, and when a game is paused or over.

## Windows

- **Snapping works the way it does in Windows.** Drag a window to a side for
  half the screen, to a corner for a quarter, to the top for all of it; a pane
  of glass shows where it will land. Esc while dragging puts it back.
- **Windows key + arrows** does the same from the keyboard: left and right for
  the halves, up and down for the corners, the whole screen and away.
- Hold the pointer over the maximise button, or press **Windows + Z**, and
  pick a layout. Then the windows you have open are offered, in small, for the
  space that is left.
- Drag the line between two snapped windows and one grows as the other
  shrinks. Pull a snapped window off and it is the size it was.
- **No more flicker** when typing in Start, on the taskbar, in menus and on
  title bars: they reach the screen finished. A window also keeps its picture
  while you resize it, where it went black until the app drew again.

## Icons

- **All 61 icons are new**: white glass tiles with a few big see-through
  shapes that mix where they cross. Drawn by tools/glass_icons.py, which can
  draw them for other apps too. The apps in the App Library got new ones in
  the same style; an update there brings them to the apps you have.

## File Manager

- **A USB stick shows up in This computer by itself** and leaves when you take
  it out. Sticks without a partition table work too.
- **Long names**: 127 characters of a name (it was 31), also in the Trash,
  Start's search and the apps a file opens in.

## New games in the App Library

- **Castle 3D**: the real engine of Wolfenstein 3D (free software since id
  released it), with five floors, robots, sounds and music that we made for
  HavenDOS. The original's own files may not be shared as far as we could
  find, so they are not in it. Do you have them? Put them in a .zip, change
  the end of its name to .w3d, open it in File Manager, and Castle 3D plays
  Wolfenstein 3D or Spear of Destiny as well.
- **GB Player**: Game Boy games in a window, with sound and a save at any
  moment. Four free games come with it. Your own .gb files open from File
  Manager.

## App Library

- **The list scrolls smoothly** instead of jumping a card at a time, and has a
  scrollbar you can drag. Page Up and Page Down work too.

## Bluetooth mice and keyboards

- **Pair a Bluetooth mouse or keyboard.** Settings > Bluetooth, or the Bluetooth
  icon in the taskbar: turn it on,
  Search, put the device in pairing mode, and press Enter on it. A mouse just
  connects. A keyboard shows six digits: type them on it and press Enter.
  Both the older kind (classic Bluetooth) and the newer kind (Bluetooth LE,
  like most mice from the last few years) work.
- **They connect by themselves** after that: switch the mouse on or move it,
  and it is back, with no questions. The pairing is kept when you restart.
- In the Terminal: `bt pair <number>` after `bt scan`, `bt devices`,
  `bt connect`, `bt disconnect` and `bt forget`.
- Not yet: headphones (next update), devices that need "LE Secure
  Connections" (HavenDOS says so when one does), and devices that keep
  changing their address for privacy.

## Writer and Sheets

Two new apps in the App Library, for school and letters. They are free, made
for HavenDOS, and work without internet once installed.

- **Writer** opens and saves Word documents (.docx) and plain text. Real pages
  with headings, fonts, colours, lists, tables, pictures, headers, footers and
  page numbers; find and replace; undo as far as you like.
- **Sheets** opens and saves Excel workbooks (.xlsx) and .csv. 190 functions,
  with help while you type and a click on a cell to put it in the formula; more
  sheets, number formats, colours and lines, merged cells, sorting, filling,
  freezing rows and columns. Dutch function names, decimal commas and dates
  like 23-12 work too.
- **Both save as PDF**, straight to a USB stick if you like, and keep what
  they can't show (charts, comments, colour rules) in the file instead of
  losing it. If the computer goes off, what you were working on is offered
  again the next time.
- Not yet: showing charts, .doc and .xls files from before 2007, and Slides.

## 3D

- **HavenDOS draws 3D by itself now**, with the processor, so it works on
  every PC and needs no graphics driver. Any app can use it.
- **3D Tour**, new in the App Library: walk over an island, turn chrome shapes
  around above a mirror, or fly past planets. It shows how many pictures a
  second your PC draws; R halves the detail if that is too few.
- **The Pipes screensaver is real 3D**, with light, depth and joints.

## Fixed

- `wget` saves where you are, like every other command, and says so when a
  file could not be written; it said "Saved" before. Downloads can be 64 MB
  (it was 512 KB).
- An app that opened a file from File Manager could get only its first part.

## For people who make apps

- Apps can be written in **C++**, and have `open()`, `read()` and `lseek()`.
  sdk/README.md has a chapter about porting games.
- C: `hv_pointer(HV_PTR_HIDDEN)`; Python: `haven.pointer("hidden")`.
- 3D: OpenGL 1 in C (`<GL/gl.h>` between `hv_gl_begin()` and `hv_gl_end()`,
  see sdk/README.md) and the `haven3d` module in Python (apps/README.md).
- Open and Save As windows for apps in C: `hv_pick_open()`, `hv_pick_save()`
  and `hv_path_read()`/`hv_path_write()` for what the person picked there.
  Also `hv_mods()`, `hv_title()` and `hv_frame_ms()` (sdk/README.md).
- `strtod()` in the SDK gives the exact nearest number.
- An app is now stamped with the oldest HavenDOS it can run on, not with the
  one it was built for, so rebuilding it no longer shuts out older versions.
