# HavenDOS v0.9.15.24 Beta "Chronos": the real reason web pages failed over Wi-Fi

> **Not tested on a real machine.** `make test` passes.

`wifi sizes` on the HP, 12 Dec, on 0.9.15.23: every echo from 64 to 1400 bytes
came back, the router acknowledged 17 of 17 of our frames, and frames of 1516
bytes arrived. **The radio was fine all along.**

The fault was one layer up. A network card tells the TCP code "sent" by
returning 0. The iPhone's driver does that. The Wi-Fi driver returned the
**length** of the frame instead, and the TCP code counted anything that was
not 0 as a failure. So every piece of data, the request for a web page and
the start of every secure connection, was sent fine and then reported as
"send failed" at once. The connection itself never carried data, so
connecting worked; ping, DNS and DHCP don't go through that check.

- The Wi-Fi driver now returns 0, like every other card.
- TCP now only treats a negative answer as a failure, which is what
  `include/netdev.h` has always said.
- The Wi-Fi simulator checks that a sent frame returns 0.

Everything from 0.9.15.23 (USB that stays put, tethering by itself) is in here.
