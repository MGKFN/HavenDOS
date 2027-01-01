# HavenDOS architecture

Every system in HavenDOS, each in its own box, as of 0.9.21.4. Arrows point from the system that asks to the system that answers. GitHub draws the diagram below from its Mermaid source.

```mermaid
flowchart TB
    you((You))

    subgraph SEE["What you see"]
        desktop["Desktop & windows<br/>shell/desktop.c · drivers/wm_core.inc · shell/taskbar.c"]
        apps["Apps<br/>settings · music · radio · hcode · discord · python · games"]
        shell["Terminal & shell<br/>shell/shell.c · help · man"]
        applib["App Library<br/>shell/applib.c · haven module (modhaven.c) · apps/"]
    end

    subgraph CORE["Kernel core"]
        boot["Boot, 32-bit<br/>boot/boot.S · GRUB · fs/esp.c"]
        x64["64-bit<br/>boot/boot64.S · Makefile.x64"]
        mem["Memory<br/>kernel/pmm.c · heap.c · hmem.c"]
        tasks["Tasks & timers<br/>kernel/task.c · kpoll.c · idt.c · msi.c · pit.c"]
        power["Power & ACPI<br/>kernel/acpi.c (uACPI) · power.c · shell/powermgr.c"]
        klog["Kernel log & safety<br/>kernel/klog.c · errors.c · appguard.c"]
        install["Install & updates<br/>fs/install.c · update.c · upd_sig.c · safeboot.c"]
    end

    subgraph DEV["Devices and files"]
        gfx["Graphics<br/>drivers/vga.c · vesa.c · xedisp.c · edid.c · backlight.c"]
        gl3d["3D<br/>kernel/gl.c · sdk/lib/gl.c · haven3d (Python)"]
        input["Input<br/>drivers/keyboard.c · mouse.c · i2c_hid.c · usb/hid.c"]
        sound["Sound<br/>drivers/hda.c · usb/uaudio.c · kernel/sound.c · mp3.c"]
        storage["Storage<br/>drivers/nvme.c · ahci.c · ata.c · virtio.c · usb/msc.c"]
        fs["Filesystems<br/>fs/vfs.c · fat32.c · exfat.c · iso9660.c"]
        bt["Bluetooth<br/>usb/btusb.c · bthost.c · sbc.c"]
    end

    subgraph BUS["Buses"]
        pci["PCI Express<br/>drivers/pci.c · pci_bar.c"]
        usb["USB<br/>usb/xhci_hc.c · uhci_hc.c · hub.c · hotplug.c"]
    end

    subgraph NET["Networking"]
        netstack["Network stack<br/>net/ arp · ipv4 · tcp · udp · dhcp · dns · http · ws · tls (BearSSL)"]
        wlan["Wi-Fi layer<br/>drivers/wlan.c · shell/wifimgr.c"]
        tether["iPhone tethering<br/>usb/usbmux.c · lockdown.c · pair.c · ethernet.c"]
        wired["Wired Ethernet<br/>drivers/nic.c · e1000.c · rtl8169.c · vmxnet3.c<br/>virtionet.c · pcnet.c · rtl8139.c · usb/cdcnet.c"]
        mt["MediaTek MT7902<br/>drivers/mt7902.c"]
        rtk["Realtek RTL8821CU<br/>drivers/rtw8821cu.c"]
        qca["Qualcomm QCA9377<br/>drivers/qca9377.c"]
    end

    internet((Internet<br/>GitHub · Discord · radio))

    you --> desktop & shell
    desktop --> apps
    desktop -- draws --> gfx
    desktop -- pointer --> input
    apps -- plays --> sound
    apps -- files --> fs
    shell -- files --> fs
    apps -- goes online --> netstack
    desktop --> applib
    applib -- draws 3D --> gl3d
    applib -- signed catalogue --> netstack
    applib -- APPS/<id> --> fs
    shell -- update --> install
    boot -- long mode --> x64
    x64 -- RAM over 4 GB --> mem
    power -- timer takeover --> tasks
    install -- writes --> fs
    install -- downloads --> netstack
    fs -- blocks --> storage
    gfx --> pci
    sound --> pci
    sound -- headsets --> usb
    storage --> pci
    storage -- sticks --> usb
    input -- HID --> usb
    bt --> usb
    netstack --> wlan & tether & wired
    wlan --> mt & rtk
    mt -- PCIe --> pci
    rtk -- USB --> usb
    tether -- USB --> usb
    mt & rtk & tether --> internet

    classDef see fill:#0d3a4a,stroke:#5ee7ff,color:#ffffff
    classDef core fill:#16245e,stroke:#a9bcff,color:#ffffff
    classDef beta fill:#4a0d3c,stroke:#ff6bd6,color:#ffffff
    classDef dev fill:#0d3f2a,stroke:#7dffb2,color:#ffffff
    classDef bus fill:#2a2f45,stroke:#e6ebff,color:#ffffff
    classDef net fill:#4a1520,stroke:#ff9aa8,color:#ffffff
    class desktop,apps,shell,applib see
    class boot,x64,mem,tasks,power,klog,install core
    class rtk beta
    class gfx,input,sound,storage,fs,bt dev
    class pci,usb bus
    class netstack,wlan,tether,wired,mt net
    style SEE fill:#0b1c5c,stroke:#5ee7ff,color:#5ee7ff
    style CORE fill:#0b1c5c,stroke:#a9bcff,color:#a9bcff
    style DEV fill:#0b1c5c,stroke:#7dffb2,color:#7dffb2
    style BUS fill:#0b1c5c,stroke:#e6ebff,color:#e6ebff
    style NET fill:#0b1c5c,stroke:#ff9aa8,color:#ff9aa8
```

