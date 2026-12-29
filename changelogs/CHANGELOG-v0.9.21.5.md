# HavenDOS v0.9.21.5 "Dionysus" — Wi-Fi for laptops with a Qualcomm QCA9377

Released 29 December 2026. **Stable.** The new driver has not run on a real
card yet. It was tested against a simulated card and router.

## New: the Qualcomm Atheros QCA9377

Many laptops from around 2016 to 2020 have this Wi-Fi card. HavenDOS now has a
driver for it, asked for by JSplashh, who has one.

- **Nothing to download.** The card's firmware is built into HavenDOS, so Wi-Fi
  also works in a live session from the USB stick.
- Click the Wi-Fi icon beside the clock, choose your network and type the
  password. HavenDOS joins it by itself the next time. In the Terminal it is
  `wifi start`, `wifi scan` and `wifi join <name>`.
- 2.4 and 5 GHz, open networks and WPA2, up to 72 Mb/s.
- When the connection is lost, HavenDOS notices and joins again. If the card
  itself stops, it is started afresh.

## Good to know

- **In a virtual machine it does nothing.** VMware and VirtualBox don't show the
  Wi-Fi card to the system inside. Start HavenDOS from a USB stick to use it.
- WPA3-only networks don't work yet, and neither does the Bluetooth of this card.
- Does it not work on your laptop? The steps in
  [the test guide](https://github.com/MGKFN/HavenDOS/blob/main/docs/QUALCOMM-WIFI-HARDWARE-TEST.md)
  show what to send back.
- The kernel is about 1 MB larger because of the firmware.

## Also repaired

- **Realtek USB Wi-Fi sticks (RTL8821CU):** the list that `wifi scan` prints
  showed no names, and wrong channels. Settings showed them correctly.
