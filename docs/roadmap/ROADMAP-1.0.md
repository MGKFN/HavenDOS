# HavenDOS 1.0: the plan

**HavenDOS 1.0 ships on 13 March 2027.** It's the first Stable release of
HavenDOS 1 (27H1 "Brandaris"), and the aim is a full OS you can use
every day on a real laptop.

This file is generated from `docs/roadmap/plan_1_0.py` by
`tools/roadmap_sync.py`. The GitHub milestones and issues come from the
same file.

## At a glance

| Beta | Dates | What |
| --- | --- | --- |
| **0.9.16** Wi-Fi for everyone | 12 Dec 2026 – 24 Dec 2026 | Wi-Fi without typing commands: pick a network, type the password once, and it connects by itself at every boot. |
| **0.9.17** Sound | 26 Dec 2026 – 9 Jan 2027 | Real sound through the speakers and headphones, and a music player for MP3s from USB, CD and disks. |
| **0.9.18** Store and games | 10 Jan 2027 – 23 Jan 2027 | A store to download apps from, and real games: DOOM first. |
| **0.9.19** Haven Office | 24 Jan 2027 – 6 Feb 2027 | An office suite for daily work: documents, spreadsheets and slides that open, edit, save and print-to-PDF. |
| **0.9.20** Daily use | 7 Feb 2027 – 20 Feb 2027 | Everything a laptop needs every day. Feature freeze at the end of this beta. |
| **1.0 RC** Release candidates | 21 Feb 2027 – 10 Mar 2027 | Bug fixing only. RC1 21 Feb, RC2 1 Mar, RC3 8 Mar; each one tested on the HP. |
| **1.0** HavenDOS 1 (27H1 "Brandaris") | 11 Mar 2027 – 13 Mar 2027 | HavenDOS 1.0, Stable, on 13 March 2027. |
| *64-bit dev channel* | 10 Jan 2027 – 13 Mar 2027, alongside | A 64-bit HavenDOS kernel on a separate 'dev' update channel. Experimental for 1.0; it becomes the default after 1.0 when it is as good as 32-bit. |

## How releases come out

- **Small Beta releases whenever there's something to test** (0.9.16.1, 0.9.16.2, …),
  each one tested on the HP. This is how Wi-Fi got working.
- **A milestone Beta every two weeks** (0.9.16, 0.9.17, …). Each one has a
  GitHub milestone with an issue for every item.
- **Feature freeze on 20 February.** After that, only bug fixes go in.
- **Three release candidates:** RC1 on 21 Feb, RC2 on 1 Mar and RC3 on
  8 Mar. Then 1.0 on 13 March.

## 0.9.16: Wi-Fi for everyone

*12 Dec 2026 – 24 Dec 2026.* Wi-Fi without typing commands: pick a network, type the password once, and it connects by itself at every boot.

- **HTTPS over Wi-Fi works on the HP.** 0.9.15.20 handles A-MSDU pieces; confirm wget/HTTPS and the browser demo's online parts on the HP.
- **wifi disconnect.** Leave the network cleanly (deauth, remove keys and station entries), so a second join works without a reboot.
- **Group rekey.** Answer the router's group-key handshake (EAPOL 1/2 with a new GTK) so the connection survives longer than the rekey interval.
- **Faster Wi-Fi rates.** Stop forcing the 6 Mb/s basic rate for data: let the firmware's rate control pick (RA TLV, no FIX_RATE for unicast data).
- **Wi-Fi page in Settings.** Network list with signal and lock icons, password box, Connect / Forget, current address.
- **Quick settings Wi-Fi toggle.** On/off and the network name in the quick settings flyout; the tray icon shows signal.
- **Saved networks and auto-join.** Remember networks (password stored only on the install, not in logs), join the strongest saved one at boot.

## 0.9.17: Sound

*26 Dec 2026 – 9 Jan 2027.* Real sound through the speakers and headphones, and a music player for MP3s from USB, CD and disks.

- **Intel HD Audio driver.** HDA controller, CORB/RIRB, codec widget walk to the speaker and headphone pins, one output stream (48 kHz, 16-bit stereo).
- **Volume and mute.** Master volume and mute in quick settings and with the laptop's keys; a sound in Settings to test.
- **WAV playback and system sounds.** Play .wav; startup, notification and error sounds instead of PC-speaker beeps (with a setting to turn them off).
- **MP3 decoding.** minimp3 (public domain) for MP3 to PCM, streamed so long files don't need all their memory at once.
- **Music app.** Library from USB sticks, CDs and disks, play/pause/next, a queue, keeps playing when its window is closed.
- **CD support.** Read data CDs (ISO 9660 / Joliet) from USB and SATA drives; audio CD tracks if the drive allows it.

