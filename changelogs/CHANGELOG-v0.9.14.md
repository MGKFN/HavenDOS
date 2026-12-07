# HavenDOS v0.9.14 Beta "Hermes" — updates that arrive over the air

Kyan, 7 December: he installed 0.9.13.3 from the EFI partition and asked for
0.9.14 to try the online update on, because after a failed try "I can't
press update again without rebooting".

> **Not tested on a real machine.** In QEMU: the online update (a stand-in
> GitHub that drops the connection a third of the way in) completes
> byte-for-byte; the USB stick test 17/17 (twice); `make test` passes. The
> USB fault below cannot be produced in QEMU, so its fix is checked
> against the xHCI specification, not against a failing device.

## The tethered network stopped for good after one glitch

- **What the photos showed:** after `pair`, a `ping` reported "the network
  card refused it 4 times (error -1)". Earlier the same day an online update
  failed with "TCP connect failed", and every try after that failed too,
  until a reboot.
- **The likely cause:** on a USB 3 controller (xHCI, the HP's), a garbled
  packet on the cable (a "transaction error") halts that endpoint. The
  controller then ignores it until it is told to reset it. HavenDOS reset
  an endpoint only after a stall, never after a transaction error. One
  glitch on the iPhone's sending endpoint left every later packet refused.
- **Fixed:** an endpoint halted by a transaction error or babble is now
  reset at once, and resumes where the next packet will be written, as the
  xHCI specification describes. This covers the receiving side too, and
  every USB device on the HP, not only the iPhone.

## Update now after a failed download

- A failed download used to check for updates again straight away. On a
  line that had just failed, that check failed too, so the update seemed
  gone and **Update now** went grey until a restart.
- Now the update found before stays on offer: "The download did not
  finish. Nothing was written." Press **Update now** to try again.
  **Check for updates** still looks afresh.

## A failed download says how the line was doing

- Under the error, the Updates app now adds a line like "Tethered network:
  sent 5120, failed 4, received 6200 (last send error -3)", so one photo
  shows whether the phone's link was the problem.
- `usb eth` shows the last send error too.

## Roadmap

The HavenDOS SDK (an app loader, then C, an assembler and make), planned
for 0.9.14, moves to **0.9.15**.
