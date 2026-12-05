# HavenDOS v0.9.13.1 Beta "Metis" — online updates over a weak connection

Kyan, 5 December: a photo of the Updates app on the HP, on the iPhone's
hotspot. It found 0.9.13 on GitHub, checked the signature, then stopped:
"HTTP 200, 1581 of 8431 KB arrived (resumed 8x)". Nothing was written, as
designed, but the update could not finish.

> **Not tested on a real machine.** Tested in QEMU with a test build that
> throws away 1 in 50 incoming packets, while the stand-in GitHub also drops
> the connection a third of the way in: the 8.4 MB update completes and is
> byte-for-byte right. `make test`: every suite passes.

## Why it stopped

- Every try got about 200 KB before the line went quiet for 15 seconds.
  After 8 tries in all, it gave up.
- HavenDOS let the server send only 8 KB at a time before waiting for a
  reply: about five packets. When one packet is lost, a server only resends
  it at once if three later packets arrive and get answered. With five in
  flight that rarely happens, so it waits on its own timer instead. That
  timer doubles on every loss until the download looks dead.

## What changed

- **A bigger window:** HavenDOS now lets the server send 32 KB before
  waiting (about 22 packets), so one lost packet is resent at once.
- **More room for packets that arrive early** (16 instead of 4), so the
  packets after a gap are kept rather than sent again.
- **A resent packet that overlaps** what already arrived now gives up its
  new part instead of being thrown away whole.
- **A quiet line gets a nudge:** after a second without data, HavenDOS
  answers again. That re-announces how much room it has (in case that
  message was lost) and, repeated, asks the server to resend what is
  missing.
- **Resuming keeps going while it helps:** instead of 8 tries in all, a
  download resumes as long as each try brings new bytes. It stops after
  4 tries in a row that bring nothing, or 200 in all.

## Updating

- 0.9.12.2 and 0.9.13 can update to this from a stick, or online once more.
- If online still stops on the hotspot, the USB stick from the bundle always
  works.
