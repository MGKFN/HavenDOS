# HavenDOS v0.9.15.18 Beta "Chronos" — Wi-Fi: the keys were being removed

Kyan's photo of 0.9.15.17 on the HP, 11 December, 18:08:

    Connected to KPN Steven en Kirsten with WPA2.
    No address from the router (sent 2 frames, got 0 back, 9 not decrypted).
      not decrypted: group, sec 0 CM, key id 1    (four times)
      keys given: pairwise on entry 1, group key id 1 on entries 19 and 1

The group key was now on the router's entry too, and the card *still*
saw no cipher there ("sec 0"). That pointed at the command itself, not
where it went.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 82/82.
> `make test` passes.

## The bug

The card's key command (STA_REC_KEY_V2) starts with a byte that Linux
fills with mac80211's `set_key_cmd`. In that list `SET_KEY` is **0** and
`DISABLE_KEY` is **1**. HavenDOS sent 1. Every key "installed" since
0.9.15.13 was really a request to remove it:

- the card never had the pairwise key, so frames we sent marked
  "protected" didn't go out properly encrypted, and the router couldn't
  read the DHCP request;
- it never had the group key either, hence "sec 0, CM" on every frame
  coming in.

The handshake itself (messages 1 to 4) doesn't use the card's keys,
which is why "Connected" worked all along.

The byte is now 0. The simulated card in the tests now also rejects
the wrong value, so this can't come back unnoticed.

## Also

Before asking for an address, `wifi join` now forgets the previous
address. On the HP, a failed attempt left the iPhone's address
(172.20.10.8) in place, and `ping` then tried to use it over Wi-Fi.