## 0.9.18: Store and games

*10 Jan 2027 – 23 Jan 2027.* A store to download apps from, and real games: DOOM first.

- **App Store.** A Store app over HTTPS: catalogue, details, install, update and remove; apps signed like system updates (Ed25519).
- **Package format v2.** bpkg packages with an icon, a Start menu entry, file types they open, and a version, installed per system.
- **DOOM.** doomgeneric ported, with the shareware DOOM1.WAD from the Store; keyboard, mouse, sound effects and music; full screen.
- **More games.** Polish the built-in games and add Solitaire and 2048 as Store apps; a Games folder in Start.
- **Quake (stretch).** Only if DOOM is done early: a software-rendered Quake port with the shareware pak.

## 0.9.19: Haven Office

*24 Jan 2027 – 6 Feb 2027.* An office suite for daily work: documents, spreadsheets and slides that open, edit, save and print-to-PDF.

- **Haven Write.** Documents with headings, bold/italic/underline, lists, alignment, images; save as .hdoc, export .txt, .html and .pdf.
- **Haven Sheets.** A grid with formulas (SUM, AVERAGE, MIN, MAX, IF, COUNT, cell ranges), number formats, sort; open and save .csv.
- **Haven Slides.** Title and bullet slides with themes, images, and a full-screen presenter.
- **Open Office files (read).** Open the text of .docx and the cells of .xlsx (zip + XML), so files from Windows can be read.
- **PDF export.** A small PDF writer shared by the three apps.

## 0.9.20: Daily use

*7 Feb 2027 – 20 Feb 2027.* Everything a laptop needs every day. Feature freeze at the end of this beta.

- **Battery and power.** Battery level and charging from ACPI in the tray; low-battery warning; lid close turns the screen off.
- **Haven Web (lite browser).** HTML and CSS basics, images, links, forms, over HTTPS; no JavaScript. Cut first if time runs out.
- **Files polish.** Copy/move with progress, search, thumbnails for images, open with the right app.
- **Settings complete.** Every setting in one place: display, sound, Wi-Fi, users, updates, about.
- **First-run and installer polish.** Installer and setup checked end to end on the HP and in QEMU, both BIOS and UEFI.
- **Feature freeze.** From 20 Feb only bug fixes go in until 1.0.

## 1.0 RC: Release candidates

*21 Feb 2027 – 10 Mar 2027.* Bug fixing only. RC1 21 Feb, RC2 1 Mar, RC3 8 Mar; each one tested on the HP.

- **RC1 bug sweep.** Every app opened, every command run, crashes and hangs fixed; the full test suite and harness green.
- **RC2 on the HP for a week.** Kyan uses HavenDOS as the daily system for a week and reports what breaks.
- **RC3 final checks.** Updating from 0.9.15 and from RC2, a clean install, the browser demo rebuilt.
- **Docs, manual and website.** User manual, release notes, website page and screenshots, the 1.0 video.

## 1.0: HavenDOS 1 (27H1 "Brandaris")

*11 Mar 2027 – 13 Mar 2027.* HavenDOS 1.0, Stable, on 13 March 2027.

- **Release HavenDOS 1.0.** Stable release on GitHub and the website; the browser demo updated; the Beta channel moves to 1.1 work.

## 64-bit dev channel: Experimental 64-bit

*10 Jan 2027 – 13 Mar 2027.* A 64-bit HavenDOS kernel on a separate 'dev' update channel. Experimental for 1.0; it becomes the default after 1.0 when it is as good as 32-bit.

- **x86-64 kernel boots.** Long mode, 4-level paging, the same drivers and desktop built from the same source.
- **dev update channel.** `update channel dev`: 64-bit test builds for people who want them, clearly marked experimental.
- **One ISO, both kernels.** GRUB picks 64-bit or 32-bit by CPU (decided 25 Nov: no separate Legacy edition).

## If time runs out

The date stays the same and the scope shrinks. Items are cut in this order:

1. Quake (stretch)
2. Haven Web (lite browser) -> 1.1
3. Haven Slides -> 1.1
4. Open Office files (read) -> 1.1
5. Audio CD tracks -> 1.1
6. 64-bit stays experimental (it already does not block 1.0)

## After 1.0

- **1.1:** whatever was cut, 64-bit by default once it's ready,
  and more Store apps.
- **27H2 "Lange Jaap":** a full browser and email.
