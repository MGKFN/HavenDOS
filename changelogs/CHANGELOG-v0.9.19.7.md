# HavenDOS v0.9.19.7 "Aphrodite" — the real Classic look

22 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

## Classic look is the old desktop again

"HavenDOS (Classic look)" in the boot menu starts the text desktop of
v0.9.4.1: the icon grid, the dashed Start menu, the RAM and uptime line, the
HAVENDOS taskbar, the old themes, sign-in, lock screen and right-click menu.
Everything added since then works underneath: Wi-Fi, sound, USB, Bluetooth,
updates and power.

- Apps fill the screen in the old style. Dashboard, System Monitor and
  HavenCode are back.
- Images, Updates, App Library, Discord and Trash never had a text version.
  They open under an old-style title bar; click ESC=Close to leave.
- It keeps its own desktop icons, favourites and theme, so the normal desktop
  stays as you left it.
- Haven Code, the wallpapers, night light and icon sizes belong to the normal
  desktop and are not in Classic look.

## Fixed

- **Writing to address 0 is caught.** Crash Tester's "Null pointer" and
  `crash null` close the app and leave the desktop running. Until now the
  write damaged the first bytes of memory and nobody noticed.
- **Text Editor and Haven Code together:** opening Text Editor while Haven
  Code was open left an empty window behind. Now Haven Code comes forward, and
  a Text Editor window turns into Haven Code with its files when you open that.
- Text Editor no longer shows the output of Haven Code's last run.
- Music and Images say that they are looking through your disks, instead of
  showing a black screen for a few seconds (Classic look).
- In Classic look, clicking beside the open Start menu closes it.

- **Lock on the live ISO** no longer locks you out: the guest you were signed
  in as is on the lock screen, without a password.

## Known

- Python started from Classic look's Shell has no title bar; Ctrl+D leaves it.
