# HavenDOS v0.9.21.6 "Dionysus" — HavenDefender

Released 29 December 2026. **Stable.** Tested in QEMU with harmless test files,
not yet on a real PC.

## New: HavenDefender

Virus protection, built in and on from the first start. It is in Start, under
System, and in Settings > Security.

- **Live protection.** Files are checked when they are saved, copied,
  downloaded, unpacked or opened. A dangerous one is not written, or goes to
  quarantine, and a message says what it was.
- **USB sticks** are scanned when you plug them in. HavenDefender looks for
  Windows and Linux malware too, so a bad stick doesn't travel on through
  your HavenDOS PC.
- **Ransomware shield.** When a program starts to scramble or delete your files,
  HavenDefender stops it and puts the files back.
- **Scans.** Quick, full, or only one file, folder or stick. They run in the
  background. In File Manager, right-click a file and choose Scan with
  HavenDefender.
- **Quarantine.** What it finds is locked away, not deleted. Put it back if it
  was a mistake, or delete it for good.
- **History** shows everything it did.
- In the Terminal: `defender`, `defender scan full`, `defender quarantine` and
  more. `help defender` lists them.

## What it knows

- **6,234 real malware files** by their fingerprint, from the research that the
  security company ESET publishes.
- **41 rules** for well-known families, such as WannaCry, NotPetya and ILOVEYOU,
  and for tricks like a program that calls itself `photo.jpg.exe`.
- Programs that go after HavenDOS itself, for instance your passwords.
- New definitions can come without a new HavenDOS: Scan > Update definitions.
  They count only with HavenDOS's signature. A daily update is there too, and
  off until you turn it on, because HavenDOS goes online only when you ask.

## What it can't do

- **No scanner finds everything.** New or changed malware that no rule fits gets
  past. The big scanners know hundreds of millions of files, this one thousands.
- Opening a file over 32 MB, or music and video over 4 MB, does not check it.
  A scan does.
- It can't look inside zip files with a password, or other archives such as
  .rar and .7z.
- The ransomware shield watches Python and H programs. Its copies are in memory,
  so there is a limit to how much it can put back.
- Apps from the App Library that are written in C are checked before they run,
  but the shield doesn't watch them. Outside ring 3 such an app could go around
  HavenDefender. Settings > Security has the switch for ring 3.
- It was tested with the EICAR test file and with harmless programs of our own
  that behave badly, never with live malware.

## Also changed

- `write` in the Terminal says so when a file could not be written.
- Circles and rounded boxes stay round when they go past the top or left edge of
  a window. They turned square.
- Windows that are completely off the screen no longer upset the animations.
