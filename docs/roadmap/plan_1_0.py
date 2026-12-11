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
        "from": "2026-12-26", "due": "2027-01-09",
        "goal": "Real sound through the speakers and headphones, and a music player for MP3s from USB, CD and disks.",
        "items": [
            ("Intel HD Audio driver", "HDA controller, CORB/RIRB, codec widget walk to the speaker and headphone pins, one output stream (48 kHz, 16-bit stereo)."),
            ("Volume and mute", "Master volume and mute in quick settings and with the laptop's keys; a sound in Settings to test."),
            ("WAV playback and system sounds", "Play .wav; startup, notification and error sounds instead of PC-speaker beeps (with a setting to turn them off)."),
            ("MP3 decoding", "minimp3 (public domain) for MP3 to PCM, streamed so long files don't need all their memory at once."),
            ("Music app", "Library from USB sticks, CDs and disks, play/pause/next, a queue, keeps playing when its window is closed."),
            ("CD support", "Read data CDs (ISO 9660 / Joliet) from USB and SATA drives; audio CD tracks if the drive allows it."),
        ],
    },
    {
        "version": "0.9.18", "name": "Store and games",
        "from": "2027-01-10", "due": "2027-01-23",
        "goal": "A store to download apps from, and real games: DOOM first.",
        "items": [
            ("App Store", "A Store app over HTTPS: catalogue, details, install, update and remove; apps signed like system updates (Ed25519)."),
            ("Package format v2", "bpkg packages with an icon, a Start menu entry, file types they open, and a version, installed per system."),
            ("DOOM", "doomgeneric ported, with the shareware DOOM1.WAD from the Store; keyboard, mouse, sound effects and music; full screen."),
            ("More games", "Polish the built-in games and add Solitaire and 2048 as Store apps; a Games folder in Start."),
            ("Quake (stretch)", "Only if DOOM is done early: a software-rendered Quake port with the shareware pak."),
        ],
    },
    {
        "version": "0.9.19", "name": "Haven Office",
        "from": "2027-01-24", "due": "2027-02-06",
        "goal": "An office suite for daily work: documents, spreadsheets and slides that open, edit, save and print-to-PDF.",
        "items": [
            ("Haven Write", "Documents with headings, bold/italic/underline, lists, alignment, images; save as .hdoc, export .txt, .html and .pdf."),
            ("Haven Sheets", "A grid with formulas (SUM, AVERAGE, MIN, MAX, IF, COUNT, cell ranges), number formats, sort; open and save .csv."),
            ("Haven Slides", "Title and bullet slides with themes, images, and a full-screen presenter."),
            ("Open Office files (read)", "Open the text of .docx and the cells of .xlsx (zip + XML), so files from Windows can be read."),
            ("PDF export", "A small PDF writer shared by the three apps."),
        ],
    },
    {
        "version": "0.9.20", "name": "Daily use",
        "from": "2027-02-07", "due": "2027-02-20",
        "goal": "Everything a laptop needs every day. Feature freeze at the end of this beta.",
        "items": [
            ("Battery and power", "Battery level and charging from ACPI in the tray; low-battery warning; lid close turns the screen off."),
            ("Haven Web (lite browser)", "HTML and CSS basics, images, links, forms, over HTTPS; no JavaScript. Cut first if time runs out."),
            ("Files polish", "Copy/move with progress, search, thumbnails for images, open with the right app."),
            ("Settings complete", "Every setting in one place: display, sound, Wi-Fi, users, updates, about."),
            ("First-run and installer polish", "Installer and setup checked end to end on the HP and in QEMU, both BIOS and UEFI."),
            ("Feature freeze", "From 20 Feb only bug fixes go in until 1.0."),
        ],
    },
    {
        "version": "1.0 RC", "name": "Release candidates",
        "from": "2027-02-21", "due": "2027-03-10",
        "goal": "Bug fixing only. RC1 21 Feb, RC2 1 Mar, RC3 8 Mar; each one tested on the HP.",
        "items": [
            ("RC1 bug sweep", "Every app opened, every command run, crashes and hangs fixed; the full test suite and harness green."),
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
    "from": "2027-01-10", "due": "2027-03-13",
    "goal": "A 64-bit HavenDOS kernel on a separate 'dev' update channel. Experimental for 1.0; it becomes the default after 1.0 when it is as good as 32-bit.",
    "items": [
        ("x86-64 kernel boots", "Long mode, 4-level paging, the same drivers and desktop built from the same source."),
        ("dev update channel", "`update channel dev`: 64-bit test builds for people who want them, clearly marked experimental."),
        ("One ISO, both kernels", "GRUB picks 64-bit or 32-bit by CPU (decided 25 Nov: no separate Legacy edition)."),
    ],
}

# If time runs out, these go first, in this order. 1.0 stays on 13 March.
CUT_ORDER = [
    "Quake (stretch)",
    "Haven Web (lite browser) -> 1.1",
    "Haven Slides -> 1.1",
    "Open Office files (read) -> 1.1",
    "Audio CD tracks -> 1.1",
    "64-bit stays experimental (it already does not block 1.0)",
]
