#pragma once
/* ============================================================
   HavenDOS version — SINGLE SOURCE OF TRUTH
   ============================================================

   Before v0.7.18 the version was typed out by hand in ~50 places and they
   had drifted apart: a v0.7.17 build shipped screens reading v0.7.0, v0.7.4
   and v0.7.11, the ISO's GRUB menu said v0.7.11, isodir/version.txt said
   v0.7.11, and the installer wrote a grub.cfg whose menu entries said
   v0.7.4.

   That was not only cosmetic.  fs/update.c carried

       #define HAVENDOS_VERSION "0.5.9.14"

   and fed it to ver_cmp() against the version read off the update ISO.  So
   "same version already installed" could never fire, and an OLDER ISO
   compared as NEWER and was applied as an upgrade with no warning.

   Everything now derives from the three numbers below.  tools/make_version.py
   regenerates isodir/version.txt and the ISO grub.cfg from this file at build
   time, so a release is a one-line change here.

   HAVENDOS_VER_NUM  — bare, for comparison (update.c, manifests)
   HAVENDOS_VER      — display form with a leading v, what the user sees
   HAVENDOS_FULL     — name and display version together

   No version literal is written anywhere in this comment on purpose: the
   Makefile banner used to scrape HAVENDOS_VER_NUM with an unanchored sed
   and printed EVERY match, so a literal here made the banner report the
   previous release beside the new one.  tools/make_version.py --check now
   fails the build if a version literal reappears outside this file.
*/

#define HAVENDOS_VER_MAJOR  0
#define HAVENDOS_VER_MINOR  9
#define HAVENDOS_VER_PATCH  21
/* A fourth number, for a patch release that fixes the release before it
   without adding a feature.  ver_cmp() in fs/update.c already parses four
   components, so 0.8.5.1 compares as newer than 0.8.5 and `update`
   behaves correctly across it.  Zero means "no patch", and VER_NUM below
   omits it in that case -- "0.8.6.0" would be a different string from
   "0.8.6" to ver_cmp()'s caller even though it parses the same. */
/* v0.8.7.5: these four had drifted out of step with VER_NUM below --
   they still read 0.8.6.7 through the whole of 0.8.7. Nothing in the tree
   reads them, which is why nothing complained, and a stale number nobody
   uses is still a number somebody will one day believe. */
/* ── v0.8.9: BACK TO THREE COMPONENTS, AND A WARNING ─────────────────
   0.8.8.11 was the end of a long fourth-number run. ver_cmp() compares
   component by component, so 0.8.9 is newer than 0.8.8.11 and `update`
   offers it -- verified against the parser in tests/test_vercmp.c
   rather than assumed.

   THE TRAP, which bites one way only and has already bitten once:
   0.8.8.11 vs 0.8.9 compares as a DOWNGRADE. A machine that was
   updated to a 0.8.9-numbered bundle during the 0.8.8.x series could
   never be offered anything in that series again. Nothing shipped as
   0.8.9 then; 0.8.9 is the release that took the number.

   0.8.9.1 adds a fourth component again, which is fine in this
   direction: 0.8.9.1 compares NEWER than 0.8.9, so `update` offers
   it. The rule is only ever broken by going from a longer number to a
   shorter one at the same prefix. */
/* ── v0.9.0: A NEW MINOR, AND THE FOURTH NUMBER RESETS ───────────────
   ver_cmp() compares component by component, so 0.9.0 is newer than
   0.8.9.9 at the second component and nothing after it is looked at.
   Zero here means "no patch" and VER_NUM omits it. */
/* v0.9.2.1 and .2: patches to 0.9.2 -- what its runs on the HP found.
   Each compares newer than the last under ver_cmp(). 0.9.3 is newer than
   0.9.2.2 at the third component, and the fourth goes back to zero. */
/* v0.9.6: a new third number, so the fourth goes back to zero. 0.9.6 is
   newer than 0.9.5.1 at the third component. */
