# HavenDOS v0.9.19.2 "Aphrodite" — 0.9.19 complete

21 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

Kyan: "what was left as 0.9.19.2 pls so we can merge 0.9.19 into one
release". This is 0.9.19 and 0.9.19.1 (the App Library) with what was
left of the 0.9.19 plan, as one release.

## The games, in the new style

2048, Tetris, Snake, Memory, Tic-Tac-Toe, Breakout and Pong are drawn in
the window's pixels like the 0.9.19 apps: rounded tiles and cards, score
chips top right, the keys at the bottom, dark or light with the Mode.

- **2048**: arrows, or drag a tile with the mouse. N starts again.
- **Tetris**: a ghost piece shows where it lands, a fair bag of the seven
  pieces, Space drops, P pauses. The board fits the window (the old one
  ran past the help bar).
- **Snake**: a checkered field, apples, the snake speeds up as it grows.
- **Memory**: the app icons are the cards. Click two, or arrows + Enter.
- **Tic-Tac-Toe**: click a square. Hard never loses, H switches to Easy.
- **Breakout** and **Pong**: the mouse moves the paddle.

The old text games still run where there is no window (the shell).

## Small apps, in the new style

- **Clock** is one app with three tabs: a clock face with the date,
  a **Stopwatch** with laps, and a **Timer** that rings.
- **Calendar**: a month at a time, today in red, arrows or the buttons.
- **Converter**: kinds as tabs, the unit from a list, every answer as a
  card. The first number typed replaces the 1. Its last result no longer
  sits on the help bar.
- **Notes**: type and Enter to add, double-click to change, Delete removes.

## Night light and Windows+L

- **Settings > Appearance > Night light**: Off, A little warm, Warm, Very
  warm. It takes blue out of everything on the desktop and is kept after
  a restart.
- **Windows+L** locks the screen (the sign-in screen). The Windows key on
  its own now opens Start when it comes up, so Windows+L does not open
  Start as well.

## Fixes from the 0.9.19 screenshots

- Pixel apps draw once more right after a click or a key, so a click
  shows straight away instead of after the mouse moves (Settings; the
  File Manager now takes a click before it draws the list).
- Choosing any theme moves the default wallpaper with it (Daylight for
  light themes, Bloom for dark), not only the Mode row. White icon labels
  were hard to read on Daylight after going back to Studio.
- Start search finds plurals ("wallpapers"), and "wallpaper" goes to
  Settings > Appearance, where the wallpaper is.
- The theme list in first-run setup scrolls; "Studio Light" sat on the
  key hint.
- System > Storage no longer marks a disk as "HavenDOS runs from this
  one" in a live session from the ISO (it runs from memory).

## Not in this release

- The sign-in and lock screen still use the text style.
- Reminders, Paint, Hex Viewer, the hardware info apps, Quiz and
  Minefield still use the text style.
- Virtual desktops and a second screen.
