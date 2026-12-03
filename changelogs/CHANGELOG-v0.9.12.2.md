# HavenDOS v0.9.12.2 Beta "Pegasus" — the online update, fixed for real GitHub

Kyan, 3 December, on the HP over his iPhone. **Tethering worked for the
first time**: `pair`, then `ifconfig dhcp` gave 172.20.10.8.
`curl https://github.com` worked too, so the new HTTPS works on real
hardware.

The Updates app then found 0.9.12.1 on GitHub, signed, and failed at
"Read error while fetching the new kernel".

> **Not tested on a real machine.** Built and tested in QEMU. The cause
> below was measured against the real GitHub.

## What was wrong

- **GitHub's download link redirects**, and that first answer from
  github.com carries about **6 KB of headers**: a long
  Content-Security-Policy and three cookies.
- **The address to go to next comes about 4.9 KB in.** HavenDOS read only
  the first 4 KB of headers, so it never saw where to go and the download
  came back empty.
- The manifest is a different file behind the same kind of link and got
  through. How long those headers are changes from request to request
  (the session cookie, for one).

## The fix

- **Headers can be 16 KB.** Anything longer is read and dropped, so the
  download still starts in the right place.
- **A download that stops halfway picks up where it left off.** If the
  connection stalls or drops mid-download (likely over a phone), HavenDOS
  asks for the rest from the byte it reached, up to eight times. It also
  waits 15 seconds for a slow connection, where it used to give up after 5.
- **A failed download now says what arrived**, for example
  "HTTP 200, 2769 of 8295 KB arrived (resumed 2x)", instead of only
  "Read error".

## Tests

- **`harness/esp_update.py --online`, all 14 checks pass.** The stand-in
  GitHub now behaves like the real one, and it is harder on HavenDOS:
  - its redirect carries 4.8 KB of headers before the Location line, which
    0.9.12.1 would have failed on;
  - it drops the connection a third of the way into the kernel.

  HavenDOS resumed the download from byte 2,835,901, checked the signature
  and installed a kernel identical byte for byte.
- `harness/https_0912.py`: 3/3.
- `make test`: all suites pass.

## Updating to it

You're on 0.9.12, so:

1. Connect the iPhone as before (`pair`, then `ifconfig dhcp`).
2. Open the Updates app and click **Check for updates**. It offers
   0.9.12.2.
3. Click **Update now**, then **Restart**.

The 0.9.12 you are running still has the old download code. If the
download fails again, install 0.9.12.2 from the stick once; from then on
the online update has the fix.
