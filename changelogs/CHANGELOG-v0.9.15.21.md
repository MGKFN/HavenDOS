# HavenDOS v0.9.15.21 Beta "Chronos": HavenDOS in your browser

> **HavenDOS 1.0 ships on 13 March 2027.** [Here's the plan](https://github.com/MGKFN/HavenDOS/blob/main/docs/roadmap/ROADMAP-1.0.md), and [the milestones](https://github.com/MGKFN/HavenDOS/milestones).
> **Try it in your browser:** [techhavenstudios.com/products/havendos/demo](https://techhavenstudios.com/products/havendos/demo/).
>
> **New in the 0.9.15 line:**
>
> - **Wi-Fi** on the HP's MediaTek MT7902: scan, WPA2, DHCP, online. 0.9.15.20 adds big downloads and `wifi status`.
> - **The browser demo**, plus the VMware absolute pointer for VMs.
> - **Big USB disks** over 2 TB, and dates on FAT32 files.
> - **Discord** in HavenDOS.


> **Not tested on a real machine.** `make test` passes. The browser demo
> was tested in Chromium at PC and phone sizes, landscape and portrait.

## The web demo

This release adds a page for techhavenstudios.com that runs the **real**
HavenDOS in the visitor's browser. **v86** runs it: an x86 emulator
compiled to WebAssembly, so HavenDOS runs on the visitor's own CPU,
whether that's a PC or a phone.

`tools/webdemo/build_webdemo.py OUT` builds the whole folder for
`/products/havendos/demo/`:

- **The page.** It has a start screen with a picture of the desktop,
  plus Restart and Full screen buttons. On phones it adds a ⌨ Keyboard
  button and a key strip (Esc, Tab, ⊞, Ctrl, Alt, arrows, ⌫, ⏎,
  Right-click).
- **A demo ISO.** It has one GRUB entry with no wait, and boots with
  `mode=desktop gfx=text demo quiet`.
- **The machine saved at the desktop.** The page restores this instead
  of booting, so the desktop appears within seconds instead of about 35.
  It's roughly 6 MB to download in total, and the ISO is read in pieces,
  only the parts that are needed.

## Two kernel changes for it

- **The `demo` boot flag.** It implies `live`. It skips the setup wizard
  and signs in as `guest` straight away.
- **The VMware absolute pointer** (`drivers/mouse.c`), as Linux's
  vmmouse does it, over the backdoor port 0x5658.
  - v86, QEMU's vmmouse and VMware report where the pointer *is*,
    rather than how far it moved. With it, the cursor sits exactly under
    the visitor's mouse or finger, and a tap clicks at that spot.
  - While it's on, PS/2 movement is ignored. It's the same hand
    movement a second time, and following both makes the pointer jitter.
  - It's only probed under a hypervisor (the CPUID bit) or with `demo`,
    so real hardware is never touched.