/* v0.9.6.1: the first maintenance update of 0.9.6, under THS-RM-1004
   section 12 -- fixes only, up to .10 per line. */
/* v0.9.6.6: the fixes from Kyan's 0.9.6.5 test on the HP, 17 Nov. */
/* v0.9.7: a new line, so its maintenance number starts again. */
/* v0.9.7.1: the first maintenance update of 0.9.7, from Kyan's photo of
   the sign-in screen over the Start menu, 22 Nov. Tested in QEMU only. */
/* v0.9.7.2: Retro PC's 386 and BOOT OS, exception E-6. QEMU only. */
/* v0.9.7.3: /USB everywhere, faster stick reads, file types, replugging.
   QEMU only. */
/* v0.9.7.4: USB that comes back after more than one replug. QEMU only. */
/* v0.9.7.5: Retro PC as a program of its own, for Windows and Linux. */
/* v0.9.7.6: the first Stable release; a USB device slow after a replug is retried. */
/* v0.9.7.7: a bug sweep -- fuzzing and every QEMU harness; Retro PC 0.1.1's reader fixes.
   v0.9.7.8: FAT32 from 64 MB; Notepad's Ctrl+A/X, wrap and 4000 lines; the
   THS look -- a themed boot menu and Studio, the default theme.
   v0.9.7.9: the installer asks which free space when there is more than
   one, and with none chosen takes the smallest that fits, not the first.
   v0.9.7.10: the finished look -- a smooth font in IBM Plex Mono, an arrow
   pointer, window shadows and rounded corners.
   v0.9.8 (Beta again, Kyan 24 Nov): the desktop -- windows in pixels that
   move and stack, a pixel taskbar and Start menu, an icon for every app.
   v0.9.8.1: the pointer in pixels with acceleration; no trails; an app the
   desktop runs in its own console has the screen.
   v0.9.8.2: the Shell scrolls inside its window; maximise keeps the title
   bar and taskbar; power and notifications are flyouts; icons with their
   names under them, and bigger.
   v0.9.9: every window its own pixels, any size -- resized from its edges
   and corners, snapped to half the screen; an 80x25 app zooms to fill its
   window; the Shell is the Terminal; the boot screen in pixels.
   v0.9.10: pixel building blocks (shell/pxui.c) and the first app drawn
   only in pixels (Images); screenshots (PrtSc -> PNG); a picture
   wallpaper; Best performance; the right-click menu in pixels; pinning
   from the Start menu; Python (MicroPython) as `python` and an app.
   v0.9.11: the updater -- updates up to 32 MB (0.9.11 is the bridge from
   the old 8 MB limit), signed updates (Ed25519), the Updates app.
   v0.9.12: HTTPS that real websites accept (BearSSL: ECDHE, AES-GCM,
   ChaCha20, certificates checked against Mozilla's roots); updates
   straight from the GitHub releases; the HP's touchpad descriptor read. */
/* v0.9.11.1: what the Updates app did on the HP (1 Dec) -- its question
   left pointer copies and grey blocks over the desktop and answered "no"
   to a Yes. A canvas was left on across a wait (px_canvas_*). */
/* v0.9.12.1: the online updater takes the highest version among the
   newest releases, not the first listed (GitHub's list left 0.9.12 out
   for a while after it was published). */
/* v0.9.12.2: the first real online update on the HP failed fetching the
   kernel: github.com's redirect headers (~6 KB) were cut at 4 KB, past
   the Location line. Headers to 16 KB; a stalled download resumes. */
/* v0.9.13: Haven Code, the code editor; the Trash; files on the desktop,
   dragged and pinned; a starter set of icons on a new desktop. */
/* v0.9.13.1: the online update stalled on Kyan's hotspot (1581 of 8431 KB
   after 8 resumes). TCP: a 32 KB window, 16 out-of-order slots, overlapping
   resends trimmed, a quiet line re-ACKed every second; resuming goes on
   while each try brings something. */
