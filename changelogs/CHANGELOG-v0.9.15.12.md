# HavenDOS v0.9.15.12 Beta "Chronos" — bigger disks

Kyan asked for "bigger disk support", meaning all of it: big external
drives for music, and big disks to install on.

> **Not tested on a real machine.** Checked in QEMU with a 3 TB USB disk
> whose partition starts 2.5 TiB in. `test_msc` 130/130, `make test`
> passes. The Wi-Fi driver is unchanged since 0.9.15.11.

## USB disks bigger than 2 TiB

Before this, a USB drive bigger than 2 TiB (about 2.2 TB) only ever
showed its first 2 TiB. USB storage used the 10-byte SCSI commands,
whose block numbers stop at 2^32. A big drive says so by answering
"0xFFFFFFFF" to the size question.

- **Size:** HavenDOS now asks again with the 16-byte command
  (READ CAPACITY (16)), so it sees the drive's real size.
- **Reading and writing:** on such a drive it reads and writes with
  READ (16) and WRITE (16), using 64-bit block numbers.
- **The read-ahead cache:** it now keeps 64-bit positions too.

In QEMU, a 3 TB disk shows as 3145728 MB. A FAT32 volume 2.5 TiB in
reads, and a file written there is there when the image is opened on
Linux afterwards.

NVMe and SATA (AHCI) disks already used 64-bit block numbers, and so do
the partition tables (GPT) and the FAT32 and exFAT readers. The USB
path was the one place that didn't.

## Files on FAT32 get real dates

Files HavenDOS wrote to a FAT32 stick or disk were dated 1 January 1980.
A comment in the code said the clock was "a separate, honest change".
This is that change: new files get their creation and modification time
from the clock, and rewritten files get a new modification time.

## What "bigger disk" does not cover yet

- **Installing on a big disk:** HavenDOS takes 32 GB for itself and
  leaves the rest of the disk free, on purpose (see
  `include/install_add.h`). Using the rest as a data volume needs a
  second partition and a faster formatter. It comes later.
- **Writing exFAT:** most big external drives come formatted as exFAT.
  HavenDOS reads exFAT, which is enough for playing music from one, but
  can't write it yet.
- **4K-sector USB drives:** these stay read-only. Writing a 512-byte
  sector to them needs a read-modify-write of the whole 4096-byte
  block, and a drive pulled out halfway through would lose the other
  seven sectors.
