# HavenDOS v0.9.15.20 Beta "Chronos": Wi-Fi, now for real downloads

**0.9.15.19 got HavenDOS online over Wi-Fi.** On the HP it joined
"KPN Steven en Kirsten", got the address 192.168.2.14 by DHCP, and
`ping 1.1.1.1` answered 4 out of 4 at 15 ms.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 84/84.

## HTTPS: "the secure connection failed"

Small packets such as ping and DHCP worked. Big answers didn't: a web
page, or the certificates a TLS server sends.

Routers send big downloads as **A-MSDUs**, several packets packed into
one frame. The card unpacks them and hands HavenDOS one frame per
piece. Each piece looks like this:

- the 802.11 header;
- 2 padding bytes;
- the piece's own destination, source and length;
- then the data.

HavenDOS expected the data right after the header, so it threw away
every piece. Those pieces are now read, using the source and
destination the piece itself carries. The receive queue has also grown
from 16 to 64 frames, because a TLS answer arrives as many frames at
once.

## `wifi status`

While you're connected, `wifi status` now shows:

- the network and access point;
- the channel;
- your address and the router's address;
- frame counters, including A-MSDU pieces.

Before, it probed the card again. That only made sense before joining,
and could disturb a card that's in use.
