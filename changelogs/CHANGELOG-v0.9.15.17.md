# HavenDOS v0.9.15.17 Beta "Chronos" — Wi-Fi: a unicast answer

Kyan's photo of 0.9.15.16 on the HP, 10 December, 14:02 (2.4 GHz,
channel 1):

    Message 3 of 4 checks out (MIC good), group key received.
    Connected to KPN Steven en Kirsten with WPA2.
    No address from the router (sent 2 frames, got 0 back, 14 not decrypted).
      not decrypted: group, sec 0 CM, key id 1    (four times)
      keys given: pairwise on entry 1, group key id 1 on entry 19

The new lines explain it. Every frame that failed was a group frame (to
everyone), encrypted with group key 1. The card matched each one to a
table entry that has no key 1: "sec 0" means no cipher, and CM means
cipher mismatch. So the group key isn't where the card looks for it.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 82/82.
> `make test` passes.

## Two changes, aimed differently

- **DHCP asks for a unicast answer over Wi-Fi.** The DHCP request had
  the "broadcast" flag set, so the router answered to everyone, with
  the group key. Over Wi-Fi the flag is now off. The router answers to
  our own address, encrypted with the pairwise key, which sits on the
  router's entry where the card does find it. The network stack already
  accepts a DHCP answer addressed to an IP it doesn't have yet (since
  0.8.9.8). Ethernet and USB still ask for broadcast.
- **The group key on the router's entry too.** The card most likely
  matched the group frames by sender, which is the router, so entry 1.
  The group key is now installed on entry 19 (as in Linux) and on entry
  1 under its own key number. The pairwise key goes in last, so key 0
  stays the one used to send.

If the address arrives, `ping` and the web should work even if group
frames still fail. Most traffic to one computer is unicast.

## Also seen in that photo

The handshake took three tries of message 2 before message 3 came on
2.4 GHz. The "answer the newest message 1" change from 0.9.15.16 got it
through. The key took 3 ms to work out, so the speed of that step was
never the problem.
