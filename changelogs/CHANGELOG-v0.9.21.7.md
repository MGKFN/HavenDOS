# HavenDOS v0.9.21.7 "Dionysus" — Retro PC is an app now, with graphics

Released 30 December 2026. **Stable.** Tested in QEMU, not yet on a real PC.

## Retro PC 1.1.0, in the App Library

Retro PC was a part of HavenDOS. From now on it is an app: install it from the
App Library, and it gets its updates there, without a new HavenDOS. It runs on
HavenDOS 0.9.20.2 and later.

- **Graphics.** "It switched to a graphics mode Retro PC cannot show yet" is
  gone: BOOT OS shows its mode 13h desktop, and so do games and systems that
  use the other standard VGA modes.
- **FreeDOS**, with an editor and five games, among them Space Invaders, Sudoku
  and a snake.
- **ELKS 0.9.2**, a tiny Linux for 16-bit PCs. Log in as `nxstart` for its
  desktop.
- **MikeOS 4.7**, a small system written in assembly.
- **The mouse** works in the old systems.
- **Your own**: open a `.img` boot floppy or a small `.iso` in File Manager. A
  floppy goes on the shelf and keeps what is written to it.

## After the update

- **Install Retro PC again**: App Library > Apps, or `app install retropc`. The
  `retro` command and a double-click on a `.img` file tell you too.
- **Your saved disks come along.** K-DOS's hard disk and your own floppies from
  the RETRO folder are on the new shelf the first time you open it. The hard
  disk of an image on a stick comes back when you open that image again. The
  old files stay where they are.
- An image in a RETRO folder on a stick is not in a list any more. Open it in
  File Manager.

## Good to know

- Retro PC needs the desktop. It doesn't run in the Classic look any more.
- There is no sound, and Windows or today's Linux don't start in it.
- BOOT OS's letters are mirrored in its mode 13h desktop. BOOT OS draws them
  that way itself: it looks the same in QEMU.
