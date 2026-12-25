# HavenDOS v0.9.21.1 "Dionysus" — faster 3D, no lag while updating, Settings with a reset

Released 25 December 2026. **Stable.** Tested in QEMU, not on a real PC.

A small feature update to 0.9.21, made of what came up while using it.

## Updates and downloads

- **The desktop stays smooth while HavenDOS updates or an app downloads.**
  The pointer, the keys and your windows no longer stop for a moment each
  time a file is read or written.
- Updating from a USB stick is much faster, though a very slow stick can
  still be felt a little. The search for disks at the start of an update no
  longer stops everything.
- Windows draw themselves again only when the pointer reaches something that
  changes, such as a button. That makes them quicker all the time, not only
  during a download.
- A Calculator key you press on the keyboard goes dark again by itself.
- For testers: `perf lag` in the Terminal shows how long the desktop kept you
  waiting while something ran in the background.

## Faster games and 3D

- **All processor cores draw.** Until now HavenDOS used one core for
  everything. The others now help with 3D and with bringing large pictures to
  the screen. On the PC HavenDOS is built on, the island of 3D Tour at
  1920 x 1050 went from 21 to 70 pictures a second with four cores.
- **No more lost time between pictures.** Up to a hundredth of a second was
  lost on each one.
- **Full speed while a game runs.** HavenDOS asks the processor for its
  highest clock speed then, and goes back to saving energy afterwards.
- **Benchmark** in four games: 3D Tour (a button), DOOM and Castle 3D (B on
  the title) and ClassiCube (Esc > Options > Graphics options). The same run
  every time, then the pictures a second, the slowest 1% and what it was last
  time. Your ClassiCube world is saved first and comes back.
- `perf cores` in the Terminal tests the cores and shows how fast each one
  runs. Safe Mode, or `nosmp` on the boot line, uses only one core, as
  before.

## Repairs

- A game that starts while another one is still open no longer gets the keys
  you typed in between.
- **Caps Lock's light works**, on built-in, USB and Bluetooth keyboards. On a
  USB keyboard Caps Lock itself did nothing before; it does now.
- **The full screen message goes away** after a few seconds, in games too.
- The Terminal no longer turns black after F11.
- **Trash is a folder in File Manager**, with Put back and Empty Trash. The
  Trash shortcuts open it.
- A minimised app comes back when you open it from the desktop or Start.
- The snap choices no longer open by themselves under a pointer that rests on
  the maximise button.

## Settings

- **Five categories**: System, Personalization, Network and devices, Accounts
  and security, Updates and reset. Each opens with an overview that shows what
  is set now. Start search finds the new pages too.
- **Reset** (Settings > Updates and reset). Three choices: only put the
  settings back, remove apps and settings but keep your files and accounts,
  or remove everything. It happens at the next start, and goes on by itself
  if the power fails halfway. HavenDOS itself, its driver firmware, other
  disks and USB sticks are never touched. Deleted files can still be found
  with recovery software until something else is written over them.
- **Security** (Settings > Accounts and security):
  - HavenDOS can lock itself when nobody uses it, and ask for the password
    after the screensaver. Both are off until you turn them on.
  - Passwords are kept in a much stronger way. Yours moves over the first
    time you sign in; you don't have to change it.
  - After five wrong passwords there's a wait, from 30 seconds up to 15
    minutes. Three wrong ones used to restart the PC, open work and all.
  - A list of who signed in, and when.
- The screensaver no longer starts right after you close a window that was
  open for a long time.

## Games

Your best scores and choices are now kept, also after a restart, and each
account has its own. And something new in each game:

- **2048**: the tiles slide, U takes back up to 20 moves, and the game you
  left is still there next time.
- **Tetris**: C puts a piece aside, you see the next three pieces, and full
  rows light up before they go.
- **Snake**: three speeds, with walls or without, a pause, and a golden apple
  after every fifth one.
- **Breakout**: six different walls that get faster, and things to catch: a
  wide paddle, a slow ball, two extra balls or a life.
- **Pong**: Easy, Normal and Hard, or two players at one keyboard (W and S
  against Up and Down).
- **Tic-Tac-Toe**: two players, one more level, and who begins changes.
- **Memory**: boards of 4 x 4, 6 x 4 and 6 x 6.
- **Minefield**: best times, and a click on a number that has all its flags
  opens the squares around it.

Every app gets a turn like this from now on, a few with each version. Seven
App Library apps had theirs already: Dice, Lights Out, Hangman, Fortune, ASCII
Art, Hacker Mode and Four in a Row are at 1.1.0.

## App Library apps in ring 3

- **Chess runs in ring 3**, walled off from the system by the processor: if
  it crashes or hangs, only Chess closes and HavenDOS keeps running.
- Ten more can run that way if you turn it on in the Terminal: DOOM, Pinball,
  Castle 3D, GB Player, Writer, Sheets, Slides, Video Player, and the two with
  3D of their own, 3D Tour and ClassiCube. `app ring3 doom on` does it for
  DOOM, `app ring3 doom auto` sets it back, and `app ring3` lists them all.
