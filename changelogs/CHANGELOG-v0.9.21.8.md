# HavenDOS 0.9.21.8 — Browser Beta (x86 + x64)

**This is a BETA prerelease, not a Stable release.** It includes the complete normal HavenDOS 0.9.21.7 feature set and release files, plus Haven Browser 0.1.0 from merged PRs #82 and #83 and targeted browser/DNS fixes. The normal Stable releases remain available and unchanged.

## Updating from 0.9.21.7

- This maintenance build carries the same Haven Browser Beta and normal release features as the previous build. Its version increases to **0.9.21.8**, so the installed four-component updater recognizes it as newer than 0.9.21.7. A five-component version such as 0.9.21.7.1 would compare as equal.
- On an installed 0.9.21.7 system, select the Beta channel in Updates (or run `update channel beta` in the Terminal), then check for updates. Both 32-bit and 64-bit systems receive their own signed kernel and manifest.
- The previous Stable release remains unchanged.

## Browser Beta changes

- One hybrid BIOS/UEFI ISO includes both the x86 (32-bit) and x86-64 (64-bit) kernels. Haven Browser is preinstalled offline on both and runs in Ring 3.
- Native HTML/CSS renderer, tabs, bookmarks, downloads, forms, images, Haven Shield and optional bounded ECMAScript 5.1 JavaScript (off by default).
- Browser response limit raised from 512 KiB to 2 MiB. Oversized inline scripts are skipped safely, exact-size responses are handled correctly, and HTTP/TLS diagnostics are clearer.
- Confirmed nonexistent DNS names fail promptly, no-adapter requests fail immediately, and loading messages no longer appear as page errors.

## Known limitations

- This is an experimental browser; modern JavaScript-heavy sites such as YouTube and Chess.com may not work. TLS certificate verification remains enabled; some HTTPS sites may fail because of trust or protocol compatibility.
- A tester reported a QEMU crash/freeze that has not been reproduced. The local offline test build reached the welcome screen with 4 GB assigned on both architectures and launched the browser with 256 MB assigned. Real hardware and live browsing still need testing.
- Please use a VM or spare machine and keep a backup. Report the architecture, exact QEMU command or hardware, and the last Shell Mode boot messages for crashes.

## Included from the normal 0.9.21.7 release

# HavenDOS v0.9.21.7 "Dionysus" — Retro PC is an app now, with graphics

The original stable release was published 30 December 2026. The changes below are included in this Browser Beta.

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