/* v0.9.13.2: the Tech Haven Studios mark at startup -- the site's "TH"
   square and name, in Plex Mono, before HavenDOS's own screen, and small at
   its foot. Also the first update meant to arrive online. */
/* v0.9.13.3: "TCP connect failed" fetching the kernel on Kyan's hotspot.
   The SYN is sent again (1, 2, 4, 8 s); a full socket table reaps and
   reuses TIME_WAIT slots; HTTP tries a dead connect or handshake 4 times. */
/* v0.9.14: an xHCI endpoint halted by a transaction error is reset (the
   tethered network refused every frame until a reboot); Update now stays
   on offer after a failed download; a failed download shows the USB
   link's counters. The first update meant to arrive online on the HP. */
/* v0.9.15: Kyan's desktop wishlist of 7 Dec -- an icon taskbar, the
   calendar and quick panel, no top bar, ACPI shutdown, wallpapers,
   brightness, and a timer that halts when idle. QEMU only. */
/* v0.9.15.1: Kyan's photo of the 0.9.15 taskbar (too tall, gaps too wide),
   his own colour icons, wallpapers in Settings, a lighter repaint for text
   windows, and a Discord app. */
/* v0.9.15.2: Discord logs in with a QR code -- scanned with the Discord
   app on Kyan's iPhone (net/ws.c, shell/qr.c, RSA through BearSSL). */
/* v0.9.15.3: Discord's gateway -- messages, edits, deletes, typing and
   online dots as they happen; three TLS connections at once. */
/* v0.9.15.4: Kyan's list from 8 Dec -- the server and channel lists
   scroll, a profile panel with status and Log out, server icons,
   avatars and pictures; clicks no longer lost while an app is busy. */
/* v0.9.15.5: `wifi` -- the HP's MediaTek MT7902, step 1 of 5: found,
   woken, taken from its firmware, chip id read, subsystem reset. */
/* v0.9.15.6: Wi-Fi step 2 -- DMA rings, MediaTek's firmware downloaded
   into the card (`wifi firmware`, `wifi start`), its MAC address read. */
/* v0.9.15.7: Wi-Fi step 3 -- `wifi scan`, a passive scan: the networks
   around, with channel, signal and security. */
/* v0.9.15.8: the scan, second try -- the channels listed, the card's
   own scan report printed, its wake-RX signal acknowledged. */
/* v0.9.15.9: the scan, third try -- the card heard 16 beacons and four
   frames reached HavenDOS: frames forwarded through the firmware are now
   read too, and every frame's kind is printed. */
/* v0.9.15.10: bugs from the screenshot tour -- the self test's stale TLS
   check, the panic screen at any width, the live strip on the pixel desktop. */
/* v0.9.15.11: Wi-Fi step 4a -- `wifi join`: station record, the router's
   channel (ROC), authentication, association, EAPOL message 1. */
/* v0.9.15.12: bigger disks -- USB disks past 2 TiB (READ CAPACITY/READ/
   WRITE 16), and FAT32 files dated from the RTC. */
/* v0.9.15.13: Wi-Fi step 4b -- the WPA2 four-way handshake, keys into
   the card. 4a worked first time on the HP (AID 16, EAPOL 1 read). */
/* v0.9.15.14: no message 3 on the HP -- TX status (was message 2 ACKed?),
   the BSS's own station record on association, a new ANonce honoured. */
/* v0.9.15.15: Wi-Fi step 5 -- WPA2 connected on the HP (0.9.15.14); now
   the data path: Ethernet <-> protected 802.11, a NIC for net/, DHCP. */
/* v0.9.15.16: connected again on the HP, but every frame back was "not
   decrypted" -- the interface's own WTBL entry is 19 (Linux), not 0. */
/* v0.9.15.17: group frames "sec 0 CM key id 1" on the HP -- DHCP asks for
   a unicast answer over Wi-Fi; the GTK also on the router's entry. */
