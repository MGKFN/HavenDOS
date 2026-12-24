# Wired network cards

Since 0.9.20.4 HavenDOS finds the network card by itself on nearly every PC
with a socket. Nothing has to be installed or set. This page says which chips
have a driver, what was tested, and how the drivers fit in.

## Which cards

| Family | Chips | Driver |
|---|---|---|
| Intel, PCI | 82540 to 82547 (PRO/1000; what VMware, VirtualBox and QEMU call e1000) | `drivers/e1000.c` |
| Intel, PCI Express | 82571 to 82574, 82583, 82575, 82576, 82580, I210, I211, I350 | `drivers/e1000.c` |
| Intel, on the board | 82562, 82566, 82567, 82577 to 82579, I217, I218, I219 | `drivers/e1000.c` |
| Intel, 2.5 Gb/s | I220, I225, I226 | `drivers/e1000.c` |
| Realtek | RTL8168/8111 (all), RTL8101 to 8106, RTL8125, RTL8169/8110, RTL8411, RTL8139C+ | `drivers/rtl8169.c` |
| Realtek, 100 Mb/s PCI | RTL8139 | `drivers/rtl8139.c` |
| VMware | VMXNET 3 | `drivers/vmxnet3.c` |
| KVM, Proxmox, VirtualBox | VirtIO network, old and modern | `drivers/virtionet.c` |
| VMware "Flexible", VirtualBox PCnet | AMD PCnet | `drivers/pcnet.c` |
| USB adapters, Android phones | CDC-ECM (Realtek RTL8152, 8153, 8156 and others), CDC-NCM, RNDIS; in a USB 3 (xHCI) port | `usb/cdcnet.c` |
| iPhone | Personal Hotspot over USB | `usb/ethernet.c` |

No driver yet: Broadcom, Atheros and Killer, Marvell, Realtek's RTL8126 and
8127 (5 and 10 Gb/s), sockets for fiber, Hyper-V's network, and USB adapters
that only speak their maker's own protocol (older ASIX ones). `dmesg | grep NIC`
says "no driver for the network card" with its two numbers.

## What was tested

In QEMU, on the 32 and the 64-bit kernel, with a 2 MB download each
(`harness/ethernet_09204.py`): 82540EM, 82544, 82545EM, 82574L, 82576,
RTL8139C+, PCnet, VMXNET 3, VirtIO both ways, and a USB adapter (ECM). RNDIS
and the plain RTL8139 were tried once with a kernel changed to prefer them, on
32-bit.

Against a simulated chip, in `make test`: the RTL8168 and RTL8125
(`tests/test_rtl8169.c`), and ECM, NCM and RNDIS adapters
(`tests/test_cdcnet.c`).

**Never run on a real machine so far:** all of it. The ones to look at first
are the Intel ports on the board (I217 to I219), I225 and I226, and every
Realtek chip, because QEMU does not have them.

On a machine with one of those, send the output of:

    save dmesg
    save lspci
    save ifconfig

## Which card is used

With more than one, the best one that has a cable: Intel, RTL8139, other
built-in cards, USB, Wi-Fi. When the card in use loses its cable and another
has one, the network moves there within a second or two and asks for a new
address. A card that works is not left because a better one gets a cable. One
that a person chose (joining a Wi-Fi network does that too) is kept.

## For whoever adds one

A driver is one file with one public function, `xxx_probe()`, declared in
`include/nic.h` and listed in `netdev_scan()` in `net/netdev.c`. It looks at a
PCI device, brings it up when it is its own, and gives back a table of
functions: send, receive, address, link. Everything is polled, there are no
interrupts.

- A send without a link returns -1 soon. It must not wait.
- `link_up` is asked every second or so and should cost little.
- Memory for the card comes from `nic_dma()`: below 4 GB, zeroed, kept.
- Do not reset the PHY. It costs the link for seconds, and DHCP asks at once.
