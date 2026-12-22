"""The road to HavenDOS 1.0 (13 March 2027) as data.

docs/roadmap/ROADMAP-1.0.md and the GitHub milestones and issues are both made
from this file (tools/roadmap_sync.py), so they can't drift apart. Edit here.
"""

MILESTONES = [
    {
        "version": "0.9.16", "name": "Wi-Fi for everyone",
        "from": "2026-12-12", "due": "2026-12-24",
        "goal": "Wi-Fi without typing commands: pick a network, type the password once, and it connects by itself at every boot.",
        "items": [
            ("HTTPS over Wi-Fi works on the HP", "0.9.15.20 handles A-MSDU pieces; confirm wget/HTTPS and the browser demo's online parts on the HP."),
            ("wifi disconnect", "Leave the network cleanly (deauth, remove keys and station entries), so a second join works without a reboot."),
            ("Group rekey", "Answer the router's group-key handshake (EAPOL 1/2 with a new GTK) so the connection survives longer than the rekey interval."),
            ("Faster Wi-Fi rates", "Stop forcing the 6 Mb/s basic rate for data: let the firmware's rate control pick (RA TLV, no FIX_RATE for unicast data)."),
            ("Wi-Fi page in Settings", "Network list with signal and lock icons, password box, Connect / Forget, current address."),
            ("Quick settings Wi-Fi toggle", "On/off and the network name in the quick settings flyout; the tray icon shows signal."),
            ("Saved networks and auto-join", "Remember networks (password stored only on the install, not in logs), join the strongest saved one at boot."),
        ],
    },
    {
        "version": "0.9.17", "name": "Sound",
        "from": "2026-12-26", "due": "2027-01-04",
        "goal": "Real sound through the speakers, headphones and USB headsets, and a music player for MP3s from USB, CD and disks.",
        "items": [
            ("Intel HD Audio driver", "HDA controller, CORB/RIRB, codec widget walk to the speaker and headphone pins, one output stream (48 kHz, 16-bit stereo)."),
            ("Volume and mute", "Master volume and mute in quick settings and with the laptop's keys; a sound in Settings to test."),
            ("WAV playback and system sounds", "Play .wav; startup, notification and error sounds instead of PC-speaker beeps (with a setting to turn them off)."),
            ("MP3 decoding", "minimp3 (public domain) for MP3 to PCM, streamed so long files don't need all their memory at once."),
            ("Music app", "Library from USB sticks, CDs and disks, play/pause/next, a queue, keeps playing when its window is closed."),
            ("CD support", "Read data CDs (ISO 9660 / Joliet) from USB and SATA drives; audio CD tracks if the drive allows it."),
            ("USB headsets and sound cards", "USB Audio Class 1 output (and microphone input where cheap); pick the output device in quick settings."),
        ],
    },
    {
        "version": "0.9.18", "name": "Power, speed and Bluetooth",
        "from": "2027-01-05", "due": "2027-01-13",
        "goal": "A laptop that sleeps, lasts, reacts on interrupts, never gets stuck on a bad update, and talks Bluetooth.",
        "items": [
            ("Battery and power", "Battery level and charging from ACPI in the tray; low-battery warning; lid close turns the screen off."),
            ("Sleep and wake", "Lid closed or Start > Sleep puts the laptop to sleep (S3 or s2idle, whichever the HP offers); opening it wakes to the lock screen with Wi-Fi rejoining."),
            ("Interrupts for USB and network", "xHCI and the network cards signal by interrupt (MSI) instead of being polled; the CPU halts when idle."),
            ("Safe updates", "Keep the previous kernel; if a new one doesn't reach the desktop twice, the next boot goes back to the old one and says so."),
            ("Bluetooth", "The MediaTek card's Bluetooth over USB: scan, pair and connect; mice, keyboards and headphones (A2DP with SBC) together (Kyan, 14 Dec)."),
        ],
    },
    {
        "version": "0.9.19", "name": "The desktop",
        "from": "2027-01-14", "due": "2027-01-22",
        "goal": "A desktop that feels finished: dark mode, notifications, search, more desktops, a second screen, night light and a Task Manager.",
        "items": [
            ("Dark and light mode", "A system-wide dark and light theme with an accent colour, used by the desktop and every pxui app."),
            ("Notification centre", "Notifications kept in a list from the tray, cleared one by one or all; Do Not Disturb."),
            ("Search everywhere", "Start search finds files and Settings pages as well as apps."),
            ("Multiple desktops and Alt+Tab", "Virtual desktops with a switcher; Alt+Tab shows window previews."),
            ("Lock screen", "A lock screen with a big clock, the wallpaper and notifications; type or click to sign in."),
            ("Extended desktop", "An external monitor as a second screen (not only mirrored); drag windows across."),
            ("Translatable text", "A string table and a language setting; from 0.9.19 every new or rebuilt screen takes its text from it, so 0.9.22 only fills in the translations (Kyan, 14 Dec)."),
            ("Accessibility", "Screen zoom and bigger text, next to High Contrast."),
            ("Night light", "A warmer screen in the evening: on a schedule or by hand, from quick settings."),
            ("Task Manager", "Running apps with their memory and CPU, End task for a stuck app, and the live usage graphs."),
        ],
    },
    {
        "version": "0.9.20", "name": "SDK, Store, games and a cleaner desktop",
        "from": "2027-01-23", "due": "2027-02-01",
        "goal": "Apps that aren't built in: an SDK to make them on a PC, a Store to get them, and real games, DOOM first. And a shorter Start menu, a new taskbar and new icons.",
        "items": [
            ("SDK", "An app loader for separate app files, and a toolchain to build HavenDOS apps on a PC (Windows, Linux, macOS) with headers, a template and docs (Kyan, 14 Dec: apps made on a PC first)."),
            ("Package format v2", "bpkg packages with an icon, a Start menu entry, file types they open, and a version, installed per system."),
            ("App Store", "A Store app over HTTPS: catalogue, details, install, update and remove; apps signed like system updates (Ed25519)."),
            ("DOOM", "doomgeneric ported, with the shareware DOOM1.WAD from the Store; keyboard, mouse, sound effects and music; full screen."),
            ("More games", "Polish the built-in games and add Solitaire and 2048 as Store apps; a Games folder in Start."),
            ("Chess, Snake and Pinball", "Three more games in the Store, built with the SDK."),
            ("Fewer apps in Start", "Updates and Themes move into Settings; Converter into Calculator with many kinds of units; Neofetch into System; Network Info goes. Notifications, Power and the screensavers are no longer apps (Kyan, 22 Dec)."),
            ("Disks", "Disk Info becomes a disk utility: every disk and partition with its use, name and health, in one window (Kyan, 22 Dec)."),
            ("Event viewer", "Boot Log and Login Audit Log in one app with a filter and search (Kyan, 22 Dec)."),
            ("Devices", "PCI and USB devices in one app, with the driver each one uses (Kyan, 22 Dec)."),
            ("Hex view in Haven Code", "Hex Viewer goes; Haven Code shows any file as hex (Kyan, 22 Dec, asked if it could be combined)."),
            ("Screensavers full screen", "Chosen in Settings with a preview, always over the whole screen (Kyan, 22 Dec)."),
            ("Taskbar", "A search box beside Start; the clock opens notifications; Bluetooth, Wi-Fi and sound icons with their own panels instead of quick settings; a better battery icon (Kyan, 22 Dec)."),
            ("Glass icons", "Every app icon redrawn with depth and light, our own drawings; File Manager between a folder and a face (Kyan, 22 Dec)."),
            ("Packages that really install", "Package Manager and the package step in setup go; games, extras and firmware come from the App Library and are not built in (Kyan, 22 Dec)."),
            ("64-bit becomes Stable", "The 64-bit system on the Stable channel, one ISO with both kernels (Kyan, 22 Dec)."),
            ("Quake (stretch)", "Only if DOOM is done early: a software-rendered Quake port with the shareware pak."),
        ],
    },
    {
        "version": "0.9.21", "name": "Haven Office and apps",
        "from": "2027-02-02", "due": "2027-02-14",
        "goal": "An office suite for daily work, a video player, and the small apps a laptop is expected to have.",
        "items": [
            ("Haven Write", "Documents with headings, bold/italic/underline, lists, alignment, images; save as .hdoc, export .txt, .html and .pdf."),
            ("Haven Sheets", "A grid with formulas (SUM, AVERAGE, MIN, MAX, IF, COUNT, cell ranges), number formats, sort; open and save .csv."),
            ("Haven Slides", "Title and bullet slides with themes, images, and a full-screen presenter."),
            ("Open Office files (read)", "Open the text of .docx and the cells of .xlsx (zip + XML), so files from Windows can be read."),
            ("PDF export", "A small PDF writer shared by the three apps."),
            ("Clock app", "Alarms (they ring with sound), a timer and a stopwatch."),
            ("Weather app", "Current weather and a few days ahead for a chosen place, over HTTPS."),
            ("Camera app", "The HP's webcam (USB Video Class): live view and photos saved to Pictures."),
            ("Zip in Files", "Open, extract and make .zip archives from Files."),
            ("Photo edits", "Crop, rotate and resize in Images, saved as a copy."),
            ("Terminal tabs", "Several shells in one Terminal window."),
            ("Video player", "MP4 (H.264 Baseline, e.g. the BSD-licensed h264bsd decoder, with AAC sound), MPEG-1 and animated GIF; full screen and windowed (Kyan, 14 Dec: MP4 too; moved here from 0.9.17 so sound is done first). Software decoding, so 720p is the aim on the HP."),
        ],
    },
    {
        "version": "0.9.22", "name": "Online and everywhere",
        "from": "2027-02-15", "due": "2027-02-27",
        "goal": "Mail and the web, five languages and keyboards, and every daily corner polished. Feature freeze at the end of this beta.",
        "items": [
            ("Languages", "Fill in the Dutch, German, French and Spanish translations across the desktop, Settings, installer and apps (decided 25 Nov); the strings are already translatable from 0.9.19 on."),
            ("Keyboard layouts", "US, US-International, German, French and Spanish, switched in Settings and from the taskbar."),
            ("C on HavenDOS", "TinyCC, an assembler and make running on HavenDOS itself, so apps can be built without a PC (moved here from 0.9.20)."),
            ("Haven Mail", "Read and send mail over IMAP and SMTP with TLS, moved up from 27H2. Sign-in with an app password (Gmail, Outlook and any IMAP provider; Kyan, 14 Dec). QR/OAuth sign-in after 1.0."),
            ("Haven Web (lite browser)", "HTML and CSS basics, images, links, forms, over HTTPS; no JavaScript."),
            ("Files polish", "Copy/move with progress, search, thumbnails for images, open with the right app."),
            ("Settings complete", "Every setting in one place: display, sound, Wi-Fi, Bluetooth, power, language, users, updates, about."),
            ("First-run and installer polish", "Installer and setup checked end to end on the HP and in QEMU, both BIOS and UEFI, in all five languages."),
            ("Feature freeze", "From 27 Feb only bug fixes go in until 1.0."),
        ],
    },
    {
        "version": "1.0 RC", "name": "Release candidates",
        "from": "2027-02-28", "due": "2027-03-10",
        "goal": "Bug fixing only. RC1 28 Feb, RC2 2 Mar, RC3 9 Mar; each one tested on the HP.",
        "items": [
            ("RC1 bug sweep", "Every app opened, every command run, crashes and hangs fixed; the full test suite and harness green."),
            ("Ship checks", "Every app opened on the HP, a second tester on the friend's laptop, and SECURITY.md written."),
            ("RC2 on the HP for a week", "Kyan uses HavenDOS as the daily system for a week and reports what breaks."),
            ("RC3 final checks", "Updating from 0.9.15 and from RC2, a clean install, the browser demo rebuilt."),
            ("Docs, manual and website", "User manual, release notes, website page and screenshots, the 1.0 video."),
        ],
    },
    {
        "version": "1.0", "name": "HavenDOS 1 (27H1 \"Brandaris\")",
        "from": "2027-03-11", "due": "2027-03-13",
        "goal": "HavenDOS 1.0, Stable, on 13 March 2027.",
        "items": [
            ("Release HavenDOS 1.0", "Stable release on GitHub and the website; the browser demo updated; the Beta channel moves to 1.1 work."),
        ],
    },
]

