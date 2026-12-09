# HavenDOS v0.9.15.8 Beta "Chronos" — Wi-Fi: the scan, second try

On the HP on 9 December, 0.9.15.7's `wifi scan` set up the radio without
an error. The card took every setup command. Then it said "scan done"
after only **844 ms**, and **no frames at all** reached HavenDOS. A
passive scan of every channel should take several seconds. Either the
radio did not really scan, or it heard networks and the frames never
reached HavenDOS. That photo cannot tell which, so this release makes
the next one able to.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 53/53.
> `make test` passes.

## What changes

- **The channels are listed.** The scan used to ask for "all channels",
  which the card works out from the country list HavenDOS sent it
  earlier. If the card ignored that list, there were no channels to
  scan, which would explain the 844 ms. The scan now names its channels:
  1–13 at 2.4 GHz and 19 at 5 GHz, the 32 the request holds.
- **The card's own report is printed.** The card's "scan done" message carries a
  report from the card: channels done, beacons heard (2.4 GHz and 5 GHz
  separately), the country it thinks it is in, and beacons per channel.
  - Beacons counted but nothing arrived: the problem is between the card
    and HavenDOS.
  - No channels done: the problem is the scan request or the radio setup.
- **Where the frames went.** A new line shows whether the card moved its
  index on the air ring (ring 2), the interrupt status before and after,
  and how many "wake RX" signals it sent.
- **"Wake RX" is answered.** The card can signal "there is data for you";
  Linux acknowledges that by writing it back, and HavenDOS did not. It
  does now, while it waits for answers and while it scans.

## For the photo

Run `wifi start`, then `wifi scan`. The last four lines before the
prompt are the ones that matter: "Scan done", "Card's report",
"channel:beacons" and "air ring index".