/* v0.9.15.18: the keys were never installed -- STA_REC_KEY_V2's "add" is
   mac80211's SET_KEY, which is 0; HavenDOS sent 1, DISABLE_KEY. */
/* v0.9.15.19: decryption works on the HP (24 back, 0 undecrypted), but no
   DHCP answer -- TXD7 TYPE/SUB_TYPE set as Linux does on PCIe. */
/* v0.9.15.20: online over Wi-Fi on the HP (ping 4/4), but HTTPS failed --
   A-MSDU pieces were dropped. Taken now; wifi status shows the connection. */
/* v0.9.15.21: the browser demo -- `demo` boot flag (no setup, guest) and
   the VMware absolute pointer (v86, QEMU vmmouse). */
/* v0.9.15.22: HTTPS over Wi-Fi still failed (206 frames in, 0 A-MSDU) --
   frames past MAX_RX_LEN arrive in pieces; joined now. */
/* v0.9.15.23: hot-plug walks only the port that changed; iPhone tethering
   starts by itself; `wifi sizes` -- no frame over 575 bytes arrives. */
/* v0.9.15.24: Wi-Fi send returned the length, TCP took it for a failure. */
/* v0.9.16: Wi-Fi for everyone -- saved networks joined by themselves,
   reconnecting, new keys from the router answered, `wifi disconnect`,
   the card's own rates and 802.11n, Settings > Wi-Fi; tethering that
   asks for its address by itself. */
/* v0.9.16.1: the card's "beacons stopped" is checked with the router
   before the connection is dropped (the HP dropped every ~30 s). */
/* v0.9.16.2: `dmesg | grep` works; quieter scans; older pre-releases made full. */
/* v0.9.17: sound -- Intel HD Audio, USB headsets, volume and mute, system
   sounds, MP3 and WAV, the Music app, CDs as /CD. */
/* v0.9.17.1: /USB is a stick's data partition, not its EFI partition. */
/* v0.9.17.2: the 64-bit beta uses all RAM (memory above 4 GB). */
/* v0.9.18: power, speed and Bluetooth -- battery and lid (ACPI, uACPI),
   sleep and wake, safe updates, interrupts (MSI), Bluetooth step 1. */
/* v0.9.18.1: the APIC timer takes over when ACPI stops the PIT (the HP);
   Bluetooth reads the card's answers in step. */
/* v0.9.18.2: a slow embedded controller can no longer eat the CPU (HP at
   80% busy): 20 ms waits, stale bytes flushed, rests after 3 failures,
   battery events rate-limited, ACPI work held to ~5% of the CPU. */
/* v0.9.18.3: nothing read through a failing EC is believed (the HP's
   battery icon came and went); EC queried only on SCI_EVT. */
/* v0.9.18.4: the processor rests in deep C-states (MWAIT) and picks its
   own speed (Speed Shift); `kpoll` shows CPU per task. */
/* v0.9.18.5: `>` and pipes capture everything a command prints; `save`. */
/* v0.9.18.6: trackpad read every 6-16 ms, not every 1 (HP 65% busy);
   Bluetooth: the card's 64 zero bytes mean "nothing yet". */
/* v0.9.18.7: Realtek RTL8821CU USB Wi-Fi adapters (a friend's desktop). */
/* v0.9.18.8: home Wi-Fi (the channel given back after a failed join, other routers of the same name, scan memory), Realtek driver-CD eject and USB list. */
/* v0.9.18.9: three threads in one -- menus and the X button, music without stutters + internet radio, tethering recovery. */
/* v0.9.18.10: the pointer moves without repainting the screen; music keeps decoding during big file copies. */
/* v0.9.18.11: the Realtek combo stick (0bda:c820): Wi-Fi is interface 2, not Bluetooth's 0. */
/* v0.9.18.12: radio no longer freezes (https close without waiting, 20 s connect limit); Bluetooth-on message. */
/* v0.9.19: the desktop, premium -- Settings, Files, Calculator, Text
   Editor and System (with a Task Manager) drawn in pixels, Apple-style
   icons for every app, a new Alt+Tab, a size setting for big screens,
   search everywhere, Light mode, new wallpapers, copy-paste in Discord,
   a quicker Wi-Fi join, the installer centred. */
