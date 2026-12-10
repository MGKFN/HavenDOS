# HavenDOS v0.9.15.14 Beta "Chronos" — Wi-Fi: why no message 3?

Kyan's photo of 0.9.15.13 on the HP, 10 December, 13:08:

    Associated, AID 26.
    Handshake message 1 of 4: key info 008A, ANonce 39729343C61EFAF6...
    Turning the password into the key (PBKDF2, 4096 rounds)...
    Sent message 2 of 4. Waiting for message 3...
    No message 3 came. A photo of this helps.

Joining works every time now. The router answered our message 2 with
silence. That has two possible causes:

- **It never heard message 2:** our data frames don't make it onto the
  air.
- **It heard it and rejected it:** a wrong password, or something in the
  message it didn't like.

That photo can't tell which. This release makes the next one able to.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 77/77.
> `make test` passes.

## What changes

- **Did the router hear it?** HavenDOS now asks the card for a TX status
  on every frame it sends: the report saying whether the router
  acknowledged it. After each message 2, `wifi join` prints the result:
  "the router ACKed it", "no ACK from the router", or "queue timeout
  (never sent)".
- **Repeats are counted.** A router that heard message 2 and didn't
  accept it sends message 1 again. `wifi join` counts these. If
  message 2 was ACKed and the router still repeats message 1, it says
  the most likely reason is the password (capitals count).
- **A new ANonce is followed.** If the router starts over with a new
  random number, the session key is worked out again from it.
- **The network's own record.** Like Linux on association, the card now
  also gets the network's own entry (the one for broadcast and
  multicast) with the router's address.
- **The key maths, checked separately.** The session key derivation is
  now also checked against a reference worked out with Python's own
  HMAC, not only against our own code. It matches.

## For the photo

Run `wifi start`, `wifi scan`, `wifi join KPN Steven en Kirsten`, and
type the password carefully. Photograph everything from "Joining" down,
especially the "message 2 (try ...)" lines.
