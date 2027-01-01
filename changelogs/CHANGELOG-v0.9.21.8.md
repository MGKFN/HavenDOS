# HavenDOS v0.9.21.8 "Dionysus" — Haven Browser comes with HavenDOS

Released 1 January 2027. **Stable.** Tested in QEMU, not yet on a real PC.

## New: Haven Browser

A web browser made for HavenDOS, by sathvik-coder. It is in Start from the
first start, on a new install and after an update. Nothing to download.

- **Tabs, bookmarks, history and downloads**, and private tabs.
- **Pages** with text, colours, tables, pictures (PNG, JPEG, BMP) and simple
  forms.
- **Haven Shield** blocks trackers and other hosts you don't want. You choose
  the rules and the exceptions.
- **It has memory of its own** (ring 3): a page can't reach the rest of
  HavenDOS. HTTPS certificates are always checked.
- **JavaScript is off** until you turn it on in the browser's Settings, and then
  it is a small part of JavaScript.

It is an app like the others: it gets its updates from the App Library, and you
can remove it there. Once removed it stays away. App Library > Haven Browser
brings it back.

## What it can't do yet

- Sites that are built with JavaScript, such as YouTube, Discord or Chess.com,
  don't work in it. Simple sites and articles are what it is for.
- No signing in on websites: there are no cookies, and no passwords are sent.
- Pages up to 2 MB. The layout of many sites looks plainer than it should.
- A tester of the Beta reported a freeze in QEMU that nobody could repeat yet.
  If you see one, tell us your PC or your QEMU command.

## Fixed since the Beta

- A browser you removed came back at the next start.
- A copy of the browser that was on the disk already was never replaced by the
  newer one in HavenDOS. Bookmarks and settings stay when it is.
- The App Library offered the browser to HavenDOS 0.9.21.7, where it can't open.
  It now says that it needs 0.9.21.8.

## Also

- A web address that doesn't exist says so at once, without waiting for three
  tries. Without a network, every app that looks one up hears it at once.

With the Beta of 0.9.21.8 you get this one through Updates, as usual.
