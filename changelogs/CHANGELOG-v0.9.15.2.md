# HavenDOS v0.9.15.2 Beta "Chronos" — log in to Discord with a QR code

Kyan, 7 December: he has no second computer, and an iPhone browser
cannot show an account's token. "QR CODE fuck yeh."

> **Not tested on a real machine, and not against the real Discord.** In
> QEMU, against a stand-in for Discord's QR login service
> (`harness/discord_mock.py`), the whole login ran through: key,
> handshake, QR code, the phone's approval, then the token, ending signed
> in. OpenCV read the QR code from a screenshot of the screen.
> `make test` 8047/8047, with a new QR suite.

## Log in with a QR code

Open Discord with no account yet and it shows a QR code, as Discord's
own desktop app does:

1. On the iPhone: Discord, your profile (You), **Scan QR Code**.
2. HavenDOS says "Hi Kyan!" -- tap **Log In** on the phone.
3. HavenDOS is signed in as you, and remembers it.

- **T** switches to typing a token; the token screen has a **Log in
  with a QR code** button to switch back. **Esc** cancels.
- A code that runs out (after about two minutes), or one cancelled on the
  phone: press Enter for a new one.
- **A captcha cannot be done here.** Sometimes Discord asks for one at
  the last step. Its captcha only runs in a web browser, and HavenDOS has
  none, so HavenDOS says so instead of getting stuck. Try again later.
- Discord's terms still do not allow other apps on an account. That has
  not changed.

## How

- **WebSocket** (`net/ws.c`): a client over TCP or TLS. Discord's live
  messages will use it next.
- **QR codes** (`shell/qr.c`): byte mode, level M, versions 1 to 10. The
  new `test_qr` suite pins the codes OpenCV read back.
- **The key:** 2048-bit RSA made with BearSSL from the TLS entropy
  (RDRAND and timer jitter). Discord's messages to HavenDOS are encrypted
  with it (OAEP, SHA-256), the token included. The key never leaves the
  machine.
