# HavenDOS v0.9.21.9 "Dionysus" — a browser, beside Windows, and USB on older PCs

Released 1 January 2027. **Stable.** Tested in QEMU, not yet on a real PC. There
was no Stable 0.9.21.8: that number was a Beta of the browser.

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

What it can't do yet:

- Sites that are built with JavaScript, such as YouTube, Discord or Chess.com,
  don't work in it. Simple sites and articles are what it is for.
- No signing in on websites: there are no cookies, and no passwords are sent.
- Pages up to 2 MB, and of a very long page only the first part. The layout of
  many sites looks plainer than it should.
- It was tested with pages and HTTPS servers of our own, not with real websites.
  Tell us which ones look wrong.

## Fixed since the Betas of the browser

- **Every page with a picture ended the browser.**
- **A slow website stopped the whole desktop**, pointer and all, for up to 30
  seconds. Now everything else goes on, and you can close the browser meanwhile.
  This may be the freeze that a tester had in QEMU, but we don't know that.
- Big pages were refused. Now you see as much as fits.
- Curly quotes, dashes, accents and other signs were all shown as "?".
- Searching with DuckDuckGo gave a page that needs JavaScript. It uses the one
  that doesn't now, and results open the website itself.
- Links with spaces or letters such as é in them did nothing.
- Dark text on the dark page could not be read.
- Downloads over 512 KB failed without a word. The limit is 2 MB.
- "Recently visited" on the start page can be clicked, and bookmarks and history
  show the page's title. Home and End go to the top and the bottom of a page.
- A browser you removed came back at the next start.
- A copy of the browser that was on the disk already was never replaced by the
  newer one in HavenDOS. Bookmarks and settings stay when it is.
- The App Library offered the browser to HavenDOS 0.9.21.7, where it can't open.

## New: install beside Windows on older disks too

- **Beside Windows on an old-style (MBR) disk.** Until now HavenDOS could only
  erase such a disk. Now it can use free space on it, and everything that is
  there stays: no partition is moved, resized or formatted. You choose between
  keeping everything and erasing the disk, and keeping is what is selected.
- **Windows keeps starting.** The way it starts now is saved first. After that
  you get a menu with HavenDOS and Windows, and Windows starts by itself after
  8 seconds. If you delete the HavenDOS partition later, Windows still starts,
  and `uninstall` puts everything back as it was.
- **"No disks found" says why.** Many PCs have their disk behind RAID or Intel
  RST, which HavenDOS can't read. The installer now names what your PC has, and
  warns that switching the BIOS to AHCI can stop Windows from starting.
- **On a second disk too.** HavenDOS beside Windows on an old-style disk starts
  from there also when it isn't the PC's first disk.
- **Continue always answers.** Where it was grey and did nothing, it now tells
  you what is wrong and what you can do about it.

Good to know:

- **This has not been tried with a real Windows yet, and it writes to the start
  of a disk. Have a backup of what you can't lose.**
- Make the free space in Windows first: Disk Management > Shrink Volume. An
  old-style disk holds four partitions at most, so there must be room for one.
- Before you install, choose **Restart** in Windows and not Shut down. After
  Shut down, Windows may not have saved everything to the disk.
- On such a disk HavenDOS starts the way that Windows does there: in the BIOS's
  Legacy (CSM) mode.
- Before you change partitions later (moving or deleting System Reserved,
  making another one active), run `uninstall` in HavenDOS first. The Windows
  entry in the menu uses the partition table from the day you installed. If
  Windows doesn't start any more after such a change, `uninstall` puts back the
  way the disk started before HavenDOS. It can't bring back a partition that
  was deleted; for that you need the repair tools of Windows.
- The installer leaves the disk alone when BitLocker is on, when it is a
  "dynamic disk", or when something else is in the space it needs.

## New: USB 2 controllers

PCs from about 2002 to 2012 have a USB 2 controller, called EHCI. HavenDOS could
not drive it. The keyboard often worked, because the BIOS pretends that a USB
keyboard is an old PS/2 one. It doesn't do that for a mouse, so the mouse did
nothing. Thanks to Code_viberzz for the photos.

- **Mice and keyboards work** on these PCs, on Intel, AMD and NVIDIA boards,
  also behind a USB hub. Tested in QEMU and against a simulated Intel board.
- **USB sticks** run at the full speed of USB 2, up to 480 Mbit.
- **Plugging in later works too.** HavenDOS notices it within about a second,
  also behind a hub on these controllers.
- The older USB 1 controllers beside them (OHCI) have a driver now as well.

Fixed with it:

- With a mouse on a USB 1 controller (UHCI), HavenDOS stood still for two seconds
  every time it looked at the mouse. Some old PCs and virtual machines have one.
- In a PC with both USB 3 and older sockets, a mouse in an old socket no longer
  waits for the USB 3 controller.
- `usb` shows the right port details for every kind of controller.

If the keyboard stops working: HavenDOS takes the USB controller over from the
BIOS, so the BIOS's own keyboard help ends there. If your keyboard worked in an
earlier version and not in this one, choose **Shell Mode (firmware keyboard)** in
the start menu. That leaves the controller to the BIOS, as before. Then please
tell us.

What it can't do: webcams and USB sound on these older controllers, and noticing
something plugged in later behind a hub on a USB 3 controller. `usb rescan` finds
it.

## Also

- A web address that doesn't exist says so at once, without waiting for three
  tries. Without a network, every app that looks one up hears it at once.
