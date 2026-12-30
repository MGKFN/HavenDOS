# HavenDOS v0.9.21.8 "Dionysus" — install beside Windows on older disks too

Released 30 December 2026. **Stable.** Tested in QEMU, not yet on a real PC with
Windows.

## The installer

- **Beside Windows on an old-style (MBR) disk.** Until now HavenDOS could only
  erase such a disk. Now it can use free space on it, and everything that is
  there stays: no partition is moved, resized or formatted. You choose between
  keeping everything and erasing the disk, and keeping is what is selected.
- **Windows keeps starting.** The way it starts now is saved first. After that
  you get a menu with HavenDOS and Windows, and Windows starts by itself after
  8 seconds. If you delete the HavenDOS partition later, Windows still starts,
  and `uninstall` puts everything back as it was.
- **"No disks found" says why.** Many PCs have their disk behind RAID or Intel
  RST, which HavenDOS can't read. The installer now names what your PC has, and
  warns that switching the BIOS to AHCI can stop Windows from starting.
- **On a second disk too.** HavenDOS beside Windows on an old-style disk starts
  from there also when it isn't the PC's first disk.
- **Continue always answers.** Where it was grey and did nothing, it now tells
  you what is wrong and what you can do about it.

## Good to know

- Make the free space in Windows first: Disk Management > Shrink Volume. An
  old-style disk holds four partitions at most, so there must be room for one.
- Before you install, choose **Restart** in Windows and not Shut down. After
  Shut down, Windows may not have saved everything to the disk.
- On such a disk HavenDOS starts the way that Windows does there: in the BIOS's
  Legacy (CSM) mode.
- Before you change partitions later (moving or deleting System Reserved,
  making another one active), run `uninstall` in HavenDOS first. The Windows
  entry in the menu uses the partition table from the day you installed. If
  Windows doesn't start any more after such a change, `uninstall` repairs that.
- The installer leaves the disk alone when BitLocker is on, when it is a
  "dynamic disk", or when something else is in the space it needs.
- Have a backup of what you can't lose. This writes to the start of a disk.
