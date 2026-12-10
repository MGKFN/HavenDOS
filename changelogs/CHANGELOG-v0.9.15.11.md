# HavenDOS v0.9.15.11 Beta "Chronos" — Wi-Fi step 4a: joining

On 10 December, 0.9.15.10's `wifi scan` on the HP listed **22 networks**:
names, channels, signal and security, at 2.4 and 5 GHz. The beacons come
in through the firmware on the answers ring, which 0.9.15.9 started
reading. Step 3 is done.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 65/65 against
> a simulated MT7902 and a simulated router. `make test` passes.

## New: `wifi join`

    wifi scan
    wifi join KPN Steven en Kirsten        (or: wifi join 1)

The scan list is numbered now, and `wifi join` takes a name or a number.
It does what Linux (mac80211 + mt7921) does for a station, in the same
order:

1. **Station record:** gives the card a record for the router
   (basic, PHY, rates, state, WTBL).
2. **Channel:** asks the card to go to the router's channel and stay
   there, then waits for the card's "granted".
3. **Authentication:** sends it, waits for the answer, up to three
   tries.
4. **Association:** sends the network's name, the router's own rates,
   and for WPA2 the security info (AES-CCMP, password login). Reads the
   answer and the AID.
5. **Records updated:** tells the card the router's address and channel,
   and that we're connected.
6. **WPA2:** waits for the router's first handshake message and prints
   its key info and the start of its random number.

Frames go out on TX ring 0 the way Linux's PCIe driver sends them. Each
gets a 32-byte TX descriptor and a hardware pointer block, at a fixed
rate: the lowest rate the router lists as basic. No password is asked for
or used yet. That's step 4b.

For now HavenDOS joins at the old 802.11a/b/g speeds (up to 54 Mbit/s).
The faster 802.11n/ac rates come after the connection works.

## Fixed

- The frame summary line in `wifi scan` printed `fc %02x %02x` literally.
  The kernel's text formatter only knew `%2x`. It now also accepts the
  `0` in `%02x`, everywhere.

## For the photo

Run `wifi start`, `wifi scan`, then `wifi join` with your network's name
or number. Photograph everything from "Joining" down.
