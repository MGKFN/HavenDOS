# Keeping every app moving

Kyan, 25 December 2026: "consistent updates to all apps is needed", and
regularly. So no app stays the way it was first made. This is how.

**A round goes with each version.** Take the apps at the bottom of the lists
below: the ones that have waited longest. Give each one something a person
notices, not just a new number. Then move them to the top with the date.

- **App Library apps** go live as soon as they are on `main`, on every
  HavenDOS their `min_havendos` allows, so test on the current Stable. Raise
  `version` in `app.json`, or nobody is offered the update. An app that needs
  something new from HavenDOS raises `min_havendos` too, and older systems
  keep the version they have.
- **Built-in apps** come with the next version, in its changelog.
- What an app kept for somebody (a score, a drawing, a level) is still there
  after the update. A new version reads the files of the old one.

Test: `python3 harness/appsteps.py --only=<ids>` plays a few steps in each
app and takes pictures; add steps for what is new. On 32 and 64-bit.

## App Library

| App | Last round | What it got | Next time, maybe |
|---|---|---|---|
| Retro PC | 30 Dec 2026, 1.1.0 | an app of its own; VGA graphics, a mouse, FreeDOS, ELKS and MikeOS | sound; its emulators are worked on in RetroPC |
| DOOM, Castle 3D, 3D Tour, ClassiCube | 27 Dec 2026, 1.2.0 | graphics quality from Low to Ultra | |
| Dice | 25 Dec 2026, 1.1.0 | dice of 4 to 100 sides, hold and roll again, earlier totals | a score sheet for five dice |
| Lights Out | 25 Dec 2026, 1.1.0 | stars, earlier levels, undo, hint | bigger boards |
| Hangman | 25 Dec 2026, 1.1.0 | three subjects more, a hint, a word from a friend | Dutch words |
| Fortune | 25 Dec 2026, 1.1.0 | lines you keep, twenty new ones | your own lines |
| ASCII Art | 25 Dec 2026, 1.1.0 | two lines, a box, a big size | a picture turned into letters |
| Hacker Mode | 25 Dec 2026, 1.1.0 | four colours, three kinds of code | a full screen of its own |
| Four in a Row | 25 Dec 2026, 1.1.0 | undo, hint, a kept score, who begins changes | a stronger Hard |
| Weather, Slides, Video Player | 25 Dec 2026, new | | |
| Clock & Calendar | 24 Dec 2026, new | | |
| Writer, Sheets | 24 Dec 2026 | presentations beside them | |
| Paint | 23 Dec 2026, 1.0.2 | a crash fixed | bigger pictures, text, your own colours |
| GB Player | 23 Dec 2026, new | | |
| Solitaire | 22 Dec 2026, new | | three cards at a time, best time |
| Sudoku | 22 Dec 2026, new | | best times, mistakes shown or not |
| Comets | 22 Dec 2026, new | | a list of best scores, more to pick up |
| Quiz | 22 Dec 2026, new | | more questions, two players |
| Chess, Pinball | 22 Dec 2026, new | | |
| Hello | 21 Dec 2026, new | | show the newer calls of `haven` |

## Built-in apps

The games' scores and choices are in `HOME/<name>/GAMES.TXT`, one "name
value" a line (`include/gamekit.h`). Test: `tests/test_pxgames.c`, where bots
play for hours of game time, and `harness/games_rounds.py`. The five small
apps: `tests/test_smallapps.c` (with a bot that clicks at random) and
`harness/smallapps_09212.py`. Music, Event Log and User Guide:
`tests/test_music.c`, `tests/test_radio.c` and `harness/round_09213.py`. File
Manager and Text Editor: `tests/test_fxlist.c`, `tests/test_hcwrap.c` and
`harness/round_09214.py`.

| App | Last round | What it got | Next time, maybe |
|---|---|---|---|
| File Manager | 29 Dec 2026, 0.9.21.4 | several files at once, sorting, a name typed, the path clicked | whole folders copied |
| Text Editor | 29 Dec 2026, 0.9.21.4 | word wrap, Save As, word count, a right-click menu | a bigger letter |
| Music | 27 Dec 2026, 0.9.21.3 | a Find box, songs in order, favourite stations | playlists you keep |
| User Guide | 27 Dec 2026, 0.9.21.3 | written again for today's HavenDOS | a search box |
| Event Log | 27 Dec 2026, 0.9.21.3 | Copy | a line's own page |
| Calculator | 27 Dec 2026, 0.9.21.2 | brackets, root, powers, pi, "Too big" | sin, cos and log |
| Notes | 27 Dec 2026, 0.9.21.2 | 100 long notes, Find, Copy, To the top | colours you choose |
| Reminders | 27 Dec 2026, 0.9.21.2 | "tomorrow 9:30", repeats, changing one | "again in 10 minutes" |
| Calendar | 27 Dec 2026, 0.9.21.2 | the reminders of a day, week numbers | a week at a time |
| Stopwatch, Timer | 27 Dec 2026, 0.9.21.2 | 60 laps, fastest and slowest, common times | two timers |
| 2048 | 25 Dec 2026, 0.9.21.1 | tiles that slide, undo, the game is kept | a 5 x 5 board |
| Tetris | 25 Dec 2026, 0.9.21.1 | hold, three pieces to come, full rows light up | keys held down move smoothly |
| Snake | 25 Dec 2026, 0.9.21.1 | three speeds, no walls, golden apples, pause | obstacles, held keys |
| Breakout | 25 Dec 2026, 0.9.21.1 | levels, four things that fall, keys you can hold | bricks that take two hits |
| Pong | 25 Dec 2026, 0.9.21.1 | three levels, two players, pause | |
| Tic-Tac-Toe | 25 Dec 2026, 0.9.21.1 | two players, a level more, who begins changes | |
| Memory | 25 Dec 2026, 0.9.21.1 | three sizes, more pictures | two players |
| Minefield | 25 Dec 2026, 0.9.21.1 | best times, a number opens its neighbours | your own size |
| Camera, Clock's alarms, Images, Terminal tabs, zip | 24 Dec 2026, 0.9.21 | new, or a large addition | start the next round here |
| Settings, Trash | 25 Dec 2026, 0.9.21.1 | by their own threads | |
