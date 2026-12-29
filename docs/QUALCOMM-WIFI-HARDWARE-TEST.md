# v0.9.21.5: the Qualcomm QCA9377 Wi-Fi card, first time on hardware

For JSplashh's laptop (i5-7200U, GeForce 930MX, "Qualcomm Atheros QCA9377
Wireless Network Adapter"). **Nothing here has run on a real card yet**: the
driver was written from Linux's ath10k and passes 93 checks against a
simulated card and router. Every step below answers something only the real
one can.

## Before you begin

- **Not in VMware.** A virtual machine can't see the laptop's Wi-Fi card. Put
  `HavenDOS-0.9.21.5.iso` on a USB stick (Ventoy, or Rufus in DD mode), turn
  Secure Boot off, and start the laptop from the stick.
- **Choose the live session**, not the installer. It leaves Windows alone.
- Shut Windows down fully first: hold Shift while you click Shut down.
  Otherwise the card can stay in a state that Windows left it in.
- Have a second USB stick in, formatted as FAT32. `save` writes the answers to
  it (`/USB`). No second stick? Photos of the screen are fine too.

Open the Terminal for the steps.

## 1. Is it seen?

    save lspci
    wifi

Good: `Qualcomm QCA9377 at 02:00.0, maker xxxx:xxxx. Not started (wifi
start).` The numbers may differ.

## 2. Start it

    wifi start

A few seconds. Good: `Ready: MAC xx:xx:..., chip 5020001, firmware ...`.

## 3. Scan

    wifi scan

Good: a numbered list with your network, its channel and `WPA2`.

## 4. Join

    wifi join <network name>

Type the Wi-Fi password when asked (it shows stars). Good: `Message 3 of 4
checks out`, `Connected to ... with WPA2`, then `Address 192.168.x.x`. Then:

    ping 1.1.1.1
    wget google.com

## 5. Send back, whatever happened

    save wifi status
    save dmesg

`dmesg` is the important one: its `qca:` lines say how far the card got. The
files have the names of nearby networks and your card's address in them, but
never the password.

## What each failure would mean

| where it stops | likely |
|---|---|
| `wifi` says "No Qualcomm QCA9377" | another chip than expected; `wifi` and `lspci` show its number |
| "does not wake up" / "did not come up" | power or reset; try once more after a full shutdown |
| "memory window does not work" / "pipe configuration" | the copy engines differ from Linux's here |
| "boot ROM does not answer" | the same, one step on |
| "The firmware did not start" | the firmware arrived wrong, or the clock (`dmesg`: reference clock) |
| "did not list its services" / "did not accept its settings" | the command layer (HTC, WMI) |
| scan finds nothing | the receive path, or the calibration table (`dmesg`: calibration) |
| "No answer to authentication" | frames do not reach the air |
| "message 3 ... MIC does not match", "No message 3 came" | a wrong password (capitals count) |
| connected, but no address | encryption of data frames; `wifi status` counts them |
| "the card's firmware crashed" | `dmesg` has the crash record |
