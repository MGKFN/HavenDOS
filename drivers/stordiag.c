/* drivers/stordiag.c -- see include/stordiag.h. Reads the PCI table only. */
#include "../include/types.h"
#include "../include/pci.h"
#include "../include/stordiag.h"

/* Intel's "Volume Management Device", which hides the NVMe and SATA disks of
   newer PCs behind itself (the list of Linux 6.12, drivers/pci/controller/vmd.c) */
static int is_vmd(uint16_t d)
{
    static const uint16_t id[] = { 0x201d, 0x28c0, 0x467f, 0x4c3d, 0xa77f, 0x7d0b, 0xad0b, 0x9a0b };
    for (unsigned i = 0; i < sizeof id / sizeof id[0]; i++) if (id[i] == d) return 1;
    return 0;
}

int stor_diag(const char **name)
{
    int best = STOR_NONE;
    const char *nm = "";
    for (int i = 0; i < pci_count(); i++) {
        const pci_dev_t *p = pci_get(i);
        int k = STOR_NONE; const char *w = "";
        if (!p) continue;
        if (p->vendor == 0x8086 && is_vmd(p->device)) { k = STOR_RAID; w = "Intel VMD (also called RST)"; }
        else if (p->class == PCI_CLASS_STORAGE && p->subclass == 0x04) {
            k = STOR_RAID;
            w = p->vendor == 0x8086 ? "Intel RST (RAID)" : p->vendor == 0x1022 || p->vendor == 0x1002 ? "AMD RAID" : "RAID";
        }
        else if (p->class == 0x08 && p->subclass == 0x05) { k = STOR_EMMC; w = "eMMC or an SD card reader"; }
        else if (p->class == PCI_CLASS_STORAGE) switch (p->subclass) {
            case 0x01: k = STOR_QUIET; w = "IDE"; break;
            case 0x06: if (p->progif == 0x01) { k = STOR_QUIET; w = "SATA (AHCI)"; } else { k = STOR_OTHER; w = "SATA in a mode of its own"; } break;
            case 0x08: if (p->progif == 0x02) { k = STOR_QUIET; w = "NVMe"; } else { k = STOR_OTHER; w = "NVMe in a mode of its own"; } break;
            case 0x00: k = STOR_OTHER; w = "SCSI"; break;
            case 0x07: k = STOR_OTHER; w = "SAS"; break;
            default:   k = STOR_OTHER; w = "of a kind HavenDOS doesn't know"; break;
        }
        /* the lowest number that isn't "none" says most */
        if (k && (!best || k < best)) { best = k; nm = w; }
    }
    if (name) *name = nm;
    return best;
}

const char *stor_diag_what(int k)
{
    switch (k) {
    case STOR_RAID:  return "HavenDOS can't read disks in this mode, so it doesn't see yours. That doesn't mean the disk is broken.";
    case STOR_EMMC:  return "HavenDOS can't read this kind of storage yet.";
    case STOR_OTHER: return "HavenDOS has no driver for it, so it doesn't see the disks on it.";
    case STOR_QUIET: return "HavenDOS can read this kind, but no disk on it answers.";
    }
    return "HavenDOS found no disk controller at all.";
}
const char *stor_diag_todo(int k)
{
    switch (k) {
    case STOR_RAID:  return "Don't just switch the BIOS to AHCI: Windows may not start any more. Prepare Windows for AHCI first, then switch.";
    case STOR_EMMC:
    case STOR_OTHER: return "You can install on another disk, or use HavenDOS without installing it.";
    }
    return "Check that the disk is connected, and that the BIOS shows it.";
}
