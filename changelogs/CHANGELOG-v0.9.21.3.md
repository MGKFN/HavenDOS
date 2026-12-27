# HavenDOS v0.9.21.3 "Dionysus" — the Terminal repaired, and a desktop that moves

Released 27 December 2026. **Stable.** Tested in QEMU, not on a real PC.

## The Terminal shows what commands print again

On screens of 1600 x 900 and larger, Full HD included, the Terminal was wiped
after every command. The same happened on any screen with a size above 100% in
Settings > Display. That is repaired, and so is what came with it:

- Opening the Terminal no longer squeezes the taskbar.
- The "Full screen" message no longer gets stuck in the Terminal's text.
- Changing the size in Settings saves the right screen layout, and the text in
  an open Terminal stays in place.
- After `edit`, the prompt is there right away. It was hidden until you
  pressed Enter.

## Windows and menus move

- Windows open, close, minimise, maximise and snap with a short animation.
  Start, the taskbar's panels and menus fade in and out too.
- **Settings > Display > Animations** turns this off. Best performance leaves
  it out as well, and so does a PC that is too slow for it.
- A window you bring back from the taskbar no longer keeps the grey outline of
  one in the background.

## Games

- **The mouse pointer is there as soon as a game's menu opens**, in every game
  that hides it. It used to stay away until you moved the mouse. Esc on a USB
  keyboard gives the mouse back too.
- **DOOM and Castle 3D 1.2.1**: choose with the mouse in their menus. On the
  title the pointer is free, so you can click Graphics and Benchmark.
- What you type into Start no longer reaches the game behind it.

## A quieter start

The startup tune plays once, more softly, and never louder than at 60% volume.
Part of it used to play twice, with a notification sound on top.

## Alt+F4 closes a window

It does the same as the window's X, in every app and game.

## Three apps that do more

Every app gets a turn, a few with each version. This time:

- **Music** finds songs: press Ctrl+F and type part of a title or folder. The
  library is in order now, with track 2 before track 10. Radio keeps your
  **favourite stations** and opens with them. `radio favourites` lists them in
  the Terminal.
- **User Guide** is written again for the HavenDOS of today: Start, snapping,
  the App Library, Bluetooth, USB sticks, updating, and what to do when
  something goes wrong. The old one still said that Wi-Fi did not work.
- **Event Log** copies a line, or the last lines of what you see, to paste
  somewhere else.

## Settings scrolls

A page that is longer than the window scrolls, with the wheel, the arrow keys
or the bar at its right. In a window of the normal size the last rows of
Display could not be seen before.

## One switch for ring 3

- **Settings > Security > Run apps in ring 3** does it for every app that
  supports it: 23 built-in apps and the apps from the App Library. An app that
  crashes or hangs then closes alone, and HavenDOS keeps running.
- It is **off** until an administrator turns it on, and counts from the next
  time an app opens. Chess runs in ring 3 either way. Type "ring 3" in Start
  to find the switch.
- `app ring3 doom off` in the Terminal still chooses for one app, and
  `app ring3 doom auto` follows the switch again.
- File Manager, Discord, Retro PC, Camera, Settings, the Terminal and other
  parts of the system don't run in ring 3.

## Good to know

- After you change the size in Settings, a Terminal behind that window looks
  garbled until you bring it to the front.
