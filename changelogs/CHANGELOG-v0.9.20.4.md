# HavenDOS v0.9.20.4 "Dionysus" — a world of blocks, Bluetooth headphones, more network cards and more of Discord

Released 24 December 2026. Stable. Tested in QEMU, **not tested on a real machine**.

## ClassiCube, in the App Library

- **Dig, build and explore a world of blocks**: ClassiCube, an open-source
  game in the style of Minecraft Classic, on HavenDOS's own 3D. Install it in
  the App Library or with `app install cube`. It needs this version.
- Your world is kept when you close the game. You can save more worlds under
  their own names, and a `.cw` world opens from File Manager.
- The mouse or the arrow keys look around, F11 is the full screen, and Esc >
  Options > Graphics options > Detail makes it faster on a slow PC.
- It's an unofficial port. The blocks, letters and sounds are our own. You
  play alone: servers aren't in it yet.
- **3D is faster.** Worlds of blocks draw about one and a half times as fast,
  and the picture is exactly the same. Apps get this by themselves.

## Bluetooth headphones and speakers

- Pair them in Settings > Bluetooth (or with `bt pair`), and HavenDOS's sound
  plays there while they're connected. Paired headphones reconnect by
  themselves. When they go, the speakers play again.
- Not yet: the headphones' own play and volume buttons, the microphone, and
  LE Audio.

## Network by cable

- **HavenDOS now has a driver for nearly every wired network card**: Intel
  from the PRO/1000 to the I226, Realtek (RTL8111/8168, 8101 to 8106, 8125,
  8169, 8139), the cards of VMware, VirtualBox and KVM, and USB network
  adapters. Android phones share their internet over USB.
  [The list](https://github.com/MGKFN/HavenDOS/blob/main/docs/ETHERNET.md).
- With more than one card, HavenDOS uses the one with a cable in it, and
  moves along when you move the cable.
- The old Realtek RTL8139 driver damaged some large packets. Fixed.
- New and never run on real hardware: the Realtek gigabit and 2.5 Gb/s chips,
  Intel I217 to I219, I225 and I226. Does one not work? `save dmesg` puts the
  log on a USB stick; send it to us.

## Discord, much more of it

- **Answer, change and delete.** Right-click a message, or point at it and use
  the buttons on the right. The Up key changes your last message.
- **Reactions and every emoji.** An emoji window with search, `:name` while
  you type, and the emoji of your servers. Emoji are pictures now.
- **Messages look like they do in Discord**: bold, code, quotes, spoilers,
  mentions, link previews, polls, stickers, replies.
- **Files both ways.** The + sends a file from HavenDOS, Save keeps one that
  was sent to you, and a click on a picture shows it large.
- **Search and pinned messages**, with a jump to the message. Older messages
  load by themselves when you scroll up.
- **Threads and forum channels**, and channels that aren't for you are no
  longer in the list.
- Accept or refuse friend requests, see someone's profile, set a custom
  status, mark a channel as read.
- **It keeps working behind other windows**, with a sound and the bell for a
  mention or a direct message. HavenDOS no longer waits while Discord is slow.
- Esc no longer closes Discord. The X does.
- Not there yet: voice and video, voting in polls, slash commands, GIF search,
  moving GIFs and emoji (you see a still picture), new forum posts, adding a
  friend by name, server settings. A link is copied, because HavenDOS has no
  web browser yet.
- Discord's rules don't allow apps like this one on a normal account. The
  sign-in screen says so too.

## Updates

- **Betas can stand beside Stable releases.** From 0.9.21 on, a new version
  can come out as a Beta first. You only get one if you choose Beta in
  Settings > Updates (or `update channel beta`). On Stable nothing changes.
- The Beta channel no longer switches a 32-bit system to 64-bit. That's a
  choice of its own: Settings > Updates > Switch to 64-bit.

## For makers of apps

- The SDK can say which mouse buttons are held down (`hv_buttons()`), and an
  app that takes the mouse can give it back for a menu of its own.

## Fixed

- Apps that go on in the background (Discord, a running Stopwatch, a command in
  the Terminal) stood still when you clicked another window. Now they go on.
- In a menu, the arrow keys lost to a mouse pointer resting on it.
- Self Test showed lines that passed in red when their name had "error" in it.
- A 3D app that draws less than one picture a second kept losing the mouse.
