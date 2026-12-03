# HavenDOS v0.9.13 Beta "Metis" — Haven Code, the Trash, files on the desktop

Kyan, 3 December: "Vscode port on 9.13". He named it **Haven Code** and
chose the core editor, Run code, the command palette, and themes with a
minimap. He also asked for the things he still missed on the desktop:
pinning and dragging files there, a Trash on it, and a sensible set of
built-in apps instead of the Terminal alone.

> **Not tested on a real machine.** Built and tested in QEMU
> (`harness/hcode_0913.py`, 10/10; `make test`, every suite).

> **Kernel over 8 MB.** This kernel is 8.2 MB. A system on **0.9.11 or
> newer** updates as usual, from a stick or online. A system on **0.9.10
> or older** must update to **0.9.11 first**.

## Haven Code

VS Code itself is Electron (a whole Chromium browser plus Node.js) and
cannot run on HavenDOS. Haven Code is a native editor that works the way
VS Code does, drawn in pixels in its own window. It is in the Start menu
under Apps, and on a new desktop.

- **The layout:**
  - a folder tree on the left (Ctrl+B hides it), starting in your home
    folder;
  - tabs along the top, up to 8 files (Ctrl+W closes one, Ctrl+Tab moves
    on);
  - line numbers, the current line marked, and a minimap on the right
    (click or drag it to scroll);
  - a status bar with the line, column and language.
- **Syntax colours** for C, Python, assembly, JSON, Markdown and
  Makefiles.
- **Editing:**
  - undo and redo (Ctrl+Z, Ctrl+Y); a typed word is one undo step;
  - Ctrl+C/X/V share the clipboard with the rest of HavenDOS; with
    nothing selected they take the whole line, as in VS Code;
  - Enter keeps the indent, and adds a level after `{` or a Python `:`;
  - Tab and Shift+Tab indent and unindent the selected lines;
  - brackets close themselves, and typing the closing one steps over it;
  - Ctrl+/ comments and uncomments the lines;
  - the mouse selects (double-click a word) and the wheel scrolls.
- **Finding:** Ctrl+F finds, Ctrl+H replaces (Ctrl+Enter replaces all),
  F3 finds the next one, Ctrl+G goes to a line.
- **Ctrl+Shift+P, the command palette:** every command by name: type
  part of it ("light", "pin to").
- **Ctrl+P, a file by name:** names that start with what you typed come
  first.
- **F5 runs a Python file** with the built-in Python. It saves first, and
  the output appears in a panel at the bottom (Ctrl+J shows and hides
  it). C and assembly arrive with the SDK in 0.9.14; F5 on them says so.
- **Themes:** Dark, Light and High Contrast. Ctrl+= and Ctrl+- change the
  text size.
- **Nothing is lost on close:** the window's X asks about each file with
  unsaved changes (Save, Don't save, Cancel).
- **Files opens code in Haven Code:** `.c`, `.h`, `.py`, `.asm`, `.json`,
  `.md`, Makefiles and similar. Right-click a file in Files for **Open in
  Haven Code**.
- The older BOOT language IDE, which was also called HavenCode, is now
  **BOOT IDE** in the Start menu. Its pins keep working.

## The Trash

- **Delete in Files now moves the file to the Trash**, as on Windows and
  macOS. The right-click item is **Move to Trash**.
- **The Trash window** (on the desktop, and in the Start menu under
  System) lists each file with where it came from.
  - **Restore** (or Enter) puts it back where it was, and makes its
    folder again if that folder has gone.
  - **Delete forever** (or Del) and **Empty Trash** really delete. Both
    ask first, because that cannot be undone.
- **From the Terminal:** `trash <file>` moves a file to the Trash, and
  `trash` alone says how many files are in it. `rm` still deletes at
  once.
- Trashed files live in the folder `TRASH` at the top of the system disk,
  and `TRASH.CFG` remembers where each came from. Names stay 8.3-legal
  for the HP's FAT16 disk (a clash becomes `TRSH0001.EXT`).
- Folders are not put in the Trash. Files still deletes empty folders as
  before.

## Files on the desktop

- **Pin a file or folder to the desktop:** right-click it in Files and
  choose **Pin to desktop**, or use **File: Pin to Desktop** in Haven
  Code's palette.
  - The tile is a shortcut: the file stays where it is.
  - It shows the icon for its type and opens in the app for its type
    (code in Haven Code, pictures in Images, a folder in Files).
- **Drag tiles on the desktop:**
  - drop a file onto the **Trash** and the file goes to the Trash;
  - drop an app onto the Trash and its shortcut comes off the desktop
    (the app stays in the Start menu);
  - drop a tile on another one and it moves to that place.
- A click now opens a tile when the button comes **up**, so a drag never
  opens what it carries.
- **Right-click a file's tile:** Open, Open in Haven Code, Remove from
  desktop (the file stays), Move to Trash.

## A desktop with apps on it

- **A new install starts with:** File Manager, Terminal, Haven Code,
  Images, Settings, Updates and the Trash.
- **An existing install gets the missing ones once**, when it first starts
  0.9.13. Anything you remove after that stays removed.

## Fixes found on the way

- **F5 to F10 now reach apps**, on the laptop's keyboard and on USB
  keyboards. Only F1 to F4 and F11 did before.
- **Ctrl+Shift+letter** on the laptop's keyboard now arrives as Ctrl+letter
  with Shift held, as it already did on a USB keyboard.
- **Images can be opened on a picture:** Files and the desktop now open
  `.png` and `.bmp` in Images, on that picture.

## Coming next: 0.9.14, the HavenDOS SDK

Kyan's list: compilers and tools (C, an assembler, make), and building
apps for HavenDOS that run in HavenDOS. The first step is an app loader,
so a program built in HavenDOS can be started without rebuilding the
kernel. Building ISOs comes after that.
