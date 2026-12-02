# HavenDOS v0.9.12 Beta "Pegasus" — HTTPS, online updates, the touchpad

Kyan, 2 December: "trackpad not working also go to work on https". He also
put the signing key on GitHub, so this is the first release GitHub signs
by itself.

> **Not tested on a real machine.** Built and tested in QEMU. The
> touchpad fix is from his photo of `i2chid`; it can only be confirmed
> on the HP.

> **Kernel over 8 MB.** This kernel is 8.10 MB. A system on **0.9.11 or
> newer** updates as usual. A system on **0.9.10 or older** must update to
> **0.9.11 first**, because its updater refuses anything over 8 MB.

## HTTPS that works with real websites

- **`curl` and `wget` now reach modern HTTPS sites**, GitHub included.
  - The old HTTPS (from 0.6.8) knew one cipher suite that nearly every
    website has switched off.
  - It checked no certificates, so anyone in between could have answered
    instead.
- **It is BearSSL now** (MIT licence):
  - **Protocol and key exchange:** TLS 1.2 with ECDHE (X25519, P-256,
    P-384).
  - **Encryption:** AES-GCM and ChaCha20-Poly1305.
  - **Certificates:** RSA and ECDSA.
- **Every certificate is checked:**
  - the chain up to one of Mozilla's 113 root authorities (the same list
    Firefox trusts);
  - the name against the site asked for;
  - the dates against the clock.
- **A refused connection says why**, for example:
  - "the site's certificate is not from a trusted authority";
  - "the certificate is for a different site";
  - "the site's certificate has expired (or the clock is wrong)".
- **Keys need randomness.** It comes from the CPU's random number
  generator (RDRAND, which the HP has) plus timing jitter. Without
  randomness HavenDOS refuses to connect rather than make guessable keys.
- **Links can be longer:** up to 2 KB, where they used to be cut at 255
  characters. GitHub's download links are 700–900 characters.
- The iPhone pairing still uses the old TLS code. It needs a client
  certificate of its own, and it works.

## Updates straight from GitHub

- **The Updates app and `update` now ask GitHub.** They do that when no
  USB stick, EFI partition or CD has an update **newer** than what is
  running.
  - An old update left on the EFI partition, or the ISO's own CD, no
    longer gets in the way.
  - A stick with a newer update still wins.
- **What gets downloaded:** HavenDOS finds the newest release (Betas
  included), then downloads that release's `update.inf` and
  `havendos.elf`, straight into memory. Both travel over HTTPS with the
  certificate checked.
- **The download is trusted no more than a stick.** The update's
  signature is checked exactly as for one, so a damaged or swapped
  download is refused.
- **Releases now include `update.inf` and `havendos.elf` as separate
  files**, signed by the release workflow with your key.
- **The network has to be up**, with an address from DHCP. If GitHub
  can't be reached, the Updates app says why.

## The touchpad

- **Kyan's `i2chid` photo:** "report descriptor: the bus refused the
  transfer". That description of the touchpad tells HavenDOS which bits
  are X, Y and the buttons, and it is **665 bytes** long.
- **The I2C driver could only read as much as its 64-byte buffer holds.**
  Now a long read streams through that buffer: it never asks for more
  than fits, and takes the bytes out as they arrive.
- **The next problem was waiting behind it.** The HP's Synaptics touchpad
  is a Windows Precision Touchpad:
  - Its description lists its fingers first and an ordinary mouse after.
  - Until a driver switches it to touchpad mode, it sends **only** the
    mouse reports.
  - HavenDOS took the first X it saw, the fingers', so it would have
    listened for reports that never come.
  - Now, when an ordinary relative mouse is described too, that is the
    one used, with its own buttons.
- The description can now hold 160 fields (was 48). A Precision
  Touchpad's five fingers need more than 48.
- Two-finger scrolling and gestures need touchpad mode, and they are
  later.

## Tests

- `make test`: 80 suites, all passing.
- `tests/test_i2c.c`, 68 checks (was 62):
  - The simulated controller now carries out a read as it is queued, the
    way the real one does, with a receive buffer that can overflow.
  - A 665-byte read through a 16-byte buffer works, with no overflow,
    one RESTART and one STOP.
  - A write longer than the buffer is still refused, so a register is
    never half written.
- `tests/test_i2c_hid.c`, 95 checks (was 90). A touchpad with fingers
  first and a mouse after is driven by the mouse. One with only fingers
  is driven by the fingers.
- **New `harness/https_0912.py`, 3/3.** It runs three HTTPS servers on the
  build machine and curls each from HavenDOS in QEMU, with a test build
  that also trusts a test authority:
  - a trusted certificate: the page arrives;
  - a self-signed one: refused as untrusted;
  - a certificate for another name: refused as the wrong site.
- **`harness/esp_update.py --online`, all 14 checks pass.** A server on the
  build machine plays GitHub: the releases API, and downloads that
  redirect to an 800-character signed link.
  - An installed HavenDOS runs `update`, sees the CD's update is not
    newer, and goes to GitHub.
  - It downloads the 8 MB kernel over HTTPS, checks its signature and
    installs it. The installed kernel is byte-for-byte the served one.
- `harness/esp_update.py --signed` still passes everything (an update from
  the EFI partition).
- Real GitHub can't be reached from the build machine. The first real
  online update is the one from 0.9.12 to the next release.
