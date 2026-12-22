# HavenDOS v0.9.20 — real downloads, an SDK and DOOM

Tested in QEMU, **not tested on a real machine**.

## The App Library is where everything comes from

- **Package Manager is gone.** The ten "packages" it installed were inside
  HavenDOS all along. Paint, Quiz, Fortune, Hacker Mode and ASCII Art are now
  real downloads in the App Library: installing puts them on the disk,
  removing takes them off. If you used them, install them once from there.
- Calendar, Music, the H language and the extra themes stay part of HavenDOS
  and need no package any more.
- **First-time setup asks for no packages.** One page shows how the App
  Library works, with an example you can try. Nothing is installed by it.
- **`app` in the Terminal**: `app list`, `app search <word>`,
  `app install <id>`, `app update`, `app remove <id>`, `app open <id>`. It
  takes the place of `bpkg`. The name of an installed app works as a command:
  `paint` opens Paint.
- Downloads show a progress bar, and an app can be up to 40 MB (was 4 MB).

## New in the App Library

- **DOOM**, the shareware episode: keyboard and mouse, sound effects and
  music, saved games, F11 for the full screen.
- **Chess** against the computer (four levels) or with two at one board.
- **Pinball**: a harbour table with a lighthouse and three balls at once.
- Solitaire, Sudoku, Four in a Row, Lights Out, Hangman, Comets.
- **Drivers**: the files the MediaTek MT7902 needs for Wi-Fi and for
  Bluetooth. Drivers themselves are part of HavenDOS and come with its
  updates; what can be downloaded separately is the software inside a chip.
  `wifi firmware` and `bt firmware` still work.
- The App Library no longer says "signature is wrong" in the minutes after
  new apps are published. The list and its signature are one file now.

## 64-bit is Stable

- The release ISO holds both kernels and starts the 64-bit one on a PC that
  can run it, so a new install there is 64-bit. 64-bit systems stay 64-bit.
- A 32-bit system stays 32-bit unless you ask: Settings > Updates > Switch to
  64-bit, or `update arch 64` and then `update`. Your files, settings and
  installed apps stay. `rollback` or `update arch 32` goes back.
- 64-bit systems find their update even when GitHub's list of releases is
  full of 32-bit ones. Before, they could say "GitHub could not be reached:
  HTTP 200". The updater now says so when there is nothing for your system.
- 64-bit releases are full releases now. Their notes are in changelogs/X64.md.

## Make your own: the HavenDOS SDK

Write a program in C on Windows, Linux or macOS and run it on 32-bit and
64-bit HavenDOS. `sdk/README.md` in the source has the steps: a template, a
compiler with one `pip install`, and `app add /USB/MYAPP.HAP` to try it.
Apps in C are not in a sandbox, and the App Library says so before it
installs one. Python apps still are.

## Known

- DOOM's music is played by a small synthesizer of our own, so it sounds a
  little different from a Sound Blaster.
- Quake is not in this release.
