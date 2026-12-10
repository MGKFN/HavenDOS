# HavenDOS v0.9.15.13 Beta "Chronos" — Wi-Fi step 4b: the password

Kyan's photo of 0.9.15.11 on the HP, 10 December:

    Joining KPN Steven en Kirsten: 8A:83:94:98:3A:E4, channel 1, -44 dBm, WPA2.
    On channel 1. Authenticating...
    Authenticated. Associating...
    Associated, AID 16.
    Handshake message 1 of 4: key info 008A, ANonce E12423D3303905DC...
    Step 4a done

**Step 4a worked on the first try.** The router took the station
record, the channel request, the authentication and the association,
and started the WPA2 handshake.

> **Not tested on a real machine.** `tests/test_mt7902.c`: 74/74,
> against a simulated router that does a real WPA2 handshake with its
> own copy of the password. `make test` passes. Also contains 0.9.15.12
> (USB disks past 2 TiB, dated FAT32 files).

## Step 4b: `wifi join` asks for the password

    wifi join KPN Steven en Kirsten
    Password: ************

For a WPA2 network, `wifi join` asks for the password. It shows as
stars, isn't stored anywhere, and is wiped from memory after the join.
Then:

1. **The key:** turns the password into the network key with PBKDF2
   (4096 rounds of HMAC-SHA1, salted with the network's name). Then it
   works out this session's keys from both sides' random numbers: the
   router's ANonce and our SNonce, made from the kernel's entropy.
2. **Message 2:** sends our random number and the same security element
   as in the association, sealed with the session key.
3. **Message 3:** checks the router's seal. A wrong password shows up
   here. Unwraps the network's group key (AES key wrap, RFC 3394).
4. **Message 4:** confirms.
5. **Keys into the card:** gives the card the router's key and the
   network's group key, so it encrypts and decrypts in hardware
   (STA_REC_KEY_V2).

The cryptography is BearSSL's, already in HavenDOS for HTTPS. It is
checked against the 802.11 standard's own PBKDF2 test vector and RFC
3394's key-unwrap vector.

If the password is wrong, the router stays silent after message 2, and
HavenDOS says so after three tries.

## Next

Step 5: an address from the router over Wi-Fi (DHCP), then ping and the
web.
