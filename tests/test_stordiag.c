/* tests/test_stordiag.c -- which disk controller the installer names when it
   finds no disk (drivers/stordiag.c), from made-up PCI tables. */
#include <stdio.h>
#include <string.h>
#include "../include/types.h"
#include "../include/pci.h"
static pci_dev_t dev[8]; static int ndev;
int pci_count(void){ return ndev; }
const pci_dev_t *pci_get(int i){ return i >= 0 && i < ndev ? &dev[i] : 0; }
#include "../drivers/stordiag.c"

static int total, fails;
static void put(int ven, int id, int c, int s, int p){
    memset(&dev[ndev], 0, sizeof dev[0]);
    dev[ndev].vendor = (uint16_t)ven; dev[ndev].device = (uint16_t)id;
    dev[ndev].class = (uint8_t)c; dev[ndev].subclass = (uint8_t)s; dev[ndev].progif = (uint8_t)p; ndev++;
}
static void is(const char *what, int kind, const char *name){
    const char *n = 0; int k = stor_diag(&n);
    total += 2;
    if(k != kind){ fails++; printf("    FAIL %-50s got %d\n", what, k); }
    if(!n || strcmp(n, name)){ fails++; printf("    FAIL %-50s got '%s'\n", what, n ? n : "(null)"); }
    ndev = 0;
    put(0x8086, 0x1234, 6, 0, 0); put(0x10EC, 0x8168, 2, 0, 0);   /* a bridge and a network card */
}
int main(void)
{
    ndev = 0;                                   is("an empty table", STOR_NONE, "");
                                                is("no storage at all", STOR_NONE, "");
    put(0x8086, 0x2822, 1, 4, 0);               is("a desktop with its BIOS on RAID", STOR_RAID, "Intel RST (RAID)");
    put(0x8086, 0xa77f, 1, 4, 0);               is("Intel VMD of a 13th generation PC", STOR_RAID, "Intel VMD (also called RST)");
    put(0x1022, 0x7905, 1, 4, 0);               is("AMD", STOR_RAID, "AMD RAID");
    put(0x8086, 0xa102, 1, 6, 1);               is("AHCI with nothing on it", STOR_QUIET, "SATA (AHCI)");
    put(0x8086, 0xa102, 1, 6, 1); put(0x8086, 0x2822, 1, 4, 0); is("RAID beside AHCI: RAID says more", STOR_RAID, "Intel RST (RAID)");
    put(0x8086, 0x5acc, 8, 5, 1);               is("a small laptop with eMMC", STOR_EMMC, "eMMC or an SD card reader");
    put(0x1000, 0x0097, 1, 7, 0);               is("a server's SAS card", STOR_OTHER, "SAS");
    for(int k = 0; k <= 4; k++){ total++; if(strlen(stor_diag_what(k)) < 20 || strlen(stor_diag_todo(k)) < 20){ fails++; printf("    FAIL no words for %d\n", k); } }
    total++; if(!strstr(stor_diag_todo(STOR_RAID), "Windows may not start")){ fails++; printf("    FAIL RAID doesn't warn about Windows\n"); }
    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}
