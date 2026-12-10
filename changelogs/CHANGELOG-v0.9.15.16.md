# HavenDOS v0.9.15.16 Beta "Chronos" — Wi-Fi: the frames that didn't decrypt

Kyan's photo of 0.9.15.15 on the HP, 10 December, 13:45:

    Connected to KPN Steven en Kirsten with WPA2. Step 4 of 5 done.
    Wi-Fi is now the network. Asking the router for an address (DHCP)...
    No address from the router (sent 2 frames, got 0 back, 7 not decrypted).

The handshake worked again. HavenDOS sent its DHCP request twice, and
seven frames came back from the router. The card decrypted none of
them.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 81/81.
> `make test` passes.

## The likely cause: the network's own entry

HavenDOS asks for its address with the "broadcast" flag set, so the
router answers to everyone. Broadcast frames are encrypted with the
group key, and the card looks that key up in the network's own entry in
its station table (WTBL).

HavenDOS used entry 0 for that. Linux uses entry 19
(`MT792x_WTBL_RESERVED` minus the interface number). Every place that
names that entry now uses 19, as Linux does:

- the interface's broadcast/multicast entry and its own station number,
  when the interface is added and when it joins;
- the network's own station record;
- where the group key is installed.

## If it still fails: what the card said

`wifi join` now prints why, for up to four frames that didn't decrypt:

- addressed to us or to everyone (group);
- the cipher the card saw;
- whether it reported a cipher mismatch (CM), a length mismatch (CLM)
  or a bad checksum (ICV);
- the key number in the frame's CCMP header.

It also prints which entries the keys went to. So the next photo can
tell a missing key from a wrong one.

## Also

- `wifi join` prints the password's length and how long the key took to
  work out.
- If the router repeats message 1 while that runs, HavenDOS answers the
  newest copy. A first answer carrying a stale replay counter is thrown
  away by the router.