## The systems

| System | Where | What it does | Status, 23 Dec 2026 |
| --- | --- | --- | --- |
| Desktop & windows | `shell/desktop.c`, `drivers/wm_core.inc`, `shell/taskbar.c`, `shell/startmenu.c`, `shell/taskswitch.c` | Pixel desktop, windows, Start menu, taskbar with search and Bluetooth, Wi-Fi, sound and battery panels, twenty themes | Works on the HP |
| Apps | `shell/settings.c`, `music.c`, `radio.c`, `hcode.c`, `discord.c`, `pythoncmd.c`, `tetris.c` and more | Settings, Music and internet radio, Haven Code, Discord, Python, games (Retro PC is an app of the App Library since 0.9.21.7) | Works on the HP |
| Terminal & shell | `shell/shell.c`, `help.c`, `man.c` | Commands, pipes, `>` and `save` | Works on the HP |
| App Library | `shell/applib.c`, `kernel/apploader.c`, `shell/nativeapp.c`, `sdk/`, `third_party/micropython/port/modhaven.c`, `apps/`, `tools/apps/build_catalog.py`, `.github/workflows/apps-catalog.yml` | A catalogue signed like updates (branch `apps-catalog`): install, update, remove, the `app` command. Python apps in a sandbox (the `haven` module), programs in C made with the SDK (32 and 64-bit, no sandbox), and chip firmware into `/FIRMWARE` | QEMU only |
| Accounts, lock & reset | `shell/login.c`, `passhash.c`, `powermgr.c`, `sysreset.c` | Sign-in with PBKDF2 passwords and a wait after five wrong ones, lock when away, Reset in three sizes at the next start | Works in QEMU |
| HavenDefender | `shell/hdengine.c`, `defender.c`, `defenderapp.c`, `defender/`, `tools/defender/` | Virus scanner (fingerprints and rules), live check in `fs/vfs.c`, USB scan, quarantine, ransomware shield, signed definitions beside the app catalogue | New in 0.9.21.6; QEMU, with test files only |
| Boot, 32-bit | `boot/boot.S`, `fs/esp.c` | GRUB2 Multiboot, one ISO for BIOS and UEFI | Works on the HP |
| 64-bit | `boot/boot64.S`, `boot/linker64.ld`, `Makefile.x64` | Same source in long mode, RAM above 4 GB, Stable since 0.9.20 (`x64-` releases; the ISO holds both kernels) | Works on the HP |
| Memory | `kernel/pmm.c`, `heap.c`, `hmem.c` | Pages, heap, memory above 4 GB | Works on the HP |
| Ring 3 | `kernel/vmm.c`, `userland.c`, `userelf.c`, `shell/ring3cmd.c`, `ring3demo.c`, `sdk/ring3/` | Programs in their own address space, walled off from the kernel; `ring3 <file.elf>` and Ring 3 Demo. Of the App Library apps Chess runs in it; the others and 23 built-in apps do with the switch in Settings > Security, or one by one (`app ring3`, `shell/appgate.inc`, `glgate.inc` for 3D) | Works in QEMU |
| Tasks & timers | `kernel/task.c`, `bgjob.c`, `lag.c`, `kpoll.c`, `idt.c`, `msi.c`, `pit.c` | Scheduler, background jobs, interrupts, MSI/MSI-X, APIC timer takeover | Works on the HP |
| Power & ACPI | `kernel/acpi.c`, `power.c`, `cpuidle.c`, `shell/powermgr.c`, `third_party/uacpi/` | Battery, charger, lid, power key, sleep, deep idle | Battery on the HP; sleep not confirmed |
| Kernel log & safety | `kernel/klog.c`, `errors.c`, `appguard.c`, `entropy.c` | `dmesg`, error screens, app guard, randomness | Works on the HP |
| Install & updates | `fs/install.c`, `update.c`, `update_net.c`, `upd_sig.c`, `safeboot.c`, `migrate.c`, `uninstall.c` | Install beside Windows, signed online updates, rollback | Works on the HP |
| Graphics | `drivers/vga.c`, `vesa.c`, `xedisp.c`, `xemode.c`, `edid.c`, `backlight.c` | Framebuffer, Intel Xe display, HDMI, brightness | Works on the HP |
| 3D | `kernel/gl.c`, `gl_raster.inc`, `smp.c`, `sdk/lib/gl.c`, `third_party/micropython/port/modhaven3d.c` | OpenGL 1 drawn by all processor cores (`smp_run()`), for apps in C and Python | Works in QEMU |
| Input | `drivers/keyboard.c`, `mouse.c`, `i2c_hid.c`, `usb/hid.c` | Keyboards, mice, the HP's trackpad | Works on the HP |
| Sound | `drivers/hda.c`, `usb/uaudio.c`, `kernel/sound.c`, `kernel/mp3.c` | HD Audio, USB headsets, mixer, MP3/WAV, CDs | Works on the HP |
| Storage | `drivers/nvme.c`, `ahci.c`, `ata.c`, `atapi.c`, `virtio.c`, `usb/msc.c`, `fs/blkdev.c`, `fs/gpt.c` | NVMe, SATA, IDE, VirtIO, USB sticks, GPT | Works on the HP |
| Filesystems | `fs/vfs.c`, `fat12.c`, `fat16.c`, `fat32.c`, `exfat.c`, `iso9660.c`, `ramfs.c` | FAT, exFAT, ISO 9660, `/USB`, `/CD` | Works on the HP |
| Bluetooth | `usb/btusb.c`, `bthost.c`, `bthost_le.inc`, `bta2dp.inc`, `sbc.c` | MT7902 Bluetooth: firmware, scan, pairing with classic and LE mice and keyboards, sound to headphones | Scan works on the HP; pairing not tested on it yet |
| PCI Express | `drivers/pci.c`, `pci_bar.c`, `pci_assign.c` | Finds cards, maps their memory | Works on the HP |
| USB | `usb/xhci_hc.c`, `ehci_hc.c`, `ohci_hc.c`, `uhci_hc.c`, `core.c`, `hub.c`, `hotplug.c` | Controllers, hubs, hot-plug | Works on the HP |
| Network stack | `net/` | Ethernet, ARP, IPv4, ICMP, UDP, TCP, DHCP, DNS, HTTP, WebSocket, TLS (BearSSL), X.509 | Works on the HP |
| Wi-Fi layer | `drivers/wlan.c`, `shell/wifimgr.c` | One interface for every Wi-Fi card, WPA2, saved networks | Works on the HP |
| MediaTek MT7902 | `drivers/mt7902.c`, `firmware/mediatek/` | The HP's Wi-Fi card | Online; drops now and then |
| Realtek RTL8821CU | `drivers/rtw8821cu.c`, `firmware/realtek/` | USB Wi-Fi stick | Found on the stick; Wi-Fi not tested yet |
| Qualcomm QCA9377 | `drivers/qca9377.c`, `firmware/qualcomm/` | The Wi-Fi card of JSplashh's laptop | New in 0.9.21.5; only against a simulated card so far |
| iPhone tethering | `usb/usbmux.c`, `lockdown.c`, `pair.c`, `ethernet.c` | Internet through an iPhone over USB | Fix in 0.9.18.9 waiting for a test |
| Wired Ethernet | `drivers/nic.c`, `e1000.c`, `rtl8169.c`, `rtl8139.c`, `vmxnet3.c`, `virtionet.c`, `pcnet.c`, `usb/cdcnet.c` | Nearly every wired card and USB adapter ([list](ETHERNET.md)); the network follows the cable | Works in QEMU; Realtek gigabit and newer Intel chips not tested on hardware |