/* v0.9.19.1: the App Library -- community Python apps from the internet, signed catalogue; several Python programs at once. */
/* v0.9.19.2: 0.9.19 complete -- the games and the small apps in pixels, night light, Windows+L, and the fixes from the QEMU captures. */
/* v0.9.19.3: the rest made over -- Reminders, Minefield, Quiz, Paint, Hex Viewer and the info apps in pixels; a Crash Tester; Power and Notifications part of the desktop; Classic look and Shell only in every boot menu. */
/* v0.9.19.6: File Manager's double-click and freeze, the doubled home folder, H expressions, Text Editor's own page; Shell only asks for a password. */
/* v0.9.19.7: Classic look is the v0.9.4.1 desktop again; a write to address 0 is caught. */
/* v0.9.19.5: the whole OS in the new style -- sign-in, lock, setup, the installer, Python, Package Manager, Manual, User Guide, screensavers, Retro PC and the rest on pixels; Haven Code runs H programs and replaces BOOT IDE. */
/* v0.9.19.4: fixes from the HP -- the kernel panic screen shows over the desktop, the installer copes with another system's boot file, shows the real reason and is not drawn over, uninstall cleans up, the boot menu's automatic choice is Windows again; `bootmenu`. */
/* v0.9.20: the SDK and real downloads -- programs in C, DOOM, Chess, Pinball; no more packages inside the kernel; fewer apps, a new taskbar and icons; 64-bit is Stable. */
/* v0.9.20.1: a missed read of the settings or accounts at boot no longer starts first-time setup; degree signs in Convert, the installer from the desktop stays inside its window, a clearer 64-bit panic screen. */
/* v0.9.20.2: the big one -- updates, downloads, Wi-Fi and Bluetooth in the background; 3D drawn by the processor; Bluetooth mice and keyboards; windows snap like Windows does; glass icons; Writer and Sheets, Castle 3D and GB Player as downloads. */
/* v0.9.20.3: an install on an empty disk starts with UEFI too; clicks no longer get lost; a live session has room for more than 64 files. */
/* v0.9.20.4: ClassiCube, Bluetooth headphones, more Ethernet cards and more of Discord; Betas can stand beside Stable releases. */
/* v0.9.21: Haven Office and apps. Beta first: Kyan, 24 Dec 2026: "make that beta channel ... and make 0.9.21 stable when I say so". */
/* v0.9.21.1: Settings in categories with a reset and Security, games that keep their scores, App Library apps in ring 3. */
/* v0.9.21.2: graphics quality in the 3D games; new functions in Calculator, Notes, Reminders, Calendar and Stopwatch; the number pad; built-in and Python apps in ring 3 for who turns it on. */
/* v0.9.21.3: the Terminal keeps its output on large screens; animations; a quieter start; the pointer in game menus; Music, User Guide and Event Log; Alt+F4; one switch for ring 3. */
/* v0.9.21.4: three display bugs (Terminal behind Settings, its cursor, Retro PC); File Manager with several files at once; Text Editor with word wrap. */
/* v0.9.21.5: Qualcomm Atheros QCA9377 Wi-Fi (drivers/qca9377.c), for JSplashh's laptop. */
/* v0.9.21.6: HavenDefender, against malware (shell/defender.c, shell/hdengine.c). */
/* v0.9.21.7: Retro PC is an app of the App Library (apps/retropc) and not in the kernel any more. */
/* v0.9.21.9: Haven Browser comes with HavenDOS (apps/havenweb, shell/applib.c);
   the installer goes beside Windows on an old-style (MBR) disk; USB 2 (EHCI)
   and OHCI. 0.9.21.8 was only a Beta, of the browser. */
