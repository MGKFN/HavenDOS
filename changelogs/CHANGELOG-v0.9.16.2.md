# HavenDOS 0.9.16.2 "Aeolus": bug fixes

The first release published as **Stable**. From now on every release is a
full GitHub release and marked Latest. The older pre-releases are switched to
full releases when this one is published.

## Fixed

- **`|` works as a pipe.** Only " . " (a dot between spaces) did, a leftover
  from when the keyboard could not type `|`. So `dmesg | grep tether` ran
  `dmesg` alone. Both forms work now, and the Terminal's banner says `|=pipe`.
- **`dmesg | grep wifi` (or `| grep tether`) works.** `dmesg` drew its pager
  straight to the screen, so a pipe got nothing and you saw the whole log
  instead. With a pipe it now sends plain lines with no paging.
- **Pipes hold 64 KB, up from 8 KB.** A long session's log did not fit, and
  the newest lines (usually the ones you want) were cut off.
- **Quieter Wi-Fi scans in the log.** Every scan, including each automatic
  reconnect, put about 15 lines of the card's internal counters into dmesg.
  They still appear on screen for `wifi scan`, but go into the log only when
  a scan finds nothing, which is the case they are for.

## Carried over from 0.9.16.1

- The card's "beacons stopped" is checked with the router before Wi-Fi is
  dropped. Not yet confirmed on the HP.
