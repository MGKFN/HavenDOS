# v0.9.18.7: the Realtek USB Wi-Fi adapter, first time on hardware

For the friend's desktop (i3-12100F, GT 710) and its "Realtek 8821CU
Wireless LAN 802.11ac USB NIC". **Nothing here has run on the adapter
yet**: the driver was written from Linux's rtw88 and passes 105 checks
against a pretend adapter and router. Every step below answers something
only the real one can.

You can run all of it from a **live boot** (the HavenDOS ISO on a USB
stick, e.g. with Ventoy): the Realtek firmware is built in. To keep the
saved network, use an installed HavenDOS.

Have a FAT32 USB stick in as well, so `save` can write the answers to it
(`/USB`). Send the files back.

## 1. Is it seen?

Plug the Wi-Fi stick in before booting. Then:

    save usb -vv
    wifi

`wifi` should say `Realtek RTL8821CU 0bda:c811, 480 Mb/s USB ...` (the
numbers may differ), or that it is in its "driver CD" mode. If it says
"No Realtek RTL8821CU", the `usb -vv` file says what it is instead.

## 2. Start it

    wifi start

About 10 seconds. Good: `Ready: firmware 24.11, MAC xx:xx:..., chip cut
N, antenna layout N`. If it stops anywhere, `save dmesg` and send it:
the last `rtw:` lines say which step.

## 3. Scan

    wifi scan

Good: a numbered list with the home network, its channel and `WPA2`.
Empty list: `save dmesg`.

## 4. Join

    wifi join <network name>

Type the Wi-Fi password when asked (stars). Good: `Message 3 of 4 checks
out`, `Connected to ... with WPA2`, then `Address 192.168.x.x`. Then:

    ping 1.1.1.1
    wget google.com

## 5. Send back, whatever happened

    save wifi status
    save dmesg

## What each failure would mean

| where it stops | likely |
|---|---|
| `wifi` finds nothing, `usb -vv` shows `0bda:1a2b` | the CD mode: `wifi start` should switch it; if it never comes back, unplug, wait 5 s, plug in, `wifi start` |
| "did not power on" / "efuse" | USB register access differs from Linux's on this chip |
| "firmware did not start" | the firmware download; `dmesg` has the state |
| scan finds nothing | receive path or the radio tables (`dmesg`: frames heard) |
| "No answer to authentication" | transmit path: frames do not reach the air |
| "message 3 ... MIC does not match" | wrong password (capitals count) |
| connected, but no address | encryption of data frames; `wifi status` counts |
