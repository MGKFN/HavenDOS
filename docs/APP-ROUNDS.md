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
| Dice | 25 Dec 2026, 1.1.0 | dice of 4 to 100 sides, hold and roll again, earlier totals | a score sheet for five dice |
| Lights Out | 25 Dec 2026, 1.1.0 | stars, earlier levels, undo, hint | bigger boards |
| Hangman | 25 Dec 2026, 1.1.0 | three subjects more, a hint, a word from a friend | Dutch words |
| Fortune | 25 Dec 2026, 1.1.0 | lines you keep, twenty new ones | your own lines |
| ASCII Art | 25 Dec 2026, 1.1.0 | two lines, a box, a big size | a picture turned into letters |
| Hacker Mode | 25 Dec 2026, 1.1.0 | four colours, three kinds of code | a full screen of its own |
| Four in a Row | 25 Dec 2026, 1.1.0 | undo, hint, a kept score, who begins changes | a stronger Hard |
| Weather, Slides, Video Player | 25 Dec 2026, new | | |
| ClassiCube, Clock & Calendar | 24 Dec 2026, new | | |
| Writer, Sheets | 24 Dec 2026 | presentations beside them | |
| Paint | 23 Dec 2026, 1.0.2 | a crash fixed | bigger pictures, text, your own colours |
| Castle 3D, GB Player, 3D Tour | 23 Dec 2026, new | | |
| Solitaire | 22 Dec 2026, new | | three cards at a time, best time |
| Sudoku | 22 Dec 2026, new | | best times, mistakes shown or not |
| Comets | 22 Dec 2026, new | | a list of best scores, more to pick up |
| Quiz | 22 Dec 2026, new | | more questions, two players |
| Chess, Pinball, DOOM | 22 Dec 2026, new | | |
| Hello | 21 Dec 2026, new | | show the newer calls of `haven` |
