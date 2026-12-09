# HavenDOS v0.9.15.7 Beta "Chronos" — Wi-Fi, step 3: `wifi scan`

Step 2 worked on the HP on 9 December. The patch and all three RAM code
regions went into the card, the firmware reported running (state 3), and
it answered with the card's MAC address, **28:2E:89:66:02:88**. This
release adds step 3: listening for networks.

> **Not tested on a real machine.** In `tests/test_mt7902.c` (49/49), a
> simulated chip answers each command and sends beacons over a simulated
> air. That checks the commands, the scan request byte for byte, and the
> beacon parsing, but not that the real chip agrees. QEMU has no MT7902.
> `make test` passes.

## `wifi scan`

It lists the networks around you, strongest first:

    28:2E:...  ch 6  -48 dBm  WPA2  HavenNet

Each line gives the network's address, channel, signal in dBm and
security (open, WEP, WPA, WPA2 or WPA3), then its name, or "(hidden)".
If the card has not been started yet, `wifi scan` runs `wifi start`
first.

The scan is **passive**: the card only listens for the beacons that
networks send about ten times a second, so HavenDOS still transmits
nothing.

## How

Before its first scan, HavenDOS does what Linux does between the firmware
running and a scan. It sets the calibration mode, sets the MAC registers
and turns the MAC on, sets the Netherlands' channel list (with the radar
channels listen-only) and the receive path, sets the receive filter, and
adds a station interface. Skipped, because they only matter for
transmitting: the transmit-power tables and the country power limits.

Then a hardware scan of every channel. Beacons arrive on a second receive
ring, each behind MediaTek's receive header; HavenDOS reads the signal
strength from that header, then the network's name, channel and security
from the beacon. The scan ends when the card says "scan done", or after
15 seconds.

## Also

- The MAC address now prints two digits per byte (`02`, not `2`).
- The patch's build date no longer ends in a stray line break.

## Next

Step 4: joining a network, first an open one, then WPA2. This is where
HavenDOS starts transmitting.
