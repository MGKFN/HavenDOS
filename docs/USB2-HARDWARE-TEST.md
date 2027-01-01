# Testing USB on an older PC (v0.9.21.9)

For a PC from about 2002 to 2012, where the mouse did nothing in HavenDOS. It has
never run on a real one, so every answer helps. About five minutes.

1. Write the ISO to a USB stick, as before, and start the PC from it. Leave the
   mouse and the keyboard plugged in.
2. Choose the first entry, the desktop. **Does the mouse move? Does the keyboard
   type?**
3. Pull the mouse out, wait three seconds, put it in another socket.
   **Does it move again?**
4. Open the Terminal and type `usb`. Take a photo.
5. Type `save dmesg` with a second USB stick in the PC, formatted as FAT32.
   It writes the log to that stick. Send that file. Without a second stick: `dmesg` and photos.

## If the keyboard does nothing

Restart, and choose **Shell Mode (firmware keyboard)**. That one leaves USB to
the BIOS. Type `lspci`, and send a photo of it.

## What the log says

| Line | Meaning |
|---|---|
| `EHCI 00:1D.0 at ..., 2 ports, 0 companion(s)` | an Intel board from 2009 or later: the sockets are behind a hub in the chipset |
| `EHCI ... 3 companion(s)` | an older board: slow devices go to the USB 1 controllers |
| `taken from the BIOS` | the BIOS was driving the keyboard, and let go |
| `the BIOS did not let go, taken anyway` | worth sending |
| `a low speed device, for the USB 1 controller beside it` | how it should be, followed by a `USB UHCI` or `USB OHCI` line |
| `no USB 1 controller to take it` | the mouse can't be reached: please send the log |
| `USB mouse 1234:5678 interface 0` | the mouse is found and in use |
