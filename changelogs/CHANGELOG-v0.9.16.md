# HavenDOS v0.9.16 Beta "Aeolus": Wi-Fi for everyone

> **Not tested on a real machine.** `make test` passes (the Wi-Fi simulator
> now runs 121 checks). Settings > Wi-Fi was checked in QEMU, which has no
> Wi-Fi card.

0.9.15.24 got the HP online over Wi-Fi: HTTPS and Discord worked. It still
took four commands after every boot, and after about ten minutes it stopped
working. 0.9.16 fixes both.

## Wi-Fi that stays up

- **The ten-minute drop is fixed.** Routers change the encryption keys every
  so often. HavenDOS didn't answer, so the router stopped talking to it:
  frames still went out and were acknowledged, but nothing came back. Both
  kinds of key change are answered now: a new group key, and a whole new
  pairwise key.
- **It comes back by itself.** When the router sends HavenDOS away, its
  beacons stop, it stops acknowledging, or nothing comes back for 20 seconds,
  Wi-Fi reconnects on its own, with a notification.
- **`wifi start` works more than once.** Each `wifi`, `wifi status` and
  `wifi start` mapped the card again until there was no room left ("BAR0 is
  above 4 GB and could not be mapped"). Now it's mapped once per boot.

## Wi-Fi without commands

- **Saved networks.** A network you join with a password is remembered, up
  to 8 of them. What's stored is the key made from the password for that
  network, never the password itself. It's kept in `.wifinets` on the install
  (in memory only on a live USB) and is never printed or logged.
- **Joins by itself.** A few seconds after boot, HavenDOS starts the card,
  scans and joins the strongest saved network. It waits if tethering or a
  cable already has the network, and stops after `wifi disconnect`.
- **Settings > Wi-Fi.** Turn Wi-Fi on or off, turn auto-join on or off,
  search for networks (signal, password or open, saved), press Enter to join
  (it asks for the password once), and forget saved networks with D. When
  connected it shows the address.
- **The quick panel** (the sliders button on the taskbar) shows Wi-Fi at the
  top: the network you're on, or Off. Clicking it opens Settings > Wi-Fi.
- New commands: `wifi disconnect`, `wifi connect`, `wifi saved`,
  `wifi forget <name>`, `wifi auto on|off`, `wifi fast on|off`,
  `wifi rate auto|fixed`, `wifi help`.

## Faster Wi-Fi

- Data used to go out at the slowest rate the router allows (6 Mb/s on the
  HP's 5 GHz network). Now the card's own rate control picks the rate.
- HavenDOS now asks routers for 802.11n (HT, with WMM). If the router won't
  associate with it, or nothing comes back afterwards, it joins again without
  802.11n and remembers that router for the rest of the boot.
- If the router stops acknowledging the card's chosen rates (16 frames in a
  row), it falls back to the fixed rate by itself.
- `wifi status` shows the rates in use and how many key changes were answered.

## iPhone tethering, really without commands

On 0.9.15.24 Kyan still had to type `pair` and then `ifconfig dhcp`.

- After the phone's session opens, the phone's network card is now made the
  active one, the old address is dropped, and DHCP asks again. Before this,
  DHCP thought it was already finished as soon as any earlier address had
  come from DHCP (a previous plug-in, Wi-Fi, or boot).
- A phone plugged in while locked is waited for over two minutes, not 30
  seconds, with an "unlock it" notification. A refused session is tried
  again up to five times before giving up.

## Also

- Settings > Network shows the network card that's actually in use, not
  always the first one.
- `net/netdev.c`: `netdev_unpin()`, so a network card that was chosen and
  then went down (Wi-Fi disconnected) no longer keeps the network.
