# HavenDOS v0.9.13.3 Beta "Metis" — connections that open on a weak line

Kyan, 7 December: on 0.9.13.1, on the iPhone hotspot, the Updates app found
0.9.13.2 on GitHub, read its signed manifest, backed up the kernel, then
stopped: "Read error while fetching the new kernel. TCP connect failed."
Nothing was written.

> **Not tested on a real machine.** Tested in QEMU with a test build that
> throws away the first answer to every other connection attempt and 1 in
> 50 data packets, while the stand-in GitHub also drops the connection a
> third of the way in: the signed update completes byte-for-byte. `make
> test`: every suite passes.

## Why it stopped

Two ways to get "TCP connect failed", and the photo cannot tell which; both
are fixed:

- **The opening packet was sent only once.** HavenDOS asked to connect,
  then waited 5 seconds and gave up. If that packet or the server's answer
  was lost on the hotspot, the update failed on the spot.
- **The six connection slots could fill up.** A closed connection waits
  10 seconds before its slot is free again, and those slots were only
  cleared while some other connection was being waited on. Checking for
  the update uses three connections. Two checks, then the long kernel
  backup with nothing running, could leave no slot for the download.

## What changed

- **The opening packet is sent again** after 1, 2, 4 and 8 seconds, as other
  systems do. HavenDOS gives up only after 15 seconds of silence.
- **A full connection table makes room:** finished slots are cleared first,
  and if none is free the oldest closed one is reused.
- **Downloads try a failed connection 4 times**, and a secure handshake that
  died because the line dropped. A certificate or clock problem is still
  reported at once, since trying again would not change it.
- **The error says which it was:** "no answer from the server" or "all
  connections are in use".

## Updating

- **From 0.9.13.1 or 0.9.13.2:** Updates > Check for updates > Update now.
  The download itself still uses that version's code, so if it fails, press
  Update now again. A failure writes nothing.
- **After the iPhone's `pair`:** run `ifconfig dhcp` before using the
  network, as before.
