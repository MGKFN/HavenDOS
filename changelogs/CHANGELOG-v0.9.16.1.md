# HavenDOS v0.9.16.1 Beta "Aeolus": Wi-Fi stays connected

> Tested in the Wi-Fi simulator (`make test`, 123 checks). The fix itself is
> for the HP and has not been seen on it yet.

## What the HP showed on 0.9.16 (13 Dec)

- Saved networks joined by themselves at boot, and reconnecting worked.
- iPhone tethering came up with no commands ("tether: session open --
  iPhone tethering is on", "Apple USB Ethernet carrier up").
- But Wi-Fi dropped about 30 seconds after **every** join with
  "lost KPN ... (beacons stopped 65535)", while the router sat at -39 dBm.

## Fixed

- The card's "beacons stopped" event (MCU event 0x13) no longer drops the
  connection on its own. HavenDOS now asks the router (an ARP for it over
  Wi-Fi, once a second). Anything from the router means it is still there
  and the connection stays up. Eight asks with nothing back drop it as before.
- `wifi status` says how many times the card's warning turned out wrong.
