#pragma once
/* Which disk controller is in this PC that HavenDOS can't read? (0.9.21.8)
 *
 * "No disks found. Connect one, or set the BIOS to AHCI" was all the installer
 * said, on a PC whose disk was there all along behind Intel RST. This looks at
 * the PCI table, so it names what is really there. */
#define STOR_NONE     0     /* no controller of any kind                   */
#define STOR_RAID     1     /* RAID, Intel RST, Intel VMD, AMD RAID        */
#define STOR_EMMC     2     /* eMMC or an SD reader                        */
#define STOR_OTHER    3     /* SAS, SCSI, SATA of a kind of its own        */
#define STOR_QUIET    4     /* one we can read, with no disk that answers  */

/* `name` is what to call it, such as "Intel RST (RAID)". A controller we
   can't read wins over one we can. */
int stor_diag(const char **name);

/* The two sentences for it: what is wrong, and what the person can do. */
const char *stor_diag_what(int kind);
const char *stor_diag_todo(int kind);