#define HAVENDOS_VER_BUILD  9

/* VER_NUM stays plain dotted numbers because fs/update.c compares it with
   ver_cmp() to decide whether an ISO is newer.  The channel and codename are
   separate macros so they can appear on screen without ever reaching that
   comparison -- a version string with a word in it would make every update
   check unpredictable. */
#define HAVENDOS_VER_NUM    "0.9.21.9"
#define HAVENDOS_VER        "v" HAVENDOS_VER_NUM
#define HAVENDOS_NAME       "HavenDOS"
#define HAVENDOS_CHANNEL    "Stable"
/* "Gaia", v0.9.3: the earth -- the ground an install stands on, and now
   all of it rather than the first 2047 MB. RM-1003 named it for 0.9.1;
   the display series ("Janus", 0.9.0-0.9.2.2) took those numbers first,
   so the road-to-1.0 releases each move up by two. */
/* "Prometheus", v0.9.4: the one who carried fire to make more of it -- an
   installed system that installs itself. */
/* "Hephaestus", v0.9.5: the smith -- the apps, rebuilt.
   "Daedalus", v0.9.6: who built the labyrinth, a place of many passages
   with more than one thing moving in it -- several apps open at once.
   RM-1003 gave the name to an app-port wave that Hephaestus finished;
   the handoff said it would take whatever number it reached. */
/* "Mnemosyne", v0.9.7: memory -- the release that keeps the oldest
   builds alive (Retro PC boots K-DOS Beta 1.1b) and teaches every
   install the numbers it will be known by. */
/* "Hestia", v0.9.8: the hearth -- the home a desktop is. Kyan, 24 Nov:
   back to Beta until HavenDOS 1.0, the road to it re-planned around a
   pixel desktop (claude/havendos-road-to-1.0-pixel-desktop.md). */
/* "Theia", v0.9.9: the titaness of sight, who gave light its shine -- the
   release where every window is its own pixels, of any size. */
/* "Athena", v0.9.10: the goddess of crafts and of reason -- the release
   that gives HavenDOS its own building blocks to draw with, and Python. */
/* "Pegasus", v0.9.12: the winged horse -- the release that reaches out
   to the real internet, and brings updates home by itself. */
/* "Metis", v0.9.13: the titaness of wisdom and of craft -- the release
   that gives HavenDOS a place to write code (Haven Code). */
/* "Hermes", v0.9.14: the messenger -- updates that arrive over the air. */
/* "Chronos", v0.9.15: time itself -- a 1 kHz timer and the TSC as the
   clock, an idle that halts, and a clock that opens a calendar. */
/* "Aeolus", v0.9.16: the keeper of the winds -- the release that puts
   HavenDOS on the air by itself. */
/* "Orpheus", v0.9.17: the musician whose playing moved stones -- the
   release in which HavenDOS makes real sound. */
/* "Hypnos", v0.9.18: the god of sleep -- the release in which a laptop
   running HavenDOS can sleep, and wake up again. */
/* "Aphrodite", v0.9.19: beauty -- the release that makes the desktop
   look the way Kyan wants it: premium, every app in the new style. */
/* "Dionysus", v0.9.20: the god of revels and of the stage -- the release
   that brings the games, and lets anyone put on a show of their own. */
#define HAVENDOS_CODENAME   "Dionysus"
#define HAVENDOS_FULL       HAVENDOS_NAME " " HAVENDOS_VER " " HAVENDOS_CHANNEL \
                            " \"" HAVENDOS_CODENAME "\""

