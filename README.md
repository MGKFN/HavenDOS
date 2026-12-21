# HavenDOS

HavenDOS is an operating system written from scratch in C and x86 assembly by Tech Haven Studios: its own 32-bit kernel, drivers, filesystems, TCP/IP and TLS stack, a shell, and a pixel desktop with windows, on modern UEFI hardware.

It boots on a 2022 HP laptop from its own partition beside Windows 11, drives that laptop's external HDMI monitor, reads USB sticks, and reaches the internet over its own Wi-Fi card (a MediaTek MT7902, with WPA2) or through an iPhone over USB.

[**Download**](https://github.com/MGKFN/HavenDOS/releases) · [Report a bug](https://github.com/MGKFN/HavenDOS/issues)

HavenDOS is heading for **1.0 on 13 March 2027**. Since 14 December 2026 every release is published as Stable, so the newest one is always "Latest" on the releases page.

## Current version: 0.9.17 "Orpheus": sound

HavenDOS makes real sound: Intel HD Audio (speakers and headphones), USB headsets, volume and mute with the laptop's keys and in quick settings, startup and notification sounds, MP3 and WAV, a Music app that keeps playing with its window closed, and CDs as the folder `/CD`. See [the changelog](changelogs/CHANGELOG-v0.9.17.md).

**HavenDOS 1.0 ships on 13 March 2027.** [The plan](docs/roadmap/ROADMAP-1.0.md)

**Try it in your browser:** [techhavenstudios.com/products/havendos/demo](https://techhavenstudios.com/products/havendos/demo/).
It's the real HavenDOS running in an x86 emulator on your own device, on a PC or a phone.

The 0.9.15 line, most recent first:

- **0.9.15.21.** The browser demo, built by `tools/webdemo/`. Adds a `demo` boot option, plus the VMware absolute pointer, so in a VM the cursor sits right under your mouse or finger.
- **0.9.15.19.** **Online over Wi-Fi** on the HP's MediaTek MT7902. It joins with WPA2, gets an address by DHCP, and ping works. 0.9.15.20 handles big downloads (A-MSDU), and `wifi status` shows the connection.
- **0.9.15.11 to 0.9.15.18.** Wi-Fi step by step: scan, join, the WPA2 handshake, keys. Also big USB disks (READ(16), over 2 TB) and dates on FAT32 files.
- **0.9.15.1 to 0.9.15.4.** Discord in HavenDOS: QR login, the gateway, pictures. New icons.
- **0.9.15 "Chronos".** The clock, calendar and timers.

Every release is a Beta pre-release. They're tested on the build machine and in QEMU, and most of them also on the HP. [All changelogs](changelogs/).

## Earlier releases

| Version | What it did |
| --- | --- |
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
- **Update:** `update` installs a newer kernel from a USB stick, the EFI partition or CD, and checks a CRC before writing anything.
- **Tasks:** several apps open at once, Alt+Tab, background jobs. Apps are windows with minimize, full screen and close, under a taskbar.
- **Display:** the Iris Xe's HDMI port driven by HavenDOS itself: the monitor read over DDC, lit, scaled, and lit again when plugged back in.
- **Storage:** NVMe, AHCI, ATA/IDE and VirtIO disks; USB mass storage. FAT12, FAT16 and FAT32 read-write, exFAT read-only, GPT and MBR.
- **USB:** xHCI and UHCI, hubs, keyboards and mice, mass storage, and Apple's USB Ethernet interface.
- **Input:** PS/2 and USB keyboards and mice with the scroll wheel; an I2C-HID trackpad driver. The mouse works in every app.
- **Network:** RTL8139, e1000 and iPhone USB tethering; DHCP, DNS, TCP with retransmission, HTTP, TLS 1.2.
- **Cryptography, in-kernel:** big-number arithmetic with Montgomery reduction, RSA-2048 key generation, SHA-256, AES-128-CBC, X.509 v3 and DER, PKCS#1 v1.5.
- **Desktop:** a text-mode desktop with a start menu, file manager, editor, calculator, calendar, clock, Settings, a System app, games (Minefield, 2048, Breakout and more), a manual and a guide. User accounts and twenty themes.

## System map

HavenDOS is built from these systems, each with its own folder or files. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) draws them as one diagram, with what each one talks to and its status on real hardware.

| Group | Systems |
| --- | --- |
| What you see | Desktop & windows (`shell/desktop.c`), Apps (`shell/`), Terminal & shell (`shell/shell.c`) |
| Kernel core | Boot, 32-bit (`boot/boot.S`), **64-bit beta** (`boot/boot64.S`, `Makefile.x64`), Memory (`kernel/pmm.c`, `hmem.c`), Tasks & timers (`kernel/task.c`, `kpoll.c`, `msi.c`), Power & ACPI (`kernel/acpi.c`, uACPI), Kernel log (`kernel/klog.c`), Install & updates (`fs/install.c`, `fs/update.c`, `fs/safeboot.c`) |
| Devices and files | Graphics (`drivers/xedisp.c`, `vga.c`), Input (`drivers/keyboard.c`, `i2c_hid.c`), Sound (`drivers/hda.c`, `usb/uaudio.c`), Storage (`drivers/nvme.c`, `ahci.c`), Filesystems (`fs/fat32.c`, `exfat.c`, `iso9660.c`), Bluetooth (`usb/btusb.c`) |
| Buses | PCI Express (`drivers/pci.c`), USB (`usb/xhci_hc.c`) |
| Networking | Network stack (`net/`), Wi-Fi layer (`drivers/wlan.c`), **MediaTek MT7902 Wi-Fi** (`drivers/mt7902.c`), **Realtek RTL8821CU Wi-Fi** (`drivers/rtw8821cu.c`), iPhone tethering (`usb/usbmux.c`, `lockdown.c`), Wired Ethernet (`drivers/e1000.c`) |

## Hardware status

Tested on an HP laptop with an Intel Alder Lake CPU, NVMe SSD and xHCI USB, and in QEMU and UTM. HavenDOS also runs day to day on a friend's laptop.

| On the HP laptop | Status |
| --- | --- |
| UEFI boot, install beside Windows 11 on NVMe | Working |
| Built-in keyboard | Working |
| USB mouse | Working; plugged back in, works again since 0.9.6.6; the wheel on real mice since 0.9.7 |
| Unplugging and plugging back in | On 0.9.7.5 one device sometimes stayed gone until the next replug. 0.9.7.6 tries a slow device again; to be confirmed on the HP |
| USB sticks (FAT16/FAT32; exFAT read-only) | Working |
| `update` from a USB stick | Working |
| iPhone USB tethering | **Working** since 0.8.9.9: DHCP, DNS, ping, HTTP |
| iPhone pairing | Stages 1 and 2 working; stage 3 pairs, and the TLS session after it is refused by the phone (not needed for tethering) |
| External HDMI monitor | **Working** since 0.9.6.2; on 0.9.6.5 it fell back to the unscaled picture, and why is being looked into |
| Several apps at once, windows, Alt+Tab | **Working** (0.9.6.5) |
| Built-in trackpad (I2C-HID) | Its controller now gets a memory window (0.9.6.6); the search for it held the boot until 0.9.6.7. To be tested |
| MediaTek Wi-Fi | No driver (planned for 28H2) |

AHCI has found a real SATA disk on a friend's older HP.

## Try it

Download `HavenDOS-<version>.iso` from the [latest release](https://github.com/MGKFN/HavenDOS/releases/latest). A virtual machine is the easiest place to start.

```sh
# BIOS
qemu-system-i386 -m 512 -cdrom HavenDOS-0.9.8.2.iso -boot d

# UEFI (needs OVMF firmware), with a disk to install to and a USB controller
qemu-img create -f raw disk.img 4G
qemu-system-x86_64 -m 1G -bios OVMF.fd -cdrom HavenDOS-0.9.8.2.iso \
  -drive file=disk.img,if=virtio,format=raw -device qemu-xhci -boot d
```

The GRUB loader is unsigned, so **Secure Boot must be off** on real hardware.

Default accounts after installation: `admin` / `Admin@123`, `bootos` / `BootOS2026`, `guest` with no password. Change them.

**Before installing on a real machine, back up your files** and read the installer's disk preview carefully. Installing beside Windows uses existing unallocated space and does not shrink Windows for you; the whole-disk option replaces the disk layout. The HavenDOS system partition is FAT32 from 64 MB (FAT16 only below that), and the installer takes at most 32 GB of free space, leaving the rest free. **New to this?** Follow the [install guide](docs/HavenDOS-Install-Guide.pdf).

### Updating an installed system

Download `HavenDOS-<version>-bundle.zip` and read `update/README-UPDATE.md` inside it. On Windows, `Update-HavenDOS.cmd` puts the new kernel on a USB stick or the EFI partition; on Linux, `stage-havendos-update.sh` does the same. Then run `update` in HavenDOS.

## Build it

On Debian or Ubuntu:

```sh
sudo apt install gcc-multilib make python3 python3-pip grub-common grub-pc-bin \
  grub-efi-amd64-bin xorriso mtools dosfstools exfatprogs exfat-fuse gdisk openssl zip
pip install hid-parser

make havendos_pass1.elf && make havendos.elf && make   # the ISO
sudo make test                                          # 77 suites, 7755 checks
```

`grub-pc-bin` and `grub-efi-amd64-bin` are both needed: without the first the ISO has no BIOS boot image. The build is two-pass — the kernel embeds a copy of itself for the installer — so build the two kernels before `make`. `make test` runs as root because the exFAT fixture is made with a loop device.

`HANDOFF.md` describes the state of the tree in detail and is the place to start reading the code.

## Repository layout

| Path | What |
| --- | --- |
| `kernel/`, `boot/` | Kernel entry, interrupts, memory, timer, tasks |
| `drivers/` | Display (including the Iris Xe), keyboard, mouse, PCI, storage controllers, I2C |
| `usb/` | Host controllers, USB core, HID, mass storage, hubs, usbmux, lockdown |
| `fs/` | FAT, exFAT, GPT, the block layer, installer, updater and `migrate` |
| `net/` | TCP/IP, DNS, HTTP, TLS, RSA, X.509, plists |
| `shell/` | The shell, the desktop, the window chrome and the apps (Retro PC is `shell/retro.c`) |
| `emu/` | Retro PC's emulated PCs: the 8086 (`cpu86.c`, `pcbios.c`) and the 386 (`cpu386.c`, `pc386.c`) |
| | Retro PC as a program for Windows and Linux lives in its own repo, [MGKFN/RetroPC](https://github.com/MGKFN/RetroPC). `emu/` comes from there (`tools/sync_emu.py`; `emu/FROM-RETROPC.txt` says which version) |
| `tests/` | Native test suites — `make test` |
| `tools/` | Build scripts, the checks `make` runs, and the injection harnesses |
| `harness/` | Scripted QEMU testing |
| `rescue/` | The update staging scripts for Windows and Linux |
| `docs/` | Hardware test procedures; `docs/roadmap/` holds the roadmap PDFs, built from `docs/rm100x/` |
| `changelogs/` | One changelog per release |
| `manual/` | The operator's manual |
| `archive/` | Old source archives, kept for history; `archive/retro/` holds the old builds Retro PC boots |

## How releases are made

Every release is built by [GitHub Actions](.github/workflows/release.yml) from the source in this repository. When a commit on `main` changes the version in `include/version.h`, the workflow builds the ISO, runs the full test suite and publishes the release (`v0.9.8.2` now) with three files:

| File | For |
| --- | --- |
| `HavenDOS-<version>.iso` | Booting and installing |
| `HavenDOS-<version>-bundle.zip` | Updating an installed system, plus the hardware test docs |
| `HavenDOS-<version>-source.zip` | Building it yourself |

A release whose tests fail is not published. A Stable release is a full GitHub release and becomes "Latest"; anything below Stable is a pre-release. The tag, ISO name and pre-release flag come from `tools/release_names.py`.

## Where it's going

**HavenDOS 1.0: 13 March 2027.** The full plan is in [docs/roadmap/ROADMAP-1.0.md](docs/roadmap/ROADMAP-1.0.md), and each Beta has a [GitHub milestone](https://github.com/MGKFN/HavenDOS/milestones).

| Beta | Dates | What |
| --- | --- | --- |
| 0.9.16 | 12–24 Dec | **Wi-Fi for everyone.** Settings page, saved networks, auto-join, faster |
| 0.9.17 | 26 Dec – 4 Jan | **Sound.** Intel HD Audio, volume, system sounds, MP3, the Music app, CDs, USB headsets |
| 0.9.18 | 5–13 Jan | **Power, speed and Bluetooth.** Battery, sleep and wake, interrupts, safe updates, Bluetooth |
| 0.9.19 | 14–22 Jan | **The desktop.** Dark mode, notification centre, search everywhere, multiple desktops, lock screen, second screen, zoom, night light, Task Manager |
| 0.9.20 | 23 Jan – 1 Feb | **SDK, Store and games.** The SDK (apps built on a PC), an app store with signed packages, DOOM, Solitaire, 2048, Chess, Snake, Pinball |
| 0.9.21 | 2–14 Feb | **Haven Office and apps.** Write, Sheets, Slides, PDF, .docx/.xlsx; Video player (MP4), Clock, Weather, Camera, zip, photo edits, Terminal tabs |
| 0.9.22 | 15–27 Feb | **Online and everywhere.** Five languages and keyboards, C on HavenDOS, Mail, a lite browser, Files and Settings finished. Feature freeze |
| RC1–RC3 | 28 Feb – 10 Mar | Bug fixing only, with a week of daily use on the HP |
| **1.0** | **13 Mar 2027** | **HavenDOS 1, 27H1 "Brandaris"**, Stable |
| 64-bit | from 15 Dec, alongside | A 64-bit beta (`make x64`), published as `x64-<version>` pre-releases on the Beta channel. It doesn't hold up 1.0 |

If time runs out, the date stays the same and the scope shrinks. The cut order is in the plan.

## Bugs and contributions

[Open an issue](https://github.com/MGKFN/HavenDOS/issues) with your version, the hardware or VM settings, BIOS or UEFI, and the steps that lead to the problem. A photo of the screen or of `dmesg` helps more than a description of it.

Hardware testing is the most useful contribution there is: every release so far has found something on a real machine that emulation never showed.

## License

[MIT](LICENSE) · Tech Haven Studios
