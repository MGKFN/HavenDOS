# HavenDOS v0.9.21.2 "Dionysus" — graphics quality, and five apps that do more

Released 27 December 2026. **Stable.** Tested in QEMU, not on a real PC.

@@GRAPHICS@@
## Five apps that do more

Every app gets a turn, a few with each version. This time:

- **Reminders** understands how you say it: `tomorrow 9:30`, `fri 14:00`,
  `in 20 min`, `15 jan`, `every day 8:00`. A reminder can come back every day,
  week, month or year: tick it off and it moves to the next time. What is next
  stands on top, and a double-click changes one.
- **Calendar** shows the reminders of each day, with a dot on days that have
  one, and adds new ones. It also shows the number of each week.
- **Notes** holds 100 notes instead of 18, three times as long, and shows them
  whole. Ctrl+F finds a word in them.
- **Calculator** has brackets, roots, squares, powers and pi. A sum that is
  too large now says so; it used to give a wrong number.
- **Stopwatch** keeps 60 laps instead of 8, marks the fastest and the slowest,
  and copies them. The **Timer** has buttons for the times people use most, and
  goes by ten seconds with Left and Right.

Your notes, reminders and earlier sums are still there.

## Repairs

- **Reminders warn you while an app is open.** The warning only came when the
  desktop itself was in front.
- **Start, Stop, Lap and Reset work with the mouse** in the Stopwatch and the
  Timer. One click was repeated without end, and the desktop hung with it.
- **Settings and System open in their own window** when you start them from
  the Terminal (`open matrix`, `open updates`, `settings sound`, `sysinfo
  network`). They used to take over the Terminal's window and leave their
  picture in it.
- **The number pad works** on USB and Bluetooth keyboards. Num Lock works on
  every keyboard, with its light.
- Opening a song from File Manager or Start while Music is open now plays it.

## More apps in ring 3

- **23 built-in apps can run in ring 3**, walled off from the system by the
  processor: the eight games, Calculator, Reminders, Notes, Calendar, Clock,
  Stopwatch, User Guide, Manual, Terms and Privacy, Images, Event Log, Music,
  Text Editor, Haven Code and Python. If one crashes or hangs, only that app
  closes. It is off until you turn it on: `app ring3 calc on` in the Terminal.
- **Python apps from the App Library** can run that way too, all of them
  unchanged: `app ring3 <name> on`.
- In ring 3, none of these apps can open the passwords, the accounts or the
  settings.
