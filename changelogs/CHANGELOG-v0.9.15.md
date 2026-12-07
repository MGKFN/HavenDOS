# HavenDOS v0.9.15 Beta "Chronos" — the desktop, rebuilt

Kyan, 7 December, with two photos and a wishlist: a taskbar of icons, a
clock that opens a calendar, no top bar, shutdown that works, built-in
wallpapers, brightness, live usage figures, and a smoother system. He
asked for this before the SDK: "I want the desktop interrupts stuff
first everything moves to 0.9.16".

> **Not tested on a real machine.** In QEMU (BIOS and UEFI): shutdown
> powers the machine off; the taskbar, calendar, quick panel and
> wallpapers were checked on screen; uptime matches the host's clock; an
> idle desktop uses about 13% of a host core instead of 102%; the ESP
> update test passes; Haven Code's test 10/10; `make test` passes.
> Brightness cannot be tried in QEMU (there is no Intel panel there).

## The taskbar

- **Icons only.** Open apps show as their icon, with no name beside it.
- **A pinned app has one button.** When a pinned app is open, its pin
  shows it with a dot under the icon (a line when it is in front), and no
  second button appears for it. Clicking the pin brings the window
  forward, or minimises it when it is already in front.
- **A taller bar**, at least one and a half times the height of a title
  bar.
- **A Start button of its own**: the TH mark of Tech Haven Studios.
- **The clock** shows the time over the date (day-month-year). The
  version number is gone from it.
- **"RAM free" and "up"** are no longer printed on the desktop. They are
  in the quick panel (below).

## The calendar

Click the clock: a flyout with the time to the second, the weekday and the
full date, and the month with today marked. The arrows (or Left and Right)
go to other months. Esc, Enter or a click outside closes it.

## The quick panel

A new button left of the bell opens it:

- **Brightness**: a bar to click or drag, or Left and Right in steps of
  10. On a machine whose panel HavenDOS cannot drive, it says why.
- **Memory, Processor, Storage**: how much is in use, updated every half
  second while the panel is open. Processor is how busy the CPU has been
  (from the time it spent waiting).
- **Uptime**, and a **System monitor** button that opens System.

There is no GPU figure: HavenDOS draws everything with the CPU, so there
is no GPU work to measure yet.

## No top bar

On the desktop, the bar along the top is gone. The wallpaper (or the
theme's pattern) fills that row instead.

## Shutdown turns the machine off

- Shut down used to stop HavenDOS and leave the machine on. It now uses
  ACPI, as other operating systems do: it finds the machine's tables
  (from the BIOS area, or from the UEFI memory map) and asks for the "S5"
  off state.
- The new command `acpi` shows what was found, so a machine where it
  fails can be diagnosed from one photo.

## Built-in wallpapers

Start > **Wallpapers**: Haven, Ember, Ocean, Aurora, Dusk and Paper, all
drawn by HavenDOS itself, so they take no space on disk. "None" goes back
to the theme's colours. The choice is kept across restarts.

## Brightness

On Intel laptops like the HP, brightness is set through the display
engine's backlight controls. This is new and untested on hardware: if the
quick panel says "not available" on the HP, a photo of it says why.

## Smoother: the timer, the clock and idle

- The system timer runs at 1000 Hz (it was 100), so timing is finer.
  Polled devices are still checked 100 times a second.
- Time is measured with the processor's own counter (the TSC), calibrated
  at startup, instead of reading the timer chip each time.
- When there is nothing to do, HavenDOS halts the processor until the
  next interrupt instead of spinning. That is what makes the processor
  figure possible, and it should make the HP's fan quieter.
- USB and the network are still polled. Moving them to interrupts is
  planned, not done.

## Apps in windows

- An app in a window no longer repeats its own name in a bar inside it
  (the File Manager, among others): the window's title bar already says
  it.
- The Wallpapers window fits all its tiles at any size.
- The installer no longer says the ISO has no live desktop: it points to
  the first boot entry, a live session.

## Not in this release

- The new look for every app (the File Manager, System and the other
  text apps). That is the next desktop job.
- The System and Settings pages that still open apps of their own.
- Interrupts for USB and the network.
- Known: after closing a flyout with Esc, the first click sometimes does
  nothing.

## Roadmap

The HavenDOS SDK (an app loader first, then C, an assembler and make)
moves to **0.9.16**.
