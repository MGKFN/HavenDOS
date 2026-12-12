# HavenDOS v0.9.15.23 Beta "Chronos": USB that stays put, tethering by itself, and the Wi-Fi size test

> **Not tested on a real machine.** `make test` passes; test_kpoll 186/186
> (9 new checks).

## USB: unplugging one device no longer breaks the others

Kyan, 12 Dec: "when smth disconnects it still fails all other usb devices
so hot-plug never rlly works".

Every plug event used to walk the **whole** bus: every device was given back
to the controller and every port was reset, the mouse, the keyboard and the
iPhone included. A device slow to come back from that reset was lost, and
the phone's network was dropped every time anything was plugged in or out.

Now a plug event walks **only the port that changed**. Everything else keeps
its place, its address and its connection. The phone's network is dropped
only when the phone itself is unplugged. `usb rescan` still walks the whole
bus, and so does a plug event on a hub.

## iPhone tethering works out of the box

Kyan: "Tethering should work OOB".

Plug the iPhone in with Personal Hotspot on:

- **The first time,** HavenDOS makes its keys in the background (about a
  minute on the HP; the desktop keeps working), then the phone asks
  **Trust This Computer?** A notification says so. Tap Trust.
- **Every time after that,** it connects within a few seconds.

You get a notification "iPhone tethering is on", and an address without
`ifconfig dhcp`. No `pair` needed. `pair auto` says what it is doing;
`dmesg | grep tether` has the details. `pair` still works by hand.

## Wi-Fi: what 0.9.15.22 showed, and the test that finds the size

On the HP: `wget https` failed, `wget http` said "send failed", 160 frames in,
**none bigger than 575 bytes**, and none came in pieces. So 0.9.15.22's fix
was not the cause: big frames never arrive at all. Small ones (DHCP, DNS,
ping, the start of a TCP connection) get through both ways.

- **`wifi sizes`** pings the router with growing sizes (64 to 1400 bytes)
  and says for each one whether it came back. One photo shows exactly where
  it stops.
- **`wifi status`** now also shows how many of our data frames the router
  acknowledged, frames in by size, and the card's bad-checksum count.
- Frames the card has already turned into Ethernet were thrown away. They
  are now taken. If the big frames were arriving that way, this alone fixes it.
