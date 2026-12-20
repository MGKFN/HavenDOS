# HavenDOS v0.9.18.9

Three fixes in one release, as Kyan asked: menus, music, and tethering.

## Menus and the X button

- Right-click menus, Start and the taskbar panels now close when you
  click somewhere else.
- A right-click somewhere else moves the menu there.
- A window's X no longer opens the Start menu.
- The in-window menus in Files and the editor close on any click outside.
- Clicks on the black screen while the laptop wakes are ignored.

## Music without stutters, and internet radio

- Music no longer stutters while the system is busy: the timer feeds the
  sound card from 2 s of already-decoded audio. It keeps playing during
  an 8 MB USB copy.
- Internet radio: the `radio` command and Music > Radio. Search stations
  (radio-browser.info) and play them.

## iPhone tethering

On the HP the link to the iPhone was up, but every DHCP request failed
to send ("error -1").

- After 3 failed sends in a row, HavenDOS claims the phone's network
  interface again (which resets both ends of the pipe) and sends once
  more.
- The DHCP failure message now says what USB reported, not just -1.
  `usb eth` shows how many times the interface had to be claimed again.

## Tests

- test_wm 117/117, test_sound 34/34, test_radio 13/13, test_mt7902
  134/134, test_rtw8821cu 105/105, and the rest of `make test`.
- QEMU: menus 8/8, radio 13/13, sound 22/22, power 10/10.
