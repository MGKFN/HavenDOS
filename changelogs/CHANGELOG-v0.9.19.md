# HavenDOS v0.9.19 "Aphrodite"

The desktop, premium. Kyan, 21 Dec: "some apps still use the old style ...
all icons revamped ... better graphics, nicer feeling, more premium". Tested
in QEMU, not yet on a real machine. Updates stay 32-bit; the 64-bit line
stays the beta (x64-0.9.19).

## Apps in the new look

- **Settings** is drawn in pixels: a sidebar with icons, rows grouped in
  cards, switches for on/off, a slider for the volume, arrows for choices,
  checkboxes, theme previews, a message pill and page buttons. Every page
  works with the mouse; the keys still work.
- **File Manager** looks like a Finder window: places (Home, This computer,
  the stick, the CD, Trash), Back, the path, icons with kind and size,
  folders first. Right-click menu: open, rename, copy, cut, paste, Trash,
  new folder, pin to desktop, Haven Code, move to. Ctrl+C / Ctrl+X / Ctrl+V
  copy and move files, Del, F2, Backspace, Ctrl+N. No longer limited to 32
  files a folder (256).
- **Calculator**: a pocket calculator with round keys, decimals, per cent,
  +/-, a history down the side (click one to use it), the keyboard, Ctrl+C
  copies the result and Ctrl+V pastes a sum.
- **Text Editor** opens in its own window (Haven Code's editor in a light,
  plain notepad mode), also from Files.
- **System** has a sidebar, live tiles for the processor (with a graph of
  the last minute) and memory, and cards for every tab.
- **Task Manager** (new, System > Task Manager, `system tasks`): every open
  app with its state, how long it has been open and its stack; Switch to and
  End task (asks first).

Still in the old style, for 0.9.19.x: the games, Converter, Clock, Notes,
Reminders, Paint and the other small apps, and the sign-in screen.

## Icons

78 icons in one Apple-like style: rounded squares with a soft gradient and a
white symbol, matching the ones Kyan sent (his own are kept). Drawn from
128-pixel pictures and scaled smoothly to any size.

## The rest of the desktop

- **Alt+Tab** is new: a rounded panel with big app icons and the name of
  the one picked. Tab / Shift+Tab / arrows move, release Alt (or Enter or a
  click) switches, Esc cancels, Q or Del closes an app.
- **Size for big screens**: Settings > Display > "Size of text, icons and
  windows": 100 to 200 %. A screen of 1600x900 or more starts at 125 %.
- **Search everywhere**: Start finds apps by what they do ("files", "task
  manager", "radio"), Settings pages ("wifi", "dark", "wallpaper") and
  files in your home folder and on the stick.
- **Light mode**: Settings > Appearance > Mode. A new theme, Studio Light;
  the default wallpaper changes with it.
- **Wallpapers**: four new ones -- Bloom (now the default on a new
  desktop), Tide, Glow and Daylight.
- **The installer** is centred on big screens instead of in the top-left
  corner.

## Copy and paste

Every text box (Ctrl+V pastes, Ctrl+C / Ctrl+X copy or cut what is typed,
Ctrl+U clears), Files, the Calculator, the Terminal and Haven Code share one
clipboard. **Discord**: Ctrl+V pastes into the message box, Ctrl+C / Ctrl+X
copy what is typed, and right-clicking a message offers Copy text, Copy name
and Reply.

## Wi-Fi joins faster

Kyan: Wi-Fi took 30 s to 2 min to connect. Joining by itself used to scan all
32 channels (5-10 s) before anything else. HavenDOS now remembers the
channel each saved network was last joined on (.wifichan) and listens there
first, which takes a moment; the full scan only runs when that fails. It
starts 1.5 s after the desktop (was 3 s) and retries after 3 s and 10 s
(was 5 s and 15 s). Not yet measured on the HP.

## Not in this release

Night light, the lock screen, virtual desktops, the second screen and
translations (all in the 0.9.19 plan) move to 0.9.19.x updates.

## Tests

`make test`: all suites pass (test_theme now counts 14 base themes).
QEMU: Settings, Files, Calculator, Text Editor, System and every tab,
Task Manager, Alt+Tab, Start search (apps, Wi-Fi settings), Light mode and
the default wallpaper. 32-bit and 64-bit builds both boot BIOS and UEFI.