/* ── v0.9.7: THE NUMBERS HAVENDOS 1 WILL CARRY (THS-RM-1004 s.1-11) ────
   Taught to the updater now, so that every installed 0.9.x already
   understands them when 27100.1000 arrives.

   PRODUCT 0 is the 0.9.x line: it keeps HAVENDOS_VER_NUM and the
   display above. From HavenDOS 1, PRODUCT is 1, RELEASE "27H1",
   BUILD 27100, REVISION 1000, and HAVENDOS_VER_NUM is "27100.1000" --
   still plain dotted numbers, so ver_cmp() takes 27100.1000 as newer
   than any 0.9.9.N and the tools need nothing new to compare them.

   CHANNEL_ID: CH00 Experimental, CH10 Development (local only), CH20
   Beta, CH30 Public Beta, CH40 Release Preview, CH50 Stable. The
   HAVENDOS_CHANNEL word above is the fallback; kernel/verinfo.c names
   channels from the number. */
#define HAVENDOS_PRODUCT     0
#define HAVENDOS_RELEASE     ""
#define HAVENDOS_BUILD       0
#define HAVENDOS_REVISION    0
/* v0.9.7.6: Kyan, 23 Nov 2026: "0.9.7 releases are stable now". From
   here the 0.9.7 line is Stable: GitHub's "Latest", no early-access
   warnings, and an installed system with no /boot/channel.inf follows
   Stable -- so every later 0.9.7.N has to be Stable too, or it refuses
   it. A Beta system (0.9.7.5 and before) takes a Stable update. */
/* v0.9.8: Beta again (CH20). A system following Stable takes it after
   `update channel beta`; fs/update.c says so when it refuses. */
/* v0.9.16.1 (14 Dec): Kyan: "from now on everything is stable release".
   Stable (CH50) again from here: GitHub's "Latest", no pre-release flag.
   A Beta system takes a Stable update, so nothing is cut off. */
/* v0.9.21: Beta (CH20) on 24 Dec 2026, beside the Stable 0.9.20.4; Stable
   (CH50) from 25 Dec, when Kyan said so. A system with the Beta takes the
   Stable one of the same number (fs/update.c). */
#define HAVENDOS_CHANNEL_ID  50
#define HAVENDOS_LEVEL       2      /* 1 maintenance, 2 feature update, 3 the half-year release */
#define HAVENDOS_VENDOR     "TechHaven Studios"

/* ── IS THIS A PRE-RELEASE? ──────────────────────────────────────────
   v0.8.8.8. One switch, here, next to the channel it follows, so that
   turning the warnings off is a single edit on the day there is a 1.0
   and not a hunt through four files.

   Everything that says "early access" reads this: the boot splash,
   the notice after it, the setup wizard and `ver`. Set it to 0 and
   every one of them goes quiet; nothing else changes. */
#define HAVENDOS_PRERELEASE 1

/* v0.9.19.3: "Stable" and "BETA SOFTWARE" on one boot screen read as a
   contradiction. Every release is Stable now; it is still before 1.0. */
#define HAVENDOS_EA_LINE1   "BEFORE 1.0 -- STILL BEING BUILT"
#define HAVENDOS_EA_LINE2   "Expect bugs. Do not keep anything here you cannot lose."

/* ── THE 64-BIT BETA (x86-64) ─────────────────────────────────────────
   15 Dec 2026, Kyan: "make an 64 bit test version and publish that as
   beta". The same source, built by Makefile.x64 into a long-mode kernel.
   It is on the Beta channel (CH20) whatever the 32-bit line is on, and
   says it is 64-bit wherever the version is shown. The tools that read
   this file (tools/release_names.py, make_version.py) take the FIRST
   definition of each name, which is the 32-bit line's above; the beta's
   own manifest is written by `make_iso_manifest.py --x64`. */
/* 22 Dec 2026, 0.9.19.8: the 64-bit kernel is Stable too, on the same
   channel as the 32-bit one -- the two are architectures of one release.
   (It was "Beta (64-bit)", CH20, from 0.9.17.1 to 0.9.19.7.) */
#ifdef __x86_64__
#define HAVENDOS_ARCH        "x86_64"
#define HAVENDOS_ARCH_BITS   64
#else
#define HAVENDOS_ARCH        "i386"
#define HAVENDOS_ARCH_BITS   32
#endif
