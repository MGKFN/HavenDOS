# HavenDOS v0.9.18.5

## `>` saves everything a command prints

`irq > /USB/irq.txt` wrote an empty file. Commands like `irq`, `power` and
`kpoll` print straight to the screen, and only some commands went through
the shell's pipe buffer. While the shell captures output for a pipe or a
redirect, everything a command prints now goes into it. So `irq | grep
cpu` works too. A failed write says so ("Could not write /USB/...")
instead of reporting the bytes as written.

## `save <command>`

A quick way to keep test output without taking photos. `save irq` runs
`irq` and writes what it printed to the FAT32 USB stick as
`/USB/irq-HHMMSS.txt` (the command's name and the time). Pipes work:
`save dmesg | grep bt`. Without a stick, the file goes in the current
folder.

Checked in QEMU with a GPT FAT32 stick: `edit /USB/biology.txt` + Ctrl+S,
`cp notes.txt /USB/notes.txt` and `save irq` all wrote real files.
