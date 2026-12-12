# HavenDOS v0.9.15.22 Beta "Chronos": Wi-Fi, the big frames

On 0.9.15.21, on the HP:

    wget https://example.com    ->  Error: the secure connection failed
    wifi status                 ->  26 sent, 206 received (0 in A-MSDU pieces), 0 not decrypted

So it wasn't A-MSDU. **Small packets get through** (ping, DHCP, DNS);
**full-size ones don't**, and every real download is full-size. A TLS
server's certificates are a few of them in a row.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 85/85.

## Frames in pieces

The card is told the longest frame it may hand over in one piece:
1536 bytes, the same value Linux uses. A longer frame comes in
**several pieces**, one per descriptor, and only the last piece is
marked as the end. A 1500-byte TCP segment over Wi-Fi is about 1600
bytes, so it always comes in pieces.

HavenDOS treated every piece as a whole frame. The first half of each
big packet arrived cut short and the second half as nonsense, so TCP
never got its data. The pieces are now put back together first, the way
Linux's mt76 does it. The simulator now sends a 1500-byte packet in
three pieces and checks that it comes back whole.

`wifi status` now also says how many frames were joined from pieces,
and the biggest frame seen.
