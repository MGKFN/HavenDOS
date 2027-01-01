# HavenDOS

HavenDOS is an operating system written from scratch in C and x86 assembly by Tech Haven Studios: its own kernel, 32-bit and 64-bit, drivers, filesystems, TCP/IP and TLS stack, a shell, and a pixel desktop with windows, on modern UEFI hardware.

It boots on a 2022 HP laptop from its own partition beside Windows 11, drives that laptop's external HDMI monitor, reads USB sticks, and reaches the internet over its own Wi-Fi card (a MediaTek MT7902, with WPA2) or through an iPhone over USB.

[**Download**](https://github.com/MGKFN/HavenDOS/releases) · [Report a bug](https://github.com/MGKFN/HavenDOS/issues)

HavenDOS is heading for **1.0 on 13 March 2027**. "Latest" on the releases page is always the newest Stable release. From 0.9.21 on there can be Betas beside it; only systems set to Beta get those.

## Current version: 0.9.21.9 "Dionysus"

**Haven Browser comes with HavenDOS**: a web browser of its own for simple pages, with tabs, bookmarks, downloads and a tracker blocker, in Start from the first start. Also in it:

- **The installer can add HavenDOS beside Windows on an old-style (MBR) disk**, in free space, with everything on it kept; until now it could only erase such a disk. When it finds no disk, it names the disk controller that it can't read, such as Intel RST.
- **USB mice and keyboards work on PCs from about 2002 to 2012.** Those have USB 2 controllers (EHCI), which HavenDOS did not drive until now: the keyboard worked through the BIOS and the mouse did not work at all. USB sticks on them are fast too.

See [the changelog](changelogs/CHANGELOG-v0.9.21.9.md).

In 0.9.21.7 **Retro PC became an app**, in the App Library, and it does graphics: BOOT OS shows its mode 13h desktop, and FreeDOS with five games, ELKS (a tiny Linux) and MikeOS are new in it. It gets its updates without a new HavenDOS. See [its changelog](changelogs/CHANGELOG-v0.9.21.7.md).

In 0.9.21.6 came **HavenDefender**, virus protection that is built in. It checks files as they are written and opened, scans USB sticks, puts what it finds in quarantine, and stops a program that starts to scramble your files, then puts them back. It knows 6,234 real malware files by their fingerprint, from ESET's published research, and it can't catch everything. See [the changelog](changelogs/CHANGELOG-v0.9.21.6.md).

In 0.9.21.5 there is a new Wi-Fi driver, for laptops with the **Qualcomm Atheros QCA9377** card. Its firmware is built in. It is new and has only run against a simulated card so far. See [its changelog](changelogs/CHANGELOG-v0.9.21.5.md).

In 0.9.21.4 File Manager works with several files at once, sorts by name, kind or size, and jumps to a file when you type its name. Text Editor continues long lines in the next row, has Save As, and counts words. Three display bugs are gone: the garbled Terminal after a size change, its cursor in the wrong place, and Retro PC's list around the old PC. See [its changelog](changelogs/CHANGELOG-v0.9.21.4.md).

In 0.9.21.3 the Terminal shows what commands print again on Full HD and larger screens. Windows, Start and menus move with short animations, which Settings > Display can turn off. Music finds songs and keeps your favourite radio stations, the User Guide is written again, and Alt+F4 closes a window. One switch in Settings > Security runs every app that supports it in ring 3; it is off until you turn it on. See [its changelog](changelogs/CHANGELOG-v0.9.21.3.md).

In 0.9.21.2 DOOM, Castle 3D, 3D Tour and ClassiCube have graphics settings from Low to Ultra, and DOOM draws at up to 1280 x 800. Reminders understands "tomorrow 9:30" and "every day 8:00", and Calendar shows them. Notes, Calculator, Stopwatch and Timer do more too. The number pad works on every keyboard, and 23 built-in apps and all Python apps can run in ring 3 if you turn it on. See [its changelog](changelogs/CHANGELOG-v0.9.21.2.md).

In 0.9.21.1 games and 3D draw with all processor cores, and four of them have a benchmark. The desktop stays smooth while HavenDOS updates or an app downloads. Settings has five clear categories, a **Reset** with three choices, and a Security page. Eight built-in games got new things to play with and remember your best scores. Trash is a folder in File Manager, Caps Lock's light works, and Chess runs in ring 3, walled off from the system by the processor. See [its changelog](changelogs/CHANGELOG-v0.9.21.1.md).

In 0.9.21 Haven Office became complete: **Slides** makes presentations and opens PowerPoint files, beside Writer and Sheets. New too: a Video Player, Weather, the webcam in the Camera app, alarms that ring, zip files, picture editing and Terminal tabs. See [its changelog](changelogs/CHANGELOG-v0.9.21.md).

In 0.9.20.4 ClassiCube came to the App Library: a world of blocks to dig and build in, on HavenDOS's own 3D, which got faster. Bluetooth headphones and speakers play HavenDOS's sound, nearly every wired network card has a driver, and Discord does much more. See [its changelog](changelogs/CHANGELOG-v0.9.20.4.md).

In 0.9.20.3 an install on an empty disk, such as a new virtual machine's, starts with UEFI as well as with a BIOS, and the ISO starts on 32-bit UEFI too. Python apps from the App Library work again on 64-bit, clicks no longer get lost in apps that draw slowly, and a live session has room for more apps. HavenDOS can also run programs in ring 3, walled off from the system by the processor; Ring 3 Demo (Start > System) shows what that means. Built-in and App Library apps don't run in it yet. JSplashh wrote the first memory manager and ring 3 code. See [its changelog](changelogs/CHANGELOG-v0.9.20.3.md).

Updates, app downloads, Wi-Fi and Bluetooth run in the background, so you can do something else meanwhile. HavenDOS draws 3D by itself, pairs with Bluetooth mice and keyboards, snaps windows like Windows does, and has new glass icons. New downloads: Writer and Sheets, which open and save Word and Excel files, Castle 3D (Wolfenstein 3D's engine) and GB Player for Game Boy games. That was 0.9.20.2, the big one: [its changelog](changelogs/CHANGELOG-v0.9.20.2.md).

The App Library is now the one place to get apps: DOOM, Chess, Pinball, Solitaire, Sudoku and more, installed with one click or with `app install <name>`. Package Manager is gone, and what it "installed" is a real download now. The Start menu went from more than 50 apps to 36, the taskbar has a search box and separate Bluetooth, Wi-Fi, sound and battery panels, and every icon is new. The release ISO starts the 64-bit kernel on a PC that can run it. See [the changelog of 0.9.20](changelogs/CHANGELOG-v0.9.20.md).

**Make your own app.** In Python, or in C with [the HavenDOS SDK](sdk/README.md) on Windows, Linux or macOS. Send it in as a pull request to [`apps/`](apps/README.md); the catalogue is signed like updates.

**HavenDOS 1.0 ships on 13 March 2027.** [The plan](docs/roadmap/ROADMAP-1.0.md)

**Try it in your browser:** [techhavenstudios.com/products/havendos/demo](https://techhavenstudios.com/products/havendos/demo/).
It's the real HavenDOS running in an x86 emulator on your own device, on a PC or a phone.

- **0.9.21.5.** A driver for the Qualcomm Atheros QCA9377 Wi-Fi card, with its firmware built in. [Changelog](changelogs/CHANGELOG-v0.9.21.5.md).
- **0.9.21.4.** Several files at once and sorting in File Manager, word wrap and Save As in Text Editor, three display bugs repaired. [Changelog](changelogs/CHANGELOG-v0.9.21.4.md).
- **0.9.21.3.** The Terminal repaired on Full HD screens, animations on the desktop, one switch for ring 3, favourite radio stations, a new User Guide, Alt+F4, the pointer in game menus, a quieter start. [Changelog](changelogs/CHANGELOG-v0.9.21.3.md).
- **0.9.21.2.** Graphics quality in the 3D games, Reminders that repeat and understand "tomorrow 9:30", a Calendar that shows them, more in Notes, Calculator, Stopwatch and Timer, the number pad, 23 built-in apps in ring 3 for who turns it on. [Changelog](changelogs/CHANGELOG-v0.9.21.2.md).
- **0.9.21.1.** A small feature update: faster games and 3D on all processor cores, benchmarks, no lag during updates and downloads, Settings with Reset and Security, games that remember, Caps Lock's light, Trash as a folder, Chess in ring 3. [Changelog](changelogs/CHANGELOG-v0.9.21.1.md).
- **0.9.21.** Slides, Video Player, Weather, Camera, alarms, zip files, picture editing, Terminal tabs. [Changelog](changelogs/CHANGELOG-v0.9.21.md).
- **0.9.20.4.** ClassiCube, faster 3D, Bluetooth headphones, more wired network cards, more of Discord, Betas beside Stable. [Changelog](changelogs/CHANGELOG-v0.9.20.4.md).
- **0.9.20.3.** Programs in ring 3 (with thanks to JSplashh), UEFI on an empty disk, clicks that got lost, room in a live session. [Changelog](changelogs/CHANGELOG-v0.9.20.3.md).
- **0.9.20.2.** The big one, see above. [Changelog](changelogs/CHANGELOG-v0.9.20.2.md).
- **0.9.20.1.** Repairs: a missed disk read at the start no longer brings up first-time setup, degree signs in Convert, the installer opened from the desktop, and the 64-bit crash screen. [Changelog](changelogs/CHANGELOG-v0.9.20.1.md).

The 0.9.19 line, most recent first:

- **0.9.19.7.** Classic look in the boot menu is the old v0.9.4.1 text desktop again, with today's drivers underneath, and writing to address 0 no longer goes unnoticed. [Changelog](changelogs/CHANGELOG-v0.9.19.7.md).
- **0.9.19.6.** File Manager opens folders on a double-click and no longer freezes, H programs join text and numbers, Text Editor has its own empty page, and Shell only asks for your password. [Changelog](changelogs/CHANGELOG-v0.9.19.6.md).
- **0.9.19.5.** The whole OS in the new style: sign-in, lock screen, setup, the installer, Python, Package Manager, User Guide, Manual, ASCII Art, Retro PC and the screensavers. Haven Code runs H programs and replaces BOOT IDE. [Changelog](changelogs/CHANGELOG-v0.9.19.5.md).
- **0.9.19.4.** Fixes: the kernel panic screen shows over the desktop, reinstalling works when another system has replaced the boot file, the installer gives the real reason when it refuses a disk, and the boot menu starts Windows by itself again. [Changelog](changelogs/CHANGELOG-v0.9.19.4.md).
- **0.9.19.3.** The rest made over: Reminders, Minefield, Quiz, Paint, Hex Viewer and the hardware and log apps in the new style, a Crash Tester for forcing app crashes and kernel panics, Power and Notifications as part of the desktop, and a Classic look and Shell only entry in every boot menu. [Changelog](changelogs/CHANGELOG-v0.9.19.3.md).
- **0.9.19.2.** 0.9.19 complete: the games (2048, Tetris, Snake, Memory, Tic-Tac-Toe, Breakout, Pong) and Clock/Stopwatch/Timer, Calendar, Converter and Notes in the new style, night light, Windows+L locks, and fixes. [Changelog](changelogs/CHANGELOG-v0.9.19.2.md).
- **0.9.19.1.** The App Library: community Python apps from the internet, installed in one click, each in its own folder. Several Python programs can be open at once. [Changelog](changelogs/CHANGELOG-v0.9.19.1.md).
- **0.9.19.** The desktop, premium: apps drawn in pixels, a new Alt+Tab, Light mode, new wallpapers, a size setting for big screens and search in Start. [Changelog](changelogs/CHANGELOG-v0.9.19.md).

The 0.9.18 line, most recent first:

- **0.9.18.12.** Internet radio no longer freezes when an https station connects or stops.

- **0.9.18.11.** A Realtek Wi-Fi and Bluetooth combo stick is found: HavenDOS takes its Wi-Fi interface, not the Bluetooth one.
- **0.9.18.10.** The pointer moves smoothly (it no longer redraws the windows under it), and music keeps playing during long file copies.
- **0.9.18.9.** Menus and Start close when you click outside them, music without stutters, internet radio (`radio`), and tethering that recovers by itself.
- **0.9.18.8.** Wi-Fi at home on the MT7902: a failed join is undone cleanly and the other routers with the same name are tried, 5 GHz first.
- **0.9.18.7.** A driver for the Realtek RTL8821CU USB Wi-Fi stick, with its firmware built in.
- **0.9.18.5 and 0.9.18.6.** `>` captures everything a command prints and `save` writes it to a USB stick; the trackpad and Bluetooth use less CPU.
- **0.9.18.1 to 0.9.18.4.** Fixes from the HP: the APIC timer takes over when ACPI stops the old PC timer, the embedded controller can no longer eat the CPU, deep idle and Speed Shift.

**64-bit.** Every release is built for 32-bit and 64-bit PCs from the same source. The ISO holds both kernels and starts the right one. A 32-bit system stays 32-bit until you choose Settings > Updates > Switch to 64-bit. The 64-bit update is published as `x64-<version>`.

Every release is tested in QEMU first, and most of them also on the HP. [All changelogs](changelogs/).

## Earlier releases

| Version | What it did |
| --- | --- |
| [0.9.17](changelogs/CHANGELOG-v0.9.17.md) "Orpheus" | Sound: Intel HD Audio, USB headsets, volume keys, system sounds, MP3 and WAV, the Music app, CDs as `/CD`. 0.9.17.2: the 64-bit beta uses all RAM |
| [0.9.16](changelogs/CHANGELOG-v0.9.16.md) "Aeolus" | Wi-Fi for everyone: Settings > Wi-Fi, saved networks, auto-join, reconnect. 0.9.16.2 is the first Stable release |
| [0.9.15](changelogs/CHANGELOG-v0.9.15.md) "Chronos" | The clock, calendar and timers; Discord with QR login (0.9.15.1 to .4); Wi-Fi step by step until online over WPA2 on the MT7902 (0.9.15.19); the browser demo (0.9.15.21) |
| [0.9.5.1](changelogs/CHANGELOG-v0.9.5.1.md) | The modern look in every app; 2048, Breakout, Tic-Tac-Toe, Memory, Notes, Stopwatch, Converter; `open` |
| [0.9.5](changelogs/CHANGELOG-v0.9.5.md) | The apps rebuilt: one command reference behind `help`, `man` and the Manual; a real Settings; one System app; twenty themes |
| [0.9.4.1](changelogs/CHANGELOG-v0.9.4.1.md) | Saving in your home directory on FAT32 installs, and fixes from the 1.0 screenshots |
| [0.9.4](changelogs/CHANGELOG-v0.9.4.md) | An installed HavenDOS can install HavenDOS, onto another disk |
| [0.9.3](changelogs/CHANGELOG-v0.9.3.md) | Installs over 2047 MB are FAT32, up to 32 GB |
| [0.9.2.2](changelogs/CHANGELOG-v0.9.2.2.md) | The monitor locks on to HavenDOS's signal; `gfx color` and `gfx b` to find out why it is black |
| [0.9.2.1](changelogs/CHANGELOG-v0.9.2.1.md) | `gfx on` past step 28; USB keyboards and mice on every interface |
| [0.9.2](changelogs/CHANGELOG-v0.9.2.md) | `gfx on` drives the HDMI port, every register write read back |
| [0.9.1](changelogs/CHANGELOG-v0.9.1.md) | `gfx edid` reads the external monitor over DDC |
| [0.9.0](changelogs/CHANGELOG-v0.9.0.md) | `gfx` reads the Iris Xe display engine; iPhone tethering confirmed on the HP |
| [0.8.9.9](changelogs/CHANGELOG-v0.8.9.9.md) | Pairing and tethering at once; the phone reaches the internet |
| [0.8.9.8](changelogs/CHANGELOG-v0.8.9.8.md) | DHCP works, for the first time on any network |
| [0.8.9.7](changelogs/CHANGELOG-v0.8.9.7.md) | The iPhone pairing transport fixed |
| [0.8.9.6](changelogs/CHANGELOG-v0.8.9.6.md) | Performance: a write-combining framebuffer; the pointer at every resolution |

**Helios** (0.8.8 to 0.8.9) was the iPhone release. The HP's only route to a network is an iPhone over USB, and iOS turns tethering on only for a computer it has *paired* with. Pairing took a usbmux channel, Apple property lists, RSA-2048 key generation, three X.509 certificates and TLS 1.2 with a client certificate, all written for this kernel.

Every release has its full changelog in [`changelogs/`](changelogs/).

## What's in it

- **Boot:** one hybrid ISO for BIOS and UEFI through GRUB. Framebuffer console at any resolution the firmware offers, with the character grid chosen by the user.
- **Install:** beside an existing Windows installation in free space, or on an empty disk with its own EFI System Partition. `uninstall` removes it again and never touches a boot loader it did not put there. `migrate` moves a FAT16 install to FAT32.
- **Update:** `update` downloads a signed release from GitHub, or takes a newer kernel from a USB stick, the EFI partition or CD. If the new kernel fails to start twice, the previous one boots again.
- **64-bit:** the same source also builds for x86-64 (`make x64`), and is Stable since 0.9.20.
- **Power:** battery, charger, lid and power key through ACPI (uACPI), sleep and wake, deep idle and Speed Shift.
- **Tasks:** several apps open at once, Alt+Tab, background jobs. Apps are windows with minimize, full screen and close, under a taskbar.
- **Display:** the Iris Xe's HDMI port driven by HavenDOS itself: the monitor read over DDC, lit, scaled, and lit again when plugged back in.
- **Storage:** NVMe, AHCI, ATA/IDE and VirtIO disks; USB mass storage; CD drives. FAT12, FAT16 and FAT32 read-write, exFAT read-only, ISO 9660 with Joliet, GPT and MBR.
- **USB:** every kind of controller (xHCI, EHCI, OHCI and UHCI), hubs, keyboards and mice, mass storage, audio, Wi-Fi and Bluetooth sticks, network adapters, and tethering from iPhones and Android phones.
- **Input:** PS/2 and USB keyboards and mice with the scroll wheel; an I2C-HID trackpad driver. The mouse works in every app.
- **Network:** Wi-Fi with WPA2 on the MediaTek MT7902, the Qualcomm Atheros QCA9377 (new, not tested on a real card yet) and the Realtek RTL8821CU, wired cards from Intel and Realtek, the ones of VMware, VirtualBox and KVM, USB network adapters and tethering ([list](docs/ETHERNET.md)); DHCP, DNS, TCP with retransmission, HTTP, WebSocket, TLS 1.2.
- **Sound:** Intel HD Audio and USB headsets, a mixer, MP3 and WAV, audio CDs, internet radio.
- **Bluetooth:** the MT7902's Bluetooth: firmware, scan, and pairing with mice and keyboards (new in 0.9.20.2) and with headphones and speakers (new in 0.9.20.4); pairing is not tested on the HP yet.
- **Cryptography, in-kernel:** big-number arithmetic with Montgomery reduction, RSA-2048 key generation, SHA-256, AES-128-CBC, X.509 v3 and DER, PKCS#1 v1.5.
- **Desktop:** a pixel desktop with windows, a Start menu, and a taskbar with search, Bluetooth, Wi-Fi, sound and battery; a file manager, editor, Haven Code, calculator, calendar, clock, Music with internet radio, Discord, Python, Settings, a System app, games (Minefield, Tetris, 2048, Breakout and more), Retro PC, a manual and a guide. User accounts and twenty themes.

## System map

HavenDOS is built from these systems, each with its own folder or files. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) draws them as one diagram, with what each one talks to and its status on real hardware.

| Group | Systems |
| --- | --- |
| What you see | Desktop & windows (`shell/desktop.c`), Apps (`shell/`), Terminal & shell (`shell/shell.c`) |
| Kernel core | Boot, 32-bit (`boot/boot.S`), **64-bit** (`boot/boot64.S`, `Makefile.x64`), Memory (`kernel/pmm.c`, `hmem.c`), Tasks & timers (`kernel/task.c`, `kpoll.c`, `msi.c`), Power & ACPI (`kernel/acpi.c`, uACPI), Kernel log (`kernel/klog.c`), Install & updates (`fs/install.c`, `fs/update.c`, `fs/safeboot.c`) |
| Devices and files | Graphics (`drivers/xedisp.c`, `vga.c`), Input (`drivers/keyboard.c`, `i2c_hid.c`), Sound (`drivers/hda.c`, `usb/uaudio.c`), Storage (`drivers/nvme.c`, `ahci.c`), Filesystems (`fs/fat32.c`, `exfat.c`, `iso9660.c`), Bluetooth (`usb/btusb.c`) |
| Buses | PCI Express (`drivers/pci.c`), USB (`usb/xhci_hc.c`) |
| Networking | Network stack (`net/`), Wi-Fi layer (`drivers/wlan.c`), **MediaTek MT7902 Wi-Fi** (`drivers/mt7902.c`), **Realtek RTL8821CU Wi-Fi** (`drivers/rtw8821cu.c`), **Qualcomm QCA9377 Wi-Fi** (`drivers/qca9377.c`), iPhone tethering (`usb/usbmux.c`, `lockdown.c`), Wired Ethernet (`drivers/e1000.c`, `rtl8169.c`, `vmxnet3.c`, `virtionet.c` and others, see `docs/ETHERNET.md`), USB adapters (`usb/cdcnet.c`) |

## Hardware status

Tested on an HP laptop with an Intel Alder Lake CPU, NVMe SSD and xHCI USB, and in QEMU and UTM. HavenDOS also runs day to day on a friend's laptop.

| On the HP laptop | Status |
| --- | --- |
| UEFI boot, install beside Windows 11 on NVMe | Working |
| Built-in keyboard | Working |
| Built-in trackpad (I2C-HID) | **Working** since 0.9.12 |
| USB mouse | Working; plugged back in, works again since 0.9.6.6; the wheel on real mice since 0.9.7 |
| USB sticks (FAT16/FAT32; exFAT read-only) | Working, also sticks with an EFI partition first (0.9.17.1) |
| `update` | Working |
| Several apps at once, windows, Alt+Tab | **Working** (0.9.6.5) |
| External HDMI monitor | **Working** since 0.9.6.2 |
| Sound: speakers, headphones, volume keys | **Working** since 0.9.17 |
| MediaTek MT7902 Wi-Fi | **Online** since 0.9.15.19 (WPA2, DHCP, ping); it can still drop once after joining |
| iPhone USB tethering | **Working** since 0.8.9.9; stopped getting an address on 20 Dec, and 0.9.18.9's fix is to be confirmed |
| iPhone pairing | Stages 1 and 2 working; stage 3 pairs, and the TLS session after it is refused by the phone (not needed for tethering) |
| Battery, charger and lid | Battery shown since 0.9.18.3; sleep and wake to be confirmed |
| Bluetooth | Firmware and scan work; mice and keyboards new in 0.9.20.2, headphones in 0.9.20.4, not tested on it yet |
| 64-bit | Installed on the HP and in daily use, with Wi-Fi and sound |

| On a friend's desktop | Status |
| --- | --- |
| Realtek RTL8821CU USB Wi-Fi stick | Found since 0.9.18.11; Wi-Fi to be tested |

| On JSplashh's laptop | Status |
| --- | --- |
| Qualcomm Atheros QCA9377 Wi-Fi | Driver new in 0.9.21.5; to be tested |

AHCI has found a real SATA disk on a friend's older HP.

## Try it

Download `HavenDOS-<version>.iso` from the [latest release](https://github.com/MGKFN/HavenDOS/releases/latest). A virtual machine is the easiest place to start.

```sh
# BIOS
qemu-system-i386 -m 512 -cdrom HavenDOS-0.9.20.iso -boot d

# UEFI (needs OVMF firmware), with a disk to install to and a USB controller
qemu-img create -f raw disk.img 4G
qemu-system-x86_64 -m 1G -bios OVMF.fd -cdrom HavenDOS-0.9.20.iso \
  -drive file=disk.img,if=virtio,format=raw -device qemu-xhci -boot d

# the same ISO on a 32-bit PC: the 32-bit kernel
qemu-system-i386 -m 1G -cdrom HavenDOS-0.9.20.iso -boot d
```

The GRUB loader is unsigned, so **Secure Boot must be off** on real hardware.

Default accounts after installation: `admin` / `Admin@123`, `bootos` / `BootOS2026`, `guest` with no password. Change them.

**Before installing on a real machine, back up your files** and read the installer's disk preview carefully. Installing beside Windows uses existing unallocated space and does not shrink Windows for you; the whole-disk option replaces the disk layout. The HavenDOS system partition is FAT32 from 64 MB (FAT16 only below that), and the installer takes at most 32 GB of free space, leaving the rest free. **New to this?** Follow the [install guide](docs/HavenDOS-Install-Guide.pdf).

### Updating an installed system

Run `update` in HavenDOS: it downloads the newest release from GitHub and checks its signature. `update arch 64` moves a 32-bit system on a 64-bit PC to the 64-bit kernel, and `rollback` goes back. Without a network, download `HavenDOS-<version>-bundle.zip` and read `update/README-UPDATE.md` inside it. On Windows, `Update-HavenDOS.cmd` puts the new kernel on a USB stick or the EFI partition; on Linux, `stage-havendos-update.sh` does the same. Then run `update` in HavenDOS.

## Build it

On Debian or Ubuntu:

```sh
sudo apt install gcc-multilib make python3 python3-pip grub-common grub-pc-bin \
  grub-efi-amd64-bin grub-efi-ia32-bin xorriso mtools dosfstools exfatprogs exfat-fuse gdisk openssl zip
pip install hid-parser

make havendos_pass1.elf && make havendos.elf && make   # the ISO
sudo make test                                          # the native test suites
```

`grub-pc-bin` and `grub-efi-amd64-bin` are both needed: without the first the ISO has no BIOS boot image. `grub-efi-ia32-bin` adds the loader for 32-bit UEFI. The build is two-pass — the kernel embeds a copy of itself for the installer — so build the two kernels before `make`. `make test` runs as root because the exFAT fixture is made with a loop device.

`HANDOFF.md` describes the state of the tree in detail and is the place to start reading the code.

## Repository layout

| Path | What |
| --- | --- |
| `kernel/`, `boot/` | Kernel entry, interrupts, memory, timer, tasks |
| `drivers/` | Display (including the Iris Xe), keyboard, mouse, PCI, storage controllers, I2C |
| `usb/` | Host controllers, USB core, HID, mass storage, hubs, usbmux, lockdown |
| `fs/` | FAT, exFAT, GPT, the block layer, installer, updater and `migrate` |
| `net/` | TCP/IP, DNS, HTTP, TLS, RSA, X.509, plists |
| `shell/` | The shell, the desktop, the window chrome and the apps |
| `apps/` | The apps of the App Library. `apps/retropc` is a window of its own around the emulated PCs of [MGKFN/RetroPC](https://github.com/MGKFN/RetroPC), which is also a program for Windows and Linux (`tools/sync_emu.py` copies them; `src/from.txt` says which version) |
| `tests/` | Native test suites — `make test` |
| `tools/` | Build scripts, the checks `make` runs, and the injection harnesses |
| `harness/` | Scripted QEMU testing |
| `rescue/` | The update staging scripts for Windows and Linux |
| `docs/` | Hardware test procedures; `docs/roadmap/` holds the roadmap PDFs, built from `docs/rm100x/` |
| `changelogs/` | One changelog per release |
| `manual/` | The operator's manual |
| `archive/` | Old source archives, kept for history |

## How releases are made

Every release is built by [GitHub Actions](.github/workflows/release.yml) from the source in this repository. When a commit on `main` changes the version in `include/version.h`, the workflow builds the ISO, runs the full test suite and publishes the release (`v0.9.18.11` now) with three files:

| File | For |
| --- | --- |
| `HavenDOS-<version>.iso` | Booting and installing |
| `HavenDOS-<version>-bundle.zip` | Updating an installed system, plus the hardware test docs |
| `HavenDOS-<version>-source.zip` | Building it yourself |

A release whose tests fail is not published. A Stable release is a full GitHub release and becomes "Latest"; anything below Stable is a pre-release. The tag, ISO name and pre-release flag come from `tools/release_names.py`. A second workflow, [beta-x64.yml](.github/workflows/beta-x64.yml), builds the 64-bit kernel from the same commit, boots it in QEMU, and publishes it as `x64-<version>`.

## Where it's going

**HavenDOS 1.0: 13 March 2027.** The full plan is in [docs/roadmap/ROADMAP-1.0.md](docs/roadmap/ROADMAP-1.0.md), and each Beta has a [GitHub milestone](https://github.com/MGKFN/HavenDOS/milestones).

| Beta | Dates | What |
| --- | --- | --- |
| 0.9.16 | released 13 Dec | **Wi-Fi for everyone.** Settings page, saved networks, auto-join, faster |
| 0.9.17 | released 14 Dec | **Sound.** Intel HD Audio, volume, system sounds, MP3, the Music app, CDs, USB headsets |
| 0.9.18 | released 15 Dec, now 0.9.18.11 | **Power, speed and Bluetooth.** Battery, sleep and wake, interrupts, safe updates, Bluetooth |
| 0.9.19 | released 21 Dec | **The desktop.** Dark mode, notification centre, search everywhere, multiple desktops, lock screen, second screen, zoom, night light, Task Manager |
| 0.9.20 | released 23 Dec | **SDK, Store, games and a cleaner desktop.** The SDK (apps built on a PC), an app store with signed packages, DOOM, Solitaire, 2048, Chess, Snake, Pinball; a shorter Start menu, a new taskbar and icons; 64-bit on Stable |
| 0.9.21 | released 25 Dec, now 0.9.21.9 | **Haven Office and apps.** Writer and Sheets (out since 0.9.20.2), Slides; Video player (MP4), Clock, Weather, Camera, zip, photo edits, Terminal tabs |
| 0.9.22 | 15–27 Feb | **Online and everywhere.** Five languages and keyboards, C on HavenDOS, Mail, a lite browser, Files and Settings finished. Feature freeze |
| RC1–RC3 | 28 Feb – 10 Mar | Bug fixing only, with a week of daily use on the HP |
| **1.0** | **13 Mar 2027** | **HavenDOS 1, 27H1 "Brandaris"**, Stable |
| 64-bit | from 15 Dec, alongside | Started as a beta on 15 Dec (`make x64`), Stable since 0.9.20 |

If time runs out, the date stays the same and the scope shrinks. The cut order is in the plan.

## Bugs and contributions

[Open an issue](https://github.com/MGKFN/HavenDOS/issues) with your version, the hardware or VM settings, BIOS or UEFI, and the steps that lead to the problem. A photo of the screen or of `dmesg` helps more than a description of it.

Hardware testing is the most useful contribution there is: every release so far has found something on a real machine that emulation never showed.

## License

[MIT](LICENSE) · Tech Haven Studios

The emoji in Discord are [Twemoji](https://github.com/twitter/twemoji), © Twitter, Inc and other contributors, [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/), made smaller.
