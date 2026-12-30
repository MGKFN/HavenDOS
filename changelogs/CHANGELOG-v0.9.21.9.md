# HavenDOS v0.9.21.9 "Dionysus" — USB on older PCs

Released 30 December 2026. **Stable.** Tested in QEMU and against a simulated
Intel board, not yet on a real PC. Thanks to Code_viberzz for the photos.

## New: USB 2 controllers

PCs from about 2002 to 2012 have a USB 2 controller, called EHCI. HavenDOS could
not drive it. The keyboard often worked, because the BIOS pretends that a USB
keyboard is an old PS/2 one. It doesn't do that for a mouse, so the mouse did
nothing.

- **Mice and keyboards work** on these PCs, on Intel, AMD and NVIDIA boards,
  also behind a USB hub.
- **USB sticks** run at the full speed of USB 2, up to 480 Mbit.
- **Plugging in later works too.** HavenDOS notices it within about a second,
  also behind a hub on these controllers.
- The older USB 1 controllers beside them (OHCI) have a driver now as well.

## Fixed

- With a mouse on a USB 1 controller (UHCI), HavenDOS stood still for two seconds
  every time it looked at the mouse. Some old PCs and virtual machines have one.
- In a PC with both USB 3 and older sockets, a mouse in an old socket no longer
  waits for the USB 3 controller.
- `usb` shows the right port details for every kind of controller.

## If the keyboard stops working

HavenDOS takes the USB controller over from the BIOS, so the BIOS's own keyboard
help ends there. If your keyboard worked in an earlier version and not in this
one, choose **Shell Mode (firmware keyboard)** in the start menu. That leaves the
controller to the BIOS, as before. Then please tell us.

## What it can't do

- Webcams and USB sound on these older controllers.
- Notice something plugged in later behind a hub on a USB 3 controller. `usb
  rescan` finds it.