# Runs beside the milestones, does not block 1.0.
DEV64 = {
    "version": "64-bit dev channel", "name": "Experimental 64-bit",
    "from": "2027-01-05", "due": "2027-03-13",
    "goal": "A 64-bit HavenDOS kernel on a separate 'dev' update channel. Experimental for 1.0; it becomes the default after 1.0 when it is as good as 32-bit.",
    "items": [
        ("x86-64 kernel boots", "Long mode, 4-level paging, the same drivers and desktop built from the same source."),
        ("dev update channel", "`update channel dev`: 64-bit test builds for people who want them, clearly marked experimental."),
        ("One ISO, both kernels", "GRUB picks 64-bit or 32-bit by CPU (decided 25 Nov: no separate Legacy edition)."),
    ],
}

# Kyan, 14 Dec: everything is planned for 1.0 and 13 March stays. Only if an
# item is still not done at the freeze does it move, in this order.
CUT_ORDER = [
    "Quake (stretch)",
    "Chess, Snake and Pinball -> Store after 1.0",
    "Haven Web (lite browser) -> 1.1",
    "Haven Slides -> 1.1",
    "Open Office files (read) -> 1.1",
    "Audio CD tracks -> 1.1",
    "64-bit stays experimental (it already does not block 1.0)",
]
