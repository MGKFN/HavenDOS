# HavenDOS v0.9.15.9 Beta "Chronos" — Wi-Fi: the scan, third try

Kyan's photo of 0.9.15.8 on the HP, 9 December, 21:55:

    Scan done after 842 ms: 4 frames heard, 0 networks.
    Card's report: 32 channels done, 16 beacons (0 at 2.4 GHz, 0 at 5 GHz), state 7, country --
    channel:beacons  1:5 2:0 3:0 4:1 5:1 6:1 7:0 8:1 9:0 10:0 11:3 12:0 13:0 36:0 40:1 ... 108:3 ...
    air ring index 0 -> 4, interrupt status C000001 -> C000005, wake-RX signals 0
    Frames came in, but none was a beacon.

So **the radio works**: the card tuned to all 32 channels and heard 16
beacons, 5 of them on channel 1. What failed is the handover: 4 frames
reached HavenDOS and it did not take any of them as a beacon.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 55/55.
> `make test` passes.

## What changes

- **Frames forwarded through the firmware are read.** Linux
  (`mt7921_queue_rx_skb`) reads three kinds of packet as a received
  frame: a normal frame, a "normal MCU" frame, and an event marked with
  flag 1, which can come in on the answers ring. HavenDOS only read the
  first kind, and only on the air ring. Both rings are checked now.
- **Every frame is accounted for.** After the scan, `wifi scan` prints:
  - the frames by kind;
  - why each frame that was not counted as a beacon was left out: too
    short, not a frame, bad checksum, already a data frame, cut short, or
    a frame but not a beacon;
  - a one-line summary of the first six frames: ring, kind, flag, length,
    which header groups it has, where the 802.11 header starts, and its
    first two bytes;
  - any other messages from the card during the scan, by id.

  If no networks show up this time, that photo says exactly what the
  four frames were.

## For the photo

Run `wifi start`, then `wifi scan`. The useful lines are everything from
"Scan done" down.
