# HavenDOS v0.9.19.4 "Aphrodite" — fixes from the HP

22 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

Kyan, on 0.9.19.3: "the kernel panic screen in crash test never shows the
panic screen", "Just freeze", the Classic look entry was missing after the
update, and reinstalling was refused with the boot screen drawn over the
installer.

## Kernel panic

- The panic screen now takes the whole screen. With windows on, it was
  drawn into the crashed app's window and never shown, so the PC only
  looked frozen. It says how to turn the PC off.

- An app crash shows a proper screen in the app's own window: which app,
  the cause, and Close. It was drawn where nothing showed it, so the app
  seemed to hang until a key was pressed.
- **Crash Tester tells the truth about null pointers.** "Null pointer" and
  "Wild pointer" were caught only because of how the test was compiled.
  HavenDOS does not catch a write to address 0 yet, and the button now
  says so. New button: Bad memory access (#GP), which is caught.
  Memory protection for apps is planned for after 1.0.

## Windows

- **PCI Devices and USB Devices open filled in.** They stayed empty until a
  key was pressed: the command inside was waiting at a "more" prompt nobody
  could see. The same went for `save` with a long list.
- With both open, each shows its own list, and the text is fixed-width, so
  the columns line up and no letters go missing.
- **Light and Dark** swap the wallpaper when memory is short too: a new
  wallpaper reuses the old one's memory.

## Installing again

- **Another system's boot file no longer blocks the install.** HavenDOS
  saves the boot file it replaces as `BOOTX64.HDB`. If Ubuntu, for example,
  had put its own file there since, that name was taken and the installer
  refused the disk. It now saves the new one beside it (`BOOTX64.HD1`, and
  so on) and never writes over an earlier copy.
- **The real reason is on the screen** while the disk is highlighted. The
  advice to shrink a partition only shows when space is the problem.
- The note on the highlighted disk can be read again (it was red on blue).
- The boot screen comes down before the installer starts. It kept drawing
  its dots and log lines over it.

## Uninstalling

- If another system has put its own boot file in place since, `uninstall`
  leaves it alone. It used to put the older saved one back over it.
- `uninstall` also removes `grub.old` and a staged update. Those made it
  stop with "something else is in it".

## Boot menu

- The automatic choice after 8 seconds is **Windows** again. In 0.9.19.3 it
  was Classic look, because the new entries were added above Windows.
- Systems that update get the repaired menu. It shows on the **second**
  start: the menu is read before HavenDOS gets to update it.
- New command: `bootmenu` rewrites the menu and says what it did.

## Tested

In QEMU: every Crash Tester button, an install over the HP's layout of
leftover boot files (Windows, Ubuntu's boot file and both saved ones
unchanged, and it starts), the installer with a USB stick plugged in
halfway, PCI and USB Devices, and Light/Dark with 256 MB.

## Next

0.9.19.5 brings the new style to what is still in text: sign-in, setup, the
installer, ASCII Art, Retro PC, the screensavers and the rest. Haven Code
replaces BOOT IDE.
