# HavenDOS v0.9.15.6 Beta "Chronos" — Wi-Fi, step 2: the firmware goes in

Step 1 worked on the HP on 9 December. `wifi` found the MT7902 at 2:0.0
with its registers above 4 GB, mapped them, and took control on the first
try. It read chip 7902 at revision 0 and firmware state 1: powered, no
firmware yet. This release loads the firmware.

> **Not tested on a real machine.** QEMU has no MT7902. The download runs
> against a simulated chip and its MCU (`tests/test_mt7902.c`, 37/37). The
> simulation checks that every command has the right header, that the
> bytes the card receives are exactly the files' bytes, and the start
> address. It cannot check that the real chip agrees, which is what
> Kyan's photo will show. `make test` passes.

## Two new commands

- **`wifi firmware`** downloads MediaTek's two firmware files for the
  MT7902 (about 820 KB together) from this release on GitHub, the same
  way online updates download. Each file is checked against its SHA-256,
  which is built into the kernel, and saved to `/FIRMWARE`. Run it once,
  with the network up (`ifconfig`).
- **`wifi start`**:
  1. does step 1 and resets the Wi-Fi part of the chip;
  2. sets up the DMA rings;
  3. sends the patch (one encrypted section);
  4. sends the RAM code (three regions);
  5. starts it, and waits for the card to report the firmware running;
  6. asks the firmware for the card's **MAC address**, as proof that it
     answers.

  Every step is printed, so a photo shows where it stopped. Nothing is
  sent over the air.

## How

Like Linux's mt7921 driver: `mt7921_dma_init` (MT7902 case),
`mt792x_dma_enable`, `mt7921e_mcu_init`, `mt76_connac2_load_patch`,
`mt76_connac2_load_ram`, `mt7921_mcu_get_nic_capability`.

- **Rings:**
  - commands go on TX ring 15 (the MT7902's, not the MT7921's 17);
  - firmware goes on TX ring 16, in 4 KB pieces;
  - everything the card sends comes back on RX ring 0.
- **No interrupts:** HavenDOS polls the rings, as it does for everything
  else.

## The firmware

The firmware is MediaTek's, from linux-firmware. Its terms allow
redistribution for use with devices containing MediaTek chips.

- The files and their licence are in `firmware/mediatek/` and are
  attached to every release.
- They are not part of the kernel and not covered by HavenDOS's licence.
- The release workflow compares them byte for byte with linux-firmware,
  and refuses to publish if they differ.

## Next

Step 3, the scan: the networks in range, with their names, channels and
signal strength.
