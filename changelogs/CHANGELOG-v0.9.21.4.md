# HavenDOS v0.9.21.4 "Dionysus" — several files at once, and three display bugs gone

Released 29 December 2026. **Stable.** Tested in QEMU, not on a real PC.

## Three display bugs repaired

- **After you change the size in Settings > Display**, a Terminal behind that
  window stays readable. It looked garbled until you brought it to the front,
  and its letters kept the old size.
- **The Terminal's cursor** stays at the prompt when you maximise a snapped
  window and put it back. It ended up somewhere else in the window.
- **Retro PC** clears its list every time an old PC starts. From the second
  time on, the list stayed visible around it.

## File Manager

- **Several files at once.** Hold Ctrl and click, hold Shift and click or use
  the arrow keys, or press Ctrl+A for everything. Copy, cut, paste and Trash
  then do them all, and the bar at the bottom shows how many and how large.
- **Click Name, Kind or Size to sort.** Click again for the other way round.
  Folders stay on top.
- **Type the start of a name** to jump to it.
- **Click a folder in the path** at the top to go back to it.

## Text Editor

- **Long lines go on in the next row**, so you no longer scroll sideways. Alt+Z
  turns that off and on. Haven Code can do it too, there it starts switched off.
- **Save As**, with Ctrl+Shift+S or a right-click. The file you started from
  stays as it was.
- The bar at the bottom counts the words, also of what you selected.
- A right-click shows a menu with copy, paste, undo, find and more.
- Very long lines, of more than 4096 characters, were invisible. They show now,
  without colours.

## Good to know

- Folders can't be copied or moved together with files. A folder on its own can
  still be moved with a right-click.
