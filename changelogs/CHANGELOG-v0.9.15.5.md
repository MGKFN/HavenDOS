# HavenDOS v0.9.15.5 Beta "Chronos" — Wi-Fi, step 1: the MT7902 answers

Kyan, 9 December: "maybe some starting on MT7902 wifi". The HP's only
network card is a MediaTek MT7902 (PCI `14C3:7902`). Until now HavenDOS
reached the internet only through the iPhone's USB tethering.

Linux has supported the MT7902 since 7.1, inside its mt7921 driver
(`drivers/net/wireless/mediatek/mt76`, BSD-3-Clause-Clear). That driver
is the reference this work follows.

> **Not tested on a real machine.** QEMU has no MT7902. The driver's
> logic was checked against a simulated chip (`tests/test_mt7902.c`,
> 17/17). In QEMU, `wifi` correctly reports that there is no card.
> `make test` passes. The first real run is Kyan's, on the HP.

## The new command: `wifi`

`wifi` does the following, and prints each step:
- finds the card;
- maps its registers, including when the firmware placed them above 4 GB;
- wakes it to D0;
- takes it from its firmware ("driver own"), the handshake Linux does;
- reads the chip id and revision, then reports whether the Wi-Fi firmware
  is running.

`wifi reset` also resets the Wi-Fi part of the chip, as Linux does before
loading firmware.

Nothing is sent over the air and nothing is written to disk. Windows
starts the card from scratch on its next boot.

The output covers every way this step can fail:
- no card;
- a card that answers all ones (powered down);
- "driver own" timing out, which is a known MT7902 problem on Linux;
- a reset that never finishes.

## The road, one release per step (each needs the HP)

1. **This:** the card answers.
2. The DMA rings and the firmware download. Two files from
   linux-firmware: `WIFI_MT7902_patch_mcu_1_1_hdr.bin` and
   `WIFI_RAM_CODE_MT7902_1.bin`. They will be files on the disk, not
   part of the kernel. Done when the card reports its firmware version.
3. **Scan:** the networks in range, with their names and signal strength.
4. **Joining:** an open network first, then WPA2. HavenDOS does the 4-way
   handshake; the chip does the encryption.
5. **Data:** frames through the network stack, so DHCP, the web, Discord
   and online updates work over Wi-Fi. Then a Wi-Fi page in Settings.
