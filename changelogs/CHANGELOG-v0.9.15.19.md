# HavenDOS v0.9.15.19 Beta "Chronos" — Wi-Fi: the frames going out

Kyan's photo of 0.9.15.18 on the HP, 11 December, 18:25:

    Connected to KPN Steven en Kirsten with WPA2.
    No address from the router (sent 4 frames, got 24 back, 0 not decrypted).

**Decryption works now.** Every one of the 24 frames from the router
came out of the card readable, so the key fix in 0.9.15.18 was right.
What's left is the other direction: 4 DHCP requests went out, and no
answer came back.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 82/82.
> `make test` passes.

## The likely cause: two missing fields in the frame descriptor

Every frame HavenDOS hands the card comes with a descriptor (TXD). On
PCIe cards Linux also writes the frame's type and subtype into its 8th
word (TXD7: `mt76_connac2_mac_write_txwi_80211`, `if (mt76_is_mmio(dev))`).
HavenDOS left that word at zero, which says "management frame, subtype
0".

For authentication and association, which really are management frames,
the card coped. A data frame described as management is the likely
reason the encrypted DHCP requests never reached the router. TXD7 now
carries the frame's real type and subtype, as Linux does, and the test
simulator now checks it.

## More to go on if it still fails

`wifi join` now also says what came back:

- how many frames were to us and how many to everyone;
- how many were ARP, how many IPv4, and how many came from a DHCP
  server.

Status reports from the card (TXS) are now also looked for on the
answers ring, not only on the air ring.
