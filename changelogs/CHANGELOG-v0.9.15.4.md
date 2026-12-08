# HavenDOS v0.9.15.4 Beta "Chronos" — Discord: icons, pictures, scrolling, Log out

Kyan, 8 December, after trying 0.9.15.3: "It works but I can't scroll in
server lists no profile logout nth no icons for servers no images." All
four are done.

> **Not tested on a real machine, and not against the real Discord.** In
> QEMU, against `harness/discord_mock.py` (24 servers, 30 channels,
> icons, avatars, two pictures): `harness/discord_ui_09154.py` 10/10 and
> `harness/discord_gw_09153.py` 12/12. `windows_099.py` 14/14 and
> `hcode_0913.py` 10/10 still pass after the click fix below. `make test`
> passes.

## Discord

- **Scrolling.** The mouse wheel scrolls whatever the pointer is over: the
  server column, the channel list (with a thin scroll bar) or the
  messages. Point at a server to see its name.
- **Server icons, avatars and pictures.**
  - Servers show their own icon. Selected or pointed at, it rounds into a
    squircle, as in Discord.
  - Messages show the sender's avatar. A run of messages from one person
    shows the avatar and name once.
  - Pictures in messages appear in the chat: attachments, link previews
    and GIFs (as a still frame), at up to 400 x 300.
  - Pictures load one at a time when you are not typing or clicking, and
    only once they are on screen. Until one arrives you see "Loading the
    picture...".
- **You, bottom left:** your avatar, name and status. Click it for:
  - **Online**, **Idle**, **Do Not Disturb**, **Invisible**. These are
    kept for next time.
  - **Change account** (as F2).
  - **Log out**, after a confirmation. It also ends the token at Discord
    (`POST /auth/logout`, as Discord's own app does), so a copy left on
    the disk is worth nothing. Then it forgets the account and goes back
    to the QR code.

### How the pictures work

HavenDOS can read PNG but not JPEG or WebP. Discord's media server
converts and resizes, so every picture is asked for as a PNG at exactly
the size shown. A 4000 x 3000 photo arrives as a small 400 x 300 PNG.

Up to 48 pictures are kept in memory (about 12 MB at most); the ones not
seen for longest are dropped first. A picture that fails is not asked
for again. If the network itself fails (no name lookup, a timeout), the
app waits a minute before trying again rather than freezing on every
picture. `dmesg | grep discord` shows why a picture did not load.

## Fixed for every app

- **A quick click is no longer lost while an app is busy.** Pixel apps
  read the mouse button as it is *now*. A click that went down and up
  while the app was drawing or loading a picture was never seen. Every
  press is now remembered until the app looks (presses older than 5 s
  are dropped, not turned into a click wherever the pointer happens to
  be).
- **Pop-up menus no longer close or choose on their own.** A menu
  ignored "the first event" on the idea that it would be the release of
  the click that opened it. When the pointer moved first, that release
  then closed the menu. Worse, with the pointer over an item, it chose
  that item: Discord's profile menu opened over "Log out" and logged
  out. Now a release only counts after a press inside the menu. The
  Discord menu also opens above the panel, never under the pointer.

## Not possible: the real Discord app

Kyan asked whether the Discord desktop app for Linux or Windows could be
ported instead. It cannot. That app is Electron: a whole Chromium web
browser with Node.js, built for a 64-bit Linux, Windows or macOS with
threads, a full C library and graphics drivers. HavenDOS is a 32-bit OS
written from scratch, with none of those. Porting it means writing a web
browser first.

It also would not help the account question. Discord's terms are about
the account being driven by a client Discord did not make, and a ported
copy would be exactly that. HavenDOS's client talks to the same servers
the way Discord's own apps do.
