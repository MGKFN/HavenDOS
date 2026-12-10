# HavenDOS v0.9.15.15 Beta "Chronos" — Wi-Fi step 5: online

Kyan's photo of 0.9.15.14 on the HP, 10 December, 13:23:

    Joining KPN Steven en Kirsten: 82:83:94:98:3A:E3, channel 108, -45 dBm, WPA2.
    Associated, AID 22.
    Handshake message 1 of 4: key info 008A ...
    Sent message 2 of 4. Waiting for message 3...
    Message 3 of 4 checks out (MIC good), group key received.
    Sent message 4 of 4.
    Connected to KPN Steven en Kirsten with WPA2.

**HavenDOS connected to a WPA2 network on its own Wi-Fi driver.** It
used the 5 GHz radio, channel 108. Step 4 is done.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 81/81. The
> simulated router now also answers encrypted data. `make test` passes.

## Step 5: Wi-Fi carries the network

After "Connected", `wifi join` carries on:

1. **A network card:** Wi-Fi registers with the network stack as a
   network card of its own kind (`Wi-Fi`) and becomes the active one,
   the way a USB adapter does.
2. **Sending:** turns each Ethernet frame from the stack into an 802.11
   data frame to the router, marked protected. The card adds the
   encryption (AES-CCMP) in hardware with the keys from the handshake,
   as Linux has it do.
3. **Receiving:** keeps a data frame from the router only if the card
   says it decrypted it, then turns it back into Ethernet. A frame the
   card couldn't decrypt is dropped and counted.
4. **DHCP:** asks the router for an address and prints it:
   `Address 192.168.x.y, router 192.168.x.1. Step 5 of 5 done`.

After that, `ping`, `nslookup`, `wget`, `update`, Discord and the rest
go over Wi-Fi.

A `wifi scan` while connected keeps the connection's data path where it
was. Frames from the air are still sent at the router's lowest basic
rate. Faster rates are for later.

## Also

The TX status reports (0.9.15.14) didn't arrive on the HP ("no TX
status from the card"). The handshake worked anyway. They are left in
and will be looked at separately.
