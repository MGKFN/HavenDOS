# HavenDOS v0.9.15.1 Beta "Chronos" — your icons, a smaller taskbar, Discord

Kyan, 7 December, the evening after 0.9.15, with a photo of the taskbar
and a set of his own app icons: "add those ... also the spacing ... it's
still laggy in system part ... wallpapers should be in settings ... make
a basic port of Discord ... task bar bit too big for my feeling."

> **Not tested on a real machine, and Discord not tested against the real
> Discord.** In QEMU: the icons, the taskbar, Settings > Appearance and
> the Discord app were checked on screen; Discord was tried against a
> local stand-in for its API (servers, channels, messages, sending, direct
> messages, friends; a bot and an account). `make test` passes
> (8019/8019).

## Your icons

Fourteen of Kyan's full-colour icons replace the symbol icons for:
File Manager, Settings, Images, Calendar, Notes, Music Player, Trash,
Package Manager, Network Info, Notifications, Starfield, folders, the
generic app icon, and the new Discord app. They show everywhere an app
has an icon: the taskbar, the Start menu and the desktop. The other apps
keep their symbol icons for now.

## The taskbar

- **Smaller.** It is about one and a quarter title bars tall. On the HP
  that is one text row (about 44 pixels) where 0.9.15 took two (76).
- **Closer together.** The gap between icons now follows the size of the
  icon, not the height of the bar. The TH Start button is the same size
  as the icons.

## Wallpapers are in Settings

Settings > Appearance > **Wallpaper**: Left and Right (or Enter) go
through off, the theme's pattern, and the six built-in pictures
(Haven, Ember, Ocean, Aurora, Dusk, Paper). It changes at once and is
saved. Wallpapers is no longer in the Start menu (`open wallpapers` still
opens the picker).

## Less lag in text windows

A window that shows text (System, the Terminal, Settings and most other
apps) used to copy one rectangle around everything that changed. When
the clock in a corner and a figure lower down changed together, that was
most of the window, every second. It now copies only the rows that
changed. On the HP, where the screen is written without a cache, that
copy was the stutter in System.

## Discord

A new app, **Discord** (Start menu, Apps). It shows your servers, their
text channels, direct messages and friends. It reads the last 50
messages of a channel and sends messages. It checks for new ones every
20 seconds, after you send, and on F5.

- **Signing in.** Type a token (or save it as `DISCORD.TXT` on the
  system disk or a USB stick). F2 changes it later. Discord does not let
  other apps sign in with an email and password: it asks for a captcha.
- **Your own account** works with its token. **Discord's terms do not
  allow other apps on an account, and Discord can disable an account for
  it.** The sign-in screen says so. The token is as good as your
  password: never give it to anyone.
- **A bot** works too, and is allowed: make one at
  discord.com/developers, turn on Message Content Intent, and add it to
  your server.
- Mentions show as names. Custom emoji show as `:name:`. Picture emoji
  are left out, because the font cannot draw them. Times are in your
  time zone, worked out from the server's clock.
- **Not yet:** live updates, images, emoji, avatars, replies, reactions,
  editing, threads, uploads, notifications and voice. See the plan in
  HANDOFF.md.

## Also

- `http_request()`: HTTP requests other than GET, with headers and a
  body. A resumed download over plain HTTP now really sends its Range
  header (it was dropped before).
