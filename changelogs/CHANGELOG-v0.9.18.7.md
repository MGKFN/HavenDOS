# HavenDOS v0.9.18.7

Kyan: "its my friends card i want support for it" -- a Realtek 8821CU
"802.11ac USB NIC" stick in a desktop with no Wi-Fi of its own.

## Realtek RTL8821CU USB Wi-Fi

HavenDOS now drives the Realtek RTL8821CU USB Wi-Fi adapters (the many
"AC600" / "802.11ac USB NIC" sticks; Device Manager calls it "Realtek
8821CU Wireless LAN 802.11ac USB NIC"). Plug it in, then:

    wifi start
    wifi scan
    wifi join <network name>

or use Settings > Wi-Fi. Everything the MediaTek card already does works
with it: WPA2 passwords, saved networks, joining by itself after boot and
after a drop, `wifi status`, `wifi disconnect`, `wifi connect`.

- **The firmware is built in.** Realtek's firmware (linux-firmware's
  `rtw88/rtw8821c_fw.bin`, 139 KB) is inside the kernel, so there is no
  `wifi firmware` step, and it works from a live USB boot too.
- **The "driver CD".** Many of these sticks first show up as a small CD
  drive holding the Windows driver. `wifi start` tells it to switch over
  to Wi-Fi and waits for it to come back.
- **What it does not do yet:** 802.11n/ac speeds (it sends at up to
  54 Mb/s, picked from the signal strength), 40/80 MHz channels, power
  saving, WPA3-only networks and networks whose broadcast cipher is
  TKIP (it joins them, but cannot read their broadcasts).
- **Not tested on the adapter yet.** It was written from Linux's rtw88
  driver and checked against a pretend adapter and router (below). The
  friend's PC is the first real one.

## One Wi-Fi interface

The shell, Settings, the Start menu and the Wi-Fi manager used to call
the MediaTek driver by name. They now go through `drivers/wlan.c`, which
picks the card: the one already running, else a Realtek adapter on USB,
else the MediaTek MT7902 on PCI. A USB adapter plugged in after boot is
noticed (the Wi-Fi manager asks again each time, instead of once).

## Tests

`tests/test_rtw8821cu.c`, 105 checks: CCMP, PBKDF2 and AES key wrap
against their published test vectors; the TX descriptor and checksum, the
RX walk, the efuse format, the radio tables' conditions, which USB
endpoint each queue uses; the whole start-up against a register model
(every byte of the firmware file lands where its header says); then scan,
join and the WPA2 handshake against a router that checks every MIC, data
both ways, a group rekey, a replay, a forged frame, a deauth, lost
beacons and a wrong password.
