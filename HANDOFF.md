# HavenDOS — handoff, 1 January 2027

Current release: **v0.9.21.9** (Stable, GitHub's Latest) (codename "Dionysus"),
on main of MGKFN/HavenDOS, published by the Release workflow; the 64-bit
update x64-0.9.21.9 (Stable too) by beta-x64.yml. Paste this file into a new
chat, with the bundle zip, to pick up where this left off.

0.9.21 was the first Beta (v0.9.21+beta, 24 Dec); Kyan made it Stable on
25 Dec. The plan to 1.0 uses 0.9.22 for "Online and everywhere", so what came
after 0.9.21 is 0.9.21.1, 0.9.21.2, 0.9.21.3, 0.9.21.4,
0.9.21.5, 0.9.21.6, 0.9.21.7 and 0.9.21.9. There is no Stable 0.9.21.8: it was a
Beta of the browser. What PR 80 and 84 called 0.9.21.8 came out in 0.9.21.9.

## v0.9.21.9: Haven Browser comes with HavenDOS (1 Jan 2027)

Haven Browser (apps/havenweb) is sathvik-coder's, PR 82 and 83. Kyan asked for
it as a default app. Two Betas had it first: v0.9.21.7+beta (30 Dec) and
v0.9.21.8+beta (31 Dec), from release/0.9.21.8-browser-beta.

- **It stays an app.** `make` builds its package and puts it in both kernels
  (1.2 MB each); `bundled_browser()` in shell/applib.c unpacks it into APPS/ when the
  desktop starts. An older copy is replaced and keeps its DATA; a newer one
  from the App Library is left alone.
- **APPS/BUNDLED** is the note that it was put there, so a browser somebody
  removed stays away. In the Betas it came back at every start. The two Resets
  that remove apps remove the note too (shell/sysreset.c).
- **A change in apps/havenweb needs a higher version in its app.json**, or
  nobody who has it gets it: neither the App Library nor a new HavenDOS replaces
  the same number. The Betas changed it and both said 0.1.0; this is 0.1.2.
- **min_havendos is 0.9.21.8**: it asks for call table 5 and pages up to 2 MB.
  0.1.0 said 0.9.21, so the App Library offered it to 0.9.21.7, where it only
  says "This app needs a newer HavenDOS".
- The browser does not run in ring 0, whatever Settings > Security says.
- **A page loads in a job** (BG_WEB, a_http_once() in shell/nativeapp.c). It was
  loaded in the app's own task, and a slow server held the desktop for up to
  30 s. That may be the freeze a tester of the Beta had in QEMU; nobody has
  confirmed it. The job has its own copy of everything, so an app that is ended
  meanwhile is no problem. a_http(), which other apps use, still waits in front.
- **No thread-local variables in apps.** stb_image had one, and every page with
  a picture ended the browser at address 0. sdk/hvbuild.py refuses them now
  (PT_TLS); the host tests can't see it, because Linux has them.
- **What is drawn is ASCII** (src/text.c folds the rest: quotes, dashes,
  accents). The page itself stays UTF-8.
- **Search** uses html.duckduckgo.com, which needs no JavaScript, and
  hb_url_unwrap() opens the page behind its counting links.
- **Test:** `python3 harness/browser_09219.py <kernel.elf> <installed.img>`; with
  `--only=https` a kernel that trusts the test authority (https_0912.py).
  Real websites were not reached from the machine that tested this.
- Limits of the browser itself: docs/haven-browser/compatibility.md.

## v0.9.21.9: beside Windows on an MBR disk (30 Dec 2026)

Code_viberzz, a friend of Kyan's, tried to install on their own PC: an old-style
(MBR) disk with Windows and 32 GB made free, and a BIOS on RAID. The installer
found no disk and Continue did nothing; with AHCI it would have offered only to
erase the disk.

- **fs/mbr_add.c** (include/mbr_add.h says what is written and why there): GRUB
  in sectors 1024 on, the old sector 0 in 2046, a note of ours in 2047, and
  sector 0 last, in one write. The Windows disk signature, the other three
  entries and the active flag stay. Refused: four partitions, BitLocker,
  dynamic disks, tables we don't understand, a boot area that is in use.
- **The menu** chainloads sector 2046, the very start code that ran before.
  GRUB's core has a small menu of its own inside (boot/beside/grub.cfg) that
  does the same when the HavenDOS partition is gone.
- **fs/install.c, beside_mbr()** is reached through havendos_install_additive()
  when a disk has no GPT; `rep->mbr` says so. The partition has type 0x1C, so
  Windows doesn't mount it. The kernel gets `vol=XXXX-XXXX` and mounts only the
  volume with that serial number (fs/fat32.c).
- **uninstall** does it backwards (mbra_undo), and a second run finishes one
  that stopped halfway.
- **The copy in 2046 keeps the partition table of the install.** Windows' start
  code reads the active partition from its own copy, so after System Reserved
  is moved or another partition is made active, the menu's Windows entry looks
  in the old place. `uninstall` first (it keeps today's table). Never refresh
  2046 while our entry is in the table.
- **drivers/stordiag.c** names the controller when there is no disk, from the
  PCI table. Intel RST in RAID mode speaks AHCI underneath, so support is
  possible, but a disk in a real RAID set or with Optane must then be refused.
  Not done.
- **Tests:** tests/test_mbradd.c (every write fails once, in three ways),
  test_installadd.c (the whole install, Windows' sectors compared),
  test_stordiag.c, harness/beside_mbr_09218.py (QEMU, with small programs that
  play the part of Windows). NOT tried with a real Windows or on a real PC.
- **On another disk than the first one** the volume is found by `vol=`
  (fat32_init), and blk_boot_dev() answers with that disk from then on. Known
  limit, older than this: the whole-disk and GPT installs write no `vol=`, so on
  a second disk those may still not be found.

## v0.9.21.9: USB 2 controllers (30 Dec 2026)

Code_viberzz, a friend of Kyan's, started 0.9.21.3 on a PC with an EHCI: the
keyboard worked, a wired mouse did not. The keyboard was the BIOS pretending to
be a PS/2 one. Kyan: "His pc has echi but how his keyboard works then".

- **usb/ehci_hc.c** drives the EHCI: control, bulk, interrupt, split
  transactions for slow devices behind a high speed hub (every Intel board of
  2009 to 2013 has one inside the chipset), and the handover of a slow device to
  a companion controller. **usb/ohci_hc.c** drives the OHCI companions of AMD,
  NVIDIA and SiS boards. `usb_first_contact()` in usb/core.c is what they share.
- **Order matters:** `usb_init()` registers EHCI, OHCI, UHCI, xHCI. The EHCI
  decides for every shared port. `USB_EMOVED` from attach() means "it is on the
  companion now", and is not an error.
- **The BIOS keyboard ends when these drivers start**, so usb/hid.c has to have
  it. `nousbkbd` (the "firmware keyboard" entries in GRUB) and the new `noehci`
  leave EHCI and OHCI untouched. Port 0x64 then reads 0xFF: drivers/keyboard.c
  stops there, or the pointer would jump.
- **UHCI never polled without waiting.** `uhci_bulk()` waits 2 s for a mouse
  that lies still, and `usb_intr_poll()` fell back to it: with a mouse on a UHCI
  the whole system crawled. `uhci_poll()` has queue heads of its own.
- **Hot-plug behind hubs** (usb_hub_changed / usb_hub_rescan), not for hubs on
  an xHCI: untried there.
- usb/hid.c only lets devices on the xHCI wait for the xHCI's interrupt.
- **Tests:** tests/test_ehci.c has the Intel hub, which QEMU can't imitate (its
  hub is full speed). harness/ehci_09219.py starts 10 PCs without PS/2.
  `ELF=<old kernel>` shows the bug.
- **Not run on a real PC.** docs/USB2-HARDWARE-TEST.md is the list for it.
- Not in it: isochronous transfers (webcam, USB sound) on EHCI and OHCI.

## v0.9.21.7: Retro PC is an app (30 Dec 2026)

Kyan sent a photo of BOOT OS's mode 13h entry ("a graphics mode Retro PC cannot
show yet"), asked for more systems in Retro PC, and wanted it as a package,
version 1.1.0.

- **apps/retropc** is a native App Library app. Its emulators, font and disk
  images come from github.com/MGKFN/RetroPC with `tools/sync_emu.py <checkout>`
  (src/from.txt has the version and SHA-256s; `make` checks them). Only
  src/main.c, app.json and the pictures are HavenDOS's. Emulator bugs are
  repaired in RetroPC, never here.
- **Gone from the kernel:** shell/retro.c, emu/, archive/retro/,
  include/retro_images.h, test_emu86, test_emu386 (RetroPC has them all), and
  retro386.py and retro_boot.py. Everything below about shell/retro.c is history.
- **Left in the kernel** (shell/applib.c): `applib_retro()` for the `retro`
  command and for .img and .iso files when no app opens them, and
  `retro_carry()`, which copies KDOS11B.HDD and the person's floppies from RETRO
  to APPS/retropc/DATA once. DATA/carried says it was done.
- **The other systems** are free software by others: apps/retropc/credits.txt
  names every part, its licence and the exact commit. Their source is a download
  of every RetroPC release (GPL). FreeDOS's floppy is made by RetroPC's
  tools/make_freedos_img.py, the same bytes every time.
- **Test:** `harness/retropc_09217.py <kernel.elf>`, with any kernel from
  0.9.20.2. BOOT OS needs minutes in QEMU (an emulator in an emulator), about
  20 seconds on a PC.
- Not in the Classic look any more: native apps need the pixel desktop.

## v0.9.21.6: HavenDefender (29 Dec 2026)

Asked for by Kyan: a defender against real malware. Three parts:

- **shell/hdengine.c, the scanner.** Bytes in, verdict out; no files, no
  screen, so tests/test_hdengine.c runs it on the PC. SHA-1 and SHA-256
  fingerprints, 41 rules (words that must all be in a file of a kind), double
  names like photo.jpg.exe, zips two deep.
- **shell/defender.c, the service.** Hooks in vfs_write() and vfs_delete()
  (weak, so tools without it still link), checks before anything is opened or
  run, the USB scan, quarantine, history, definitions. Scans are the job
  BG_DEFENDER (shell/bgjob.c).
- **shell/defenderapp.c, the window** and the command `defender`.

- **The definitions** are defender/ (malware.txt and rules.txt), packed into
  defender/defs.bin by tools/defender/build_defs.py. malware.txt comes from
  github.com/eset/malware-ioc by tools/defender/collect.py: hashes only, never
  a sample, and not those of the real programs that ESET lists beside the
  malware. Our own words in rules.txt are split with ~ and stored xor 0x5C, or
  HavenDOS would find itself (and so would other scanners).
- **New definitions without a release**: change defender/, raise SERIAL, run
  build_defs.py, push to main. apps-catalog.yml signs them ("havendos-defs-v1")
  and puts defender.signed beside the catalogue. A HavenDOS takes only a
  signed file with a higher serial.
- **The daily update is off** until somebody turns it on: the Privacy Policy
  promises that HavenDOS goes online only when asked (shell/legal.c).
- **Ransomware shield**: while a Python or H program runs (not a native
  one, which without ring 3 could go around all of this), the first
  write or delete of a readable file keeps a copy in memory. Three files made
  unreadable, ten deleted or twenty written over stop it, and the copies go back. HavenDOS's own
  apps are not watched, and a program somebody chose to trust isn't either.
- Opening checks files up to 32 MB (music and video up to 4 MB); writing and
  scans check all.
- Quarantine is QUARANT/ on the system disk: Q0001.HDQ (xor 0xA5, so nothing
  can run it), INDEX.TXT, ALLOW.TXT, HISTORY.TXT, DEFS.DAT. Programs can't
  touch it (shell/sysgate.inc). In a live session it is in memory.
- Only an administrator can turn something off, put something back or trust it.
- **harness/ is full of real attacks on HavenDOS** (ring3apps_0922.py), and
  the scanner says so. That is right, not a bug.
- Tested with the EICAR test file and programs of our own that behave badly, in
  QEMU. No live malware was run, and none is in the repo.
- Tests: tests/test_hdengine.c, harness/defender_09216.py.

## v0.9.21.5: Qualcomm QCA9377 Wi-Fi (29 Dec 2026)

For JSplashh's laptop (i5-7200U, GeForce 930MX). drivers/qca9377.c follows
Linux's ath10k (v6.12, ISC licence; notice in firmware/qualcomm/): reset,
copy engines, the boot ROM (BMI), HTC, WMI commands, HTT data. Polled, no
interrupts, like the other two. PCI 168c:0042 only.

- **Firmware** is linux-firmware's, unchanged, built in with .incbin (1.06 MB,
  the kernel grew by that). The calibration table is picked by the card's PCI
  subsystem numbers from board-2.bin, else board.bin. dmesg says which.
- **Two chip versions**: 1.1 (0x05020001) needs its fast clock set and takes
  the firmware through the memory window; 1.0 through the boot ROM.
- **Radio**: 802.11n on 20 MHz where the router has it, else a/b/g. No 40/80
  MHz, no 802.11ac rates, no WPA3. Channels 1-11 active, the rest passive
  ("world" rules).
- **The chip encrypts.** Keys go in with INSTALL_KEY after message 4 has left.
  Frames that came in unencrypted on an encrypted network are dropped.
- **Losing the router**: the firmware need not hand over beacons, so after 5 s
  of silence we ask the router (probe request), after 15 s it is gone. Reason
  0xfffc = the card itself stopped; the next `wifi start` or auto-join resets it.
- drivers/wlan.c chooses: what runs, Realtek on USB, MT7902, QCA9377.
- Tests: tests/test_qca9377.c, 93 checks: the real firmware files into a
  pretend card (every byte compared), a WPA2 router, rekeys, crashes, odd
  messages. The pretend card was written from the same Linux source as the
  driver, so a misreading of that source would be in both.
- **klog_snprintf() is not printf**: no widths (`%-24s` even leaves its argument
  behind) and hex in capitals. That had the wrong calibration table chosen, and
  `wifi scan` of the Realtek driver print nonsense. Both Wi-Fi tests now include
  the kernel's own formatter, and tools/check_klog_fmt.py also reads
  klog_snprintf(), SAY(), LOG() and WARN().
- NOT on a real card. docs/QUALCOMM-WIFI-HARDWARE-TEST.md is JSplashh's test.
  It can't be done in VMware: a virtual machine doesn't see the Wi-Fi card.
  Bluetooth of the same card (USB) has no driver.

## v0.9.21.4: three display bugs, File Manager and Text Editor (29 Dec 2026)

- **A size change reaches every window.** Settings > Display > Size makes a new
  text grid. Only the window in front was laid out for it; the others kept a
  viewport of the old grid until they came forward. vga_set_mode() now calls
  chrome_grid_changed(), which lays out each window with its own console loaded
  (task_each_console()). A window taller than the new grid loses its oldest
  lines, not its place.
- **The Terminal's cursor**: a window that moves or changes size takes the drawn
  caret along (vga_caret_follow(), wm_caret_moved()).
- **Retro PC**: g_px_new, everything is drawn again when a PC starts.
- **File Manager**: shell/fxlist.inc has the order, the picked files and typing
  to jump, without any drawing, so tests/test_fxlist.c can include it. Several
  files at once is fx_many(). Folders can't be copied or moved that way.
  Shift and Ctrl come from keyboard_key_mods(), as the key was pressed:
  drawing the window takes longer than a quick Shift+Down.
- **Text Editor and Haven Code** are one program (shell/hcode.c). Word wrap is
  shell/hcwrap.inc; the page's top is a line and a row of it (top, tsub). On in
  Text Editor, off in Haven Code, Alt+Z. A line of over 4096 characters was
  never drawn at all before; it is now, without colours.
- Tests: harness/display_09214.py, harness/round_09214.py (--ring=3 too).
- NOT on a real PC.

## v0.9.21.3: Music, User Guide, Event Log and Alt+F4 (27 Dec 2026)

The app round of this version (docs/APP-ROUNDS.md).

- **Music**: a Find box (Ctrl+F) that looks at folders too, songs in order of
  name with numbers as numbers, favourite stations. The kernel keeps those
  (shell/radio.c, `HOME/<name>/RADIO.TXT`): in ring 3 Music may only name a
  station of the list it was given, never an address.
- **User Guide**: every page written again; the 0.9.5 text said Wi-Fi did not
  work. When something changes for people who use HavenDOS, change it here too.
- **Event Log**: Copy, Ctrl+C for the chosen line.
- **Alt+F4** (KEY_CLOSE) is the window's X: g_close_req and an Esc. It never
  existed before.
- **chrome_no_header()**: an app with its own title row in the Terminal, such
  as `edit`, left that row hidden afterwards, with the prompt on it.
- Tests: tests/test_music.c, tests/test_radio.c, harness/round_09213.py
  (--ring=3 too).

## v0.9.21.3: animations on the desktop (27 Dec 2026)

Kyan: "now I'm missing animations in the OS". There never were any before.

- drivers/wm_anim.inc (its header explains it): the window manager changes
  its RAM copy of the screen at once, as before; an animation is only a way of
  SHOWING the copy (an_compose() in wm_show()), timed by the clock. Nothing
  waits for one, and clicks go to where things are, not where they seem to be.
- Animated: windows (open, close, minimise, restore, maximise, snap), Start,
  the taskbar's panels, menus. Not: full screen, sign-in and lock, tabs,
  toasts, a window being dragged, anything inside an app.
- vga_wm_anim_step() draws the next picture: from kernel_poll(), after drawing
  and with the pointer. At most half of the processor's time; none at all on a
  PC that needs more than 25 ms for a picture (AN_MAX_US).
- To move a window with an animation: vga_wm_morph(1), place it, vga_wm_morph(0)
  (chrome.c wm_sync_to()). Without that a window jumps, as a drag needs.
- Settings > Display > Animations (config "animations", on by default). Best
  performance leaves them out too.
- vga_wm_front() paints the whole outline in the new colour: a window brought
  back from the taskbar kept the grey one (in 0.9.21.2 as well).
- Tests: tests/test_wm.c, harness/animations.py (films each one). `perf bench`
  in QEMU: no difference that stands out from its own spread.
- NOT on a real PC.

## v0.9.21.3: long Settings pages scroll (27 Dec 2026)

shell/settings.c scroll_px(): a page that ends below the window scrolls with
the chosen row, the wheel or its bar; the title stays. Before, Best performance
and Animations were under the edge of a normal window at 1280x800. The pages
with a list of their own (Appearance, Desktop, Accounts, Wi-Fi, Bluetooth,
Screensaver) keep scrolling that with the wheel once the page is at its end.
Test: harness/round_09213.py --only=long.

## v0.9.21.3: one switch for ring 3 (27 Dec 2026)

Kyan chose "Off, with a Settings switch" for ring 3 in the normal release.

- Settings > Security > "Run apps in ring 3", for administrators.
  cfg_ring3_apps(), `ring3_apps=` in .havendos_config. The first that says
  something decides: the choice for one app (APPS/<id>/RING, or APPS/RING3:
  "snake" on, "-snake" off), the switch, then ring3_apps[] in
  shell/nativeapp.c (Chess). docs/RING3.md is up to date.
- Tests: harness/ring3apps_0922.py --by-switch, on an installed disk.
- NOT on a real PC, nor its speed there with everything in ring 3.

## v0.9.21.3: the pointer in the menus of games (27 Dec 2026)

Kyan: "when entering pause menus in games the cursor doesn't come back
automatically".

- A key hides the arrow until the mouse moves (mouse_note_typing), and Esc is
  a key. shell/appptr.c appptr_back(): an app that had no arrow and gets it
  back shows it at once, and keys leave it alone until the app takes it again.
  For every app that uses hv_pointer() or hv_mouse_motion(), and dialogs.
- usb/hid.c tells appptr_key() about keys too: Esc on a USB keyboard did not
  give the mouse back.
- drivers/keyboard.c kbd_raw_put(): what is typed into Start or a menu no
  longer goes to the game behind it. The Esc that closed Start opened DOOM's menu.
- **DOOM and Castle 3D 1.2.1**: the mouse is the game's only while one plays,
  not on the title. In their menus the pointer chooses and a click selects
  (M_PointAt() in m_menu.c, HandleMenu() in wl_menu.cpp); G and B on the title
  can be clicked. In Castle 3D a click no longer answers "Leave the castle?".
- harness/pointer_09202.py --part=doom|castle|cube|games [--kbd=usb].
- NOT on a real PC.

## v0.9.21.3: the Terminal keeps its output on a 1080p panel (27 Dec 2026)

Kyan: "terminal seems to just don't show output and just clear instantly".
On every panel of 1600x900 and up (the size starts at 125 % there), and on any
other with Settings > Display > Size above 100 %. Since 0.9.19.

- **shell_run()** compared the WINDOW's size with the shell's grid before each
  prompt, so in a Terminal it called vga_set_mode() every time. It now leaves
  the grid alone while there is a desktop, and compares the panel's.
- **vga_set_mode()** took a sized cell for vga_set_mode_fill()'s and never
  answered "already so": it blanked the console. New flag: fbc_grown.
- The same call laid the whole desktop out again on 80x25 when a Terminal
  opened (the taskbar no longer reached the edges). A panel nobody chose a grid
  for now keeps the one the boot fitted, in Shell Mode too (shell_pref_follow()).
- Settings and `resolution` saved the window's size as the panel's grid.
- toast_dismiss(): Enter in the Terminal takes "Full screen -- F11 ..." away
  first; it was scrolled into the text. ctx_reflow(): a window's text is not
  indented after the size changed.
- Test: harness/fixes_09212.py --only=hd. QEMU's 1280x800 is exactly 80x25 and
  hides all of this; full_hd() makes an ISO that starts in 1920x1080.
- Open: while Settings is in front after a size change, a Terminal behind it
  looks garbled until it comes forward.

## v0.9.21.2: graphics settings in the games (27 Dec 2026)

Kyan asked for "settings for graphics quality" in 3D Tour and the ported games.
Only apps and the SDK changed, so they run on the versions they ran on before.

- **sdk/lib/graphics.c** (hv_graphics*, hv_setting, hv_fps): the panel, kept as
  numbers in graphics.dat in the app's DATA folder. New rows go at the end.
  sdk/lib/gl.c hv_gl_auto(): 50, 67, 80 or 100 % by the time a picture took.
- **3D Tour** (G, or the button): resolution, view distance, shapes and trees,
  smooth textures, water and mirrors. High is the picture of 0.9.21.1.
- **DOOM** (G, or Options > Graphic Detail): the engine draws at 320x200 times
  `hires` 1 to 4 (i_video.c I_SetHires); menus and the status bar are drawn in
  blocks. Medium, 640x400, is new and the default; Low is the old picture.
- **Castle 3D** (G on the title and in the game): the same four sizes
  (id_vl.cpp VL_SetResolution), and Wolf4SDL's shading with a table of ours
  (wl_shade.cpp). Medium is the picture of 0.9.21.1.
- **ClassiCube** (Options > Graphics options > Quality): sets detail, view
  distance, lighting and shadows (haven/Window_HavenDOS.c). Medium is 0.9.21.1.
- Benchmarks run with the chosen settings and say so. Compare results only
  within one level.
- DOOM and Castle 3D still draw on one core; only the copy to the screen is
  shared. 3D Tour and ClassiCube draw on all.
- Checked on Linux with AddressSanitizer (DOOM, Castle 3D) and in QEMU, 32 and
  64-bit. NOT on the HP.

## v0.9.21.2: a round for five small apps (27 Dec 2026)

- **Reminders** (shell/reminders.c): reminders_parse() reads a date as people
  type it, reminders_tick() moves one that repeats, reminders_on() says whether
  it is on a day (the Calendar asks). The file is as it was; a repeat is a word
  at the end of the text ("|daily", "|monthly 31"), which older versions show.
  cal_dow(), cal_mdays(), cal_week() and cal_add() are there too.
- reminders_service() runs from the idle waits (shell/powermgr.c), next to
  alarms_service(). The desktop's own loop stands still behind an app.
- **Calculator** (shell/calc.c): six places, 64 bits. Everything that can get
  too large goes through cx_add(), cx_mul(), cx_div() or cx_pow().
- **An event stays in `in` until the next pxui_poll()/pxui_wait().** A loop that
  goes round without one has to clear pressed and released as well as the key:
  the Stopwatch did not, and clicked its own button for ever.
- tests/test_smallapps.c plays them by script and at random;
  harness/smallapps_09212.py is the real window, `--ring=3` the same in ring 3.

## v0.9.21.2: built-in and Python apps in ring 3 (26 Dec 2026)

- docs/RING3.md has all of it. shell/ring3apps.c lists the apps, their files and
  what they may do; ring3/builtin.c stands in for the kernel. Off by default.
- Tests: harness/ring3apps_0922.py, on an installed system too (`--disk=`).
- NOT tested: a real PC, their speed, a real radio station.

## v0.9.21.2: Settings from the Terminal, the number pad (26 Dec 2026)

- `open matrix` (stars, pipes, themes, updates), `settings <page>` and
  `sysinfo <tab>` ran Settings or System in the Terminal's own task, whose
  window then stayed a picture. desktop_open_page() and desktop_open_by_name()
  open them in their own window; in the Classic look and Shell Mode they run
  where they are, as before. After every command the Terminal calls
  vga_wm_text(), so nothing that draws in pixels can keep its window.
- **Num Lock** (drivers/keyboard.c): num_usb for USB and Bluetooth, starts on;
  num_ps2, starts OFF, because small laptops turn letters into a number pad
  with it. Shift gives the other meaning. The lights go the way of Caps Lock's.
- harness/fixes_09212.py (open, pad), 32 and 64-bit. NOT on a real keyboard.

## v0.9.21.1: no lag during updates and downloads (25 Dec 2026)

Kyan: "still some lag while updating and downloading apps". `perf lag`
(kernel/lag.c, include/lag.h) counts how long the front window waited between
two looks at its keys while a job ran, and samples who had the processor.

- Files moved one 512-byte sector per command. blk_read_n()/blk_write_n()
  (fs/blkdev.c) take up to 64 KB; NVMe, AHCI and USB sticks have span
  functions, a driver that refuses gets them one by one. fs/fat32.c uses them
  when the mount says fat32_on_disk().
- usb/xhci_hc.c looks for 300 us before it sleeps a whole millisecond.
- The new kernel's checksum (from a table) and SHA-512 give turns in between.
- Pieces between two turns: bg_fit() makes them as large as the disk does in
  a few ms. A job's turn is 2 ms while the pointer moves, else 4.
- An update maps the kernel's place once (fat32_map(), exfat_map()) and reads
  from there; it mounted the stick again for every piece before.
- blk_scan() in a job does not start the SATA and IDE controllers over.
- pxui_hover_hits(), said in each frame: this window follows the pointer only
  through pxui_hit(). pxui_wait() then returns for a move only when one of
  those answers changes. NOT for an app that draws from in->mx or in->my.
- Measured in QEMU, not on the HP. A USB transfer still holds the processor
  until it is done (the driver's buffer is shared), so a very slow stick can
  still be felt. The FAT16 driver still goes sector by sector.

## v0.9.21.1: every core draws, benchmarks (25 Dec 2026)

- **kernel/smp.c, include/smp.h**: smp_run(fn, arg, n) calls fn(arg, 0..n-1)
  on all cores and waits. Kernel, drivers and apps stay on the first core;
  there are still no locks, so fn may only calculate (rules in smp.h). Cores
  come from ACPI's MADT and start by INIT/SIPI through a borrowed page below
  1 MB. Pieces are taken one by one, never in fixed shares: the HP's
  i5-1235U has 2 fast cores with 2 threads each and 8 efficient ones. A core that faults
  is recovered and the main core does its piece again. `nosmp` on the boot
  line or Safe Mode switches it off; an APIC left in x2APIC mode does too.
  It starts after safeboot_boot(), so an updated PC that hangs in it twice
  goes back to the version before.
- **kernel/gl.c**: triangles are collected and drawn in bands of 16 rows, one
  band a piece. haven_gl_t grew by late, finish and show. The result is the
  same pixel for pixel with 1 and 4 cores (tests/test_gl.c).
- **drivers/wm_core.inc** wm_many(): a window's rows go to the mirror and the
  screen on all cores (64-bit: movntdq).
- **kernel/kpoll.c**: kpoll_sleep_ms() counts microseconds; it rounded up to
  ticks of 10 ms. kpoll_turn() lets others run without a rest.
- **kernel/cpuidle.c** cpu_speed_games(): HWP preference 0x20 instead of 0x80
  while an app draws without a pause, on every core that works.
- **Benchmark**: sdk/lib/bench.c (hv_bench_*). It needs no new calls, so those
  apps run on older versions too.
- Speed: `test_gl --speed 4`, `perf bench`, `perf cores`. QEMU's fps only
  compare with each other.
- NOT on a real machine: starting the cores on the HP, MWAIT there, the clock
  speed request, efficient cores. First thing to ask for: `save perf cores`
  and the benchmark of 3D Tour.
- A driver for the graphics chip: see knowledge/claude/havendos-xe-graphics-and-64bit.md
  in the project files. None is generic; each maker's chips need their own.

## v0.9.21.1: Caps Lock light, toasts, Trash (25 Dec 2026)

- **Caps Lock**: one state for every keyboard (drivers/keyboard.c). The light
  goes out by 0xED on PS/2 (a small state machine; the answers 0xFA/0xFE come
  in with the keys), SET_REPORT on USB (usb/hid.c), an output report on
  Bluetooth (usb/bthost.c). The first 0xED is only sent from the getchar
  path, never from the interrupt: in the middle of mouse_init() the answer
  was taken for the controller's configuration and the keyboard went dead.
  On USB, Caps Lock did nothing at all before.
- **Toasts**: a game only calls pxui_poll(), and only pxui_wait() ended the
  pill. Now both do. shell/toast.c gives back the row it covered.
  Under a text app there is no pill: pxui_toast() asked for the window's
  canvas, which makes it a window of pixels for good, so in 0.9.21 F11 left
  the Terminal black. vga_wm_in_pixels() says which kind a window is.
- **Trash** is the folder TRASH in File Manager (trash_rows() and
  trash_action() in shell/desktop.c); shell/trash.c only keeps the index
  TRASH.CFG. app_trash is still in the app list, so shortcuts and search
  work: desktop_run_app() turns it into File Manager.
- A minimised app comes back when it is opened from the desktop or Start.
- The snap choices need the pointer to move onto the maximise button.
- harness/fixes_0922.py (caps, banner, trash, snap). NOT on a real machine: the
  HP's light, a real USB or Bluetooth keyboard.

## v0.9.21.1: a round for the built-in games (25 Dec 2026)

- docs/APP-ROUNDS.md: every app gets its turn, a round with each version.
- shell/gamekit.c: what the games keep, HOME/<name>/GAMES.TXT, at most 64
  names of 11 letters. Read once per user, written by gk_save() at the end
  of a game and on leaving, never during one.
- shell/pxgames.c: 2048 (slide, undo, the game goes on after a restart),
  Tetris (hold, three to come, cleared rows light up), Snake (speeds, walls or
  none, golden apples), Breakout (six walls, power-ups, up to three balls),
  Pong (levels, two players), Tic-Tac-Toe (two players), Memory (three
  sizes). shell/pxmore.c: Minefield keeps its best times and a number with
  its flags opens the rest.
- held_read() there reads which keys are DOWN (kbd_raw_get), so two people
  can hold a key each. A keyboard that only sends characters still works.
- Tests: tests/test_gamekit.c, tests/test_pxgames.c (bots, with the
  sanitizers), harness/games_rounds.py on 32 and 64-bit. By hand in QEMU: a
  2048 game is still there after a restart from an installed disk.
## v0.9.21.1: Settings in categories, Reset, Security (25 Dec 2026)

- **Settings** (shell/settings.c): five categories, `cat_first[]`; the pages in
  the S_ enum are in the order of the list, a category's together. In pixels a
  category has an overview of cards (S_N + its number, `card()`); in cells the
  categories are headings. A new page needs: S_, sect_names, sect_keys,
  sect_icon, sect_sub, run_page, and a line in g_setq (shell/startmenu.c).
  settings_next() wakes a Settings that is open already (bg_poke).
- **Reset** (shell/sysreset.c): Settings writes /boot/reset.inf and restarts;
  sysreset_boot() does it in kernel/main.c, after the disk is mounted and
  before a setting is read. The note goes last, so a power cut goes on where
  it was. NEW STATE FILES in the root must be added to f_settings or f_memory
  there, or a reset leaves them. /BOOT, /EFI, /FIRMWARE, firmware packages,
  USB and CD are never touched. tests/test_sysreset.c.
- **Passwords** (shell/login.c, shell/passhash.c): .passwd, PBKDF2-HMAC-SHA256
  with a salt, about 0.2 s; .passwd2 is its copy. An old password (djb2 in
  .accounts) is moved over at the first sign-in. While /boot/havendos.bak is
  the version from before, .accounts keeps the old number too, so "Go back to
  the previous version" locks nobody out; the next update drops it.
  After five wrong ones a wait of 30 s to 15 min instead of a restart.
- **Lock when away** (shell/powermgr.c autolock_service, from the idle hook):
  not in full screen. user_idle_ticks() is the keyboard and mouse; the
  screensaver uses it too, it used to start when a window was closed after a
  long time.
- Tested in QEMU, 32 and 64-bit, on an installed FAT32 disk. NOT on the HP.

## v0.9.21.1: App Library apps in ring 3 (25 Dec 2026)

- A native app's .hx runs in ring 3 as it is: docs/RING3.md,
  "App Library apps". shell/appgate.inc is the kernel's side of the table,
  kernel/userland.c has the canvas (user_canvas/user_unshare) and the limits,
  drivers/wm_core.inc frees window pixels only through px_free().
- **A new entry in haven_abi.h needs a case in gate()**, or it answers -1 in
  ring 3. tests/ring3app is the app that uses every entry once: add it there.
- Only Chess does by default (ring3_apps[] in shell/nativeapp.c); `app ring3
  <id> on` for another. Checked in QEMU, 32 and 64-bit: Chess, DOOM, Pinball,
  Castle 3D, GB Player, Writer, Sheets, Slides, Video Player.
- 3D (branch ring3-3d): 3D Tour and ClassiCube run in ring 3 too, unchanged.
  The renderer stays in the kernel; the app's side writes its calls down
  (ring3/glapp.c, ring3/glwire.h) and shell/glgate.inc checks and does them.
  **A new entry in haven_gl_t needs a line in all three.** gl3d_watch() in
  kernel/gl.c is what lets a drawing without end be stopped.
- Python apps (branch ring3-python): MicroPython a second time as a ring 3
  program, ring3/pyhost.c, built by tools/make_ring3.py. **A kernel function
  that is new to modhaven.c needs a line in ring3/pyhost.c.**
- Built-in apps (branch ring3-builtin): 23 of them, the same source a second
  time as one ring 3 program, ring3/builtin.c, calls in ring3/syswire.h,
  answered by sys_gate() in shell/sysgate.inc; the list, with the files and
  rights of each, is shell/ring3apps.c. ALL OFF by default (`app ring3 snake
  on`). **A kernel function that is new to one of these apps needs a line in
  ring3/builtin.c**; the link names it. docs/RING3.md says which apps stay in
  the kernel, and why.
- NOT done: File Manager, Discord, Retro PC, Camera; any measurement on a real
  PC.
- Tests: harness/ring3apps_0922.py (--only=speed compares with ring 0),
  test_vmm, test_apploader, test_gl through ring 3, test_glgate (nonsense in
  the list of 3D calls; give it more rounds with -fsanitize=address after a
  change in glgate.inc).

## v0.9.21, Haven Office and apps (Beta 24 Dec, Stable 25 Dec 2026)

- **Slides** (apps/slides, native): deck.c the model, pptin.c/pptout.c the
  file, paint.c the drawing, show.c the show; buf, zip, xml, font, pdf and ui
  come from apps/writer/src. What it doesn't know in a .pptx is kept.
- **Video Player** (apps/video, native): OpenH264's decoder with two bugs in
  B pictures repaired (deblocking.cpp, mv_pred.cpp, marked), FAAD2 (GPL), the
  MP4 reader mp4in.c is ours, pl_mpeg with a bound check added. The sound is
  the clock. tests/video/judge.py compares every picture with ffmpeg's.
- **Weather** (apps/weather, Python): Open-Meteo. Tested ONLY with
  tests/weather/fake.py; the real service was not reachable from the build
  machine. A file DATA/server with an address replaces it.
- **Camera** (shell/camera.c, built in): usb/uvc.c over the isochronous IN
  stream of usb/xhci_hc.c (one per controller; xHCI only, no UHCI/OHCI/EHCI).
  MJPEG and YUY2, no bulk cameras. The stream is stopped, then alternate
  setting 0. tests/webcam/fake.py is a webcam over usbredir for QEMU;
  harness/camera_0921.py. NOT run with a real webcam.
- **Alarms** (shell/alarms.c), HOME/<name>/ALARMS.TXT. **Zip** (shell/ziparc.c).
  **JPEG/GIF** (kernel/jpeg.c, kernel/png.c), **picture editing** (shell/photoedit.c
  is the arithmetic, shell/images.c the window). **Terminal tabs**:
  shell/chrome.c and drivers/wm_core.inc.
- pxui: toast_push() in a pixel window is pxui_toast(), a pill over the
  picture that is never in the app's canvas.
- drivers/mouse.c mouse_takes(): with the absolute pointer of a virtual
  machine, a key pressed in the middle of a PS/2 packet is a key.
- usb/xhci_hc.c: a stall on endpoint 0 is recovered (it halted it for good).
- Table 4 (HAVEN_ABI 4): path_read_at, is_fullscreen.
- Tests: harness/apps_0921.py and camera_0921.py on 32 and 64-bit.
- Repaired after the Beta (dec455e): Images reads a size it doesn't know
  (shell/images.c load()); Camera uses vga_wm_covered() instead of
  vga_wm_solo_on(), which its own full screen or stage made true.
  harness/fixes_0921.py.
- An app's module must not be called data.py: on FAT that is its folder DATA.

## v0.9.20.4, ClassiCube, faster 3D, Betas (24 Dec 2026)

- apps/cube: ClassiCube (BSD-3, state of 22 Dec 2026) on the built-in 3D.
  Ours are src/src/haven/ (Platform, Window, Audio) and the PLAT_HAVENDOS
  block in Core.h; other edits are marked HAVENDOS. No launcher, network,
  music or plugins. The art and sounds are ours: src/art/make_art.py makes
  default.zip and sounds.zip. ClassiCube's own cc_textures.zip and
  cc_audio.zip are NOT used: where they come from is not clear.
- Files in it: map-*.cw, tex-*.zip, shot-*.png in the app's DATA; a document
  picked or opened on the computer is '/' + its path. The world is kept in
  map-last.cw when the game closes.
- kernel/gl.c quick_draw(): triangles and squares from float arrays without
  light. test_gl's t_quick() holds it to the long way, pixel by pixel.
- Table 3 (HAVEN_ABI 3): hv_buttons(). An app that asks for an arrow gives a
  taken mouse back (shell/appptr.c).
- Betas: a version whose channel is below Stable is tagged v0.9.21+beta and
  x64-0.9.21+beta, a pre-release, never Latest. Updaters up to 0.9.20.3
  skip a tag with a + in it. From 0.9.20.4 Stable systems ask GitHub for
  /releases/latest; Beta ones take the highest in the list, and a Stable
  release with the Beta's own number counts as newer. Beta no longer means
  64-bit. tests/test_updnet.c, tools/release_names.py --selftest.
- Test: harness/cube_09204.py on 32 and 64-bit. NOT on a real machine.

## v0.9.20.4, Discord (24 Dec 2026)

- shell/discord.c (state, queue, REST, gateway) and shell/discord_ui.inc (all
  drawing, the emoji window, profile, picture viewer, side panel). Text goes
  through shell/dctext.c (markdown, mentions, emoji), tests/test_dctext.c.
- include/emoji_data.h: 1,906 pictures of 32 px from Twemoji (CC-BY 4.0, named
  in the README), made by tools/make_emoji.py.
- Network: quick requests go through a background queue (BG_CHAT, BG_CHATPIC
  in include/bgjob.h); http_body_sent gives "Sending ... %".
- Its own messages at the bottom are say(): toasts are drawn in text cells and
  do not show in a pixel window.
- Background: Discord sets TP_RUN once signed in. wm_bring() in shell/chrome.c
  made EVERY app wait that was left with the mouse; now only TP_PAUSE ones.
  So the Stopwatch, a Terminal command and app installs go on too. Other apps
  and games stay TP_PAUSE and wait as before.
- shell/pxui.c: the wheel is kept per task and is no longer also KEY_UP; a
  menu follows the pointer only when it moves.
- NOT there: voice and video (no microphone, no Opus, and Discord wants its
  DAVE encryption), voting, slash commands, GIF search, moving pictures, new
  forum posts, friends by name (captcha), server settings, links (copied).
- Tests: harness/discord_09204.py against harness/discord_mock2.py,
  discord_gw_09153.py, discord_ui_09154.py (px_abs.py: the demo desktop and an
  absolute pointer). NOT run against discord.com, nor on a real machine.

## v0.9.20.4, Bluetooth headphones (24 Dec 2026)

- A2DP source in usb/bta2dp.inc (included by usb/bthost.c): AVDTP on PSM
  0x19 both ways (we DISCOVER, GET_CAPABILITIES, SET_CONFIGURATION, OPEN,
  open the media channel, START; headphones that call us get answers as
  seid 1, an SBC source). SBC 48 kHz, joint stereo if offered, 16 blocks,
  8 subbands, loudness, bitpool min(53, theirs). RTP packets of as many
  119-byte frames as fit min(their MTU, ACL size) -- 5 at MTU 672.
- usb/sbc.c + include/sbc.h: the SBC encoder (float, Taylor cosine, no libm).
  tests/test_sbc.c decodes its output with ffmpeg: 63 dB on a tone.
- The headphones are a mixer output ("Bluetooth: <name>", irq_feed 0): the
  read position moves by the clock in bthost_tick, 40 ms ahead; registered
  on START, unregistered on SUSPEND/CLOSE/disconnect (back to the speakers).
  Another output picked meanwhile: silence is sent.
- Pairing: BTK_AUDIO (3), Just Works. bt_pair_found returns -4 only for
  LE-only audio (LE Audio is not there). Paired headphones that call and do
  not open AVDTP within 3 s: we open it.
- NOT here: AVRCP (their buttons, volume), the headset profile (mic), AAC,
  an SDP record of our own (L2CAP PSM 1 is refused; headphones that insist
  on reading it will not stream), LE Audio.
- Tests: test_bthost 151 (simulated AirPods: pairing, streaming, pause,
  reconnect both ways, MTU 895, a 44.1-only sink). NOT run on the HP yet.

## v0.9.20.4, Ethernet (24 Dec 2026)

- docs/ETHERNET.md lists the chips and what was tested. New: drivers/nic.c,
  rtl8169.c, vmxnet3.c, virtionet.c, pcnet.c, usb/cdcnet.c; e1000.c and
  rtl8139.c are rewritten. include/nic.h is what they share.
- net/netdev.c shows every network device on the bus to every probe.
  pci_scan_net() and pci_scan_net2() are gone, include/e1000.h and rtl8139.h
  too. NETDEV_MAX is 8, five of them for cards in the machine.
- Every wired driver reports its link now, so netdev_preferred() takes the best
  card WITH a cable, and net/net_tick.c moves the network when a cable moves
  (netdev_reconsider()). DHCP is asked two seconds after a cable goes in.
- The old RTL8139 driver damaged about one full frame in six (the ring's end).
- Tests: harness/ethernet_09204.py (32 and 64), test_rtl8169, test_cdcnet,
  test_netdev. NOT run on a real machine. I217 to I219, I225/I226 and the
  Realtek chips are not in QEMU: ask for `save dmesg` from the first PC.

## v0.9.20.3, ring 3 (23 Dec 2026)

- Started by JSplashh (#70: the first VMM, TSS and int 0x80), finished in
  #71. docs/RING3.md is the guide: kernel/vmm.c, userland.c, userelf.c,
  usertest.c, the `ring3` command, sdk/ring3.
- shell/ring3demo.c, app id `ring3`: the same bytes called as kernel code and
  given to userland_run_code(). They go for g_r3demo, eight bytes nothing
  else uses. The endless one is never run in ring 0.
- drivers/uhci.c: a finished TD under the element pointer is not the end of
  a transfer (td_stops_queue()). Older than ring 3; seen on a loaded PC.
- NOT done: desktop and App Library apps in ring 3, windows or sound for ring
  3 programs. A 32-bit PC without page tables has no ring 3.
- Tests: harness/ring3_09203.py, harness/ring3demo_09203.py, test_vmm,
  test_uhci. NOT tested on a real machine.

## v0.9.20.3, clicks (24 Dec 2026)

- shell/uimouse.c turns clicks into keys for the text apps. Its hook runs
  inside keyboard_getchar() and emptied the press latch (mouse_btn_edge)
  before pxui_poll() read it, so a click shorter than one frame was lost in
  every pixel app. pxui_poll() switches that layer off for its own read.
- pxui's button state is per task (g_p[] in shell/pxui.c).
- vga_wm_owner(): whose window is drawn at a pixel, resize bands aside.
- fs/ramfs.c grows by 64 files at a time (up to 2048).
- Test: harness/clicks_09203.py.

## v0.9.20.3, Python apps on 64-bit (23 Dec 2026)

- modhaven.c had its own copy of pxui_in_t. 0.9.20.2 added a field to the
  kernel's, so pxui_poll() wrote four bytes past the end of the module's: over
  a saved register on 64-bit, over something harmless on 32-bit. The records
  are in include/pxui_types.h and include/http_types.h now, included by both.
- Test: harness/pyapps_09203.py opens every Python app. Run it on BOTH kernels
  before a release that touches pxui, the port or shell/pythoncmd.c.

## v0.9.20.3, UEFI on an empty disk (23 Dec 2026)

- A tester's VMware machine set to UEFI did not start after an install: on a
  disk without a GPT the installer wrote an MBR and a BIOS GRUB, whatever had
  started it. The HP was fine because its disk had a GPT.
- An EMPTY disk (fs/gpt_new.c gpt_disk_blank(): first and last MB all zero,
  512 MB or more) now gets a GPT: BIOS boot partition with core.img, 100 MB
  EFI, HavenDOS. install_blank() in fs/install.c makes the table and lets the
  additive installer do the rest. Every other disk takes the path it took: a
  disk with an older BIOS install of HavenDOS stays BIOS when reinstalled.
- The EFI menu (fs/esp.c) picks Windows only if bootmgfw.efi is found, else
  HavenDOS. MENU_MARK is unchanged on purpose, so menus on installed systems
  are not rewritten; the `bootmenu` command does it.
- 32-bit UEFI: BOOTIA32.EFI on the ISO, and on disks that were empty. Builds
  need grub-efi-ia32-bin; tools/check_iso_bootable.py fails without it.
- Tests: harness/blank_disk_09203.py (one install, started by 64-bit UEFI,
  32-bit UEFI and BIOS), test_installadd, test_esp, and new injections in
  tools/check_installadd_suite.py and check_esp_suite.py. Those two still
  report one MISSED each ("the kernel's write result is ignored", "the menu
  has no kernel command line"); 0.9.20.2 has the same two gaps.
- harness/uefi_dualboot.py and wholedisk_fat32.py read text screens, and the
  installer is pixels now; wholedisk_fat32.py also expects an MBR on an empty
  disk. Both need work before they say anything again.
- NOT tested in VMware or on a real machine.

## v0.9.20.2, games and the SDK (23 Dec 2026)

- apps/castle3d: Wolf4SDL (GPL) in C++ on a small stand-in for SDL
  (src/haven_sdl.cpp). Our own game data, *.hvn, is made by
  src/art/make_data.py (models.py draws the robots, floors.py the maps and
  checks that each can be finished). haven_data.cpp takes the original's
  files from a .w3d (a .zip). WL1's files are NOT in it: no proof was found
  that they may be shared. Edits to the engine are marked HAVENDOS.
- apps/gbplayer: Peanut-GB and minigb_apu, four free games (credits.txt).
- SDK: C++ (hvbuild.py for_cxx(), include/cxx, lib/cxx.c, constructors in
  crt0.c), lib/posix.c. HAVEN_ABI 2: hvbuild.py stamps an app with the lowest
  table it needs (HV_NEEDS in sdk/lib). The pointer: shell/appptr.c.
- Tests: harness/pointer_09202.py, castle3d_09202.py, gbplayer_09202.py.
- Next: ClassiCube on kernel/gl.c.

## v0.9.20.2, Bluetooth mice and keyboards (23 Dec 2026)

- usb/bthost.c (+ usb/bthost_le.inc) is the host above usb/btusb.c. Classic:
  SSP (Just Works for mice, passkey shown for keyboards, PIN 0000 for pre-2.1),
  link keys in the root dotfile .btdevs (8 devices, 96-byte records "HBT1"),
  page scan on so paired devices call back, L2CAP signalling, HID boot
  protocol on PSM 0x11/0x13. LE: LE legacy pairing (c1/s1 with BearSSL AES,
  checked against the spec's sample values), LTK+EDIV+Rand saved, HID over
  GATT (service 1812, boot mouse 2A33 / boot keyboard 2A22 notifications).
  Paired LE devices that are away go on the controller's filter accept list
  with LE Create Connection (policy 1), so they connect when they wake;
  `bt scan` cancels that and it is re-armed after.
- usb/btusb.c: bt_hci_queue (one command at a time, next on its CC/CS or
  after 2 s), bt_acl_send, and bt_pump, a kpoll client "bt" registered when
  Bluetooth first comes on. g_busy is a counter: while a command here waits
  for its answer, the pump leaves the event endpoint alone but still drains
  bulk IN. Input goes to usb/hid.c hid_feed_keyboard/mouse.
- Settings > Bluetooth page (shell/settings.c page_bt); the background-jobs
  thread made its scan and pairing run as bg jobs.
- Tests: test_bt 52 (pump, queue, ACL reassembly), test_bthost 111 (classic
  mouse/keyboard/PIN/timeouts/reconnect, LE mouse/keyboard/passkey/wrong
  passkey/SC-only/no HID/reconnect with saved LTK).
- NOT on hardware yet. Missing: LE Secure Connections, RPA (IRK + resolving
  list), report protocol (non-boot devices), A2DP headphones (0.9.20.3).
  On the HP, if pairing fails: `save dmesg` after `bt pair` has every step.

## v0.9.20.2, Writer and Sheets (23 Dec 2026)

- apps/writer and apps/sheets: our own C (ZIP, XML, PDF and layout too); the
  only libraries are stb_truetype and stb_image. Sheets builds the shared
  parts out of ../writer/src ("sources" in its app.json): buf, zip, xml, font,
  pdf, ui. Fonts: Carlito, Liberation and such, with the widths of Word's.
- Files keep what the apps don't understand: docxin/docxout and xlsx.c write
  the original parts back, with only what changed replaced.
- Documents: hv_pick_open/hv_pick_save (shell/filepick.c) and hv_path_* in
  shell/nativeapp.c. An app reads and writes only what was picked, or what it
  was opened with. applib_open_with() leaves a file for an app that runs.
- keyboard.c keeps Shift/Ctrl/Alt with each key in the ring (kbd_mod): a
  quick Ctrl+End used to arrive as End.
- Tests: `python3 tests/office/run.py` on a PC (264 formulas against
  LibreOffice, a workbook there and back); tests/office/host.c runs either
  app's window on a PC from a script; harness/office_0920.py does it in QEMU
  and reads the stick back afterwards (11 checks, 32 and 64-bit).
- A live HavenDOS has room for one of the two in its RAM disk, not both.
- NOT on hardware yet. Missing: showing charts, .doc/.xls, Slides (next),
  tracked changes.

## v0.9.20.2, the desktop part (23 Dec 2026)

- Painting: everything the window manager paints goes to wm_mir (RAM) and
  reaches the screen finished in wm_show() (drivers/wm_core.inc), which also
  mixes in the pointer and the snap preview (vga_wm_ghost). Never write
  fbc_addr from a painter: that was the flicker. tests/test_wm.c checks it.
- Snapping: shell/snap.inc, included by shell/chrome.c. A snapped window has
  t->snap and a zone t->z in thousandths of the space above the taskbar.
  Only the task in front runs, so a window behind gets t->resync and is
  brought forward: for good when picked, for one redraw when its neighbour
  was resized (visit_go, with vga_wm_quiet so nothing blinks).
- A pixel app's surface is kept over a resize (surf_keep) until it draws.
- Icons: tools/glass_icons.py draws all 61; its docstring says how to draw
  one for another app. `python3 tools/glass_icons.py`, `python3 tools/make_color_icons.py`, then make.
- File Manager: include/fmpath.h has the lengths (name 128, path 224).
  usb_hotplug_settled() counts finished rescans, blk_scanned() says whether
  the disks were looked for at all.

## v0.9.20.2, the built-in 3D (23 Dec 2026)

- kernel/gl.c and gl_raster.inc: OpenGL 1.x, drawn by the processor. Our own
  code, no library. No graphics driver, no shaders, one texture at a time.
  The only way in is the table gl3d_table() (include/gl3d.h). Its functions
  are listed once, in sdk/include/haven_gl.h (HV_GL_LIST); add at the END.
- Every app has its own context (hv_glctx); all its memory hangs on a list, at
  most 256 MB, and goes with it (release() in shell/nativeapp.c).
- Programs in C: sdk/lib/gl.c and glu.c, `gl` is a field of table 2. Python:
  the haven3d module, port/modhaven3d.c. It checks every size and number and
  asks for the canvas again at each call, because a window can be resized
  while a menu waits. After changing its names: tools/vendor_micropython.py.
- 64-bit uses SSE2; 32-bit the x87, about a third of the speed in QEMU. No
  SSE in the 32-bit kernel: its interrupts do not save it.
- Pipes (shell/pxsaver.c pipes3()) keeps the picture and the depth from frame
  to frame and draws only what grew. pipes() is for a PC without the memory.
- Tests: tests/test_gl.c; tools/gl_compare.py compares nine scenes with Mesa
  (needs libosmesa6-dev; not part of make test). apps/tour3d is the example.
- Python's port/lib.c sincosf() called itself (gcc joins sinf and cosf of one
  number): haven3d.ball() restarted the PC. Fixed; it was there before 0.9.20.2.
- Next: ClassiCube (0.9.20.3) can use its OpenGL 1 backend on this.

## v0.9.20.2, background jobs (23 Dec 2026)

- include/bgjob.h says all of it; kernel/bgjob.c is the code. A job is a task
  without a window (task_spawn_job). In a job, sleep_ms() is everyone else's
  turn, so the drivers' own waits did not have to change. One job of a kind at
  a time: BG_UPDATE, BG_APPS, BG_WIFI, BG_BT, BG_NET.
- A job never draws. It calls bg_say(), bg_progress(), bg_ask(); pages show
  bg_status() and so on, and pxui_watch_jobs(1) makes pxui_wait() return when
  there is news. A Terminal command uses bg_run(), or bg_follow() in a loop of
  its own: that one reads the keyboard, because the Windows key and all clicks
  on windows are handled in keyboard_getchar().
- Locks: BGL_UDP (DNS, DHCP), BGL_WLAN (the Wi-Fi card; drivers/wlan.c takes
  it). net/http.c has its buffers per task (cx()).
- shell/netjobs.c: Wi-Fi, Bluetooth and DHCP as jobs, for Settings, the
  taskbar panels and the commands. shell/updates.c: check_fn, run_fn.
  shell/applib.c: one job does the catalogue, the icons and the installs, from
  a queue (g_q); only it changes g_c.
- fs/fat32.c fat32_sys_write_file(): a big file goes down in 64 KB pieces and
  gets its name at the end.
- Long work without a wait: call bg_breathe(). `wget` and Python programs in a
  Terminal still hold everything while they load.
- Tests: tests/test_task.c, test_fat32sys.c; harness/background_09202.py.
  Wi-Fi and Bluetooth jobs cannot be tried in QEMU: not tried on the HP yet.

## v0.9.20, the App Library part (23 Dec 2026)

See changelogs/CHANGELOG-v0.9.20.md. Where things are:
- Programs in C (.hx: a 16-byte note and a PIE ELF; app32.hx and app64.hx in
  one package): kernel/apploader.c loads them, shell/nativeapp.c is what they
  can call, the table is sdk/include/haven_abi.h (only ever add at its end).
  They run in the kernel's address space: no sandbox. sdk/README.md,
  sdk/hvbuild.py (clang, gcc or zig).
- bpkg is gone. `app` is app_shell_cmd() in shell/applib.c; a word that is an
  installed app runs it (applib_shell_word). pkg_music and pkg_calendar are
  what is left of shell/packages.c.
- Three kinds in the catalogue: python, native, firmware. Firmware goes to
  /FIRMWARE with its SHA-512 beside it; drivers/mt7902.c and usb/btusb.c take
  a file with their built-in hash or one applib_firmware_ok() knows.
- catalog.signed is the signature and the list in one file; the pair
  catalog.txt and catalog.sig stays for 0.9.19.
- Setup's page_apps() (shell/pxsetup.c) is a demo and installs nothing.
- Tests: tests/test_apploader.c, test_chess.c, test_pinball.c;
  harness/apps_0920.py, appcmd_0920.py, apptrust_0920.py in QEMU.
- Not tried on a real machine. Quake: left out, its data may not be passed on.

## v0.9.20, the clean-up part (23 Dec 2026)

- shell/desktop.c `moved[]`: every app that moved, and where to (a Settings
  page, a tab of System, Calculator's Convert, Event Log, Haven Code). Rows
  leave the registry in reg_trim(); reg_alias() keeps old pins, `open <app>`
  and searches working. The Classic look keeps all the old rows.
- shell/events.c Event Log, shell/diskutil.c Disk Utility (read only, on
  purpose), shell/convert.c Convert (tests/test_convert.c), hex view in
  shell/hcode.c (draw_hex; g_open_hex opens the next file as bytes).
- shell/traypanels.inc: the Bluetooth, Wi-Fi, sound and battery panels.
- Settings pages page_saver and page_updates in shell/settings.c.
- Icons: tools/make_apple_icons.py draws all 61, make_color_icons.py packs
  them. Kyan's pictures of 7 Dec are in tools/assets/kyan_icons.

## v0.9.19.7 (22 Dec 2026): the real Classic look

See changelogs/CHANGELOG-v0.9.19.7.md. Where things are:
- Classic look (style=classic, boot_is_classic()) is the v0.9.4.1 text
  desktop: shell/classic_ui.inc (themes, taskbar, frames; in ui.c),
  shell/classic_desk.inc (icons, Start, menus; in desktop.c),
  shell/classicapps.c (Dashboard, System Monitor, the title strip).
  reg_classic() renames and swaps app rows; DESK_CLASSIC is its icon list;
  pins live in FAVCLASS.CFG and DSKCLASS.CFG, the theme in CLASSIC.CFG.
- Apps with only a pixel version run on the stage under a title strip
  (classic_stage_begin, vga_stage_strip in drivers/wm_core.inc).
  app_only_px() in desktop.c decides which.
- highfb_null_guard() (kernel/highfb.c): page 0 is read-only with CR0.WP while
  an app is guarded. A write from the system outside an app is logged
  ("null pointer: the system wrote to") and let through, not a panic.
- Text Editor and Haven Code share one set of open files (shell/hcode.c), so
  only one task runs either: app_open_slot(), hcode_become_code().
- pxui_wake(slot) makes an app draw again without input.

## v0.9.19.6 (22 Dec 2026): fixes from the 0.9.19.5 screenshots

See changelogs/CHANGELOG-v0.9.19.6.md. Where things are:
- fat_scan_removable() (shell/fat32cmd.c) is what fs/usbvol.c uses for /USB:
  the block table as it stands, removable disks only. fat32_scan_volumes()
  calls blk_scan(), which sets up AHCI and ATA again; never call it from a
  draw loop. File Manager asks for /usb and /cd every two seconds.
- drivers/mouse.c mouse_take_left() counts presses and double clicks in the
  driver; pxui_poll() reads them.
- shell/boot_lang.c has one expression evaluator (parse_expr);
  tests/test_hlang.c runs real programs.
- login_shell() (shell/login.c): the password for mode=shell on an installed
  system. `repair` on the kernel line skips it; only the ISO's "Update
  installed system" entry has it.

## v0.9.19.5 (22 Dec 2026): the whole OS in the new style

See changelogs/CHANGELOG-v0.9.19.5.md. Where things are:
- shell/pxstage.c + include/pxstage.h: "the stage", the whole screen as one
  pixel canvas for what runs before or over the desktop: sign-in, lock
  (shell/login.c), setup (shell/pxsetup.c), the installer
  (shell/iso_installer_px.inc), idle screensaver (shell/pxsaver.c).
  stage_open() refuses in Classic look, without a framebuffer or without
  memory; the caller then runs its old text screen. Both must keep working.
- shell/pxdoc.c: Manual, User Guide, Terms and Privacy. shell/pxcon.c: a
  pixel console with scrollback (Python). shell/pxtools.c: Package Manager,
  ASCII Art, Hacker Mode, px_notice(). shell/retro.c app_retro_px().
- Haven Code (shell/hcode.c) runs .boot and .h programs through hooks in
  shell/boot_lang.c. BOOT IDE is registered only in Classic look.
- login.c signed_once: automatic sign-in happens once per power-on, so Lock
  stays locked.
- shell.c shell_run() guards each command: a crash returns to the prompt.
- QEMU harnesses that READ setup, sign-in, installer or app text need
  style=classic on the kernel line; the new screens have no text cells.
- Still text on purpose: the Terminal, Shell and Safe Mode, the kernel panic
  screen, the boot log, and everything in Classic look.

## v0.9.19.4 (22 Dec 2026): fixes from the HP

See changelogs/CHANGELOG-v0.9.19.4.md. Where things are:
- drivers/vga.c vga_panic_takeover(), called by isr_handler: window manager
  off, viewport and capture off, the boot console's cells on the screen.
- fs/esp.c: backups of a foreign \EFI\BOOT\BOOTX64.EFI are a stack,
  BOOTX64.HDB, .HD1 .. .HD9 (include/esp.h esp_backup_path). Install adds
  the next, uninstall restores the newest and leaves a foreign loader alone.
- MENU_MARK ("# menu N") in CFG_TEXT: raise N whenever CFG_TEXT changes, or
  installed systems keep the old menu. Entry 1 must stay Windows
  (default=1); tests/test_esp.c checks it. GRUB reads the menu before
  HavenDOS starts, so a refreshed menu shows on the SECOND start.
- vga_captured(): pagers ask it and never wait while output is captured.
- px_mono()/px_mono_w/px_mono_h (wm_core.inc, wm.h): fixed-width text in
  pixels from the console font. Use it for anything with columns.
- desktop_app_crashed_px() in shell/desktop.c: the app-crash screen.
- Address 0 is MAPPED on this kernel: null reads and writes do not fault.
- `bootmenu` rewrites the EFI menu by hand and says why it did or did not.
- kernel/main.c ends the boot splash before iso_install_wizard().
- Next, 0.9.19.5: everything still in text gets the new style (sign-in and
  lock, setup, legal, installer, ASCII Art, Retro PC, screensavers, Hacker
  Mode, Manual, Guide, Package Manager). Haven Code runs H programs and
  replaces BOOT IDE, which stays in Classic look only.

## v0.9.19.3 (22 Dec 2026): the rest made over

See changelogs/CHANGELOG-v0.9.19.3.md. Where things are:
- shell/pxreport.c: px_report(title, hint, gen) runs a command with its
  output captured (vga_capture) and shows it in a card. Used by PCI, USB,
  Boot Log, Self Test, Fortune (shell/apps_extra.c) and the Audit Log.
- shell/pxmore.c: Minefield (plays mines_model.c), Quiz (quiz_get() in
  shell/packages.c), Paint (320x200 colour-index canvas, BMP save), Hex
  Viewer (64 KB). Each *_px() returns 0 with no window.
- Reminders in pixels: app_todo_px() in shell/desktop.c, above app_todo.
- desktop.c app_made_over(fn): the one list of apps that get a pixel
  window. Classic look = cmdline style=classic (kernel/main.c
  boot_is_classic()) turns that list off, so every app runs its text code.
- Boot menus: fs/esp.c CFG_TEXT has Classic look + Shell only;
  esp_refresh_menu rewrites any HavenDOS menu without "style=classic", so
  updaters get them. fs/install.c s_wd_cfg (BIOS) too. ISO grub.cfg has
  Classic look as the LAST entry (harnesses count entries).
- desktop_run_app: notif_center opens notif_flyout_run(); app_power opens
  startmenu_power_menu() (pxmenu in the middle of the screen).
- Crash Tester: app_crashtest in shell/crashcmd.c; crash panic|reboot|
  hang|memory added. Icon "crashtest" in tools/make_apple_icons.py.
- Still own look: sign-in/lock screen. Text on purpose: BOOT IDE, ASCII
  Art, Retro PC, screensavers. No virtual desktops.

## v0.9.19.2 (21 Dec 2026): 0.9.19 complete

Kyan asked for what was left of 0.9.19 as one release with the App Library.
See changelogs/CHANGELOG-v0.9.19.2.md. Where things are:
- shell/pxgames.c: 2048, Tetris, Snake, Memory, Tic-Tac-Toe, Breakout,
  Pong in pixels, plus the shared frame include/pxgx.h (gx_begin, chips,
  banner, buttons, tabs). Each *_px() returns 0 with no window and the
  text game runs. Hooks are the first line of each text game.
- shell/apps2.c (end): Clock/Stopwatch/Timer (app_clock_px(tab)),
  Converter, Notes, Calendar in pixels. tests/test_games2.c defines
  HD_NO_PX, which turns the pixel code and hooks off.
- Night light: drivers/wm_core.inc nl_px/fb_row on the four ways pixels
  reach the screen (the mirror keeps true colours); vga_night_set(on,warm);
  Settings > Appearance row nt+4; applied in images_desktop_start.
- Windows+L: KEY_LOCK (0x1E2). The Windows key now sends KEY_SUPER on
  RELEASE when no other key went with it (drivers/keyboard.c, usb/hid.c).
- pxui_wait draws one more frame right after a click/key (redraw flag).
  KNOWN: in QEMU the File Manager still shows a click on a file only after
  the next input event; Settings does not have this. Not seen on hardware.
- Still text style: sign-in/lock screen, Reminders, Paint, Hex Viewer,
  hardware info apps, Quiz, Minefield. No virtual desktops yet.

## v0.9.19.1 (21 Dec 2026): the App Library

Kyan: "An App Library for community made apps"; he chose Python apps first
(native apps wait for the SDK and memory protection). See
changelogs/CHANGELOG-v0.9.19.1.md and apps/README.md. Where things are:
- Apps live in apps/<id>/ on main (app.json, main.py, icon.png). A PR is
  checked by .github/workflows/apps-catalog.yml; on main it runs
  tools/apps/build_catalog.py, signs catalog.txt with HAVENDOS_SIGN_KEY
  over "havendos-apps-v1\n" + catalog.txt, and force-pushes the branch
  apps-catalog (catalog.txt, catalog.sig, <id>-<ver>.hap, <id>.png).
  Serial = build time; HavenDOS refuses a lower one (APPS/SERIAL).
  APPS/SOURCE overrides the URL (the harness uses it).
- shell/applib.c: the app (Discover/Installed/Updates), fetch + verify,
  .hap install (HAP1, "F <size> <name>" + bytes, "E"), APPS/<id>/APP.INF,
  Start entries through 32 appreg slots (desktop_apps_changed), icons
  through wm_icon_register (wm_core.inc rticon: a 128 px master, sizes
  made on first use).
- Python: third_party/micropython/port/modhaven.c is the `haven` module
  (sandbox: haven_resolve/data_path). havendos_port.c keeps up to 4
  interpreters (pyinst_t), swapped with py_park/py_unpark around every
  task switch point. After changing modhaven.c, regenerate genhdr with
  tools/vendor_micropython.py.
- Test: harness/applib_0919.py (builds a test-key catalogue; the ISO must
  be built with its --key-header, see the file). 12/12 on 32 and 64-bit.
- An empty private repo MGKFN/HavenDOS-Apps was made early on and is not
  used; Kyan can delete it.
- Next: let apps declare more permissions, a "report app" path, native
  apps with the 0.9.20 SDK.

## v0.9.19 "Aphrodite" (21 Dec 2026): the desktop, premium

Kyan asked for every app in the new style, Apple-like icons, a new Alt+Tab,
the installer centred, wallpapers, DPI, copy-paste/Discord, faster Wi-Fi
(changelogs/CHANGELOG-v0.9.19.md). Where things are:
- Icons: tools/assets/coloricons/<id>.png (256 RGBA squircles; Kyan's own
  kept), tools/make_apple_icons.py draws missing ones (Material Symbols),
  tools/make_color_icons.py packs 128 px BGRA, filtered + zlib, into
  include/icons_color.h; wm_core.inc cicon_at() decodes and area-scales,
  cached per size.
- Pixel apps (CHF_PIXEL in desktop.c app_run_inline): Settings keeps its
  page code; in a window put/row/info are recorded (g_se, row idx = Up/Down
  number) and render_px() paints them. Files app_files_px, Calculator
  app_calc_px (64-bit fixed point), Text Editor = hcode g_notepad, System
  sysapp.c app_system_px (same recording trick) + Tasks tab. A pixel loop
  must not memset(&in) and then read in.key (0, not -1): that spun System.
- Alt+Tab: taskswitch.c switcher_px. Scale: vga.c vga_set_ui_scale,
  cfg ui_scale, main.c boot_ui_scale (125 % at >= 1600x900).
- Start search: startmenu.c V_SET/V_FILE entries, desktop_find_files
  (runs once typing pauses 250 ms), desktop_open_path.
- Studio Light = theme 13 (base count 14; legacy_map shifted). Wallpapers
  6-9 new, Bloom default once (cfg wall_set).
- Wi-Fi: wifimgr .wifichan + mt7902_scan_quick; join_from_scan.
- Not done (0.9.19.x): games/small apps/sign-in still text style, night
  light, lock screen, virtual desktops, second screen, translations. Also
  from another thread's screenshots: 2048 board past its window, Converter
  last line over the help bar, maybe Retro PC switching the desktop to
  Haven colours.
- Nothing of 0.9.19 tested on the HP yet.

## v0.9.18.12 (21 Dec 2026): radio no longer freezes

- Branch radio-connect-timeout (04a7362, music thread): tlsb_close sends
  close_notify without waiting (br_sslio_close hung on endless streams),
  http_stream_open has a 20 s deadline, tlsb_recv_nb for stream reads.
  https harnesses need the test-CA build (see their headers).
- Bluetooth (bt-on-quiet): FUNC_CTRL status only logged, as Linux does on 79xx.
  `bt start` CONFIRMED on the HP 21 Dec (BT 5.2, 28:2E:89:66:02:89); `bt scan`
  finds many devices. Next: pairing.
## v0.9.18.11 (21 Dec 2026): Realtek combo stick, the right interface

The friend's stick on 0.9.18.10: `wifi start` listed 0BDA:C820 (an ID we
know) as class E0, 3 endpoints, then "No Realtek RTL8821CU adapter". It is
the Wi-Fi + Bluetooth combo: interfaces 0/1 are Bluetooth (E0), Wi-Fi is a
class FF interface further on (Linux matches 0xff/0xff/0xff). find_card()
claimed interface 0 and saw one bulk OUT. Now it surveys the configuration
(usb_survey_config), takes the first alt-0 class-FF interface with 3+
endpoints (rtwu_pick_iface, unit-tested), claims it beside Bluetooth (or
re-selects the configuration with only it if that does not fit), and logs
"rtw: ... Wi-Fi on interface N". Still not past this point on hardware.

## v0.9.18.10 (20 Dec 2026): smooth pointer, music during copies

- Branch smooth-pointer-copies (4eddc2e, music thread): wm_core.inc keeps a
  pointer-free copy of the screen (a move restores 16x16: 6 us vs 7.6 ms in
  QEMU); fs/blkdev.c calls snd_busy_decode() after each sector so a long `cp`
  can't drain the 2 s FIFO. radio_09188 now 14/14 here (was 12/13), pointer
  5/5, test_sound 39/39.

## v0.9.18.9 (20 Dec 2026): three threads combined (Kyan asked for one release)

- Menus and the X button (branch fix-menus-and-close-button, e6c06d0): menus
  close on an outside click, right-click elsewhere moves the menu, X no longer
  opens Start. harness/menus_09188.py 8/8.
- Music without stutters + internet radio (branch music-radio-smooth, 2538f10):
  timer-fed HDA from a 2 s decoded buffer, `radio` and Music > Radio.
  test_sound floor fixed to 34 (the branch said 35 but has 34 checks).
  harness/radio_09188.py: 12/13 here, the "no underrun during an 8 MB copy"
  check fails in this container on the music branch alone too (220-327
  underruns while the capture shows no gap).
- Tethering (usb/ethernet.c): after 3 failed sends in a row the interface is
  claimed again (bring_up -> SET_INTERFACE alt 1) and the frame retried, max 5
  times; DHCP failure text shows the USB error. HP 20 Dec: link up, every DHCP
  send -1. Cause unknown; asked for `save usb eth` + `save dmesg`.

## v0.9.18.8 (20 Dec 2026): home Wi-Fi, Realtek driver CD

- MT7902 (drivers/mt7902.c): a failed join is undone like Linux -- roc_abort()
  (UNI_ROC_ABORT tag 1, token 1, dbdc 0xff), bss_join_(0), sta_rec_remove().
  The ROC is also given back after a successful join and in leave(). Before,
  the card stayed on the router's channel: at Kyan's grandma's (Ziggo) every
  later scan took 6.8 s and heard only ch 10-11.
- join_common tries up to 3 routers with the SSID: 5 GHz first when rssi >= -70,
  then strongest; moves on only on no answer (rc -5 auth/ROC, -4 assoc).
- remember_scan(): BSSes heard in the last 2 min are appended to g_bss after
  the printed list, "(heard N s ago)". wifimgr tries each saved name once.
- Realtek: eject of the driver CD (0bda:1a2b) goes through msc_eject_usb()
  (usb/msc.c owns the interface), waits 9 s. No adapter: rtwu_list_usb() lists
  every USB device (wlan.c none(), rtwu_start, rtwu_probe).
- NOT confirmed on hardware: HP at grandma's, friend's 8821CU (no `usb -vv` yet).
  Open: "layout: Settings drew 20280 cells outside 90x24" on the HP.

## v0.9.18.7 (18 Dec 2026): Realtek RTL8821CU USB Wi-Fi

For Kyan's friend's desktop (i3-12100F, GT 710, "Realtek 8821CU Wireless
LAN 802.11ac USB NIC"). drivers/rtw8821cu.c is a port of Linux rtw88
(rtw8821c + usb.c + mac.c + fw.c, used under its BSD-3 option): USB
vendor-request register access (0x4e0 reg_sec after always-on writes),
power sequences, efuse, firmware download through reserved pages + DDMA
(rtw8821c_fw.bin built in with .incbin, licence in firmware/realtek/),
MAC init, radio tables (include/rtw8821c_table.h, generated by
tools/make_rtw8821c_table.py from rtw88's rtw8821c_table.c), H2C, wifi-only
coex, channels and efuse TX power. Own MLME (probe/auth/assoc), WPA2-PSK
4-way and rekeys, software CCMP (BearSSL), legacy rates <=54 Mb/s from
RSSI, 20 MHz. CD mode 0bda:1a2b ejected with SCSI CBWs. drivers/wlan.c
picks MT7902 or Realtek for the shell/Settings/wifimgr/startmenu (wlan_*).
tests/test_rtw8821cu.c: 105 checks, register model + WPA2 router.
NOT on hardware yet: docs/REALTEK-WIFI-HARDWARE-TEST.md is the friend's
test. Endpoint map follows rqpn_table_8821c (3 OUT: BE data on the 3rd).

## v0.9.18.6 (16 Dec 2026): trackpad polling, Bluetooth empty reads

HP `save` files on 0.9.18.5: C10 + HWP on, kpoll tasks 3%, busy 69%.
Cause (by reasoning, not yet measured): i2c_hid_poll ran every wait-loop
turn (~1 ms), each a full report over 400 kHz I2C. Now every 6 ms while
active, 16 ms when idle 250 ms; `kpoll` shows trackpad reads and CPU.
BT: the MT7902 answers C0/01/0x30 with 64 zero bytes when empty; only
0xE4 counts (test_bt simulates it). Battery dirty re-read min 5 s.

## v0.9.18.5 (16 Dec 2026): `>` captures everything, `save`

vga_capture() in drivers/vga.c sends every vga_putchar() to the shell's
pipe buffer while a pipe's first stage or a redirect runs, so commands that
print with vga_printf (irq, power, kpoll) can be piped and saved. `save
<command>` writes to /USB/<cmd>-HHMMSS.txt (current folder without a FAT32
stick). Kyan uses `edit /USB/x.txt` and `cp` to the stick for school;
both confirmed working on the HP.

## v0.9.18.4 (16 Dec 2026): deep idle, Speed Shift, CPU per task

HP on 0.9.18.3: EC fixed (0 timeouts, ACPI 2.8%), but 45-55% busy and
fans always on, also before ACPI. kernel/cpuidle.c: MWAIT with the deepest
C-state CPUID leaf 5 lists (Intel only; C1 if the APIC timer is the tick
and there is no ARAT), ECX=0 (QEMU #GPs on ECX=1). HWP on with EPP 0x80.
Boot options nomwait, nohwp. `kpoll` has a CPU column (since last run);
`irq` shows rest state and Speed Shift. Untested on the HP.

## v0.9.18.3 (15 Dec 2026): battery icon came and went on the HP

Notify 0x81 cleared "present" and the re-read ran through a failing EC.
Now g_ec_fails counts every failed EC access; any _STA/_BIX/_BST/_PSR/_LID
answer computed while it moved is dropped (last good value kept), and
"not present" must be seen twice. EC queries only when SCI_EVT is set.

## v0.9.18.2 (15 Dec 2026): the HP's embedded controller

On 0.9.18.1 the HP sat at 80%+ CPU with ACPI on: `power` showed 507 EC
timeouts and 435 firmware events (each a _Qxx that notifies the battery).
EC waits are now 20 ms max (were ~100 ms), stale output bytes are flushed
before each transaction, the EC rests 5 s after 3 failures in a row,
battery events re-read at most every 2 s, and power_work waits 20x its
own cost after a slow round. `power` shows wait failures and ACPI cost.
Confirmed on the HP in 0.9.18.1: the APIC timer takes over (PIT stopped).

## FOR A NEW CHAT: READ THIS FIRST

**0.9.18.1 (15 Dec): HP facts from 0.9.18.** With ACPI on, the HP's 8254 PIT
stops (firmware clock-gates it on entering ACPI mode): no IRQ0, hlt only woke
on keys. kernel/msi.c lapic_timer_takeover() checks 30 ms of TSC for PIT ticks
after uacpi_initialize and after GPE setup; if none, the LAPIC timer (TSC-
calibrated, divide 16, periodic, vector 0x57 = last MSI slot, PIC IRQ0 masked)
gives the 1 kHz tick; pit_set_rate reprograms it. Boot options `pitstop` (mask
IRQ0 to act out the HP) and `apictimer` (force it). On the HP: MSI works (xHCI
492, Wi-Fi 1456 interrupts). Bluetooth: chip 7902, ROM 8A00, firmware 3
sections; WMT answers were one behind (something queued on the control pipe
before the first command) -> wmt_drain + skip other-op answers + klog each.
0.9.17/0.9.17.1 updaters parse "x64-0.9.18" as version 64 (pick the beta).

**0.9.18 "Hypnos" (15 Dec): power, speed and Bluetooth step 1.** Kyan chose
(card) to release now with Bluetooth in stages: step 1 (firmware, on, scan)
here; 2 pairing, 3 mice/keyboards (HID, HOGP), 4 headphones (A2DP/SBC) in
0.9.18.x, each confirmed on the HP first.
- ACPI: uACPI vendored in third_party/uacpi (commit f685f42d), built into
  libuacpi.a by both Makefiles. kernel/acpi_host.c = the uACPI kernel API,
  polled and single-threaded (SCI handler run from the "power" kpoll client,
  never IRQ 9). kernel/power.c: EC (ECDT or PNP0C09 _CRS ports, 0x80/0x81/0x84,
  _Qxx), battery PNP0C0A (_BIX/_BIF/_BST), charger ACPI0003, lid PNP0C0D,
  power button (fixed event + PNP0C0C + Intel HID 0xCE notify). `noacpi`.
- shell/powermgr.c: s2idle sleep (LPS0 _DSM 3/4/5/6, backlight, mute,
  wifimgr_sleep, vga_blank in the text console, PIT 100 Hz, hlt), wakes on
  lid/power key/any key, then desktop_lock_screen. Requests are acted on in
  idle waits only (kpoll idle hook, ui_idle, keyboard_waitchar, shell line
  reader; weak symbol so test suites link). Battery warnings 20/10/5 %.
  Tray battery item in shell/taskbar.c; Start power flyout has Sleep.
- fs/safeboot.c + fs/esp.c: markers /boot/try1..3; ESP grub.cfg boots
  havendos.bak with rollback=auto when try3 exists; esp_refresh_menu()
  rewrites a HavenDOS-written ESP menu once at boot (old one kept as
  /EFI/HAVENDOS/grub.old). BIOS installs: markers harmless (no `test`).
- kernel/msi.c: local APIC on (LINT0 ExtINT kept), MSI and MSI-X (QEMU's
  qemu-xhci is MSI-X only), vectors 0x50-0x57. xHCI gated polling with
  20-miss fallback (xhci_gate_report); MT7902 Wi-Fi MSI acks only.
- usb/btusb.c: MT7902 BT (0E8D:1EDE): WMT firmware download per btmtk.c
  (FC6F out, vendor C0/01 val 0x30 in), EP reset opt, func on, HCI init,
  inquiry + LE scan, remote names. /FIRMWARE/MT7902BT.BIN from the release
  (firmware/mediatek/BT_RAM_CODE_MT7902_1_1_hdr.bin, sha 4f53b5e0...).
  tests/test_bt.c simulates the card (36 checks).
- QEMU: harness/power_0918.py (SSDT battery/charger/lid via -acpitable,
  needs iasl) 10/10 on 32-bit and x64. Nothing of this run on the HP yet.

**0.9.17.2 (15 Dec): the 64-bit beta uses RAM above 4 GB.** Kyan confirmed
0.9.17.1-x64 live on the HP (desktop, Terminal, sound; mouse "way smoother",
drawing "a bit slower", boot slower -- booted from Ventoy USB, so not a fair
comparison; asked for `perf bench` photos of both). kernel/hmem.c: memory-map
regions above 4 GB (hmem_note_region, from MB1/MB2 parsing) are identity-mapped
with 2 MB pages in PDPT entries 4-63 (static hi_pd, 64 GB ceiling) and handed
out in 64 KB chunks. ONLY CPU-only buffers go there: pmm_alloc_big/pmm_free_big
(= pmm_alloc_contig on 32-bit), used by drivers/wm_core.inc for window surfaces,
glyph tables, wallpaper. Never give a high pointer to a device: ahci run_cmd now
refuses one. pmm_total/free_blocks include high memory on x64
(pmm_low_*_blocks = below 4 GB). QEMU -m 8G: PMM 3071 MB + 5120 MB above 4 GB,
`mem` 8 GB, desktop + perf bench fine. fs/update.c: same version but other
arch (man.arch vs HAVENDOS_ARCH_BITS) = an update ("Switch kernels"), also in
upd_check (cmp forced to 1). Kyan chose (card) to switch his NVMe install via
`update channel beta` + `update` rather than a second install (installer
refuses a 2nd HavenDOS per disk: INSTADD_E_ALREADY, same HAVENDOS label). Next for 64-bit: heap/ramfs above 4 GB
would need their DMA users audited first.

**64-bit beta (15 Dec).** Kyan: "make an 64 bit test version and publish that as
beta so we have an real beta path". Started now instead of January (roadmap's
"64-bit dev channel"), on the **Beta** channel rather than "dev".
- `make x64` (or `make -f Makefile.x64`): build64/havendos64.elf and
  HavenDOS-<ver>-x64-beta.iso, from the same source. Makefile.srcs holds the one
  source list both Makefiles use. 32-bit build and `make test` are unchanged.
- boot/boot64.S: Multiboot 32-bit entry -> long-mode check -> PML4/PDPT/4 PDs of
  2 MB pages identity-mapping 0-4 GB (boot_pd) -> EFER.LME -> 64-bit GDT -> SSE
  on -> kernel_main(edi, esi). Linked at 1 MB, -mcmodel=small -mno-red-zone, so
  every pointer still fits the uint32_t the tree stores addresses in (heap and
  DMA are below 4 GB). highfb.c's PAE path reuses boot_pd for windows above 4 GB.
- `#ifdef __x86_64__` versions of: idt.c (16-byte gates, 15 pushes, fxsave
  around the C handler, iretq), task.c (switch saves rbx rbp r12-r15 rflags),
  appguard.c (8-slot jump buffer), kpoll_asm.h, pit.c, crashcmd.c, main.c sgdt.
  version.h: on x86_64 CHANNEL_ID 20 "Beta (64-bit)", HAVENDOS_ARCH_BITS 64.
- Updater: manifests may say `arch=x86_64` (refused without long mode). Tags
  `x64-<ver>` are the 64-bit line: fs/update_net.c takes them only when the
  system follows Beta (or below) AND the CPU has long mode (ver_wants_x64);
  Stable systems skip them, and pre-beta updaters read "x64-..." as no version.
  This reaches 32-bit installs only from the next Stable release.
- .github/workflows/beta-x64.yml: on every push to main, if `x64-<ver>` has no
  release, builds, runs harness/x64_smoke.py (QEMU), publishes a PRE-release
  (never Latest): ISO, update.inf (CH20, arch=x86_64, signed), havendos.elf.
  release.yml now leaves x64- pre-releases alone.
- Any harness runs against the beta with HAVENDOS_QEMU=qemu-system-x86_64.
  QEMU results: sound_0917 22/22, retro386 7/7, python_0910 15/15,
  uefi_dualboot all passed (install beside Windows + boot the disk),
  x64_smoke 4/4. appguard_boot 14/19 and mouse_apps 4/14 fail the SAME checks
  on the 32-bit 0.9.17.1 ISO (those harnesses are out of date).
- Found by the beta, fixed for both: drivers/keyboard.c's poll ran with
  interrupts on, so IRQ1 could take a byte between the poll's status and data
  reads and the poll read it again (first letter of a line doubled).
- Not done yet: RAM above 4 GB (still the 32-bit 4 GB map), one ISO with both
  kernels, not tested on a real machine.


**0.9.17.1 (15 Dec).** Sound WORKS on the HP (Kyan). His MP3 stick is GPT with a
200 MB ESP first and a 29 GB FAT32 data partition: usbvol took the first FAT32 volume
(the ESP). `find()` in fs/usbvol.c now prefers non-ESP, then the biggest. Wi-Fi on
0.9.17: drops once (not every 30 s); `dmesg | grep wifi` asked for.

**0.9.17 "Orpheus" (14 Dec), sound.** Roadmap milestone 0.9.17, all seven items,
built and checked in QEMU only (`harness/sound_0917.py` 22/22: the guest's audio is
captured to WAV and checked by frequency; `make test` with three new suites).
- **drivers/hda.c**: Intel HD Audio. Class 04/03, or Intel 04/01 / 04/80 with a memory
  BAR (the HP's 8086:51C8 is cAVS/SOF class 04/01; its legacy HDA registers are used
  the way Linux's dsp_driver=1 does). BAR above 4 GB via highfb_map_io. Intel: TCSEL and
  DEVC NOSNOOP cleared. CORB/RIRB with RINTCTL on (QEMU stops answering after RINTCNT
  responses otherwise), immediate-command fallback. The codec walk (host-tested in
  tests/test_hda.c) finds analog output pins (line out, speaker, HP), BFS to a DAC
  through mixers/selectors, unmutes at 0 dB, pin ctl 0x40 (+0x80 HP), EAPD. One output
  stream (tag 1), 48 kHz 16-bit stereo, 1 s ring, BDL of 4. Jack sense (F09) moves
  speaker <-> headphones (hda_service, ~2x a second).
- **kernel/sound.c**: the mixer ("sound" kpoll client, 10 ms): fills 250 ms ahead of the
  card's position, zeroes what was played (a stall is a gap, not a repeat), one stream
  (player, any rate, resampled) + 8 effect voices (new ones mixed 10 ms ahead).
  Volume v^2 in software, mute, system sounds on/off saved in config (snd_volume,
  snd_muted, snd_system). Volume keys (E0 30/2E/20) -> snd_volume_step (toast + tick).
- **usb/uaudio.c + xHCI isochronous OUT** (`iso_out`/`iso_queued` ops, one stream per
  controller, 256-TRB ring, SIA, IOC every 4th, watchdog). UAC1 only, 48 kHz 16-bit
  stereo setting required, no feedback endpoint (async devices may slip a ms now and
  then), no mic. Probed once a second from snd_work; a new output is selected.
  In QEMU (usb-audio on qemu-xhci) 5 of 6 harness runs played cleanly; one stayed
  silent although the headset was found -- not reproduced since (`ONLY_USB=1
  python3 harness/sound_0917.py` runs just that part and prints `sound` on failure).
- **shell/player.c** (queue, MP3 via kernel/mp3.c = minimp3 CC0 with NO_SIMD on x87,
  WAV 8/16/24/32/float/extensible, ID3v2 tags; files read whole, max 48 MB),
  **shell/music.c** (the Music app), `play`, `sound` (shell/soundcmd.c), Settings > Sound,
  the quick panel's Volume/Output rows.
- **fs/cdvol.c**: /CD, read only. A USB CD drive first (usb/msc.c now keeps type 05 and
  subclass 02), then the IDE/ATAPI one. ISO 9660 + Joliet. Audio CD tracks as
  Track01.wav... (READ TOC + READ CD, ATAPI only). AHCI ATAPI is not read yet.
- **Ask for (HP):** `update`, then `sound` and `sound pins` (photo), `sound test`, the
  volume keys, an MP3 from a USB stick in Music, headphones in and out. If silent: does
  `sound` name 8086:51C8 and a codec (Realtek ALC?), and do `sound pins` show a speaker
  path? The HP may need its DSP firmware (SOF) for speakers on some models; legacy HDA
  is the bet. Also still open from 0.9.16.x: the Wi-Fi beacon-loss fix on the HP.


**0.9.16.2 (14 Dec), bug fixes:** `|` is a pipe (only ' . ' was), `dmesg` works in a pipe (klog_line_text), pipe
buffers are 64 KB, scan diagnostics are logged only when a scan finds nothing.
The release workflow now turns every older pre-release into a full release
(GitHub refuses release edits from the Claude session itself, 403).
Known: lspci (and other commands that draw straight to the screen) ignore a pipe.

**Every release is Stable from 14 Dec 2026** (Kyan: "from now on everything is
stable release"). include/version.h has HAVENDOS_CHANNEL_ID 50 / "Stable", so the
Release workflow publishes as a full release and marks it Latest. All earlier
GitHub pre-releases were switched to full releases too.

**0.9.16.1 (13 Dec).** The HP on 0.9.16 confirmed that tethering starts by itself
and saved networks auto-join and reconnect, but Wi-Fi dropped ~30 s after every
join on the firmware's beacon-loss event (0x13) with the router at -39 dBm.
That event is now only a hint: the driver ARPs the router over Wi-Fi once a
second and drops only after 8 asks with nothing back (`g_bcn_check` in
drivers/mt7902.c). Still to look at: dmesg showed "layout: Settings drew 6240
cell(s) outside its 90x24 console" on the HP; not reproduced in QEMU (no card).

**0.9.16 "Aeolus" (13 Dec), Wi-Fi for everyone.** On top of 0.9.15.24, which the HP
confirmed (HTTPS wget, Discord live over Wi-Fi). What the HP showed on 13 Dec, and what
0.9.16 does about it:
- **After ~10 min nothing came back** (5379 frames out, all ACKed, ping timed out): the
  router changed keys. `eapol_connected()` in drivers/mt7902.c answers a group key
  handshake (1/2 -> install GTK -> 2/2) and a new 4-way (PTK from the PMK kept in
  `g_pmk` while connected), both answers encrypted. Decrypted EAPOL is no longer passed
  to the stack as data. `mt7902_service()` (kpoll, 1 s) also declares the link lost on
  deauth/disassoc, the firmware's BSS_BEACON_LOSS (eid 0x13), 48 non-ACKed data frames,
  or 20 s of sending with nothing received; shell/wifimgr.c then rejoins.
- **Second `wifi start` -> "BAR0 ... could not be mapped"**: highfb windows ran out
  (one per probe). BAR0 is mapped once per boot now.
- **Tethering still needed `pair` + `ifconfig dhcp`**: net_dhcp_work() treats any
  non-FALLBACK address source as done. `at_take_network()` in shell/paircmd.c makes the
  phone's NIC active, clears the address, sets FALLBACK and resets the DHCP retry.
  Locked phone: 40 tries (2 min) with a notification; a refused session retried 5x.
- New: shell/wifimgr.c (saved networks as PMKs in `.wifinets`, hex; auto-join kpoll
  client "wifi", backoff 5 s..5 min; `wifimgr_busy()` keeps it off `wifi` and Settings),
  Settings > Wi-Fi (S_WIFI), the quick panel's Wi-Fi row (-> `settings_next("wifi")`),
  `wifi disconnect|connect|saved|forget|auto|fast|rate|help`, data at the card's rates
  (no FIX_RATE; back to fixed after 16 non-ACKs), 802.11n (HT cap + WMM in the assoc
  request, STA_REC_HT, WTBL_HT, phymode GN/AN) with a retry without HT if association
  (-4) or DHCP (-3) fails, remembered per BSSID for the boot. `g_jb` is now a copy
  (a scan while connected re-sorted g_bss under it). test_mt7902 121.
- **Ask for (HP):** see the test steps in the 0.9.16 thread: `update`, `wifi join`
  once, reboot -> joins by itself; leave it 30+ min and `wifi status` (new keys
  count); Settings > Wi-Fi; `wifi disconnect` / `wifi connect`; iPhone plugged in with
  no commands (`pair auto`, `dmesg | grep tether` if not).
- Left for 0.9.16.x: the tray icon showing signal strength; HT40/VHT; WPA3.


**0.9.15.24 (12 Dec, ~19:40):** `wifi sizes` on the HP: 64..1400 all came back, 17/17 ACKed,
1516-byte frames in. Cause of "send failed": wifi_send() returned the LENGTH, tcp_send() tested
`!= 0`. Netdev contract is <0 = failure. Fixed both (wifi returns 0; tcp `< 0`). test_mt7902 86.
**Ask for:** `wget http://example.com` and `wget https://example.com` on Wi-Fi. If HTTPS works,
Kyan wants the new chat (0.9.16 work) -- bundle + handoff.

**0.9.15.23 (12 Dec, evening), on top of the state below:**
- **Wi-Fi on 0.9.15.22, HP photo:** joined, DHCP 192.168.2.14. `wget https` -> "the secure
  connection failed"; `wget http` -> "send failed" (connect worked, the GET was never ACKed).
  `wifi status`: 14 sent, 160 received, 0 A-MSDU, 0 not decrypted, 0 joined, **biggest frame
  575 bytes**. So big frames never reach ring 2 at all; the pieces theory is out too.
  - 0.9.15.23 adds `wifi sizes` (echoes to the router, 64..1400 bytes; `icmp_ping_size()` in
    net/icmp.c), `wifi status` lines for data-frame TX status (ACKed / not), an RX size
    histogram and MIB SDR3 FCS errors (MIB+0x698 >> 16, as mt792x_regs.h).
  - Header-translated frames (RXD2 bit 13; MDP_DCR0 RX_HDR_TRANS_EN is set in mac_init) were
    dropped as g_fdrop[3]. When connected they now go to `on_data_hdrtrans()` as Ethernet.
  - **Ask for:** a `wifi sizes` photo and a `wifi status` photo. Leads if big echoes are LOST:
    the AP sends RTS above a threshold and we never answer CTS; or something in RX filtering
    by length. Linux sources are reachable with curl from raw.githubusercontent.com.
- **USB hot-plug walks only the changed port** (`usb_enumerate_ports()` in usb/core.c,
  `usb_rescan_ports()` in usb/hotplug.c). Entries keep their index; `usb_dev_t::gen` is new
  and unique per attach. NIC/mux/lockdown are dropped only if their entry was on a changed
  port (`usbnet_uses_any`, `usbmux_dev_index`). A hub on a changed port falls back to
  `usb_rescan_all()`. `usb_device_count()` is now the table length; it can have holes
  (`usb_device_live()` counts valid ones) -- every walker already skips !valid.
- **Automatic tethering:** shell/paircmd.c `pair_auto_work()`, a 50 ms kpoll client
  (registered in kernel/main.c beside usb_kpoll_register). New plug-in (by gen): stored
  record -> StartSession (+TLS, failure ignored) -> `net_dhcp_retry_reset()`; no record ->
  DevicePublicKey, two keygens one step per tick, Pair, re-sent every 3 s while Pending (2
  min), save, session. Notifications via `notif_push`. `pair` sets `g_pair_busy`; `pair auto`
  prints the state. Kyan asked for this (12 Dec, "Tethering should work OOB").
- Kyan also asked (12 Dec): every release goes to GitHub so `update` works. The Release
  workflow publishes on a push to main with a new version.

**State on 12 Dec 2026 (end of the Wi-Fi chat):**
- **THE PLAN NOW: HavenDOS 1.0 on 13 March 2027.** `docs/roadmap/ROADMAP-1.0.md`, generated from
  `docs/roadmap/plan_1_0.py` by `tools/roadmap_sync.py` (`--github` = milestones + issues, made once,
  matched by title). This replaces RM1005's dates up to 1.0.
  - 0.9.16 Wi-Fi for everyone (12–24 Dec)
  - 0.9.17 Sound (to 9 Jan)
  - 0.9.18 Store + DOOM (to 23 Jan)
  - 0.9.19 Haven Office (to 6 Feb)
  - 0.9.20 Daily use, then the freeze (20 Feb)
  - RC1 21 Feb, RC2 1 Mar, RC3 8 Mar
  - 1.0 on 13 Mar
  - 64-bit runs alongside on a `dev` channel and never blocks 1.0
  - If time runs out, the cut order is in the plan.
- **Wi-Fi (MT7902) WORKS on the HP since 0.9.15.19.** It joined WPA2, got 192.168.2.14 by DHCP, and
  `ping 1.1.1.1` answered 4/4.
  - HTTPS failed on 0.9.15.19. 0.9.15.20 handles A-MSDU pieces, which is the likely cause.
  - **0.9.15.21 on the HP, 12 Dec:** `wget https://example.com` still failed with "the secure
    connection failed". `wifi status` showed 26 frames sent, 206 received, 0 in A-MSDU pieces and
    0 not decrypted, so A-MSDU was NOT the cause.
  - **0.9.15.22** joins frames the card delivers in PIECES. Above MAX_RX_LEN (1536) a frame spans
    several descriptors, and only the last one has LAST_SEC0. This is how mt76_dma_rx_process works
    (rx_head + frags). Before the fix, every full-size TCP segment was cut short.
    `wifi status` now prints how many frames were joined and the biggest frame size.
  - **Ask for:** `wget https://example.com`, `wget http://example.com` (TLS vs TCP), and a
    `wifi status` photo.
- **0.9.16 work, in order:**
  - `wifi disconnect`
  - group rekey (EAPOL 1/2 with a new GTK)
  - firmware rate control for data (no FIX_RATE)
  - the Settings Wi-Fi page, quick-settings toggle, saved networks and auto-join
    (store the password only on the install, never in logs)
- **SECURITY:** Kyan once typed his Wi-Fi password into the chat. Never put it in files, commits,
  docs or memory.
- **The browser demo** (0.9.15.21) is live at techhavenstudios.com/products/havendos/demo/.
  - Rebuild it for each release with `python3 tools/webdemo/build_webdemo.py OUT`; the saved state
    only fits that exact ISO.
  - Kyan uploads the folder himself.
- **GitHub from this environment:** the REST API works (milestones, issues). Releases cannot be
  edited directly. Notes come from `changelogs/CHANGELOG-v<ver>.md` through CI; to refresh the notes
  of an existing release, run the workflow by hand with
  `gh api repos/MGKFN/HavenDOS/actions/workflows/<file>/dispatches -f ref=main`.

- **The plan is THS-RM-1005 REV E** (`docs/roadmap/HavenDOS-Roadmap-RM1005.pdf`,
  built from `docs/rm1005/`). It lays out every release from here to
  29H2. THS-RM-1004 (`docs/rm1004/`) still holds the numbering standard
  (its sections 1–11).
- **Kyan is testing 0.9.6.5 on the HP now.** The checklist is
  RM-1005 section 6 and `docs/MOUSE-AND-MONITOR-HARDWARE-TEST.md`.
  Expect photos:
  - windows: minimize, full screen and Alt+Enter, X, the taskbar chips,
    Start;
  - the mouse in Settings (from the Start menu and from the right-click
    menu), two-finger scrolling, the USB wheel;
  - the monitor scaled, not the fallback (`dmesg | grep monitor`);
    unplugging and replugging it;
  - from 0.9.6, still waiting: Alt+Tab on the USB keyboard, `migrate`,
    `resolution` on the panel.
- **What the photos lead to:** 0.9.6.6 and later for what they show,
  fixes only, made on **main**. Then **0.9.7** (~24 Nov): the new
  versioning in the updater (RM-1005 section 7), plus Retro PC.
- **Retro PC is finished on the branch `emu86`, not on main.** It is
  exception E-1 (RM-1005 section 3), decided by Kyan on 17 Nov: it lands
  with 0.9.7 and never in a 0.9.6.N. To make 0.9.7, merge `emu86` into
  main first (rebase it if 0.9.6.N commits came in between), then fold
  `changelogs/next/0.9.7-retro-pc.md` into `CHANGELOG-v0.9.7.md` and
  delete it. See the section "ON THE BRANCH emu86" below.
- **Kyan has more old builds** (K-DOS, KOS, early HavenDOS). When he
  sends them they go in `archive/retro/` with a line in `IMAGES.txt`.
  That is content, allowed in any release by E-1; emulator features
  (graphics modes, sound, a DOS) are not.
- **Decided 16 Nov:** update over the internet moves into **0.9.8**,
  after the new TLS. It installs only a signed `update.inf`, and the
  ESP, USB and CD updates stay. Seven questions are open (RM-1005
  section 21), among them who generates the signing key.
- **The fixes-only rule was bent twice** (0.9.6.3 and 0.9.6.5), each
  time by Kyan's decision. From 0.9.7 it holds again unless he decides
  otherwise.
- **Standing rules:**
  - push every version to GitHub;
  - hand over a bundle zip (`python3 tools/make_release_bundle.py`);
  - diagnose from photos and never ask for a downgrade;
  - make failures explain themselves on screen;
  - documents like RM-1005 use the retro THS house style.
- **Careful:** `tests/test_chrome.c` is the desktop bars' 58-check suite.
  The window layout suite is `tests/test_window.c`. Don't create a file
  without checking it isn't already there.

## 0.9.15.22 (12 Dec) — WI-FI: FRAMES IN PIECES
0.9.15.21 on the HP: HTTPS still "the secure connection failed"; `wifi status` 26 sent, 206 received,
0 A-MSDU, 0 not decrypted. Small packets work, big ones don't. rxd_next() took every descriptor for a
whole frame, but past MAX_RX_LEN (MDP_DCR1/DMA_DCR0 = 1536, as Linux) the card spreads a frame over
several descriptors with LAST_SEC0 only on the last (mt76: q->rx_head + skb frags). Now joined (up to
4 pieces, g_rxjoin); rxd_done() returns every piece. Sim delivers a 1500-byte frame in 600-byte pieces:
85/85. wifi status: "Big frames joined from pieces: N; biggest frame X bytes" -- if N stays 0 and X
stays < 1536, the cause is elsewhere (then: TCP over Wi-Fi with `wget http://`, MSS, retransmits).

## 0.9.15.21 (11 Dec) — THE BROWSER DEMO (v86)
Kyan wants a HavenDOS demo on techhavenstudios.com, PC + phone; picked: the REAL OS in v86 (x86 in wasm).
- tools/webdemo/: index.html (page), build_webdemo.py OUT (demo ISO + v86 + SeaBIOS + headless boot in
  Playwright -> save_state at the desktop -> state.bin.zst ~3 MB + poster.png), README.txt (upload to
  /products/havendos/demo/, needs application/wasm + byte ranges). Rebuild the folder every release: the
  state only fits that exact ISO/BIOS/memory (128 MB, vga 16 MB).
- kernel: `demo` cmdline (implies live, no setup wizard, autologin guest; boot_is_demo() is WEAK in
  mouse.c/login.c because host suites link those files alone).
- drivers/mouse.c: VMware absolute pointer (port 0x5658, cmds 10/39/40/41), polled from mouse_sync();
  PS/2 movement ignored while on; probed only with demo or CPUID hypervisor bit.
- Wi-Fi status at this point: 0.9.15.19 online on the HP (ping ok); 0.9.15.20 (A-MSDU) awaiting HTTPS test.

## 0.9.15.20 (11 Dec) — WI-FI: A-MSDU, AND A REAL `wifi status`
0.9.15.19 ON THE HP: ONLINE. DHCP 192.168.2.14 (router .254), ping 1.1.1.1 4/4 at 15 ms. TXD7 was the TX bug.
But HTTPS: "the secure connection failed". Cause found: big answers come as A-MSDU; the card splits them
(MDP_DCR0 DAMSDU_EN) into one frame per piece = QoS header (QoS bit 7 / RXD4 bits 1:0), 2 pad bytes, then
DA SA LEN + LLC. on_data_frame wanted LLC right after the header -> dropped every piece. Now parsed (with/without
the pad, sim covers it); RX queue 16 -> 64. `wifi status` now prints the connection (ssid, bssid, ch, IP,
counters incl. A-MSDU) instead of re-probing a card in use. Sim 84/84.

## 0.9.15.19 (11 Dec) — WI-FI: TXD7 FOR DATA FRAMES
HP photo of 0.9.15.18 (18:25, `wifi join 01` -> 82:83:94:98:3A:E3 ch 108, AID 8): connected; DHCP sent 4, got 24
back, 0 not decrypted => RX + keys WORK. No DHCP answer => TX of protected data suspected. Found: Linux on PCIe
(mt76_is_mmio) sets TXD7 TYPE (21:20) / SUB_TYPE (19:16) for every 802.11-format frame; we left TXD7 = 0. Now set;
sim checks it. Diagnostics: came back to-us/group, ARP/IPv4/DHCP-server counts; TXS also taken from ring 0.
If still no answer: compare the rest of TXD for data (TID, no FIX_RATE for unicast data with RA), consider 802.3
TX (HDR_FORMAT 802_3 + WTBL hdr_trans) as Linux actually uses (SUPPORTS_TX_ENCAP_OFFLOAD).

## 0.9.15.18 (11 Dec) — WI-FI: KEYS WERE BEING DISABLED
HP photo of 0.9.15.17 (11 Dec 18:08): connected (msg 3 on try 1), DHCP 2 sent / 0 back / 9 not decrypted, all
"group, sec 0 CM, key id 1" even with the GTK on entries 19 and 1. Root cause: install_key() put 1 in
sta_rec_sec.add -- Linux puts mac80211's enum set_key_cmd there, SET_KEY = 0, DISABLE_KEY = 1. So no key was ever
installed (PTK nor GTK). Fixed to 0; sim now flags add != 0. Also net_set_ip(0,0,0) before Wi-Fi DHCP (a failed
run kept the iPhone tether's 172.20.10.8). Keep: unicast DHCP flag, GTK on 19 and 1, PTK last.

## 0.9.15.17 (10 Dec) — WI-FI: UNICAST DHCP, GTK ON THE AP ENTRY TOO
HP photo of 0.9.15.16 (14:02, 8A:83:94:98:3A:E4 ch 1, AID 27): msg 2 x3 then msg 3 OK, connected; PBKDF2 3 ms;
DHCP: sent 2, got 0, 14 not decrypted -- all "group, sec 0 CM, key id 1" (keys: PTK entry 1, GTK id 1 on 19).
=> the card matches group frames to an entry without key 1 (probably by TA = router -> entry 1).
Changes: dhcp_set_broadcast_flag() in net/dhcp.c (Wi-Fi clears the BOOTP broadcast flag for its DHCP so the
answer is unicast, PTK); GTK installed on 19 AND on 1 (key id 1), PTK on 1 last. Next photo decides: unicast
decrypts? group with key on entry 1 decrypts? If group still CM: look at mt7921 group RX (BSS info, MUAR, RCA).

## 0.9.15.16 (10 Dec) — WI-FI: NOTHING DECRYPTED
HP photos 13:41-13:45: two fails at msg 3 (router repeated msg 1 x3; password confirmed correct by Kyan --
plain 18 ASCII chars; was on 82:83:94:98:74:4A, an extender), then 13:45 CONNECTED on 82:83:94:98:3A:E3 ch 108
AID 13 but DHCP: "sent 2 frames, got 0 back, 7 not decrypted". DHCP uses the broadcast flag -> OFFER is group
(GTK). Fix: WCID_BSS = 19 (Linux MT792x_WTBL_RESERVED - vif idx) for uni_add_dev BASIC bmc_tx_wlan_idx/sta_idx,
bss_join, sta_rec_bss, and the GTK install (was 0). Diagnostics: first 4 undecrypted frames (group/unicast, SEC_MODE,
CM/CLM/ICV, CCMP key id) + where keys went. Also: password length + PBKDF2 ms printed; after PBKDF2 pump 30 ms and
answer the newest msg 1 (replay counter); after msg 3 arrives absorb 20 ms more.
NOTE: Kyan posted his Wi-Fi password in chat -- never put it in files/docs/commits.

## 0.9.15.15 (10 Dec) — WI-FI STEP 5: DATA PATH + DHCP
HP photo of 0.9.15.14 (13:23): CONNECTED WITH WPA2 (5 GHz BSSID 82:83:94:98:3A:E3 ch 108, AID 22; msg 3 MIC good,
GTK received, msg 4 sent). TXS: "no TX status from the card" (TXS not delivered -- maybe needs a different ring
or TXD5 bits; open). Step 4 DONE.
Step 5: NET_BUS_WIFI (4) in netdev.h + netdev_preferred list; WIFI_OPS (send/recv/mac/link) registered after the
handshake (go_online), netdev_set_active, dhcp_request() called and the address printed. TX: Ethernet -> fc 08 41
(ToDS|Protected), A1 BSSID A2 us A3 DA, LLC/SNAP + EtherType; TXD3 PROTECT_FRAME (card does CCMP, no IV space
-- mt7921_set_key sets no IV flags). RX (on_data_frame via g_join_sink): FromDS data from our BSSID to us or group;
protected frames kept only if RXD1 SEC_MODE != 0 and !CM/CLM/ICV_ERR (IV+MIC stripped by hw); QoS (+2) and HTC
(+4) headers; LLC/SNAP -> DA(A1) SA(A3) type payload; 16-slot queue; recv() pumps both rings. Rekey EAPOL kept
in g_eapol_buf (group rekey not yet answered!). Scan while connected saves/restores the sink.
NEXT: Kyan's photo of DHCP; then `wifi status/disconnect`, group rekey (msg 1/2 of group handshake), rate
control (non-fixed rate / HT), Settings page (list, password, Connect/Forget, auto-join), then audio/MP3/DOOM.

## 0.9.15.14 (10 Dec) — WI-FI: NO MESSAGE 3 (diagnostics)
HP photo of 0.9.15.13 (13:08): joined again (AID 26, ch 1), msg1 008A, PBKDF2 done, msg2 sent, "No message 3
came". Either data TX doesn't reach the air, or the router rejected msg2 (password / content). PTK derivation
now cross-checked against Python hmac (test). Added: TXD5 PID|TX_STATUS_HOST on every frame, PKT_TYPE_TXS (0)
parsed in on_frame_ (entries of 8 dwords after 2; ACK error bits s0[18:16], PID s3[31:24]) -> "message 2 (try n):
the router ACKed it / no ACK / queue timeout"; counts msg1 repeats; re-derives PTK on a new ANonce;
sta_rec_bss(): Linux's sta_update(NULL, ASSOC) = wcid 0, muar 0x0e, WTBL only (generic peer=BSSID, rx, hdr_trans).
Reading the next photo: ACKed + msg1 repeats -> MIC/password/content; no ACK or no TXS -> data TX path (TXD for
data frames, queue, wcid/WTBL state); queue timeout -> never transmitted.

## 0.9.15.13 (10 Dec) — WI-FI STEP 4b: WPA2 HANDSHAKE
HP photo of 0.9.15.11 (11:46): `wifi join KPN Steven en Kirsten` -> BSSID 8A:83:94:98:3A:E4 ch 1 -44 dBm,
authenticated, associated AID 16, EAPOL 1 key info 008A ANonce E12423D3... -> 4a WORKS FIRST TRY.
4b: shell prompts Password (stars) when mt7902_net_security()==WPA2; handshake(): wpa_pmk (PBKDF2-SHA1 4096,
BearSSL HMAC), wpa_ptk (PRF-384), msg2 info 010a with SNonce + the exact RSN IE from assoc (g_rsn_ie), MIC =
HMAC-SHA1(KCK)[:16]; msg3 MIC check (wrong password = mismatch... but real routers just go silent after msg2),
GTK KDE unwrapped with KEK (wpa_unwrap RFC 3394); msg4 info 030a; then install_key(): UNI STA_REC_UPDATE with
STA_REC_KEY_V2 (tag 17, len 44, cipher 5 CCMP) -- TK on wcid 1 (muar 0), GTK on wcid 0 (muar 0x0e).
EAPOL frames: data fc 08 01 ToDS, LLC 888e, TX q AC_BE, fixed rate, wcid 1, unprotected.
Test links libbearssl.a (-no-pie); sim router does a real handshake; 802.11 PBKDF2 vector + RFC 3394 vector. 74/74.
NEXT step 5: data path -- TX 802.11 data (QoS? we're non-WMM legacy) with PROTECT_FRAME (hw CCMP), RX of
protected frames (hw decrypt; check RXD for decrypted / hdr_trans), hook into netdev so DHCP/ARP/IP run over it.

## 0.9.15.12 (10 Dec) — BIGGER DISKS
Kyan's wishlist (10 Dec): real sound (HD Audio), MP3 from USB/CD/big disks, polish, "some GPU work", real DOOM,
and "bigger disk support -- all of them". This release: usb/msc.c READ CAPACITY(16) when RC10 says 0xFFFFFFFF,
READ(16)/WRITE(16) when blocks > 2^32 (m->big, rw_cdb()), 64-bit read-ahead positions; QEMU 3 TB usb-storage
with FAT32 at LBA 5368709120 reads/writes (checked with mtools on the host). fat32.c stamps entries from the
RTC via weak fat32_now() (drivers/rtc.c). test_msc 130 (huge-disk sim). NOT done: data volume on the rest of a
big install disk (32 GB cap by design), exFAT write, 4K-sector USB writes.
Wi-Fi 0.9.15.11 (`wifi join`) is waiting for Kyan's HP photo.

## 0.9.15.11 (10 Dec) — WI-FI STEP 4a: JOIN
HP photo of 0.9.15.10 (11:11): wifi scan lists 22 networks (Kyan's: "KPN Steven en Kirsten", ch 108 -42 dBm and
ch 11; KPN229D36_ExtraWiFi5G/2G; WPA2 mostly, one WPA3). Beacons arrive as r0 t7 f1 (forwarded on ring 0).
Step 3 DONE. Kyan wants Wi-Fi in Settings later (after join + DHCP work): list, password box, Connect/Forget,
quick-settings toggle, auto-join at boot.
New `wifi join <ssid|n>` (mt7902_join): STA_REC_UPDATE (UNI 0x03: BASIC conn INFRA_AP, PHY, RA legacy, STATE,
WTBL{GENERIC,RX,HDR_TRANS no_rx_trans}) wcid 1 -> UNI ROC 0x27 JOIN (grant = UNI event 0x27 with option&2) ->
auth (TX ring 0: TXD 32 B + hw TXP 32 B, frame in own buffer, q ALTX0, FIX_RATE = lowest basic) -> assoc req
(router's own rate IEs, RSN CCMP/PSK, group as router) -> uni_add_bss BASIC+QBSS (bssid, conn_state 0) + RLM ->
STA_REC state 2 with AID -> wait EAPOL 1/4 (data frame, LLC 888e, unprotected). Legacy rates only (no HT IE).
bss_t now keeps rates IEs, beacon interval, cap, RSN group, PSK AKM, DTIM. klog_format accepts %02x.
Sim: router answers auth (ring 2), assoc (forwarded ring 0), sends EAPOL 1; ROC grant; 65/65.
NEXT 4b: PBKDF2-SHA1(passphrase, ssid, 4096) -> PMK; PRF-512 -> PTK; msg 2 with RSN IE + MIC (HMAC-SHA1);
msg 3: verify MIC, unwrap GTK (AES key unwrap); msg 4; install PTK (pairwise) + GTK via STA_REC_KEY_V2 / sec key;
then EAPOL TX as data (q AC_BE, not fixed rate? mac80211 sends EAPOL at min rate: FIX_RATE fine).

## 0.9.15.10 (9 Dec, night) — TOUR BUGS
Screenshot tour (QEMU, 235 shots, every app + all 148 commands; harness in /home/claude/tour, not in repo) found:
selftest http_strerror(TLS) stale check (fixed: non-empty), panic header 80-col (fixed: vga_cols()), live strip
on pixel desktop drew RAM/up (fixed: only the LIVE warning when vga_wm_on()). cppcheck --enable=warning over
kernel/drivers/fs/usb/net/shell/emu: 31 hits, all others false positives (string-bounded loops, crashcmd, guarded
GRUB stub, games2 guarded). OPEN: desktop text strip bleeds over the bottom pixel rows of pixel windows (Discord)
on desktop redraw -- compositor must clip text cells under CHF_PIXEL windows.
Kyan asked for "interrupts for everything": NOT done blind. Polled today: keyboard? (IRQ1 yes), mouse IRQ12 off
(polled 8042), xHCI/UHCI polled, e1000/rtl8139 polled, NVMe/AHCI polled, MT7902 polled. Plan: one driver per
release with an HP test each -- start with e1000/MT7902 MSI, then xHCI event ring IRQ.

## 0.9.15.9 (9 Dec, night) — WI-FI SCAN, THIRD TRY (frame kinds)
HP photo of 0.9.15.8 (21:55): "Scan done after 842 ms: 4 frames heard, 0 networks. Card's report: 32 channels
done, 16 beacons (0 at 2.4 GHz, 0 at 5 GHz), state 7, country --; channel:beacons 1:5 4:1 5:1 6:1 8:1 11:3 40:1 108:3;
air ring index 0 -> 4, interrupt status C000001 -> C000005, wake-RX 0; Frames came in, but none was a beacon."
=> RF + scan request WORK. Hand-over fails: 4 frames on ring 2, none parsed as beacon/probe-resp.
Changes: on_frame_(b,len,ring) accepts PKT_TYPE 2, 8, and 7 with flag (d0[19:16]) == 1 (mt7921_queue_rx_skb
renames that NORMAL_MCU); the scan loop feeds such packets from ring 0 too. Prints "frames by kind",
"left out: short / not a frame / FCS-band / data(802.3) / cut short / not a beacon", first 6 frame summaries
(ring, type, flag, rxd len/dma len, groups d1[15:11], 802.11 offset, fc bytes), and ring-0 event ids.
NEXT from the photo: if they're type 2 with fc != 80/50 -> header offset wrong (group bits / G5 size / pad);
if not type 2 -> what kind; if beacons dropped by the MAC -> RX filter (MCU set_rxfilter / RFCR, DROP_OTHER_BSS).

## 0.9.15.8 (9 Dec, evening) — WI-FI SCAN, SECOND TRY (diagnostics)
HP photo of 0.9.15.7 (18:05): wifi start fine again (MAC 28:2E:89:66:02:88); wifi scan: "Radio set up"
(every EXT/UNI command answered), "Scan done after 844 ms: 0 frames heard, 0 networks".
Too fast for a real passive scan, and nothing on ring 2. Changes: scan req now channel_type 4 with
32 channels (1-13 band 1, 36..140 band 2) at offset 160; the SCAN_DONE body (mt76_connac_hw_scan_done:
complete_channel_num@4, state@5, beacon_scan_num@8, alpha2@17, channel_num[64]@20,
beacon_probe_num[64]@212, beacon_2g@340, beacon_5g@344) is printed as "Card's report" +
"channel:beacons"; "air ring index A -> B, interrupt status X -> Y, wake-RX signals N";
MT_MCU_CMD (WFDMA0+0x1f0) read+written back in rxd_drain (Linux acks it in the irq tasklet).
SUSPECTS still not done vs Linux: no rate/tx power tables (CE SET_RATE_TX_POWER), no CLC load, no LED,
no fw log; data RX ring assumed 2 (MT_RX_DATA_RING_BASE 0x520). If "beacons" > 0 but ring idx
unchanged -> RX data path; if 0 channels -> request/domain; if channels but 0 beacons -> RF/power.

## 0.9.15.7 (9 Dec, evening) — WI-FI STEP 3: `wifi scan` (passive)
HP photo of 0.9.15.6 `wifi start` (17:49): reset ok (11), DMA on, host own ok, ready (state 1),
patch 8A108A10 section 0 119168 -> 900000, RAM ____000000 regions 0-2 (414608 -> 918400,
287696 -> 2015C00, 10768 -> 404400), firmware running YES (state 3), MAC 28:2E:89:66:02:88,
1 other message. `wifi firmware` afterwards: both files "already here, checked".
NEW wifi scan (drivers/mt7902.c "step 3"): scan_prepare once per start: EXT 0x21 EFUSE_BUFFER_MODE
{0,1,0,0}; mac_init regs (MDP 0xf000/4, TMAC 0x21000/0xa1000+0xf4, RMAC 0x21400/0xa1400+0x3c4/
0x380, MIB 0x24800/0xa4800+4, WF_DMA 0x21e00/0xa1e00, WTBLOFF 0x23400/0xa3400+8); EXT 0x46
MAC_INIT_CTRL {1,0}; CE 0x0f SET_CHAN_DOMAIN "NL" 2.4 1-13 + 5 GHz 36-140 (>=52 flags 0x0a),
no wait; EXT 0x4e SET_RX_PATH (76 bytes, ch1, nss from NIC cap TLV 8); CE 0x0a RX filter
fif=bit31|bit6, no wait; UNI 0x01 DEV_INFO (omac 0, tag 0 len 12, active, MAC) + UNI 0x02 BSS_INFO
basic (len 32, conn_type 0x10001, conn_state 1). UNI header = 48 bytes: len@32, cid(16)@34,
pkt 0xa0@37, seq@39, option 7@43. EXT: cid 0xed, ext@41, set_query 1, ext_ack@43=1.
Scan: CE 0x03, 1186-byte req (passive, wildcard, version 1, SPLIT_SCAN bit5, bssid@1110 ff),
no wait; beacons on RX ring 2 (0xd4520, static 64 x 2 KB, also drained inside every mcu() wait);
RXD: d0 len|type<<27 (2 = frame), d1 groups (b11 G1 16B, b12 G2 8B, b13 G3 8B RCPI0 in 2nd word,
b15 G5), d2 b13 hdr_trans skip, HDR_OFFSET b15:14 x2, d3 ch b15:8; rssi = (rcpi-220)/2.
Done = MCU event eid (byte 28) 0x0d on ring 0, else 15 s.
Bug the sim caught before shipping: RSN pairwise count is at v[6], not v[8].
tests/test_mt7902.c: 49/49 (sim answers EXT/UNI, sends beacons + a data + an 802.3 frame).
NEXT: Kyan: `wifi start` then `wifi scan` -> photo. Then step 4 (join): needs TX data path
(TXD for mgmt frames on TX ring 0), sta_rec/bss_info UNI updates, auth/assoc frames, then
EAPOL 4-way (PBKDF2-SHA1 PMK, PTK, MIC) + key install (sta_key). First open network.

## 0.9.15.6 (9 Dec, evening) — WI-FI STEP 2: FIRMWARE INTO THE MT7902
HP photo of 0.9.15.5 `wifi`: found 2:0.0 class 2/80, BAR0 0x60_00000000 (64-bit, paged in),
LPCTL 0, firmware own ok, driver own ok (1 try), chip 7902 rev 0 bound F0, ASIC 79020000,
firmware state 1 (powered, not ready). `wifi reset` photo not sent (not needed).
NEW: `wifi firmware` (download from github.com/MGKFN/HavenDOS/releases/download/v<ver>/, SHA-256
compiled in, saved as /FIRMWARE/MT7902PA.BIN + MT7902RA.BIN) and `wifi start` (probe+reset,
dma_setup, SWDEF_MODE=0, host own via 0x18060010, L0s off, NIC_POWER_CTRL, patch: sem(0x10)
-> PATCH_START(0x05) 0x900000 119168 mode 0x80000009 -> scatter 4 KB on ring 16 -> FINISH(0x07)
-> sem release (expect 3); RAM: 4 regions, #3 NON_DL, region 0 override 0x918400; TARGET_
ADDRESS_LEN(0x01) + scatter each; FW_START(0x02) {1, 0x918400}; poll CONN_ON_MISC&3==3;
GET_NIC_CAPAB (0x8a, CE) TLV 7 = MAC).
MCU message = 64-byte header (txd0 len|CMD<<23|0x20<<25, txd1 bit31|1<<16, len-32, pq_id 0x8000,
cid, 0xa0, set_query 1(CE)/3, seq 1..15) + payload on TX ring 15. Answers on RX ring 0: type
(byte3>>3) 7/8 with byte 29 == seq; status byte at 32; body after 36. Rings: TX 0xd4300+16n,
RX 0xd4500+16n, desc {buf0, ctrl(SD_LEN0<<16, LAST_SEC0 b30, DMA_DONE b31), buf1, info}.
N_TX 16, N_RX 64 x 2 KB, static (identity-mapped). Polling, no IRQs.
firmware/mediatek/: the two .bin (from hmtheboy154/mt7902 == OnlineLearningTutorials copy;
patch built 20251212, hw/sw 0x8a108a10; RAM ____000000 20251212032127) + LICENCE.mediatek
(Redistributable-mediatek text). release.yml attaches them and COMPARES with git.kernel.org
linux-firmware (mismatch = error, unreachable = warning) -- check that step's log.
tests/test_mt7902.c: simulated MCU, 37/37, built -m32 (pointers are DMA addresses).
NEXT: Kyan runs `ifconfig` (tether), `wifi firmware`, `wifi start` -> photo. Then step 3: scan
(MCU_CE_CMD? hw_scan via mt76_connac_mcu_hw_scan, events MCU_EVENT_SCAN_DONE + beacons on
the data RX ring -> needs RX data ring 2 (MT_RX_DATA_RING_BASE 0x520) and RXD parsing).

## 0.9.15.5 (9 Dec) — WI-FI STEP 1: `wifi` (MT7902 14C3:7902)
Kyan: Discord works (0.9.15.4 still to be tested by him). Asked how big the kernel gets with
the SDK + all of Discord, and to start on the MT7902 Wi-Fi (Linux 7.1 supports it in mt7921).
SIZE (measured 0.9.15.4): ELF 9.15 MB = ~4.6 MB kernel + a second full copy embedded for the
installer (fs/install.o) -> every KB of code costs 2 KB of file. Biggest: drivers/vga.o 1.39 MB
(fonts), fs/esp.o 0.97 MB (GRUB EFI), retro 0.28, tls_bear 0.18; discord.o only 52 KB. Update
buffer 32 MB. Rough estimates given: rest of Discord ~0.2 MB + voice ~0.5 MB; SDK loader ~50 KB
in-kernel, tcc+libc ~0.5 MB, make ~0.1 MB; Wi-Fi driver ~0.15 MB + ~1 MB firmware as FILES.
Advice: after the app loader, ship Discord/compiler as apps on disk, not in the kernel.
drivers/mt7902.c (reference: Linux mt76/mt7921 pci.c, mt792x_core.c, mt792x_dma.c, regs):
BAR0 1 MB (highfb_map_io if >4G), LPCTL 0x7c060010 -> BAR 0xe0010 (SET_OWN b0, CLR_OWN b1,
OWN_SYNC b2), fw_own then drv_own (10 x 50 ms), L1 remap: 0xfe24c[15:0] = addr>>16, read
0x40000+(addr&0xffff); CHIPID 0x70010200, REV 0x70010204, CONN_ON_MISC 0x7c0600f0 -> 0xe00f0;
`wifi reset` = WFSYS 0x18000140 b0 low 50 ms, high, poll b4 INIT_DONE 500 ms.
tests/test_mt7902.c: a simulated chip (17/17, in make test). Shell: `wifi` in shell.c next to
acpi; cmddb entry (CDB_HW). Firmware download from this container is BLOCKED (git.kernel.org,
gitlab 403): step 2 should have the Release workflow fetch WIFI_MT7902_patch_mcu_1_1_hdr.bin and
WIFI_RAM_CODE_MT7902_1.bin from linux-firmware and ship them as files (ESP or /FIRMWARE).
NEXT: Kyan's photo of `wifi` then `wifi reset` on the HP; then step 2 (WFDMA rings: MT7902 uses
MCU-WM TXQ 15, no MCU_WA ring, bigger RX ring 0 -- see mt7921_dma_init; FW download: patch sem,
regions, start).

## 0.9.15.4 (8 Dec, evening) — DISCORD: ICONS, PICTURES, SCROLLING, PROFILE/LOG OUT
Kyan on 0.9.15.3: "It works but I can't scroll in server lists no profile logout nth no
icons for servers no images". Also asked to port the real Discord (Electron) -- answered:
impossible (needs Chromium+Node on 64-bit Linux/Windows), and no help for the ToS question.
shell/discord.c "pictures" section: dimg_t cache (48, ~12 MB, LRU by g_img_frame),
img_get(url) marks wanted when drawn, img_pump() fetches ONE in the idle loop (>=150 ms
idle), png_decode; IM_FAIL remembered; network error (st<0) pauses fetching 60 s.
URLs: <cdn>/icons/<g>/<hash>.png?size=64, <cdn>/avatars/<u>/<hash>.png?size=64,
attachments/embeds: proxy_url + format=png&width=W&height=H (max 400x300) -- PNG only,
no JPEG/WebP decoder. cdn= in DISCORD.CFG (default https://cdn.discordapp.com).
img_draw(): scaled + rounded-corner mask into vga_wm_canvas, clipped by clip_set().
draw_all rewritten: rail + channel list scroll (g_rail_off/g_side_off px, wheel routed by
pointer x), server tooltips, profile panel (hit kind 4) -> pxui_menu above the panel:
Online/Idle/DND/Invisible (op 3 + status= in cfg, IDENTIFY presence uses it), Change
account, Log out (dialog, POST /auth/logout for user tokens, forget all, back to QR).
Avatars + grouped runs of messages; pictures under the text.
shell/pxui.c: pxui_poll takes mouse_take_clicks() so a whole click between polls is seen
(edges >5 s old dropped); pxui_menu_ counts a release only after a press inside it.
TESTS: harness/discord_ui_09154.py 10/10 (mock: 24 servers, 30 channels, PNG CDN),
discord_gw_09153.py 12/12 (now sets cdn=), windows_099 14/14, hcode_0913 10/10, make test.
NOT tested on the HP or against discord.com. Unknowns there: whether media.discordapp.net
answers format=png for every picture (a failure shows "[the picture would not load]" and
logs to dmesg), and how long a cdn TLS handshake holds the UI on the HP.
NEXT: Kyan's HP run (QR login, live, pictures); then step 2 of the plan (replies, edit/
delete own, reactions, threads, pins, mentions into the bell).

## 0.9.15.3 (8 Dec) — DISCORD GATEWAY: LIVE MESSAGES (step 1 of the plan below, DONE)
shell/discord.c "the gateway" section: gw_start/gw_stop/gw_tick (called from the idle loop,
never blocks except ws_open on (re)connect), gw_dispatch: READY (session_id,
resume_gateway_url, user.id, presences), READY_SUPPLEMENTAL merged_presences.friends,
RESUMED, PRESENCE_UPDATE, GUILD_CREATE, MESSAGE_CREATE/UPDATE/DELETE, TYPING_START,
CHANNEL_CREATE (DM). Heartbeat with jitter, zombie = no ACK before next beat -> drop+resume.
op 7 / 9 handled; close 4004 + 4010-4014 final (4014 on a bot retries w/o privileged
intents). ws_shutdown(4000) keeps the session, 1000 on leaving the app. Backoff 2..60 s;
resume URL failing twice -> fresh IDENTIFY at gw= (DISCORD.CFG, default
wss://gateway.discord.gg/?v=10&encoding=json). Users send no intents; bots 55553.
UI: unread pips/mention badges (g_unr, cleared in load_messages), presence dots (g_pres),
"X is typing...", "(edited)", Live dot or a short note; toasts on DM/mention. No REST
polling while live; send_msg appends the POST answer, msg_append dedupes the echo by id.
READY buffer: kmalloc 2 MB, halving to 192 KB; ws_truncated() -> klog. klog "discord: ..."
for every connect/close/READY (dmesg | grep discord).
net/tls_bear.c: THREE slots keyed by fd (TLSB_E_BUSY when full), tlsb_open_count();
tlsb_close on a dead conn waits 1 s, not 15. net/ws.c: ws_close_code, ws_truncated,
ws_shutdown(code).
TESTS: harness/discord_gw_09153.py 12/12 (plain) and 12/12 with MOCK_TLS=/tmp/hd_https
against an ISO built with `make_ca_roots.py --extra /tmp/hd_https/ca.pem` (certs:
https_0912.py --make-certs) -- the two-TLS-at-once case. Put real roots back after.
Build box needs: gcc-multilib, grub-*-bin, xorriso, mtools, dosfstools, exfatprogs,
exfat-fuse, gdisk, qemu-system-x86, python websockets>=13, cryptography, opencv.
If make regenerates tests/update_fixture.inc on a box without exfat-fuse it fails: touch it.
NOT tested against discord.com or on the HP. A user READY is unknown in size; it is fine
if truncated (guilds/channels still come from REST).
NEXT: Kyan's real QR login photo (0.9.15.2) and a first live run on the HP; then step 2:
replies, edit/delete own, reactions (:name: n), threads, pins, mentions into the bell.

## 0.9.15.2 (7 Dec, night) — DISCORD QR LOGIN (DONE; the plan below was carried out)
net/ws.c (WebSocket, ws:// and wss://; ws_poll never blocks: tlsb_pending/tcp_rx_avail),
shell/qr.c (+ tests/test_qr.c, hashes pinned to codes OpenCV decoded), tlsb_entropy().
discord.c qr_login(): BearSSL keygen 2048 (fast enough in QEMU), SPKI DER by hand, OAEP
SHA-256; sends {"op":"nonce_proof","nonce": base64url(decrypted)} -- Discord's v2 wants
the nonce itself, not the old sha256 "proof". Fingerprint checked against our own key.
Ticket -> POST {api}/users/@me/remote-auth/login (no Authorization) -> encrypted_token.
Captcha in the answer -> a message (never attempted). harness/discord_mock.py plays the
RA gateway on ws://:8766 (RA_SCAN_S / RA_OK_S seconds for the "phone"); DISCORD.CFG
ra=ws://10.0.2.2:8766/?v=2. UNTESTED against discord.com (sandbox cannot reach it):
the real login POST may want more headers (X-Super-Properties?) -- check Kyan's photo.
NEXT: the gateway (live messages) over net/ws.c -- step 1 of the plan below.

## 0.9.15.1 (7 Dec, evening) — KYAN'S ICONS, SMALLER TASKBAR, DISCORD
- Colour icons: tools/assets/coloricons/<app id>.png (Kyan's set, 256 px) ->
  tools/make_color_icons.py -> include/icons_color.h (ARGB, 16/24/32/48). px_icon()
  draws one in place of the family icon of the same name; wm_icon_find returns
  ICON_COUNT+i for a colour-only one (discord). Some of his icons (Photos, Settings,
  Trash, folder, Calendar) look like Apple's -- he was told; swap the PNG if needed.
- Taskbar: vga_wm_bar_rows wants 1.25x title (1 row on the HP); tb_isz()/tb_cell().
- Wallpaper row in Settings > Appearance (wall_step); `wallpapers` hidden from the
  Start menu (startmenu.c menu_hidden).
- wm_flush_cur_: surface windows blit changed row bands, not one bounding box.
- shell/discord.c: REST only (http_request in net/http.c). Bot or user token,
  auto-detected (Bot first, then raw; cfg kind=). Home = DMs (/users/@me/channels) +
  friends (/users/@me/relationships), POST /users/@me/channels opens a DM.
  harness/discord_mock.py is a plain-HTTP stand-in (api= in DISCORD.CFG). NEVER
  tried against discord.com (the sandbox cannot reach it): BearSSL + GTS roots
  should do it.
- NEXT CHAT STARTS HERE (Kyan, 7 Dec 21:27: "QR CODE fuck yeh"): Discord before the SDK.
  He has no second computer and an iPhone cannot show its token, so: LOG IN WITH A QR
  CODE, like Discord's desktop app (remote auth v2), then live messages. Pieces:
  a. WebSocket client over TLS (client frames masked; text, ping/pong, close).
  b. RSA-2048 key pair (BearSSL keygen, our DRBG), public key as SPKI DER base64;
     RSA-OAEP-SHA256 decrypt; SHA-256; base64 and base64url.
  c. QR encoder (byte mode, ECC M, version 4-6 for ~66 bytes), drawn big in the app.
  d. Protocol: wss://remote-auth-gateway.discord.gg/?v=2 WITH "Origin: https://discord.com".
     <- hello{heartbeat_interval}; -> init{encoded_public_key};
     <- nonce_proof{encrypted_nonce}; -> nonce_proof{proof = base64url(sha256(nonce)), no =};
     <- pending_remote_init{fingerprint}: QR of https://discord.com/ra/<fingerprint>;
     -> heartbeat every interval (<- heartbeat_ack);
     <- pending_ticket{encrypted_user_payload}: "id:discrim:avatar:username" -> "Hi <name>, tap Yes";
     <- pending_login{ticket}: POST /api/v9/users/@me/remote-auth/login {"ticket"} ->
        {"encrypted_token"} -> decrypt -> the token, saved as kind=user;  <- cancel: start over.
     If the login answers with captcha_key, say so (do not try to solve captchas).
  e. Test with a Python stand-in (cryptography + websockets) over ws://10.0.2.2, and check
     the QR with an OpenCV decode of a screenshot. Then the gateway (step 1 below).
- KYAN WANTS A FULL DISCORD PORT ("every feature"). Plan, in this order:
  1. Gateway: WebSocket over TLS (wss://gateway.discord.gg/?v=10&encoding=json, no
     compression), IDENTIFY, heartbeats; live MESSAGE_CREATE/UPDATE/DELETE, typing,
     presence (real online dots), unread marks, READY gives guilds+DMs in one go.
  2. Replies, edit, delete, reactions (shown as :name: n), threads, pins, @mentions
     and notifications into the bell.
  3. Pictures: avatars, emoji (Twemoji PNGs), attachments -- kernel/png.c exists;
     ask the CDN for ?format=png; a JPEG decoder is needed for photos.
  4. Uploads (multipart), server/channel settings, profiles, search.
  5. Voice last: UDP + xsalsa20/aead encryption, Opus decode/encode, and an audio
     driver for the HP's HDA codec (only AC97 exists). Each step a release.

## 0.9.15 "Chronos" (7 Dec) — KYAN'S DESKTOP WISHLIST; SDK MOVES TO 0.9.16
Project doc claude/havendos-desktop-wishlist-2026-12-07.md has his 14 items. Done:
shell/taskbar.c rewritten (TI_START TH mark, TI_PIN with open dot/accent line via
desktop_tbpin_slot, icon-only TI_WIN, TI_QUICK, TI_CLOCK time over dd-mm-yyyy);
vga_wm_bar_rows() (>=1.5x title, <=4 rows). startmenu.c: clock_flyout_run (calendar),
quick_flyout_run (brightness, mem, cpu_busy_pct, storage, uptime, System monitor).
ui.c: no top bar under the WM (row 0 = wallpaper pattern). kernel/acpi.c: FADT via RSDP
or multiboot mmap regions 3/4, \_S5 from DSDT AML, SLP_TYP+SLP_EN; `acpi` command;
machine_poweroff tries it first. drivers/backlight.c: CNP+ PCH PWM 0xC8250/54/58 (untested
on the HP). shell/wallpapers.c: six procedural wallpapers, cfg "builtin:N". kernel/pit.c:
PIT 1000 Hz, kpoll every 10th IRQ (KPOLL_HZ 100), TSC calibrated over 50 ms, sleep_ms hlt
when IF set, idle accounting -> cpu_busy_pct. ui_kit_panel drops a title equal to the
window's (chrome_title). Website shots: /tmp/web flow (installed disk, OVMF, srv.py driver).
OPEN: item 12 (System/Settings tabs that open own apps -- ask Kyan which), item 13 (pixel
redesign of every text app), USB/NIC interrupts, Settings > Brightness, GPU figure (none:
software rendering), first click after an Esc-closed flyout sometimes ignored.
hcode_0913 went 7/10 once then 10/10 twice -- watch for flakiness.

## 0.9.14 "Hermes" (7 Dec) — ONLINE-UPDATE TEST RELEASE; SDK MOVES TO 0.9.15
Kyan installed 0.9.13.3 by the EFI method and asked for 0.9.14 to test online updating.
usb/xhci_hc.c ep_recover(): cc 3 (babble) / 4 (transaction error) halt an xHCI endpoint;
now Reset Endpoint + Set TR Dequeue to our enqueue (x_data and the interrupt/bulk poll
path). Before, only STALL was recovered -> ipheth TX refused forever (Kyan's "card
refused it 4 times", and connects failing until reboot). Not reproducible in QEMU.
shell/updates.c: a failed download keeps g_chk (Update now stays enabled). fs/update.c
prints usbnet_summary() ("Tethered network: sent/failed/received, last send error");
the word "USB" is banned outside fs/blkdev.c by check_bus_label.py -- careful.

## 0.9.13.3 (7 Dec) — "TCP CONNECT FAILED" ON THE HOTSPOT
Kyan's photo: 0.9.13.1 read the manifest, backed up, then the kernel GET failed to
connect. tcp_connect: SYN resent at 1/2/4/8 s (seq already advanced; resend at
seq-1), 15 s total. sock_alloc: reap TIME_WAIT via tcp_rtx_check, else reuse the
oldest TIME_WAIT. http open_request: 4 tries of connect+TLS (TLS retried only on
TLSB_E_IO), DNS twice, error names -1/-2. Test build: net_test.h with
NET_TEST_DROP_SYNACK (every other SYN-ACK) + DROP_EVERY 50 -> esp_update --online ok.
Also seen: after `pair` (lockdown TLS still fails, known), ping without `ifconfig dhcp`
reported "card refused it 4 times (error -1)" -- not yet looked into.

## 0.9.13.2 (5 Dec) — THE STUDIO MARK AT STARTUP
kernel/bootsplash.c: th_ident() before px_furniture() (pixels only): the site's mark
(MGKFN/techhavenstudios .brand-mark: "TH" Plex Mono semibold on #b83d22, name in Plex Mono)
drawn from font_aa by mono_text(); ~1.4 s fade, keys skip after 300 ms; g_begin_ms reset
after it. Small mark at the foot (g_foot). Kyan's first intended online-only update.

## 0.9.13.1 (5 Dec) — ONLINE UPDATE OVER THE HOTSPOT
Kyan's photo: 1581 of 8431 KB after 8 resumes on the iPhone hotspot. net/tcp.c: RX ring
8 -> 32 KB, OOO slots 4 -> 16, overlapping resends trimmed, per-socket nudge ACK after 1 s
without data (rx_tick/nudge_tick; works through BearSSL's 200 ms reads). net/http.c: resume
while each try brings bytes (stop at 4 dry in a row or 200). Test-only lossy build:
include/net_test.h `#define NET_TEST_DROP_EVERY 50` (gitignored) + https_0912 test CA +
`ESP_WAIT=900 harness/esp_update.py --online` -> all ok. At 1-in-7 it crawls (slirp is Reno).

## LATEST: 0.9.13 Beta "Metis" (3 Dec) — HAVEN CODE, THE TRASH, FILES ON THE DESKTOP

- **Haven Code** (`shell/hcode.c`, app id `code`, CHF_PIXEL): Kyan's "VS Code
  port", named by him. Tree, tabs, line numbers, minimap, syntax colours
  (C/Python/asm/JSON/Markdown/Makefile), undo/redo, find/replace, Ctrl+P
  (ranked: same-case prefix > prefix > contains > fuzzy), Ctrl+Shift+P palette
  (CMDS[] table, run_command(i) by index -- append only), F5 runs .py through
  `python_set_output` into the bottom panel, Dark/Light/HC themes. Code is drawn
  from font_aa (vga_font_aa) scaled to the cell and cached. `hcode_set_open(path)`
  opens a file (consumed at start and on every loop, so it works when already open).
  Python is handed "/"+path: make_path treats a bare path as the Terminal's cwd.
- The old BOOT IDE (id `havencode`) is labelled "BOOT IDE" now.
- **Trash** (`shell/trash.c`, `include/trash.h`, app id `trash`): files move to
  `TRASH/` (8.3 names, `TRSHnnnn.EXT` on a clash), `TRASH.CFG` = `name\tpath`
  lines. Files' Delete and right-click "Move to Trash" use it; `trash` command.
  Permanent delete only in the Trash window, each with a question.
- **Desktop files** (desktop.c, "FILES ON THE DESKTOP"): `DESKFILE.CFG` paths;
  grid items >= DESKF_BASE (1000) are files; `desk_item()` / `desk_item_open()`
  wrap both kinds. Press-drag-release: release in place opens, onto the Trash
  trashes (file) or unpins (app), onto another tile reorders within its kind.
  `desktop_pin_file()`, `desktop_unpin_file()`, `desktop_file_pinned()` are public.
- **Starter desktop:** `DESK_STARTER` seeds a new DESKTOP.CFG; an existing one
  gets the missing ones once (marker `DESK0913.CFG`).
- **Keyboard:** F5–F10 = 0x13F–0x144 (PS/2 and USB); PS/2 Ctrl+Shift+letter is a
  control code like USB. `keyboard_mods()` (KMOD_*) tells Ctrl+H from Backspace.
- **Icons:** `code`, `trash`, `_pin` appended. `delete` and `push_pin` come from
  `tools/assets/msr-icons-extra2.ttf` so the older extra icons stay byte-identical.
- **Tests:** `harness/hcode_0913.py` 10/10 (Ctrl+P, edit, save, F5 output, palette
  theme + pin, drag onto Trash, restore, `trash`). `make test` all pass.
- **Not done / next:** 0.9.14 SDK (app loader first, then C compiler, assembler,
  make; ISOs later). Offered and not yet answered: compress the embedded kernel
  copy and drop GRUB's unicode.pf2 to shrink the kernel/ISO -- ASK before doing it.
  Haven Code on /usb paths with F5 is untested.

## 0.9.11.1 (1 Dec): Kyan's HP photos -- the Updates app's Roll back dialog left
pointer copies / grey blocks / a ghost dialog and answered "no" to Yes. Cause: pxui_dialog
ran with no canvas begun (drew on screen), left one begun across pxui_wait, and
px_canvas_end restored a stale clip + wm_fast=1. Fix: px_canvas_begin saves the screen
state only when none is active, px_canvas_end is a no-op when none is, pxui_wait ends the
canvas while it waits, pxui_dialog/pxui_menu begin one themselves. RULE: never wait with a
canvas active.

## 0.9.12 Beta "Pegasus" (2 Dec) — HTTPS, ONLINE UPDATES, THE TOUCHPAD

- **HTTPS = BearSSL** (third_party/bearssl, upstream 79b1a99 via a mirror;
  our own Makefile, BR_USE_* off). net/tls_bear.c: tlsb_connect/send/recv/
  eof/close/last_error/strerror over net/tcp.c with br_sslio; entropy =
  RDRAND + rdtsc jitter -> SHA-256 -> inject; date from RTC (refuses before
  2024). Trust anchors include/ca_roots.h from tools/assets/ca-roots.pem
  (certifi/Mozilla, 113) by tools/make_ca_roots.py (`--check`; `--extra
  pem` for TEST builds only). net/http.c uses tlsb_*; paths 2 KB
  (HTTP_PATH_MAX). net/tls.c is still used by usb/lockdown.c (iPhone).
- **Online updates**: fs/update_net.c = UPD_SRC_NET (4), last in
  upd_source_select(); also used when the chosen local source's version is
  not newer (fs/update.c, both cmd_update_inner and upd_check). API
  .../releases?per_page=1 -> tag_name -> releases/download/<tag>/update.inf
  and havendos.elf (release workflow now uploads both). TEST builds:
  include/update_net_test.h (gitignored; `harness/https_0912.py
  --test-header`) points API_URL/DL_PREFIX at 10.0.2.2:8443.
- **Touchpad**: drivers/i2c.c reads stream through the RX FIFO (read_stream;
  b->rxfifo from COMP_PARAM_1 bits 8-15) -- the 665-byte descriptor was
  ETOOLONG. drivers/i2c_hid.c prefer_relative_mouse(): a PTP lists fingers
  (absolute) first and a relative mouse after; the mouse report is used.
  HRD_MAX_FIELDS 160. NOT confirmed on the HP yet.
- Kernel 8.10 MB: 0.9.10-and-older need 0.9.11 first.
- Tests: test_i2c 68, test_i2c_hid 95; harness/https_0912.py 3/3 (build with
  `make_ca_roots.py --extra /tmp/hd_https/ca.pem`, certs via --make-certs);
  harness/esp_update.py --online 14/14 (also needs --test-header build).

## 0.9.11 Beta "Aegis" (29 Nov) — THE UPDATER

Kyan chose: raise the 8 MB limit, signed updates, an Updates page; and HTTPS
moved earlier (0.9.12 = HTTPS + online updates from GitHub releases).

- fs/update.c: MAX_ELF_SIZE 32 MB (buffer 32/16/8 MB, g_elf_cap). Kernels
  <= 0.9.10 take 8 MB at most (BRIDGE_ELF_SIZE): **0.9.11 is the bridge and
  must stay under 8 MB**; check_update_size prints a NOTE near/over 8 MB.
  fs/install.c IMG_MAX 32 MB the same way (s_img_cap).
- Signed updates: manifest `sig=` (128 hex) = Ed25519 over
  "havendos-update-v1\n" version "\n" size "\n" SHA-512(kernel)
  (include/upd_sig.h, fs/upd_sig.c). Public key include/update_key.h (id
  3414b175). Monocypher in third_party/monocypher, pre-linked with
  `ld -r --gc-sections` (17 KB). Policy: GOOD -> say so; BAD (incl. a sig=
  that won't parse) -> refuse; NONE -> confirm.
  Signing: tools/make_iso_manifest.py with env HAVENDOS_SIGN_KEY (64 hex
  seed) or HAVENDOS_SIGN_KEY_FILE; tools/ed25519_sign.py (cryptography or
  RFC 8032 reference). Release workflow passes secret HAVENDOS_SIGN_KEY --
  **Kyan must add that secret himself** (the session could not); until then
  releases are unsigned and HavenDOS asks.
- fs/update.c output goes through upd_ui_t (include/upd_ui.h): text, color,
  confirm, progress. upd_run_ui(ui, rollback), upd_check(), upd_have_backup().
- shell/updates.c: the Updates app (CHF_PIXEL, CAT_SYSTEM, icon "updates").
- Tests: test_updsig 9 (Python-signed vectors, test key seed 01..20);
  test_update sig= parsing; harness/esp_update.py plain / --signed / --badsig
  all pass. The app's Update-now path is not yet driven in QEMU.

## 0.9.10 Beta "Athena" (25–26 Nov) — BUILDING BLOCKS, SCREENSHOTS, PYTHON

**Kyan's asks, 25 Nov evening:** image + screenshot support, "still a bit
sluggish", the trackpad still not working (waiting on his `i2chid` photo),
pinning to the taskbar impossible / pinning to the desktop broken / the
right-click menu old, and "intergrate python". Built unattended overnight;
he asked to keep chasing bugs until 08:15 on the 26th.

**What 0.9.10 is** (changelogs/CHANGELOG-v0.9.10.md):
- kernel/string.c: memcpy/memset are `rep movsl/stosl`; memcpy32/memset32.
- drivers/wm_core.inc: rdtsc stats (`vga_wm_stats`, shown by `perf`);
  `vga_wm_scroll_cur` (the Terminal scrolls by moving its surface's rows);
  a CANVAS (`px_canvas_begin/clip/end`: every px_* into a buffer); app-drawn
  windows (`own`, `vga_wm_canvas`, `vga_wm_present`); lite mode
  (`vga_wm_set_lite`: r=0, sh=0); picture wallpaper (`vga_wm_set_wallpaper`,
  cover-scaled, `bg_at()` for every WM_BG_GRAD pixel); the LT_MENU layer
  above the popup (`vga_wm_set_menu`); background 0 inside a window is flat.
  `in_layer()`: a window's content is never cut by the bottom corner curve
  (the per-pixel and fast paths disagreed; test_wm "canvas moved").
- kernel/png.c: inflate (stored/fixed/dynamic), deflate (fixed Huffman +
  LZ77), PNG decode (all colour types, <=8 bit, no interlace), PNG encode,
  BMP 24/32. tests/test_png.c with fixtures from tools/make_png_fixtures.py.
- shell/screenshot.c: PrtSc (PS/2 E0 37 and HID 0x46 -> KEY_PRTSC 0x1F3,
  taken in keyboard_getchar via a hook chrome_init sets). Name
  `Shot-YYYYMMDD-HHMMSS.png` (the system disk's names are <= 27 chars;
  "HavenDOS-..." lost its .png). USB FAT32 -> /usb/Pictures, else
  HOME/<user>/Pictures (8.3 name on a FAT16 disk).
- shell/pxui.c + include/pxui.h: immediate-mode building blocks (theme
  colours from wm_rgb, High Contrast = 2 px outlines). shell/pxmenu.c: the
  pixel menu (LT_MENU) -- the desktop's right-click (`ctx_run_pixel`) and the
  Start menu's row menu use it.
- shell/images.c: the Images app (CHF_PIXEL window), wallpaper set/clear,
  cfg `wall_img`; Settings -> Display: Best performance (`perf_mode`), Wallpaper.
- shell/perf.c: `perf [s|bench]`.
- Pinning: `desktop_tb_pinned/desktop_tb_pin_toggle` (taskbar, from
  anywhere); desktop pin refreshes icons at once (`g_icons_changed`).
- **Python:** MicroPython (MIT) vendored in `third_party/micropython`
  (167 sources + committed genhdr; port in `port/`). Built by its own
  Makefile into `build/libmpy.a`, linked into both kernel passes.
  Regenerate with `tools/vendor_micropython.py <micropython checkout>`
  (it builds the port with MicroPython's makefiles to get the qstrs).
  Flags that matter: `-ffreestanding -fbuiltin` (without -fbuiltin the
  ROM-text compression's strcmp tree is NOT folded and the library is
  1.4 MB instead of ~200 KB), `-U_FORTIFY_SOURCE`, libm with
  `__FLT_EVAL_METHOD__=0`. Glue: console (ESC [ n D / K mapped), keys ->
  VT sequences for readline, Ctrl+C via `keyboard_take_ctrl_c()` (scans the
  ring, every ~20M cycles), X = ESC + `chrome_take_close()` -> Ctrl+C,Ctrl+D,
  files via vfs + make_path, 2 MB GC heap (kmalloc once), 40 KB stack
  limit, one interpreter at a time (`g_busy`). `python`/`py` command,
  "Python" app (`app_python`).
- **Kernel size: 7.67 MB of 8 MB** (check_update_size warns). The final
  kernel embeds the pass-1 kernel (include/kernel_elf.h, raw) for the
  installer -- compressing that copy (zlib at build, png_inflate_zlib in
  fs/install.c image_acquire) is the way to get MBs back.
- Tests: make test 79 suites green; test_wm 113. harness/pixels_0910.py 7/7,
  harness/python_0910.py 15/15 (type at >= 90 ms a key: Python's prompt
  echoes every key and 50 ms doubles keys).

**Next:** the trackpad from Kyan's `i2chid` photo; compress the embedded
kernel; 0.9.11 Settings and Files on the building blocks.

## 0.9.9 Beta "Theia" (25 Nov) — WINDOWS OF ANY SIZE

**Kyan's decisions, 25 Nov (this chat):**
- **One HavenDOS, one ISO, 32-bit and 64-bit, no Legacy/Classic edition.**
  He wants both bitnesses but "i dont want legacy user to lack features".
  So: both kernels built from the same source, the same desktop and apps;
  GRUB picks by CPU (`cpuid -l`), BOOTIA32.EFI + BOOTX64.EFI both on the ESP.
  The Classic boot entry idea is DROPPED. A machine with no framebuffer at
  all starts in the Terminal (done in 0.9.9, kernel/main.c).
- **64-bit BEFORE 1.0.** **HavenDOS 1.0 = 13 March 2027.** Slot: after 0.9.17
  (languages), before the RCs (0.9.18 = the 64-bit kernel, RCs after).
- **Pixel boot splash in 0.9.9** (done); installer/setup stay 0.9.13.
- A "best performance" setting (no wallpaper/effects) for old PCs comes with
  the 0.9.10 building blocks (it needs their Settings page).
- He has NOT tested 0.9.8.2 or 0.9.9 on the HP yet. Ask: pointer copies
  above the taskbar still? Resizing on the trackpad; snapping; F11.

**What 0.9.9 is** (changelogs/CHANGELOG-v0.9.9.md):
- drivers/wm_core.inc: `wm_win_t` gained cw/ch (the window's own cell size),
  pw/ph (content px), padx/pady, skip (hidden header rows), `surf` (its
  pixels, from `pmm_alloc_contig`, freed on close) and `gl` (a glyph
  coverage table for a non-native cell size, area-averaged from font_aa).
  `vga_wm_place()` is the full geometry call; `vga_wm_geometry()` is the
  0.9.8 call kept (native cell). Cells render into the surface
  (`surf_cell/surf_all/surf_sync`), the screen is copied from it in 64 px
  tiles (`blit_surf`, fast path when `clear_above`). No surface (out of
  memory) = cells straight to the screen (`win_paint_content`), same pixels
  (test_wm checks). Gradient background inside a window is by the window's
  own y (`win_grad_y`). The caret is `shown_entry()` -- part of how a cell is
  drawn, so repaints keep it. Modes: WM_FLOAT, WM_MAXED (frame across
  `vga_wm_reach`, not 0..fbc_w), WM_TILED (snapped halves), WM_FULL (front
  full-screen window as an LT_WIN at layer 0). Resize bands: `resize_part`,
  parts WMP_RS_* (wm.h). `wm_shade_ext()` = shadow depth + offset: use it for
  every "repaint where a shadow was" (the old `wm_shadow()` left trails).
- drivers/vga.c: 5 pointer shapes, 19x19, with hotspots (`vga_pointer_kind`);
  `vga_viewport_resize()` (keeps the cursor line, scrolls up);
  `vga_px_direct(1/0/2)` and `vga_px_read()` (the splash, no WM).
- shell/chrome.c (WM path): `wm_sync()` computes the content rect from
  state (solo/maxed/snap/float rect), cells via `wm_cells_for()` -- REFLOW
  (native cell, more cells) or ZOOM (fixed grid, bigger cells, aspect of the
  console's cell). `chrome_begin_ex(name, boxed, CHF_ZOOM|CHF_RESIZE_KEY)`.
  boxed (80x25 apps) = zoom 80x25; Minefield = CHF_ZOOM at its first size;
  Settings/System = CHF_RESIZE_KEY (KEY_RESIZE 0x1F2 injected after a size
  change). `wm_drag` snaps at the reach edges/top; `wm_resize` follows the
  pointer at 25 Hz, Terminal in whole cells. Double-click title = maximise.
  `chrome_note_header()` (from ui_draw_taskbar, Settings, System) hides an
  app's own title row (skip=1). The 0.9.6.6 grow/shrink (mode change for
  full screen) is NOT used with the WM on any more.
- Terminal: appreg name "Terminal" (id stays "shell"); in a WM window the
  shell draws no bar of its own and says "HavenDOS Terminal". Shell Mode
  keeps "Shell" (harnesses key on it).
- kernel/bootsplash.c: pixel splash (Studio gradient, Plex Sans 48 bold
  wordmark, oxide rule, ring of dots, caption); redraws itself if a mode set
  clears it (sentinel pixel). font_ui.h: +SemiBold 32/48, ASCII only.
- Tests: test_wm 100 (floor raised), make test green (78 suites).
  harness/windows_099.py 14/14 at 1280x800 and 1024x768
  (`HD_SCREEN=1024x768 HD_GRID=128x48`, a tree built with FB 1024x768 and
  gfxmode=1024x768). harness/px_mouse.py: pointer to the pixel, drags.
  redraw_hunt's cls check updated (prompt on the window's first line).

**Next: 0.9.10** -- pixel building blocks drawing INTO the window surfaces
(buttons, toggles, lists, scrollbars, text fields, dialogs, menus,
tooltips, progress), theme colours, High Contrast, dirty rectangles; the
"best performance" setting. Then 0.9.11-14 apps rebuilt on them (they stop
zooming and lay out for any size), 0.9.15 games, 0.9.16 HTTPS, 0.9.17
languages, **0.9.18 64-bit kernel**, RCs, **1.0 on 13 March 2027**.

## Retro PC
- MGKFN/RetroPC v0.1.1 (23 Nov). Its roadmap: 0.2 one PC -> 0.3 disks/CD -> 0.4 graphics -> 0.5 486 ->
  0.6 Pentium -> 1.0 Windows XP install -> 1.x 64-bit -> 2.0 host virtualization (Win 10/11).
- Kyan: RetroPC is "fucking laggy". It interprets every instruction (~70 M/s); the GPU doesn't help.
  Realistic win before 2.0: a decoded-block cache in the interpreter. Next release: 0.2.

## 0.9.8.2 (25 Nov) — after four HP photos

- **Fixed:** `vga_putchar` wrapped/scrolled on the whole grid, not the
  viewport, so a maximised Shell (44 of 48 rows) wrote below its window
  and showed every third line. Now `vga_cols()/vga_rows()`. test_wm has
  the 300-line check. Probably also Kyan's "pointer trails" -- ask.
- Maximise (title-bar middle button) keeps title bar + taskbar
  (`ch_task_t.maxed`, WM_MAXED frame down to the bar, 80x25 centred).
  Full screen = F11/Alt+Enter only.
- Start → power = flyout in shell/startmenu.c (Lock, Switch user,
  Restart, Shut down). Bell / N = `notif_flyout_run()` (same file).
- Desktop tiles tall (icon over name), ~104x92 px; bigger taskbar and
  Start menu icons.
- Repro builds: /tmp/hd768 (1024x768 = the HP's GOP mode, 128x48) and
  /tmp/hd1080. QEMU scripts in /tmp/rep/.
- Open: sluggishness (WC already on; see changelog), modern apps
  (0.9.11-12), installer/boot screens (0.9.13, offered sooner).

## START HERE: 0.9.8 Beta "Hestia" (24 Nov) — THE DESKTOP IN PIXELS

Kyan, 24 Nov: users say HavenDOS "feels old". Decided (see the project doc
claude/havendos-road-to-1.0-pixel-desktop.md): keep the name; back to Beta
(CH20, PRERELEASE 1) with free numbering 0.9.8, 0.9.9, ... until 1.0 Stable
in spring; option 1 = step by step: 0.9.8 desktop, 0.9.9 resizable windows
(80x25 dropped everywhere; Shell renamed Terminal), 0.9.10 pixel building
blocks, 0.9.11-0.9.14 apps rebuilt, 0.9.15 new pixel games (old ones kept as
Legacy), 0.9.16 HTTPS, 0.9.17 languages EN/NL/DE/FR/ES, RCs, 1.0. UI font
IBM Plex Sans. The old 27100.1000 scheme is NOT used.
- drivers/wm_core.inc (#included at the end of drivers/vga.c): layers (desk =
  shadow_boot at the grid; windows = a task's cells, viewport only, at a pixel
  origin; bar callback; popup callback; LT_SOLO = one console whole-screen).
  wm_owner(x,y) = topmost layer containing the pixel (round corners);
  wm_px() paints only owned pixels, darkened by higher windows' shadows
  (shadow_at, asymmetric). Per-console painted caches wm_painted[slot][].
  put_cell/vga_flush/caret/pointer route through it when wm_is_on.
  vga_wm_full(slot) = whole screen while front (80x25 auto, F11);
  vga_wm_solo(on) = current console whole screen (lock, screensaver, Alt+Tab).
- Pixel primitives: px_fill/px_round/px_line/px_text (font_ui.h, Plex Sans
  pre-rendered 12-24 px)/px_icon (icons.h, 65 icons x 16/24/32/48, two 4-bit
  coverages a pixel). Tools: tools/make_font_ui.py, tools/make_icons.py
  (Material Symbols Rounded subset in tools/assets/msr-icons.ttf).
- shell/chrome.c: wm_sync() tells the WM the viewport/position; wm_hook()
  (from chrome_hook for every task) draws the pointer, takes WM clicks
  (drivers/mouse.c routes presses not on the front app's content to
  mouse_take_wm_clicks), drags (wm_drag), title buttons, taskbar clicks,
  Super = startmenu_run(). Never hold g_wm_busy across a task switch.
- shell/taskbar.c, shell/startmenu.c (modal; search, categories, Recent,
  Ctrl+D/Ctrl+F, lock/power). Clickables stay inside vga_wm_reach() -- the
  pointer is clamped to the grid, not the margins.
- shell/desktop.c: vga_wm_enable(1) in desktop_run; desktop icons registered
  as pixel tiles (vga_wm_desk_icon); TASKBAR_Y = D_ROWS - TB_ROWS.
- tests/test_wm.c (62, pixel read-back), tests/wm_stubs.inc (weak, WM off).
- Harnesses updated: redraw_hunt (Lock via pixel click), desktop_layout
  (search + pixel bell), layout_audit (search), window_apps.click_px().
- Known: no resize (0.9.9); duplicate app headers; Alt+Tab over the app's
  console; pointer doesn't reach margins.

## 0.9.7.10 (24 Nov) — THE FINISHED LOOK

Kyan: complaints that HavenDOS "is still text mode and outdated in 2026";
"0.9.7.10 bc then we have an full finished look if i agree with the look".
Waiting on his verdict on the look. Pixel icons were deferred (not built).
- Smooth font: tools/make_font_aa.py renders IBM Plex Mono Medium (size 46)
  into include/font_aa.h (32x64 4-bit masters; non-ASCII/box-drawing = the
  8x16 bitmap x4). drivers/vga.c fbc_aa_build() area-averages to the cell
  size; used when cells >= 12x24. `font smooth|classic` (shell/themecmd.c,
  saved as .font, in MIG_LONG_NAMES).
- Arrow pointer: vga_pointer_show/hide/pixels; drawn by fbc_ptr_over after
  every cell paint; tip = phys cell + mouse_get_frac(). Hidden while typing
  (mouse_note_typing from keyboard.c/hid.c; mouse_pointer_wanted()).
  uimouse.c/chrome.c hide only an arrow THEY showed (p_arrow): um_hook runs
  on every keyboard poll and used to hide the desktop's arrow.
- Window deco: vga_deco_window(slot, cells) -- shadow, 1-px outline, round
  corners; chrome.c paint() registers slot 0; vga_clear() drops them.
- Harness: fbtext.py reads the smooth font (numpy templates; falls back to the
  bitmap reader when >=25% '?'); arrowfind.py finds the arrow by SHAPE (edge
  0x13161c, fill 0xe8e4da / 0xe2673f), diff as fallback.
- test_console 359.

## 0.9.7.9 (24 Nov) — THE INSTALLER ASKS WHICH FREE SPACE

Kyan installed 0.9.7.8 on the HP: the disk had 34 GB free (for a hackintosh)
before the 2 GB he made for HavenDOS; havendos_install_additive took
gpt_find_free()'s FIRST fitting gap and made 32 GB of the 34. Told him: run
`uninstall` (space comes back whole), don't reinstall with 0.9.7.8.
- fs/install.c: pick_gap() -- the chosen gap (havendos_install_set_gap(first
  LBA)) or the SMALLEST that fits; havendos_install_gaps() lists usable gaps.
- shell/iso_installer.c: screen_gap_picker() "Choose the Free Space" when a
  disk has >1 usable gap; plans are made with set_gap(0) per disk.
- test_installadd 220; harness/two_gaps_0979.py 14/14 (absolute-sector layout:
  sgdisk's +N start offsets are NOT relative to the previous partition).
- Guide THS-IG-1001 REV B.

## 0.9.7.8 (24 Nov) — THE THS LOOK, FAT32, NOTEPAD

Kyan, 24 Nov: wants a FAT32 fresh install on a ~2000 MiB partition (his HP
install dates from the first installable version); themed GRUB menu (ISO and
installed) in the THS gradient/colours "like the docs and website", applied by
default with a little back story; Notepad wrap at the screen edge, more than
200 lines, Ctrl+A and Ctrl+X broken; and an install guide "so a person that
doesnt know anything could do it".
- FAT32 from 64 MB: fs/instsize.c instadd_fs_for(), INSTADD_FAT32_MIN_SECTORS.
  Nothing infers FS from size after install (vfs mounts and asks).
  test_installadd's fault injections now MEASURE the kernel-copy start via the
  progress callback (kstart_cb) -- the old "write 700" assumed a FAT16 format.
- GRUB theme: tools/make_grub_theme.py writes isodir/boot/grub/themes/havendos/,
  include/grub_theme_embed.h (data, fs/esp.c only) and include/grub_theme.h
  (names, fs/uninstall.c). Outputs are COMMITTED (needs PIL + grub-mkfont to
  regenerate). EFI loader modules + gfxmenu png (Makefile; grub_efi_embed.h
  regenerated). ESP grub.cfg guards the theme with `if loadfont ...`.
  GRUB's progress_bar ignores height (~27 px) -- dropped; the label shows it.
- Studio theme: index 0 of shell/ui.c themes[] (legacy_map all +1;
  NTHEMES_BASE 13). theme_t gained pal/grad_top/grad_bot/story.
  drivers/vga.c: fbc_rgb is mutable, vga_set_palette(rgb16, top, bot);
  background 0 drawn per pixel row from fbc_grad[] (cache stays valid: pixels
  depend on cell + row only). Text-mode VGA gets the DAC, no fade.
  No .theme file -> Studio. Retro PC forces the standard palette while open.
  harness/fbtext.py reads gradient backgrounds (each colour tried as fg).
- Notepad (shell/desktop.c): ED_ROWS 4000, ED_COLS 128, one shared ed_io
  buffer; ed_wrap() after each typed char at ED_VCOLS-1; loader wraps long
  lines. Ctrl+A was drivers/keyboard.c (0x01 = the extended-key marker:
  now pushed as 0x01 0x00). Ctrl+X: a precedence bug in ed_delete_sel.
  ed_redraw draws only to strlen (strcpy leaves stale tails).
  harness/notepad_0978.py types at 80 ms/key -- at 30 ms QEMU drops keys.
- Install guide: docs/install-guide/{content,build,style}.py/css ->
  docs/HavenDOS-Install-Guide.pdf (THS-IG-1001). Needs weasyprint + the four
  house fonts (@fontsource -> TTF in ~/.local/share/fonts). Figures in
  docs/install-guide/img/ from harness/guide_shots.py.
- make test 7824 checks. Harnesses fixed for Studio: fbtext (fade), mouse_apps
  (saturation), fat16_regress (Shell Mode + `disk`), migrate_fat32 (FAT16 made
  by the real 0.9.7.7 ISO, MIGRATE_OLD_ISO, then this kernel mcopied on).
  CAREFUL: `make all` writes HavenDOS-<ver>.iso, so building before bumping
  the version overwrites the PREVIOUS release's ISO in the tree. Get old ISOs
  from GitHub (gh api .../releases/assets/<id> -H Accept:octet-stream).

## 0.9.7.7 (23 Nov) — A BUG SWEEP

Kyan: "we need to fix unknown bugs ... just go on fixing, we can't start
0.9.8 soon enough". No bug list, so the sweep looked itself:
- gcc -fanalyzer + cppcheck over all kernel sources: only false positives.
- Mutation fuzzing under ASAN/UBSan (homemade fuzzer, no libFuzzer here;
  repair CRCs/checksums after mutating or nothing gets parsed): FAT32,
  exFAT, GPT, EDID, DHCP/DNS/IPv4, HID, DER/PEM, random 386/8086 code.
  Only bugs: Retro PC's ISO reader and kernel loader -> RetroPC 0.1.1
  (d2a89e6), synced into emu/ with tools/sync_emu.py.
- Every QEMU harness, ONE AT A TIME (running two, or alongside make,
  gives false timing failures). Found the real one: drivers/mouse.c.
  kbc_drain routes a byte to the mouse while mouse_mid_packet(); a stray
  aux byte with bit 3 set (0xFA ACK) left mouse_cycle=1 forever and ate
  the next key's make+break. A half packet now expires after 50 ms
  (MOUSE_PACKET_TICKS 5). That was retro386's intermittent freeze too
  (EIP sampled in keyboard_waitchar/kbc_drain).
- Harnesses fixed: desktop_layout (drawer footer text), wc_boot (version
  string), gptwrite_real (stubs take size_t). capture/freshdisk are 0.8.0
  helpers, not tests -- left alone.
make test: 77 suites, 7758 checks.

## 0.9.7.6 (23 Nov) — STABLE, AND USB RETRIES

Kyan, 23 Nov ~12:00, on 0.9.7.5 on the HP: "only one USB works after
the unplugs, plugging back in works, it still has too many bugs", then
"just try to guess fix them ... we're behind schedule" and "0.9.7
releases are stable now". His photos were the boot log only.

- **Stable:** version.h `HAVENDOS_CHANNEL "Stable"`, `CHANNEL_ID 50`,
  `PRERELEASE 0`. release_names.py makes it a full GitHub release
  ("Latest"). A Beta system accepts it; once updated (no
  /boot/channel.inf) a system follows Stable, so EVERY later 0.9.7.N
  must stay Stable or installed systems refuse it.
- **USB, guessed from his words:** the walk resets every port; a device
  slow back from reset was dropped at once, and the only retry fired
  when a walk found NOTHING. Now (1) usb/core.c `attach_with_retries()`:
  3 tries, 100/250 ms apart, skipped if the port empties; (2)
  usb/hotplug.c: any occupied root port with no device after a walk owes
  a re-walk, 1 s then 2 s (`HP_RETRIES` per plug event), then a log line
  naming the port. test_kpoll's sim walk now fills its table from
  sim_ports & ~sim_dead.
- If he still reports USB trouble: the log now says which port and
  whether it answered -- ask for `dmesg | grep usb`.
- Next bigger fix if the guess was wrong: walk only the changed port
  instead of the whole bus (the core rebuilds the table wholesale today;
  HID/MSC/net bind by index -- that is the work).

## AFTER 0.9.7.5 (23 Nov) — RETRO PC HAS ITS OWN REPO

Kyan, right after 0.9.7.5: "make it as its own repo also add 64 bit 32
bit and all other stuff... i would like to also use ISOS like windows".
He chose: public **MGKFN/RetroPC**; old to new, step by step; and "the
RetroPC repo is the source" of the emulators.

- **github.com/MGKFN/RetroPC**, release **v0.1.0** (pre-release) =
  what 0.9.7.5 shipped, with its own version (`src/version.h`), its own
  release workflow (RetroPC.exe, Linux tar, source), `make test` (the
  freestanding check, test_emu86, test_emu386, test_retropc) and
  ROADMAP.md: one PC with a real BIOS (0.2), IDE/ATAPI + El Torito (0.3),
  VGA/VBE + mouse (0.4, which is also HavenDOS inside HavenDOS), a 486
  (0.5), a Pentium (0.6), a Windows XP install CD (1.0), 64-bit (1.x),
  WHPX/KVM for Windows 10/11 (2.0).
- **HavenDOS no longer builds the program.** `retropc/`,
  test_retropc and the RetroPC release assets are gone from this repo
  again (workflow and bundle script are as they were at 0.9.7.4).
- **`emu/` comes from RetroPC:** `python3 tools/sync_emu.py
  <RetroPC checkout>` copies emu/*.c and the four emu headers and writes
  `emu/FROM-RETROPC.txt` (version, commit, SHA-256s). `make` runs
  `sync_emu.py --check` in version-sync and refuses a local edit: fix
  the emulators in RetroPC, then sync. RetroPC's
  `tools/check_freestanding.py` refuses anything the kernel cannot link
  (allowed outside symbols: memcpy, memset, memmove, memcmp).
- The next HavenDOS release's changelog must say which RetroPC version
  its emu/ is (FROM-RETROPC.txt), and that the RetroPC downloads moved.

## START HERE: 0.9.7.5 (23 Nov) — RETRO PC ON WINDOWS AND LINUX

Kyan chose "1 and 2" after 0.9.7.4: (1) Retro PC as a standalone program
for Windows and Linux, then (2) HavenDOS inside HavenDOS. This is (1).
He was testing 0.9.7.4's USB replug on the HP while it was built; his
answer decides whether 0.9.7.6 is a USB fix first.

**`retropc/`** (built by `make retropc`, not part of `all`):
- `retropc.c` -- the program: shell/retro.c's list, run_floppy/run_386
  and GRUB menu, drawing 80x25 cells into a 640x400 RGB picture. Notices
  go to the window title and stderr, never over the guest's screen.
  `--boot <ID>`, `<file>`, `--mem <MB>`, `--version`.
- `font.c` -- include/font8x16.h plus CP437 B0-DF made at start-up:
  box lines from an arms table (`g_arms`, U/D/L/R single/double) and
  `stop_at()`'s corner rules; shades and half blocks; the vga.c 8x8
  symbols doubled. The kernel's font leaves all of B0-DF blank.
- Hosts: `host_win32.c` (GDI, StretchDIBits, WM_CHAR + VK table, Alt+Enter
  full screen, drag-and-drop, GetOpenFileName, AttachConsole; also the
  Windows plat_* functions), `host_x11.c` (Xlib, software nearest scale,
  zenity for O), `host_null.c` (scripted keys, 16 ms virtual frames,
  `--speed` M instructions per frame, prints the screen at exit).
  `plat_posix.c`: data dir = beside /proc/self/exe, else ~/RetroPC.
- The RETRO folder is beside the program. HDD files: `RETRO/<ID>.HDD`
  for built-ins, `<name>.HDD` beside a file -- same format as HavenDOS.
- Build: `-iquote include`, never `-I`: include/string.h is the
  kernel's and shadows libc's.
- RetroPC.exe: mingw-w64 `-static -mwindows`; `make` refuses it if it
  imports a DLL outside kernel32/user32/gdi32/shell32/comdlg32/winmm/
  msvcrt. Icon and VERSIONINFO from `tools/make_retropc_res.py` (no PIL).
- `tools/make_retropc_dist.py` -> `dist/RetroPC-<ver>-windows.zip` and
  `-linux-x86_64.tar.gz`; refuses a stale build. make_release_bundle.py
  now REQUIRES both (bundle `retropc/`). release.yml installs
  `gcc-mingw-w64-x86-64 libx11-dev`, runs `make retropc` and uploads
  both as assets.

**Shared emulator changes (also in the kernel):**
- `emu/pc386.c`: F1-F10/F11/F12 sent without E0 (was E0 3B for F1).
- `emu/pc386.c`: `attr[0x10] = 0x0C` at init, the BIOS's mode register,
  so a guest that clears bit 3 (16 backgrounds) can be told apart.
  Retro PC standalone honours it; the kernel's retro.c still drops blink.

**Tests:** `test_retropc` (new, 46: `tests/test_retropc.py` drives
`retropc-headless`; K-DOS cases also under ASAN; needs xorriso for the
ISO case), `test_emu386` 36 (+2, the F-key bytes). Linux window checked
on Xvfb with xdotool. **RetroPC.exe never ran:** Wine 9.0 crashes with
"free(): invalid pointer" before loading anything on this build machine.

**Script gotchas:** in `--keys`, `\t` is Tab (it was a bare 't' at first,
which looked like BOOT OS ignoring keys). A script ending in `{W..}`
waits that long before closing. BOOT OS 0.3.1 desktop -> shell is Tab.

**Next:** (2) HavenDOS inside HavenDOS -- needs mode 13h/VESA in pc386
and a disk (ATA) for the 386. Then 64-bit K-DOS, FAT16 long names,
FAT16 sticks, real .zip, 0.9.8 HTTPS.

## START HERE: 0.9.7.4 (23 Nov) — USB AFTER REPEATED REPLUGS

Kyan on 0.9.7.3 on the HP: "unplugging and replugging works once after
that nothing all usb stuff gone". Two causes, both fixed, both in tests.

1. **Slot leak on a failed attach** (`usb/xhci_hc.c`). `x_attach_common`
   returned after Enable Slot without Disable Slot when Address Device
   was refused or the descriptor read failed. Those devices never reach
   the core table, so `x_detach` never saw them. 8 slots on the HP
   (webcam + Bluetooth + mouse + stick = 4 per walk). Fix:
   `slot_give_back()` on every failure path; new optional op
   `release_all` (`x_release_all`), called from `release_all()` in
   `usb/core.c` after every detach. It gives back any slot still
   marked, and if Enable Slot failed in the last walk (`slots_suspect`)
   it disables all slots. Both cases log a warn line, so `dmesg | grep
   xHCI` on the HP says whether this was it.
2. **The walk's own CSC** (`usb/hotplug.c`). A USB 2 device can drop
   and reconnect during `port_reset`, which sets CSC again after it was
   acked. 0.9.7.3 then read that as a replug every second. New optional
   op `port_ack_change`; `usb_hotplug_baseline()` acks every port
   before it reads the bitmap.

Tests: test_xhci 358 (+14). With the old code those checks reproduce the
HP exactly: the device is lost after a few tries and all 8 slots are held
by nothing. test_kpoll 168 (+3). `replug_0973.py` 11/11, now with ten
extra mouse replugs.

**Still open:** trackpad photos (Kyan: "ill give soon"); Retro PC as a
standalone Windows/Linux program, then HavenDOS inside HavenDOS. Kyan
chose both, in that order; start once the HP USB is confirmed.

## 0.9.7.3 (22 Nov) — /USB, FASTER STICKS, FILE TYPES, REPLUG

Kyan after 0.9.7.2: "update over USB holy fucking slow", "the abbility
to save smth to usb", "general file name extensions". He chose
"Everywhere" for USB saves, and "Just like windows or Mac OS Linux .txt
.md etc .zip" for extensions. Mid-build: "usb devices plugging back in
out still an pain point ... needs fixed before hand". Released untested
on the HP, like every 0.9.7.N.

**The pieces:**
- **`usb/msc.c` read-ahead:** READ(10) of up to 64 blocks into `g_ra`
  (32 KB, the size of the xHCI bounce buffer, now `[32768]`).
  `scsi_read_n` returns sense=1 only for 05/24, and then that one read
  falls back to a single block. Writes update or drop the cache;
  `msc_probe` drops it. QEMU: 8.5 MB went from 16.7 s to 2.1 s.
- **`fs/usbvol.c`:** `/USB` is the first removable FAT32 volume (rw) or
  exFAT (ro); FAT16 sticks are not mounted. Every call mounts with
  `fat32_mount_dev` and the `v_rd`/`v_wr` callbacks, and unmounts with
  `fat32_unmount`, which gives back the parked system volume.
  `fs/vfs.c` routes `/USB` in every function, adds USB to the root
  listing, and moves across volumes with `x_copy_delete`.
- **FAT16 folders:** `fat16_is_dir_path`, `fat16_mkdir_path`,
  `fat16_rename_path` (also moves), `fat16_remove_path`, `fat16_list_path`.
  This was the HP bug where Files showed the root in every folder.
- **VFS return convention:** delete/rename/mkdir give 0 or -1 everywhere;
  FAT32 used to give 1 for success.
- **Files types:** `FM_TYPES` in `shell/desktop.c`, `fm_type`,
  `fm_size_str`, `fm_open_file` (e editor, r Retro PC, h hex viewer via
  `g_hex_next`, m Music, n "cannot open yet").
- **Replug:** optional `port_changed` op (xHCI reads PORTSC.CSC, read
  only; `port_reset` during the walk acknowledges it). `usb/hotplug.c`
  `replugged_of()` walks when a port is connected at both polls but its
  change bit is set, only if `port_had_device()`: the HP's port 12 that
  never answers must not walk every second.
- **`mouse` command:** pointer position, buttons, USB pointer and
  trackpad counts.

**Tests:** `make test` 77 suites, 7723 checks (test_msc 125, test_kpoll
165). Harnesses: `usb_files_0973.py` 17/17 (checked with mtools and
fsck.vfat), `replug_0973.py` 9/9. QEMU `device_del` deletes the
device's `-drive`, so the replug harness uses separate stick images.

**Open:**
- Trackpad: waiting for Kyan's photos of `dmesg | grep I2C`, `i2c` and
  `mouse`.
- FAT16 long names; FAT16 sticks; real `.zip`.
- After this release, ask Kyan which Retro PC idea comes first: HavenDOS
  inside HavenDOS, or Retro PC as a standalone program for Windows and
  Linux. Do not start either without his answer.

## 0.9.7.2 (22 Nov) — A 386 IN RETRO PC, EXCEPTION E-6

Kyan sent five old ISOs and wanted them "within HavenDOS". He chose
"Now, as 0.9.7.2" for 32-bit, and "Later, after BOOT OS works" for the
64-bit K-DOS kernels.

**What the five are:**
- BOOT OS 0.3.1, 0.5.0 and 0.5.2: GRUB plus a Multiboot ELF32. These
  three run now.
- `kdos_2.iso`: K-DOS 1.0 Beta, multiboot2, long mode. This needs a
  64-bit CPU.
- `KDOS.iso`: a UDF data disc with the source, `kernel.bin` (64-bit,
  flat) and another data ISO. Nothing on it boots.

**The pieces:**
- **`emu/cpu386.c`** (`include/emu386.h`):
  - flat protected mode, ring 0, no paging;
  - GDT bases are honoured; interrupts go through the IDT (interrupt
    and trap gates);
  - exceptions are raised with `c->exc` and delivered with EIP back at
    the faulting instruction; one that cannot be delivered gives
    `X86_FAULT`, with `fault_vec` and `fault_why`;
  - no x87 (D8-DF are consumed);
  - CPUID says "HavenRetroPC", family 6, TSC/CX8/CMOV, no long mode;
  - the 64/32 DIV is `udiv64()`, because the kernel has no libgcc;
  - speed: about 70 MIPS natively (single switch with case ranges, a
    PF table, inline fetch).
- **`emu/pc386.c`** (`include/pc386.h`):
  - the 8259s (edge, ISR/IRR, OCW2/3), the 8254 (ticks from host
    milliseconds, 838 ns per count), the 8042 (keyboard and PS/2 mouse
    replies, set-1 scancodes from HavenDOS keys with shift and ctrl),
    CMOS, VGA text from B8000h with the CRTC cursor, PCI absent, ATA
    absent;
  - `pc386_iso_read()` is ISO 9660 path lookup;
  - `pc386_cfg_menu()` parses `menuentry` and `multiboot[2]` lines;
  - `pc386_boot_kernel()` handles ELF PT_LOAD or the a.out kludge,
    builds the Multiboot info at 9000h (cmdline 9800h, mmap 9C00h) and
    sets `EAX=2BADB002`.
- **Built in:** `archive/retro/bootos-*.elf` + `.cfg`, listed in
  `IMAGES.txt` with a 6th column `multiboot:<cfg>`.
  `tools/make_retro_images.py` puts the cfg into `retro_image_t`
  (`multiboot`, `cfg`, `cfg_size`).
- **`shell/retro.c`:**
  - `run_386()` and `pick_entry()` (GRUB's menu; the default is the
    first `gfx=text` non-safe entry);
  - `.ISO` files are listed from the disk and the stick;
  - `iso_load()` caps a CD image at 48 MB; guest RAM is 16 MB, or 8 MB
    if the heap can't give 16;
  - the run loop takes about 20 ms of instructions per frame.

**BOOT OS facts:**
- Its timer handler reads `int_no` through DS (a bug), so uptime stays
  0, faithfully.
- Its boot animation is delay loops: about 1.4 billion instructions,
  15 s natively, and 283 s in QEMU (nested).

**Not covered:** mode 13h and VESA display; 64-bit long mode.

**Tests:**
- `test_emu386` 34: it is -O2 without sanitizers and takes about 50 s.
- `harness/retro386.py` 7/7: about 6 minutes; it builds the ISO with
  xorriso.
- `check_machine_reset` exempts `emu/pc386.c` and `emu/pcbios.c`.

## 0.9.7.1 (22 Nov) — QEMU-TESTED, NOT ON THE HP YET

**Kyan's new rule, 22 Nov ("we need to pick up the pace"):** releases go
out tested in QEMU, each changelog saying **"Not tested on a real
machine"** until he has run it on the HP. No 0.9.6.8-10: 0.9.7 is out,
so the updater would refuse them as older. Keep going 0.9.7.2, .3 ...
He tests only what QEMU cannot: trackpad, external monitor, the real
mouse wheel, replugging.

**What his photo showed:** the sign-in screen over the Start menu. Screens
that run with NO viewport were laid out for 80x25 and painted only that,
so on 128x48 the old screen stayed around them. Apps are boxed by the
viewport and cannot leak, so the hunt was over the unboxed screens.

**Fixed:**
- `shell/login.c`:
  - `draw_theme_bg()` and the clock use `vga_cols()`/`vga_rows()`;
  - the dialogs are centred with `lg_box()` (`vga_viewport_centre(80,25)`)
    and the password box with `pw_px()`/`pw_py()`;
  - `login_screen()` saves and restores the caller's viewport and calls
    `chrome_pause()`/`chrome_resume()` (new in `shell/chrome.c`), so the
    window's taskbar clock stops painting over it and a taskbar click
    cannot get past the lock;
  - `read_pw(..., first)` takes the key the main loop had read and
    discarded, so the password's first character is no longer lost.
- The Shell's `lock` (`shell/shell_v073.c`) is now `login_screen()`.
- `clear_anim()` (`cls`) clears the whole console and calls `vga_clear()`.
- `run_setup_wizard()` runs in a centred 80x25 viewport on a cleared
  screen.
- **4 KB limits:**
  - `sh_read_whole()`/`sh_append()` in `shell/shell.c` are used by `cp`,
    `>>`, `tee -a`, `cat`, `head`, `tail`, `wc` and `grep`;
  - `wc` in `shell_v073.c` also reads the whole file;
  - `fs/ramfs.c` puts a file over 2048 bytes on the heap (max 8 MB).
- **Retro PC (`shell/retro.c`)** also lists `RETRO/*.IMG` on removable
  FAT32/exFAT volumes (`usb_scan()`, the same test as
  `fs/update_src.c`):
  - an image is read into memory and boots from there; its `.HDD` goes
    in `RETRO` on the system disk;
  - all three sources are in one scrolling list, and R scans again;
  - the bus word comes from `blk_bus_name()`, as `check_bus_label`
    requires.

**New harnesses:**
- `redraw_hunt.py` 12/12. It runs at 128x50 and signs in with
  `Admin@123` using `settle=0.2`.
- `fixes_0971.py` 7/7.
- `test_ramfs` 18.

**Checks:** 7672/7672 in 76 suites.

**Harness notes:**
- `layout_audit.py`'s Start menu walk is STALE: the menu no longer draws
  a '>' cursor at column 0, so its `walk_to()` never finds All Apps.
- A line typed at the Shell prompt stops at the screen's edge, so keep
  harness lines under 80 characters at 80x25.
- In a live session with a FAT32 stick attached, do file tests in a boot
  without the stick.

**Still open:**
- `sort` and `uniq` still read the first 4 KB.
- Typing past the screen edge at the prompt.
- ESC on the bare desktop seems to open the Start menu. Check whether
  that is intended.
- HP photos: `dmesg | grep I2C` and `dmesg | grep monitor`.

## 0.9.7 "Mnemosyne" (20 Nov) — EVERYTHING REV C PLANNED

Kyan, after 0.9.6.7 booted again: "just gimme the emulator lol, also I
like it so that u release 0.9.7 with all planned stuff okay". So 0.9.7
carries all of it. The preview ISO of Retro PC on 0.9.6.7 went to him
first, the same day.

**It is the first GitHub PRE-release.** `tools/release_names.py` gives
the workflow the tag, ISO name, title and `--prerelease` (below CH50).
"latest" stays on v0.9.6.7 until a Stable release.

**What is in it:**
- **Retro PC:** `emu/`, `shell/retro.c` and `archive/retro/`. See the
  section below. The branch `emu86` is merged; build on main.
- **The wheel on real mice** (`usb/hid.c`):
  - `mouse_try_report()` reads the report descriptor with
    `usb/hid_rd.c` and sets REPORT protocol when relative X, Y and a
    button resolve;
  - `mouse_report_rp()` decodes it into the boot layout for
    `mouse_report()` and splits big moves;
  - anything else is boot protocol, as before;
  - `test_usbhid` 49, `check_usbhid_suite` 13/13.
- **Versioning** (`kernel/verinfo.c`, `include/verinfo.h`):
  - `version.h` has PRODUCT/RELEASE/BUILD/REVISION/CHANNEL_ID/LEVEL;
    product 0 is the 0.9.x line;
  - `ver_display()` is used by `ver`, System, Settings' About,
    neofetch and the splash;
  - the manifest keys are parsed in `fs/update_src.c`;
  - `fs/update.c` refuses a less stable channel before writing;
  - `update channel [name]` is handled in `shell/shell.c`, with the
    subscription in `/boot/channel.inf`, defaulting to the build's own
    channel;
  - `make_iso_manifest.py` writes `channel=` and `level=`;
  - tests: `test_verinfo` 43, `check_verinfo_suite` 8/8,
    `test_vercmp` 39, `test_update` 169.
- **E-2:**
  - `shell/clipboard.c` is the one clipboard;
  - the editor (`app_texteditor_run` in `shell/desktop.c`) polls keys
    and the mouse, draws the pointer, and handles click, drag,
    Shift+click and the wheel;
  - `ed_clip_publish()` and `ed_clip_pull()` sync with the clipboard;
  - the Shell's Ctrl+V is in `shell_read_line()`.
- **E-3:**
  - `popup_menu()` in `shell/desktop.c`: the mouse and the keys, and
    hover follows only movement (a resting pointer once undid Down);
  - `fm_menu()`, `fm_prompt()` and `fm_copy_file()` for Files;
  - every action is judged by `vfs_exists()` afterwards, because
    fat16 returns 0 for success and fat32 returns 1.
- **E-4:**
  - `TASKBAR.CFG` pins (max 8, default `files`) through
    `desktop_tbpin_*()`;
  - the chrome bar (`CH_PIN`, `chip_x0()`) and the desktop bar
    (`ui_draw_tbpins()`, `ui_taskbar_pin_hit()`) both show them;
  - `cfg desk_small` gives small icons (`ICON_TILE_STEP` 1);
  - `test_window` 40.
- **QEMU:** `harness/features_097.py` 10/10. Note that the pointer is a
  '.' cell: move it off text before reading the screen.

**Checks:** 7654/7654 in 75 suites. `retro_boot` 9/9 twice,
`fixes_0966`, `window_apps`, `mouse_apps` and `hid_boot` all pass.

**Next: 0.9.8, HTTPS (~5 Dec), then online updates. HP photos wanted:**
1. `dmesg | grep I2C` (the trackpad);
2. `dmesg | grep monitor` (the fallback);
3. where the cursor is still missing;
4. the wheel on his mouse;
5. the iPhone after a replug.

## 0.9.6.7 (17 Nov) — THE BOOT NO LONGER WAITS ON THE TRACKPAD

**The HP's photo of 0.9.6.6:**
- the splash stopped at "I2C 00:1F.5 at FE010000: not a DesignWare core
  (type 00000000) / press any key for the boot log", and no key worked;
- the I2C step had finished, so 00:15.0/15.1 got their windows and came
  up;
- `i2c_hid_init()` then ran on real hardware for the first time.

**Why it held:**
- `wait_bit()` was 2,000,000 MMIO reads, about 1–2 s on the HP;
- the scan covers 112 addresses per controller;
- it ran before `usb_init()`, and the HP's keyboard is USB.

**Changes:**
- **`kernel/main.c`:**
  - I2C and the trackpad search now run after USB and `usb_hid_init()`;
  - `noi2c` skips both;
  - two log lines say when the step starts.
- **`drivers/i2c.c`:**
  - `wait_bit()` also ends after `I2C_WAIT_TICKS` (5 ticks, 50 ms) of
    `get_ticks()`;
  - the public transfer functions go through `verdict()`: an ETIMEOUT or
    EBUSY marks the bus `stuck` and not ready, and says so once;
  - `i2c_bus_stuck()` is new, and `i2c` shows it.
- **Tests:** `test_i2c` 62; `check_i2c_suite` 18/18. The scan's stop
  guard was MISSED, removed and recorded.

**Kyan's installed 0.9.6.6 does not boot.** The way back:
1. `Update-HavenDOS.cmd` to the ESP;
2. boot the 0.9.6.7 ISO from a stick and choose "Update installed system
   from the ESP";
3. run `update`.

Never ask him to downgrade.

**Next photo:** `dmesg | grep I2C`. Either the controllers time out
(clock off? Linux's intel-lpss may set LPSS private clock registers this
driver does not), or the search finds the trackpad.

## 0.9.6.6 (17 Nov) — WHAT THE HP SHOWED IN 0.9.6.5

Kyan tested 0.9.6.5 on the HP. Windows, the taskbar, Alt+Tab and the
mouse work ("starts to look like a real OS"). The changelog has the
full list of what he reported and what each fix is.

**Fixes:**
- **The Shell's X:**
  - `chrome_take_close()` (shared with the emu86 branch) marks an ESC
    that came from the X, and `shell_read_line()` turns it into `exit`;
  - a real key clears the mark, so a keyboard ESC is never a click;
  - the Shell's title says "exit closes".
- **Full screen fills:**
  - `vga_set_mode_fill()` in `drivers/vga.c`: a cell of any size that
    keeps 1:2, drawn nearest-pixel only while `fbc_fill` is set; every
    other path is unchanged;
  - `shell/chrome.c`'s `grow()`/`shrink()` move the app's 2000 cells
    between the box and 80x25;
  - shrink happens on F11, on `chrome_end()`, and from
    `chrome_leave_front()`, called by `shell/taskswitch.c`'s switcher
    and the taskbar's `bring()`.
- **Hot-plug:** `usb_rescan_all()` never re-ran `usb_hid_init()`.
  - It does now, right after `usb_enumerate()`.
  - `test_kpoll` checks the order `rlxehmbp`.
  - `check_hotplug_suite` has 15/15, two of them new.
- **The trackpad's controller:** `drivers/pci_assign.c` (new).
  - It assigns a 64-bit BAR the firmware left at zero, right after a
    firmware-placed range above 4 GB, choosing the closest free gap.
  - Other devices' BARs are bounded by their alignment and trimmed at
    the next base, never sized.
  - Decoding is off during the write, and the write is read back.
  - `drivers/i2c.c` calls it, and the log line says where the window
    went or why it couldn't.
  - Tests: `test_pci_assign` 44; `check_pci_assign_suite` 12/12 (its
    first run missed 2).
- **The wheel:** the desktop's Start menu (three apps a notch) and
  Files, which both read the mouse themselves.
- **The resolution at boot:** `kernel/main.c` applies a saved grid of
  80x25 or more on the framebuffer console, then `shell_grid_load()`.

**Waiting on photos:**
1. `dmesg | grep monitor`: the monitor is on the unscaled fallback
   again;
2. `dmesg | grep I2C`: whether the window was assigned, and what
   answered;
3. where the cursor is missing;
4. whether the iPhone tethers again after a replug without `pair`.

**Found and NOT fixed:**
- `dmesg | grep x` pages before the pipe once the log is longer than
  the screen, so the grep sees one page. `harness/fixes_0966.py` walks
  the pages.
- The text editor only polls the mouse after a key (`keyboard_waitchar`).
  It is rebuilt with E-2.

**`harness/retro_boot.py` on the branch:** 9/9 twice and 8/9 once after
main was merged in, on the same ISO; the failing check was not captured.
Run it three times before 0.9.7 and look at the one that fails.

**Next:** 0.9.7 (~26 Nov). Merge `emu86` (Retro PC) first. `shell/chrome.c`
conflicts: take main's version, which has `chrome_take_close()`,
`chrome_leave_front()` and the grow code. Then the versioning, E-2, E-3
and E-4 (RM-1005 REV C sections 3 and 7). E-5 HD Audio is in 0.9.9.

## RETRO PC (built 17 Nov on the branch emu86, merged in 0.9.7)

Kyan sent `kernel.img`, K-DOS Beta 1.1b, the oldest build that
survived, and asked for it to run as an emulator inside HavenDOS.

- **The CPU** is `emu/cpu86.c` with `include/emu86.h`:
  - an 8086/80186 interpreter plus the 386's 16-bit additions (the 0F
    group, FS/GS);
  - it refuses the 66h/67h prefixes, CPUID, RDTSC and the system
    instructions with EMU_FAULT, naming the bytes.
- **The PC** is `emu/pcbios.c` with `include/pcbios.h`:
  - the BIOS ROM lives at F000, where stubs trap with `0F FF nn`
    (honoured only when CS==F000);
  - it emulates the 8259, 8253 and 8042, plus INT 10h/13h/16h/1Ah/
    11h/12h/15h/18h/19h;
  - anything it does not provide becomes a notice line, never a silent
    no-op.
- **Disks:**
  - drive 00h is a copy of the image;
  - drive 80h is a 504 KB disk (1×16×63) saved as `RETRO/<ID>.HDD`;
  - there is no path to a real disk. Keep it that way.
- **The app** is `shell/retro.c` (`app_retro`, `retro_set_next`):
  - boxed 80×25;
  - F4 or the window's X leaves, the X through `chrome_take_close()`;
  - Enter from HavenDOS ('\n') reaches the old PC as CR with scancode
    1Ch, since `pc_key` maps it.
- **Images:**
  - `archive/retro/IMAGES.txt` lists them;
  - `tools/make_retro_images.py` checks each one's SHA-256, 8.3 id and
    55AA, and writes the gitignored `include/retro_images.h`.
- **Tests:**
  - `tests/test_emu86.c`, 86 checks, against QEMU's screens and disk
    writes for K-DOS;
  - `tools/check_emu86_suite.py`, 28 planted defects plus one harmless
    one (foreground only);
  - `harness/retro_boot.py`, QEMU end to end, 9/9;
  - `tools/check_emu86_sst.py` + `tests/emu86_sst.c` run the
    SingleStepTests 8088 suite (2,522,158/2,522,158). They are dev-only
    and download the suite; they are not part of `make`.
- **K-DOS's own quirks** are reproduced on purpose, and QEMU agrees:
  - `save` after `time` writes nowhere but prints [OK];
  - `taskman` garbles the screen.
- **HP check for 0.9.7:**
  - boot K-DOS and log in as admin/1234;
  - F4 and the X both come back;
  - F1–F4 on the USB keyboard (now mapped like PS/2).

## START HERE: 0.9.6.5 (16 Nov) — APPS ARE WINDOWS, THE TASKBAR STAYS

Kyan asked for this on 16 November. By his decision it ships in 0.9.6.5:
"settings no mouse", the taskbar always visible, and a title bar with
minimize, full screen and X.

- **`shell/chrome.c` and `include/chrome.h`:**
  - `chrome_layout()` and `chrome_hit()` are pure, and
    `tests/test_window.c` covers them.
  - **Layout:**
    - an any-size app gets title row 0, a viewport at (0,1,pw,ph-2) and
      taskbar row ph-1, but only if ph-2 ≥ 25 and pw ≥ 80;
    - a boxed app is 80×25 between its title row and the taskbar
      (ph ≥ 28);
    - full screen gives an any-size app the whole screen; a boxed app is
      centred and keeps its title;
    - no room means no chrome, as before.
  - **Buttons** are right-aligned, 3 cells each with a 1-cell gap and a
    1-cell margin. Taskbar: Start is cells 0–6; chips start at column 8
    and are 14 wide; the clock is the last 6 cells.
  - **Per task state** (`g_t[slot]`) is reset when `task_id` changes.
  - **`chrome_begin()`** comes from `app_run_inline` (desktop.c) when
    tasks are ready, and `chrome_end()` on exit or crash. Boxed
    surroundings come from `desktop_app_surround` via
    `chrome_set_surround`. "ESC closes" stays on the title bar, and
    `desktop_layout` checks for it.
  - **`chrome_hook()`** runs from `keyboard_getchar` before the mouse
    layer:
    - KEY_FULLSCREEN toggles full screen;
    - outside the box it draws the pointer itself (`vga_phys_*`) and
      acts on `mouse_take_clicks()`;
    - minimize is `task_set_front(0)` + `task_wait_front()`;
    - Start injects KEY_SUPER first;
    - X returns 27;
    - the clock and chips repaint every 25 ticks, or whenever the title
      bar's X cell has gone.
  - The full-screen toggle moves the box's cells (`move_box`) and blanks
    the rows that are no longer covered.
- **`drivers/mouse.c`:**
  - the position lives on the PHYSICAL grid (ratio and clamps use
    `vga_phys_*`);
  - `mouse_get()` returns box coordinates clamped to the box, with
    buttons 0 while outside it;
  - new `mouse_get_phys`, `mouse_outside`, and `mouse_take_clicks`;
    `mouse_get_clicks` returns 0 while outside, keeping the edge.
- **`drivers/vga.c`:** `vga_viewport_set`, `vga_phys_read`,
  `vga_phys_write`.
- **KEY_FULLSCREEN (0x1F0):** PS/2 F11 (0x57) and Alt+Enter; USB usage
  0x44 and Alt+0x28.
- **The Settings mouse fix:** `settings_open` sets UM_ALL and restores
  it; `app_run_inline` does the same around every app. The desktop's
  right-click menu and the Accounts shortcut ran Settings in slot 0,
  where the mouse layer is off.
- `uimouse` and `ui_draw_cursor` hide their pointers while it's outside
  the box.
- **Tests:**
  - `test_window` 25 (new), `check_window_suite` 9/9;
  - `test_kbdinit` 49, `test_uimouse` 53;
  - 7401/7401 across 71 suites;
  - QEMU `window_apps.py` 11/11 ×3.
- **Careful:** `tests/test_chrome.c` is the desktop bars' 58-check
  suite, which is different. It was overwritten by mistake during this
  work, and restored byte for byte from git before release.
- **Unproven on the HP:** all of it. In particular, F11 may be a media
  key there; Alt+Enter is the dependable way back from full screen.

## START HERE: 0.9.6.4 (16 Nov) — THE MONITOR NEVER GETS STUCK

**The HP photo, 16 Nov.** The toast said "Monitor not lit". `gfx on` was
refused as "already lit" before and after `gfx off`, yet TRANSCONF B was
0, DDI_FUNC B 00030000 and DDI_BUF B 80.

**What happened:**
- The watcher's scaled light stopped part-way. `gfx off` removed a
  scaler, a clock and DPLL0, so the attempt had got that far.
- That left the scaler on. The second `XM_EBUSY` test in `xm_plan_on`
  (the scaler) refused every later try, and its report didn't print the
  scaler.
- `xm_plan_off` only cleared what was *enabled*.

**What stopped the scaled light is still unknown.** The next photo of
`dmesg` (or of `gfx on`) will show the step.

**Changes:**
- `xm_b_residue()`: something of B is on but its transcoder isn't.
- `xm_plan_off` clears any scaler of B with a non-zero CTRL, plus its
  window (`R_B_PS_WIN_POSn/SZn`), and any non-zero DDI_FUNC.
- The EBUSY report adds PLANE_CTL B and SCALER B1/B2, an "on:" list, and
  a "not running" line.
- `shell/gfxcmd.c` `light()` is shared by `gfx on`, the watcher
  (`gfx_monitor_light`) and Settings (`gfx_monitor_refit`). It clears
  any residue first. If a scaled apply fails, it keeps
  `g_first`/`g_first_res`, clears B, lights `XM_FIT_CENTRE` (0.9.6.2's
  plan) and sets `g_fell_back`. `say_failure()` formats the step,
  register, wanted and read values for `gfx on`, `dmesg` and the toast.
- Scaler read-back holds are now PS_CTRL = enable bit only, phases = 0,
  window = full.
- `gfx b` gains SCALER_B1, SCL_WIN_SZ and SCALER_A1.

**Tests:**
- `test_xemode` 285, including a replay of the HP state;
- `check_xemode_suite` 47/47;
- 7367/7367 overall;
- `harness/mouse_apps.py` reads the version from version.h.

**The online updater (Kyan, 16 Nov: "with iPhone tethering simple
online updater possible now???"):** `net/tls.c` only offers
TLS_RSA_WITH_AES_128_CBC_SHA256 and does no certificate validation.
Modern servers, GitHub's among them, want ECDHE, which is 0.9.8's TLS
work. Recommended to Kyan: pull "update over the internet" forward from
27H2 into 0.9.8, right after that TLS work. Add an RSA-signed
update.inf, with the key pinned in the kernel and signed by the release
workflow, and keep the ESP, USB and CD sources. **Decided, 16 Nov: yes, in 0.9.8**
(the roadmap doc in the claude.ai project records it). Still open: who
generates the signing key, and where its backup lives.

## START HERE: 0.9.6.3 (16 Nov) — THE MONITOR FILLS, AND THE MOUSE WORKS EVERYWHERE

0.9.6.2 lit the LG (photo, 16 Nov: the HavenDOS screen in the middle of
it). Kyan then asked for the picture to fill the monitor automatically,
and for mouse support in Settings and every app. By his decision, both
ship in 0.9.6.3, bending the fixes-only rule once.

- **Pipe B's scaler** (`drivers/xemode.c`; the comment above
  `xm_fit_window` explains it):
  - `XM_FIT_KEEP` (the default) or `STRETCH` runs the monitor's own best
    mode;
  - PIPESRC is the picture (1024×768), and the plane sits at 0,0;
  - scaler 1 of pipe B (PS_CTRL 0x68980 = 0x80000000, i.e. pipe-bound,
    medium filter) gets a window from `xm_fit_window()` and phases from
    `xm_ps_phase()` (i915's `skl_scaler_calc_phase`);
  - on the LG, KEEP is 1440×1080 at 240,0, with phases 36C0/36C0;
  - WA 14011503117: `XELPD_DISPLAY_ERR_FATAL_MASK` (0x4421C) is set to
    all ones, then 50 ms later (the new `XM_OP_DELAY`) PS_ECC_STAT is
    cleared and the mask restored to its old value;
  - the allow-list gains pipe B's scalers (0x68900–0x68AFF), and the mask
    may only be all-ones or `p->ecc_old`;
  - `gfx off` detaches the scaler;
  - `XM_FIT_CENTRE` is 0.9.6.2 exactly;
  - the scaler arithmetic is 32-bit (the kernel has no `__udivdi3`).
- **The monitor watcher:**
  - `mon_work` in `shell/gfxcmd.c`, a kpoll client running once a second
    (the line is marked kpoll-site-ok);
  - its decisions are the pure `xm_hotplug_step` / `xm_hotplug_lit`:
    believe a change on the second agreeing read, act once per state,
    three tries then quiet until replugged, and OFF on unplug;
  - `g_gfx_busy` keeps it off a running `gfx` command.
- **Config:** `monitor_auto=1` and `monitor_fit=1`. Settings > Display
  has an "HDMI monitor" section; `gfx fit` and `gfx auto` do the same,
  and `gfx_monitor_refit()` re-lights the monitor if it is on.
- **The mouse layer** (`shell/uimouse.c`, `include/uimouse.h`):
  - `drivers/keyboard.c` calls a hook from `keyboard_getchar()`
    (`keyboard_set_mouse_hook`), so it only runs for the task in front;
  - it turns a click on a registered row (`um_row`: arrows from the
    selected row, Enter on the selected one) or button (`um_keys`), or on
    a key hint read off the bottom two rows (`um_hint_key`), into keys;
    the wheel becomes Up/Down (at most 5) and right-click becomes ESC;
  - the pointer is an inverted cell, hidden before every key leaves;
  - the tables are per task slot, reset when a slot's `task_id` changes;
  - `vga_clear()` calls `um_frame()` through `vga_set_clear_hook`;
  - **modes:** 0 for the desktop, Notes, Files, Mines, Chat (saved and
    restored around its loop) and login; HINTS|RIGHT for the games; the
    shell prompt is ZONES|HINTS|POINTER while reading a line and ALL
    while a command runs;
  - **Settings** registers every row (`row()`; information lines are
    `info()`), the sidebar sections (with ESC when the focus is on the
    page) and Y/N. `ui_kit_begin` and `ui_kit_row` register too.
- **The wheel in the drivers:**
  - `mouse_wheel_add` / `mouse_get_wheel` in `drivers/mouse.c`, bounded
    at ±8;
  - USB: byte 3 when the report has 4 bytes or more;
  - I2C: the wheel field, or two contacts, where the y travel in 1/24ths
    of the pad's range makes notches and the pointer doesn't move.
- **Tests:**
  - `test_uimouse` 51 (new), `check_uimouse_suite` 14/14;
  - `test_xemode` 274, `check_xemode_suite` 43/43;
  - `test_i2c_hid` 90, `test_usbhid` 39, `check_usbhid_suite` 8/8;
  - 7356/7356 across 70 suites;
  - QEMU: `harness/mouse_apps.py` 14/14 three runs in a row, `appguard_boot`
    19/19, `resolution_tasks` 8/8, `hid_boot` 3/3, `gfx_boot` 15/15.
- **`harness/qemu.py` `mouse_to`** now uses 4 counts per column and 8
  per row in single steps. `mouse_apps.py` also finds the pointer on a
  screenshot and corrects it, because QEMU's HID queue drops counts when
  it fills. `desktop_layout`'s bell click passes again. Its two
  drawer-layout checks fail on 0.9.6.2 as well and are not this
  release's.
- **Unproven on the HP:**
  - the scaler's picture;
  - auto-on at boot and on plug-in;
  - two-finger scroll on the real pad (contact counts may arrive
    differently);
  - the USB wheel.

## START HERE: 0.9.6.2 (16 Nov) — THE MONITOR'S BUFFER

Fixes only. The changelog has the photos' numbers.

- **The cause of the one-colour monitor.**
  - **What the HP showed:** none of `gfx try`'s four trials gave a
    picture, and the underrun rate barely moved: 1504 before, then 1346,
    1342, 1485 and 1497 of 20000, even with a 64×64 plane. So it wasn't
    bandwidth.
  - **The bug:** on display 13, `PLANE_BUF_CFG` is counted from the start
    of the pipe's MBUS half (i915 `skl_crtc_allocate_ddb` subtracts
    `mbus_ddb_offset()`, which is 2048 for S3/S4). 0.9.6.1 wrote pipe B's
    buffer as absolute 2048–4031.
  - **The fix:** `DDB_B_START`/`DDB_B_END` are now 0/1983. The panel's
    check uses the new `DDB_A_LIMIT` (2048), and `DDB_HALF` is 2048.
- **`gfx try` trial 5 (YELLOW)** moves a live buffer to 0–1983. Every
  trial now writes BUF_CFG from the snapshot, so trial 0 restores it.
- **`xm_buf_outside()`:** `gfx b` prints a four-line diagnosis when
  pipe B's buffer reaches past block 2047.
- **`gfx on`** samples the underrun rate (20,000 reads) after lighting.
- **Next:** if `gfx on` now gives a picture with 0 underruns, the
  monitor works. Then come the remaining 0.9.6.x items from the HP list
  (Alt+Tab, bar, music behind, migrate list, resolution on the HP), then
  0.9.7. If the monitor still shows only colour, the suspects left are
  the SAGV watermarks and CDCLK.
- **Tests:** `test_xemode` 236, `check_xemode_suite` 33/33; 7258/7258 overall.

## START HERE: 0.9.6.1 (16 Nov) — THE FIRST FIXES FROM THE HP

Fixes only (THS-RM-1004 section 12); the changelog has every detail.

- **`resolution` with apps open.** 0.9.6 refused whenever `task_count() > 1`,
  which on the desktop is always. Now `vga_ctx_t` records `cols`/`rows`,
  and `vga_ctx_load()` calls `ctx_reflow()` when a console made for one
  grid is loaded at another: rows are copied at the new width, a viewport
  is centred again, and the cursor is clamped. The shell's prompt-loop
  restore no longer waits for `task_count() <= 1` either.
  `vga_ctx_load()` now takes a non-const context.
- **Welcome chooser.** `login_screen` showed `first_boot_creator()`
  whenever the RAM flag `login_done` was 0, which is every boot. It's now
  gated on `has_own_account()`: any user other than admin, bootos or guest.
- **BOOT Chat** is out of the desktop registry; `chat` with no target prints
  `chat_closed()`.
- **The monitor.** On the HP the LG goes blue edge to edge with
  `gfx color blue`, and `gfx b` shows PIPE_ISR bit 31, which is underrun.
  `gfx on`'s check read IIR, where a masked underrun never latches.
  - New `xm_underrun_hits()`; `gfx b` prints the rate over 20,000 reads.
  - New `gfx try` runs 4 trials, built by `xm_snapshot()` and
    `xm_plan_trial()`: deep WM0, a 64×64 plane, both, and DBOX B credits
    8. Each has its own background colour, and trial 0 restores.
  - **Next:** whichever trial shows a picture becomes the real fix in
    `xm_plan_on`. If none does, the suspects left are SAGV watermarks,
    DBUF slice routing and CDCLK.
- **Tests:**
  - `test_console` 326 and `test_xemode` 226; 7248/7248 overall;
  - `check_console_suite` 38/38;
  - `harness/resolution_tasks.py` 8/8, and 5/7 on the 0.9.6 ISO;
  - `appguard_boot` 19/19.

## START HERE: 0.9.6 "DAEDALUS" — SEVERAL APPS AT ONCE

Kyan chose both halves of the old multitasking promise: cooperative
tasks with background jobs, and Alt+Tab between open apps that keep
their state. Both are in. `changelogs/CHANGELOG-v0.9.6.md` has all of
it; the design argument is the comment at the top of `include/task.h`.
**Read that comment before touching anything that waits.**

- **Every app is a task** (`kernel/task.c`): its own 96 KB stack with a
  canary, its own console (`vga_ctx_t`), its own crash guard
  (`appguard_ctx_t`). Slot 0 is the boot context: the desktop, or the
  shell in Shell Mode. At most 8 tasks (`TASK_MAX`).
- **One task is in front** and owns the screen, keys and mouse buttons.
  The others are PAUSED (they stop at their next keyboard read; the
  default) or RUNNING (they carry on and draw into their own console).
  `task_set_policy()` is per task and apps change it as they go:
  - the shell is paused at its prompt and running during a command;
  - the Music Player runs only while a song plays;
  - the Stopwatch runs only while it counts.
- **Cooperative.** A switch happens only where `kernel_poll()` may
  already run: `keyboard_getchar()` (through a hook the task layer
  registers), `kpoll_sleep_ms()` and `ui_idle()`.
  - `task_yield()` refuses on `kpoll_depth()>0`, inside `kernel_poll()`,
    or inside `task_lock()`.
  - `sleep_ms()` does NOT switch and must not.
  - `tools/check_task_sites.py` (in `make`) refuses task calls in
    `drivers/ usb/ net/ fs/`, a second caller of `task_switch_stack()`,
    and `sleep_ms()` in an app the registry marks `TK_RUN`.
- **Opening an app** (`desktop_run_app()`, `shell/desktop.c`):
  - It spawns a task, brings it to the front and waits in
    `task_wait_front()`. That returns when the caller is in front again:
    the app ended, or the person switched back.
  - The old body is `app_run_inline()`, used when no task can start (no
    slot, no memory, safe mode, `notasks` on the boot line).
  - Opening an app that is already open brings it forward (one of each;
    the Shell is exempt).
  - The registry's new `tasking` field is `TK_PAUSE`, `TK_RUN`
    (Stopwatch, Music Player) or `TK_SOLO` (Install: holds
    `task_lock()`, no switching).
- **Alt+Tab** (`shell/taskswitch.c`):
  - Alt is now tracked on PS/2 (left 38, right E0 38) and on the USB
    modifier byte (`keyboard_usb_mods()`).
  - Alt+Tab produces `KEY_TASKSW` (Shift: `KEY_TASKSW_BACK`), which is
    consumed inside `keyboard_getchar()` and never reaches an app.
  - The switcher draws over a COPY of the current console and loads the
    real one back, so the app under it never knows.
  - The list is in MRU order. Letting go of Alt commits; Enter commits;
    Esc cancels; X closes the highlighted app.
- **The desktop bar** shows a chip per open app: grey when paused, green
  when running behind, "Job N" for a job. Click one to bring it forward.
- **Shell:**
  - `ps` (alias `jobs`) lists tasks;
  - `fg <id|name>` brings one forward; `kill <id|name>` closes one;
  - `<command> &` runs it as a job: its own task and console, running
    behind. When it ends it raises an alert, pauses, and any key closes
    it.
  - `ping` yields between its echoes. `resolution` refuses while other
    apps are open.
- **Security, all three found while writing this:**
  - The front is PINNED (`task_pin_front()`) while `lock` or
    `login_screen()` is up. `task_set_front()` refuses, so Alt+Tab
    cannot leave a lock screen.
  - When a DIFFERENT user signs in, the previous user's apps are closed.
    Otherwise their admin shell is one Alt+Tab away for the next person.
  - The installer is `TK_SOLO`.
- **Fixed on the way:**
  - The Music Player had never played a note: `getchar()!=0`, where "no
    key" is -1.
  - `tools/make_appreg_inc.py` skipped every registry row with `fits`
    set (43 of 50 apps counted); it now fails the build on an unparsed
    row.
  - The QEMU boot harnesses had not booted since 0.9.5.1, which clears
    the screen before the welcome. They wait for the prompt too now.
- **Tests:**
  - new `test_task`, 99 checks, `-m32`, real switches on real stacks;
  - `check_task_suite.py`: 19 of 19 caught;
  - `test_console` +17 (per-task consoles); `check_console_suite.py` +4,
    all caught;
  - `test_kpoll` +2; `test_usbhid` +6;
  - **`make test`: 7214/7214 across 69 suites** (with `migrate`, below).
  - QEMU: `appguard_boot.py` 19/19 (four crashes, each inside a task),
    `helios_boot.py` 32/32.
  - Scripted runs covered the switcher, chips, the Music Player behind
    (its switch count climbing), a `ping &` job, `kill`, the lock, and
    opening an open app.
- **Screenshots:** `HavenDOS-0.9.6-screenshots.zip`. The driver scripts
  were in `/home/claude/probe` and are not in the repo.
- **Limits:**
  - A task runs until it waits: `wget ... &` blocks until done (one
    `http_get()`), and so does anything that computes without waiting.
  - No memory protection (unchanged).
  - No guard page: a stack overflow is caught by the canary at the next
    switch, and memory below the stack is not repaired.
  - `kill` leaks what the task allocated, unless it set a cleanup hook.
  - Two tasks on the network share UDP's one receive slot.
- **Seen once, not reproduced:** in one scripted run, dismissing a crash
  notice with Enter left a second Shell open, as if the Desktop had also
  seen the Enter. The same script run again, and the same steps by
  themselves with Enter and with X, all behaved. If it happens on the
  HP, note what was open.
- **Not proved on the HP.** The framebuffer console and the USB
  keyboard's Alt bit are what the laptop has to confirm: hold Alt, tap
  Tab, and see whether the panel comes up and switches on release.

### Also in 0.9.6: `migrate` (FAT16 -> FAT32 on the same disk)

Kyan's FAT16 install on the HP is stuck at 2 GB. He made an 8 GB empty
partition and asked for a way to move onto it from inside HavenDOS, then
remove the old one once the new one boots. The version stayed 0.9.6:
nothing shipped runs 0.9.6 yet. Hardware steps are in
`docs/MIGRATE-HARDWARE-TEST.md`; the changelog section explains why it is
safe.

- **The pure half, `fs/migrate_plan.c`**, linked by `tests/test_migrate.c`:
  - `MIG_LONG_NAMES`, the dotfiles carried by real name;
  - FAT16's two name forms for each;
  - `mig_fs_signature()`, which must refuse anything recognisable;
  - which types may be taken;
  - both menus.
- **The kernel half, `fs/migrate.c`:**
  - `mig_survey()`;
  - `mig_run()`: questions, then table, then volume, then copy, then
    menu, with a rollback for the volume or copy failing;
  - `mig_finish()`: menu, then zero the boot sector, then remove the
    entry.
  `fs/` must not call the task layer (`check_task_sites.py`), so
  `shell/migratecmd.c` holds the `task_lock()`.
- **`vol=XXXX-XXXX` on the kernel line:**
  - `blk_set_sysvol_serial()` in `fs/blkdev.c` holds the serial;
  - `fat16_init()` (`serial_wanted()`, on every discovery path) and
    `fat32_init()` mount only that volume;
  - `vfs_init()` falls back to the first HavenDOS partition, with a
    `klog` warning.
- **The ESP menu** is written through `esp_install()` with
  `esp_set_menu()` overriding `CFG_TEXT`, so it goes through the same
  verified writer and backup rules as an install. Each HavenDOS entry is
  `search --fs-uuid` plus `vol=`. Windows stays `default=1`.
- **`install.c: havendos_install_volume32()`** formats FAT32 at a range
  that is already a partition, and writes the kernel, the partition's
  menu and the marker. It touches neither the table nor the ESP.
- **Supporting changes:**
  - `gpt_part_t.slot` is the table slot. uninstall uses it now; it used
    the list index before, which is wrong on a table with a hole.
  - `fat16_list_path()` lists any FAT16 folder.
  - `uninstall` refuses with two HavenDOS partitions (`UNINST_E_TWO`).
- **Proof:**
  - `harness/migrate_fat32.py`: 76/76 into the empty partition, and
    76/76 with `--gap`;
  - `test_migrate` 63 and `check_migrate_suite` 15/15;
  - `test_fat32sys` 125 and `check_fat32sys_suite` 23/23;
  - `check_migrate_names.py` in `make`.
- **Not done:**
  - files over the copy buffer (64 MB) are listed, not copied;
  - the FAT32 volume doesn't grow into the space `finish` frees;
  - MBR/BIOS installs are refused.

## 0.9.5.1 — THE MODERN LOOK EVERYWHERE, NEW GAMES AND APPS

Kyan (15 Nov) liked 0.9.5's Settings and System look and asked for it on
every app and screen, including login, setup and the installer, plus new
games and apps. Done. Multitasking followed in 0.9.6 (above).

- **The look is a set of rules plus helpers in `shell/ui.c`**, with
  prototypes in `include/theme.h`. The rules are in the comment block
  above the helpers. Follow them for every new screen:
  - **No dashed boxes.** Use `ui_kit_panel(x,y,w,h,title)`: a filled
    title band over a plain body. `ui_draw_window()` now just calls it.
  - **Top bar:** `ui_draw_taskbar(title)` puts the name on the left,
    "ESC close" at W-17 and the clock at W-6. Keep app stats left of
    col ~56.
  - **Selection:** `ui_sel_colors(&fg,&bg)` gives accent&7 as the
    background, with black or white text. Never use a background in
    8-15, because those blink.
  - **Keys:** `ui_kit_footer(keys)` and `ui_kit_footer_at(y,keys)` draw
    a DARK_GREY strip.
  - **Full-screen apps:** `ui_kit_begin(title,keys)` draws the bar,
    clears the body and draws the footer.
  - **Building blocks:** `ui_kit_heading`, `ui_kit_kv`, `ui_kit_row`,
    `ui_kit_cell` and `ui_kit_bar`.
- **Desktop (`shell/desktop.c`):**
  - The bars are redesigned: date top right; start pill, user and role,
    alerts pill and clock along the bottom.
  - Icons are solid tiles, coloured per category by `catcol[]`.
  - The start menu, submenus, the context menu and the notification
    centre were restyled.
  - `desktop_open_by_name()` matches an id, or a name prefix ignoring
    case.
  - Disk Info, Network Info and User Manager now redirect to
    `app_system_open("storage")`, `app_system_open("network")` and
    `settings_open("accounts")`.
- **New games, in `shell/games2.c`:** `app_2048`, `app_breakout`,
  `app_tictactoe` (easy by default; D switches to perfect minimax) and
  `app_memory`.
- **New apps, in `shell/apps2.c`:**
  - `app_stopwatch`, with a timer mode;
  - `app_convert`, which uses `udiv64()`/`sdiv64()` because the kernel
    has no libgcc;
  - `app_notes`, saved to `HOME/<user>/NOTES.TXT`.
- **Registry and shell:** the new ids are in the desktop registry, in
  `shell_cmds[]` and in `cmddb.c`.
  - The shell runs the new commands through `desktop_open_app()`.
  - `open` lists the app ids; `open <id|name>` opens one.
- **Restyled, dashed rules removed:**
  - Tetris (solid pieces, ghost, sidebar panel), Snake and Pong;
  - Paint, Music, Quiz and Calendar (`packages.c`, `pk_bar`);
  - the apps in `apps_extra.c`;
  - Legal, the boot splash, setup, the ISO installer and login;
  - the shell's welcome and `ls`.
- **Tests:**
  - New `test_games2`, 33 checks, floor 33.
  - `test_chrome` rewritten, floor 42 raised to 58.
  - `test_accounts` gained stubs for what `login.c` now calls
    (`ui_sel_colors`, `vfs_using_disk`, `netdev_count`, `vga_clear`).
  - **`make test`: 7013/7013 across 67 suites.**
- **Screenshots:**
  - HavenDOS-0.9.5.1-screenshots.zip holds the new set and the 0.9.5 set
    in `0.9.5/`.
  - The driver scripts were in `/home/claude/promo` and are not in the
    repo.
- **Fixes found while taking the screenshots:**
  - `toast_blank()` blanks to black, not `desk_bg`. An expired toast left
    a blue stripe across the shell.
  - `shell_run()` clears the screen before the motd.
  - Pong blanks row 1, so the shell line no longer shows through.
  - The notification drawer `NC_W` went from 25 to 34.
  - `login_welcome()` reports the disk (`vfs_using_disk`) and network
    adapters (`netdev_count`) without naming a bus, and centres on any
    size.
  - Settings > About fits 80 columns, and its preview window draws the
    new way.
  - Legal uses `ui_kit_begin` and a panel.
- **Still open:**
  - The "Welcome to HavenDOS / Create new account" chooser
    (`first_boot_creator`) shows on every boot while `login_done` is
    unset, even after setup made an account. This was already true
    before 0.9.5.1.
  - BOOT Chat closes at once with no server.
  - The fortune in the shell welcome wraps mid-word.
- Not proved on the HP. These are all text-mode changes, so the
  framebuffer console should render them like QEMU does, but Kyan hasn't
  seen them on the laptop yet.

## START HERE: 0.9.5 "HEPHAESTUS" — THE APPS, REBUILT

Kyan's list (14 Nov, eight photos): help and man out of date, `users`
useless, guide out of date, themes unchanged in two years, Settings not
useful, three near-identical system apps, and the 0.8.x multitasking
promise. All done except multitasking, which is **0.9.6** (see NEXT).

- **One command reference: `shell/cmddb.c`** plus `include/cmddb.h`.
  - 128 entries, 150 names. Each has name, aliases, topic (`CDB_*`),
    synopsis, summary (max 44 chars), description, examples
    ("cmd\twhat") and see-also.
  - `shell/help.c` is the index: `help`, `help <topic>`,
    `help <command>`, `help all`.
  - `shell/man.c` renders pages into a line buffer (`ml_*`) and scrolls
    them. It also has `man_browse()` (the Manual app),
    `man_pages_view()` with a light markup (the guide), and topic pages.
  - **`tools/check_help.py`** holds the table to `exec_cmd()` both
    ways. Only `.` is exempt.
  - **Adding a command means adding a cmddb entry and a `shell_cmds[]`
    completion, or the build fails.**
- **`users`** is in `shell/userscmd.c`, along with `log`.
  - `shell/login.c` gained `get_user_pwstate()` (0 none, 1 own,
    2 the published default), `get_user_hidden()`,
    `get_user_current()`, `set_user_admin()` (keeps one admin),
    `user_last_login()` and `audit_text()`.
  - The audit log is timestamped, read back at boot, and capped at
    2 KB, dropping whole lines.
  - `passwd` now saves.
- **Themes** are in `shell/ui.c`: 12 base and 8 extra (themes-extra).
  - `theme_t` gained `desk_fg`, `pat_kind`, `pat_ch` and `pat_fg`,
    appended so old readers still line up.
  - The wallpaper is drawn by `ui_pattern_at()` /
    `ui_pattern_at_theme()`. The desktop, login, setup and Settings all
    use it.
  - `.theme` holds the theme NAME. A number from older releases goes
    through `legacy_map[]`.
  - Backgrounds stay in colours 0-7, because 8-15 blink in VGA text
    mode.
  - The `theme` command is in `shell/themecmd.c`.
- **Settings** is `shell/settings.c`, opened with `settings_open(section)`.
  The desktop id `settings` is `app_settings_v2` (fits=1).
  - New config keys in `kernel/config.c`: `desk_pattern`, `desk_info`,
    `shell_fg`, `shell_bg` (unused, kept black) and `prompt`.
  - The desktop exports its pin lists: `desktop_app_count()`,
    `desktop_app_id()`, `desktop_app_name()`, `desktop_app_pinned()`,
    `desktop_app_pin_toggle()`, `desktop_pins_reload()`, and
    `desktop_open_app(id)`.
- **System** is `shell/sysapp.c`, with `app_system_open(tab)`.
  - It replaces the desktop's sysinfo, sysinfop, dashboard and sysmon
    entries, plus the dashboard and `sysinfo` blocks in `shell.c`.
  - `pin_load()` maps those four old ids to `system`.
  - `sys_volume_space()` is shared with `df` and `neofetch`.
  - `lspci.c` exports `pci_describe()`.
- **The guide** is `shell/guide.c`, ten pages; `guide <n>` opens on a
  page.
- **Behaviour fixes:**
  - The default `h=help` alias is gone, and dropped from saved alias
    files.
  - `find` is a recursive glob.
  - `run` and `source` resolve paths from the working directory.
  - `ps`, `df` and `ver` tell the truth.
  - `chmod` and `chown` refuse honestly on FAT.
  - `color` sets the text colour only, and it persists.
  - `ps1` persists.
- Verified in QEMU on an 8 GB FAT32 install (the 0.9.4.1 promo disk,
  kernel swapped in): help, man, the browser, users, theme, ps, df, ver,
  find, the guide, all five System tabs, every Settings section, theme
  migration (old index 0 became Midnight), and the old desktop pins
  becoming one System icon.

## NEXT, AFTER 0.9.6

Nothing is decided; these are the candidates, most useful first:

- **`migrate` on the HP** (`docs/MIGRATE-HARDWARE-TEST.md`): his 8 GB
  partition, the reboot into entry 1, then `migrate finish`.
- **0.9.6 on the HP:**
  - Alt+Tab with the USB keyboard: does the panel commit when Alt is
    released?
  - the chips on a 1024x768 or 1080p bar;
  - the Music Player through the speaker while another app is in front.
- **Still open from 0.9.5.1:**
  - the "Welcome / Create new account" chooser on every boot while
    `login_done` is unset;
  - BOOT Chat closing at once with no server;
  - the shell welcome's fortune wrapping mid-word.
- **Tasks, next steps:**
  - a cleanup hook for apps that hold a socket (BOOT Chat), so `kill`
    can close it;
  - let `wget` yield between reads so a download can run as a job;
  - a receive slot per task in `net/udp.c`.
- **The display road** (0.9.2.2): the monitor lit but showed no picture;
  `gfx color` photos are still owed (`docs/GFX-ON-HARDWARE-TEST.md`
  steps 7-8).

## 0.9.4.1 (13 Nov): FIXES FOUND TAKING THE 1.0 SCREENSHOTS

Kyan asked for screenshots of the working features for the 1.0 trailer.
53 shots were taken in QEMU on an 8 GB FAT32 install; the driver scripts
were in `/home/claude/promo` (not in the repo). Fixes:
- **FAT32 homes:** VFS write and mkdir now create parent directories.
  Before this, nothing could be saved in `~` on FAT32.
- **`vfs_write` on FAT32** returns the byte count on success and -1 on
  failure.
- **`edit`** resolves paths against the working directory.
- **`vga_printf`** handles flags and widths.
- **`calc`** has `^` and reports input it can't read.
- **Setup** says "Step 7 of 7".
- **Snake's** tick check waits for a tick.

Still open:
- A new install pins only the Shell to the desktop.
- `dashboard` says "Multitasking: planned v0.8.x".
- `sysinfo` says "80x25 VGA Text Mode" on a framebuffer.

## START HERE: 0.9.4 "PROMETHEUS" — `install` FROM AN INSTALLED SYSTEM

- **An installed system installs itself.** `fs/install.c`'s
  `image_acquire()` uses the embedded image if this kernel has one;
  otherwise it reads `/boot/havendos.elf` via `fs/sysvol.c` into a pmm
  buffer, cached until `havendos_install_image_release()`.
- **It refuses the disk it runs from:** `havendos_install_target_is_self()`
  calls `inst_disk_is_boot()`, which is `blk_boot_dev()`. Additive returns
  `INSTADD_E_SELF` (-18), whole-disk returns -16, and the picker shows
  `DMODE_SELF`.
- **The wizard knows where it is running.** `from_system()` gives it a
  different welcome screen; ESC returns, and the done screen returns
  instead of rebooting.
- **The desktop Install app** now just runs `iso_install_wizard()`. Its
  old whole-disk installer and progress bar are gone.
- **Tests:**
  - `test_installadd`: 200
  - `check_installadd_suite.py`: 34/34
  - `harness/selfhost.py` (new, QEMU): 14/14. A FAT32 system installs onto
    a USB stick, the kernels match, and the stick boots.
- **NVRAM boot entry: dropped.** Kyan's HP adds one by itself.
- **Limits:**
  - `drivers/ata.c` drives one IDE disk only.
  - The system disk is chosen by bus preference, so a stick copy booted on
    the HP mounts the NVMe's volume. The fix is a volume serial on the
    kernel cmdline.
- **Next:**
  - Hephaestus (0.9.5): port the boxed apps to the real grid.
  - Optimisations: the desktop's once-a-second full repaint; hub
    hot-plug.

## 0.9.3 "GAIA" — FAT32 INSTALLS

Kyan had no monitor (12 Nov) and asked for the RM-1003 items: app port
wave 2 (Hephaestus), the FAT32 formatter (Gaia) and Prometheus, plus
optimisation and bug fixes. **Gaia shipped as 0.9.3.**
- **The installers:** FAT16 up to 2047 MB, FAT32 above it, at most
  32 GB. The rule is in `fs/instsize.c`. The volume is formatted by
  `fs/fat32fmt.c` and filled through `fs/fat32.c`. `v32_wr()` refuses
  any sector outside the volume.
- **`fat32_init()`:** on GPT, the HavenDOS type GUID, never the ESP. On
  MBR, the HAVENDOS label first, then the old first-FAT32 rule.
- **The system volume is PARKED, not dropped, while the slot is
  borrowed.** `fat32_sys_begin()`/`_end()` give it one turn. The VFS
  routes and the new `fs/sysvol.c` take that turn, and `fs/update.c` uses
  sysvol.
- **Found and fixed:**
  - `kernel/main.c` sent every non-FAT16 boot to the installer.
  - FAT16 dotfiles had blank 8.3 names; they're migrated in place.
  - `fat32_format()` over-read its label.
  - `harness/esp_update.py` never installed.
- **Proved in QEMU:**
  - `uefi_dualboot.py --gb 7/8/12`
  - `wholedisk_fat32.py` (new)
  - `esp_update.py` on FAT16 and `--gb 12` FAT32
- **Kyan:** his HP's firmware already created a UEFI boot entry on its
  own, so the NVRAM-entry half of Prometheus is **dropped**.
- **Next:**
  - Prometheus (0.9.4): an installed system installs HavenDOS by copying
    its own `/boot/havendos.elf`. The pass-1 kernel carries no image; see
    `havendos_install_image_available()`.
  - Hephaestus (0.9.5): port more of the 45 boxed apps (`fits=1` in
    `shell/desktop.c`'s appreg).
  - Optimisation: the desktop repaints fully every second; a hub's change
    endpoint isn't polled.
- **Still open from 0.9.2.2:** the monitor's missing picture. Run
  `gfx color` with the monitor connected (docs/GFX-ON-HARDWARE-TEST.md,
  steps 7-8).

## 0.9.2.2: THE MONITOR TOOK THE SIGNAL. THE PICTURE IS MISSING.

**0.9.2.1 on the HP (11 Nov, photos).**
- `gfx on` reported `Lit. 69 writes, every one read back`, with the
  frame counter going `1 -> 4 in 50 ms` and no underrun.
- **The LG came out of standby, lit and black.** So the whole signal
  path works on silicon: DPLL0, DDI B, PHY levels (VBT entry 0),
  transcoder B at 1080p60 in DVI mode, DDI_BUF out of idle. The monitor
  accepts the link and the timing.
- **But no picture.** The plane should show the 1024x768 console centred
  in the frame. A contrast-enhanced photo of the monitor shows no
  structure at all, only backlight glow.
- All plane writes read back: PLANE_CTL 94000008, STRIDE 40,
  POS 009C01C0, SIZE 02FF03FF, SURF 0, COLOR_CTL 2000, BUF_CFG 0FBF0800,
  WM copied from A, DBOX B1038C04 (fields only).
- DBUF S3/S4 were already on (no request written). PIPE_ARB_CTL B went
  0A0F -> 2A0F.

**0.9.2.2 adds the diagnostics, with no guessed fix:**
- **`gfx color [blue|red|green|white|off]`** writes PIPE_BOTTOM_COLOR B
  (0x71034; 10 bits a channel; bits 31:30 kept clear). Read the monitor:
  - all colour = the plane is not shown;
  - colour with a black box = the plane is there but fetching black;
  - still black = pixels don't reach the port.
- **`gfx b`** prints pipe B live (read only): scanline, frame counter,
  PLANE_SURF vs **PLANE_SURFLIVE (0x711AC)**, buffer, WM0, DBOX, ARB,
  BOTTOM, gamma/CSC, DBUF S3/S4, MBUS_CTL, ISR/IIR, DPCLKA.

**Suspects, to rank once the photos come back:**
- **The plane isn't shown at all.** Possible causes:
  - display 13's ARB slots: PIPE_ARB_USE_PROG_SLOTS is set and the
    PLANE_CTL ARB_SLOTS field (30:28) is copied as 1 from pipe A; check
    i915's `adlp_plane_ctl_arb_slots`;
  - the plane may not latch: compare SURFLIVE to SURF;
  - DDB/WM: check i915 `skl_ddb_*` for ADL-P.
- **It's fetching black.** GGTT 0 as seen by pipe B; the DBUF/MBUS path
  from slices 3/4.
- **Pixels don't reach the port.** PIPE_MISC, gamma/CSC, the DVI-mode
  data path.

**USB: the keyboard was on a hub.** Kyan needs the hub for ports. On
xHCI no hub's slot context ever had the Hub flag, port count, MTT or TT
think time. Without it the controller doesn't run split transactions
for low/full-speed devices behind a high-speed hub. **0.9.2.2:**
`usb/hub.c` reads the think time (wHubCharacteristics 6:5) and calls
`usb_hub_info()` before touching any port; `x_hub_info()` sends a
Configure Endpoint with A0 only and Hub/MTT/ports/think time, as Linux's
`xhci_update_hub_device()` does. Not yet confirmed on the HP. A device
plugged into a hub after boot still needs `usb rescan`.

**Tested here:**
- `make test`: 6695/6695 across 64 suites.
- Injection harnesses: `check_xemode_suite` 30/30, `check_hub_suite`
  18/18, `check_xhci_suite` 93/93, `check_usbhid_suite` 7/7.
- QEMU: `gfx_boot` 15/15, `hid_boot` 3/3.

**Next photos:** `docs/GFX-ON-HARDWARE-TEST.md` steps 7-8: `gfx on`,
`gfx color blue`, both screens; then the keyboard on its hub.

## 0.9.2.1 (earlier the same night)

`gfx on` stopped at step 28. PIPE_MBUS_DBOX_CTL's bits 31:25 are
read-only and differ per pipe, so 0.9.2.1 copies and holds only the
fields. Also, USB HID now drives every boot interface of a device; a
receiver's mouse is on interface 1.

## WHAT 0.9.1 FOUND ON THE HP (11 Nov, photos)

The full write-up is the project doc
`havendos-0.9.1-edid-on-the-hp.md`.
- GMBUS EDID read worked first time: 8 writes, 0 refused, no NAK.
- **GMBUS1 reads back as written, SW_RDY still set.** The test model now
  does the same (0.9.2).
- **The monitor:** LG 24GN65R "LG ULTRAGEAR", GSM 5C19.
  - Modes: preferred 1080p144 (346.5 MHz, needs scrambling); 1080p60
    (148.5, VIC 16, **the 0.9.2 target**); 1080p120 (285.5); 1440p75
    (304.25).
  - HF-VSDB: SCDC, 450 MHz max TMDS.
- **The raw 256 bytes are NOT in the tree.** The photo wasn't kept in
  this container, so `tests/test_xemode.c` uses the decoded modes, not
  the bytes. If Kyan re-sends the `gfx edid` raw-bytes photo, add it as a
  fixture with the serial (`0xFF` descriptor) scrubbed and the checksum
  recomputed.

## 0.9.2 (and .1), IN ONE SCREEN

- `drivers/xemode.c` and `include/xemode.h`: the writer. Its parts:
  - `xm_read()`: gated reads;
  - `xm_plan_on()` / `xm_plan_off()`: pure, returning a list of
    operations;
  - `xm_allowed()`: pure; the allow-list;
  - `xm_apply()` → `xm_wr()`: the ONE `GFX_WR`, asking first and reading
    back after.

  The sequence is i915's `hsw_crtc_enable` for HDMI on a combo PHY;
  each step names its i915 function.
- **Mode choice:** `edid_pick()` in `drivers/edid.c` takes progressive,
  ≤340 MHz, ≥ the plane, nearest 60 Hz, then largest. The `gfx edid`
  screen names the same mode.
- **Template, not model:**
  - copied from pipe A: the watermarks, MBUS credits, context latency,
    PLANE_COLOR_CTL, and the plane itself;
  - computed: timings, PLL, line time (DIV_ROUND_UP(htotal·8000/pclk)),
    DDB (S3+S4, blocks 2048-4031), PHY values (i915 HDMI table entry 6
    unless the VBT says otherwise).
- **DVI signalling** (TRANS_DDI_FUNC_CTL 91030000), so no infoframes.
- **`gfx off`** does not clear power-well requests or DBUF slices. It
  never stops a PLL that port A is on.
- **The PLL fix:** `gfx_combo_pll_khz()` doubles the fraction on a
  38.4 MHz reference (WA #22010492432). The HP's DPLL1 `00E001A5` is
  exactly i915's halved HBR entry, so it reads 270 MHz.
- **The VBT** now gives `hdmi_level` (byte 7) and `lane_reversal`
  (flags1 bit 1).
- **`check_gfx_readonly.py`** now covers two writers. It fails if:
  - `xm_wr()` writes before `xm_allowed()`;
  - `xm_allowed()` names any pipe-A offset;
  - GFX_WR appears twice.

## Next, after the photos

- **0.9.3:**
  - HDMI mode with an AVI infoframe (VIDEO_DIP_CTL B, DIP data);
  - pipe B's scaler (PS_CTRL) to fill the monitor, pillarboxed 4:3, or
    stretched as the panel is;
  - `gfx on 120` for 1080p120 (285.5 MHz);
  - `gfx` showing pipe B's state in its summary.
- **0.9.4:** SCDC over GMBUS (I2C 0x54) plus TRANS_DDI_HDMI_SCRAMBLING
  and HIGH_TMDS_CHAR_RATE for 144 Hz.
- **Later:** an extended desktop. That needs a second framebuffer and a
  GGTT mapping for it, which is a different kind of release.

## WHAT 0.9.0 FOUND ON THE HP (11 Nov, photos)

`gfx` worked first time. The full analysis is in the project doc
`havendos-0.9.0-gfx-on-the-hp.md`, and the 96 register values are a
fixture in `tests/test_gfx.c`. The facts 0.9.2 builds on:

| what | value on the HP |
|---|---|
| BAR0 / mapped | 60_01000000 / E2000000 (PSE-36) |
| BAR2 / framebuffer | 40_00000000 / 40_00000000, 1024x768, pitch 4096 |
| panel path | pipe A → transcoder A → DDI A, eDP, DP SST, 8 bpc, **x2** |
| panel timing | 1920x1080 active, 2080x1112 total, hsync 1968-2000 |
| the stretch | PIPESRC A 1024x768 scaled to 1920x1080 by the pipe scaler |
| panel clock | DPLL1 (00E001A5 / 00000088) = **270 MHz**, HBR (0.9.1 misread it as 269.7; fixed in 0.9.2) |
| free | **DPLL0** (stale 018001D4/00002644), **pipe B**, **transcoder B** |
| power wells on | PW_1, PW_A, PW_2, **PW_B**, PW_C (PW_D off) |
| who asked | the **driver** register 45404 = 0000FC0F (the GOP); BIOS reg has none |
| CDCLK | 179.2 MHz (38.4 × 14, CD2X /1.5) |
| HDMI | **DDI B**, combo PHY, GMBUS pin 2, AUX B, no LSPCON |
| hot-plug | SHOTPLUG_CTL_DDI A8: detect on for A and B; B saw a long pulse |
| DC / DMC | DC states off, DMC not loaded |
| FPGA_DBG | 80000001 before and after (firmware left it set) |
| VBT | OpRegion 2.1, RVDA at 6D280018, BDB 253, 2 children of 39 bytes |

**For 0.9.2, the GOP holds the power-well requests in the driver
register.** If HavenDOS ever turns a well off, it is turning off the
GOP's request. 0.9.2 should only ever ADD requests (PW_B is already on)
and never clear one.

## 0.9.1, IN ONE SCREEN

- `drivers/xegmbus.c`, `include/xegmbus.h`: EDID over GMBUS.
  - `gmbus_wr()` is the only write in the file, guarded to
    0xC5100-0xC5120.
  - GMBUS0 is read back after every write.
  - Uses i915's sequence, including the first-NAK retry.
- `drivers/edid.c`, `include/edid.h`: the pure EDID parser.
  - Identity, name, range limits, every DTD in block 0 and CTA
    extensions.
- `drivers/xedisp.c`, four report fixes from the HP photos:
  - requests per requester register;
  - the pipe-scaler line;
  - DDC shown for HDMI only;
  - PLL frequencies and the panel refresh (link M/N).
- `tools/check_gfx_readonly.py`: one file may write, in one function,
  behind its guard; three files never write.
- Tests:
  - `tests/test_edid.c` (99) and `tools/check_edid_suite.py` (24).
  - `test_gfx` 199 with the HP fixture.
  - `check_gfx_suite` 38.

**Not on GitHub as a release:** 0.9.0's workflow failed installing
tools. The runner couldn't resolve Ubuntu's mirror, and the re-run hung
in the same step. Ubuntu's archive was also 503 to this container. If
0.9.1's run fails the same way, it is GitHub/Ubuntu, not the tree:
re-run it later.

## WHAT 0.8.9.9 DID ON THE HP: TETHERING WORKS

Photos of 11 November, 14:31, iPhone attached, Personal Hotspot on:

```
pair            paired (stored record reused) -> StartSession OK
                TLS: failed (-1), reached ClientHello sent,
                mux: connection gone; the device reset the connection
ifconfig dhcp   DHCP OK. IP: 172.20.10.8  GW: 172.20.10.1
ping 172.20.10.1    4 replies
ping 8.8.8.8        4 replies, 20-30 ms (285 ms first)
ping google.com     -> 172.217.17.206, 4 replies
wget google.com     Saved 7.2 KB
```

**The first time HavenDOS reached the internet from real hardware.** All
three 0.8.9.9 fixes held: the interface claim, the split mux read and
the rotated source port. The 2-byte RX skip is now confirmed on a wire.

**Still open: TLS to lockdownd.** The phone resets the TCP connection
right after our ClientHello, with no alert. We offer one cipher suite,
0x003C (AES128-CBC-SHA256). That suite is the lead, but it is
unproved. The cheapest experiment is to also offer 0x002F
(AES128-CBC-SHA), which needs an HMAC-SHA1 first. **Tethering does not
need it,** so it is parked until the display work is done.

Also still never confirmed on the HP, one photo each when convenient:
the 0.8.9.6 write-combining framebuffer (`dmesg`), pointer speed and
reach, and the trackpad (`i2chid`).

Still open, not started: the desktop repaints the whole screen once a
second.

## 0.9.0, IN ONE SCREEN

- `include/xedisp.h`, `drivers/xedisp.c`: the inspector. **Not
  `gfx.h`**: `include/gfx.h` already exists and is the old display-mode
  enum `drivers/vesa.c` and `drivers/mode13.c` use. It was briefly
  overwritten while this release was written, and was caught and
  restored before anything built on it. Check that a file is new before
  writing it.
- `shell/gfxcmd.c`: the `gfx`, `gfx regs` and `gfx vbt` commands, paged.
- `kernel/main.c`: `kernel_fb_phys()`, the framebuffer's physical
  address for the cross-check.
- `tools/check_gfx_readonly.py`, run by `make`: refuses any write in
  the display code. **0.9.2 must change this check on purpose** (it did) when it
  adds `GFX_WR`. Allow the write seam in a separate file, and keep the
  inspector itself read-only.
- `tests/test_gfx.c` (174) and `tools/check_gfx_suite.py` (31/31). The
  model's power wells come from i915's `xelpd_power_wells`, written
  independently of the driver's gates.
- `harness/gfx_boot.py`: QEMU boot, 9/9.
- `tools/check_machine_reset.py`: compares hex literals by value now.
  The old substring test refused `0x60400` (a display register) as port
  0x604.

Every register offset is from Linux i915 (MIT licence), display 13. The
references used are in the file comments, by i915 symbol name. Fetch
them from raw.githubusercontent.com/torvalds/linux; the container
reaches GitHub. Directory: `drivers/gpu/drm/i915/display/`, files
`intel_display_regs.h`, `skl_universal_plane_regs.h`,
`intel_display_power_map.c`, `intel_vbt_defs.h`, `intel_bios.c`,
`intel_opregion.c`, `intel_tc.c`, `intel_ddi.c`, `intel_dpll_mgr.c`,
`intel_mg_phy_regs.h`.

## DECIDED FOR 0.9: AN IRIS XE DISPLAY DRIVER, FOR THE EXTERNAL MONITOR

Kyan, 11 November: GRUB and HavenDOS should use his monitor instead of
the built-in panel. **There is no quick way.** Both just draw into the
framebuffer the UEFI firmware lit, on the screen the firmware chose. So
**0.9 builds a display driver for the Iris Xe** (`8086:46A8`, Alder
Lake-P, display version 13).

**Scope: the DISPLAY ENGINE only**, to light a second screen and draw on
it. NOT acceleration: no GuC/HuC firmware, no command streamer, no
GGTT/PPGTT beyond what scanout needs. The project doc
`havendos-xe-graphics-and-64bit.md` called a full Xe driver
unreachable, and that still holds for acceleration. Modesetting one
output is a bounded subset.

**Two limits to tell Kyan up front:**
- **GRUB will not move.** GRUB runs before HavenDOS, on the firmware's
  choice of screen. The driver takes over once the kernel starts. A
  zero-code thing worth trying first: boot with the lid CLOSED and an
  external keyboard. Many firmwares then light only the external
  monitor, and GRUB and HavenDOS both follow.
- **It cannot be tested in QEMU** (QEMU has no Xe display engine).
  Every step is proved by photos from the HP, so every step must print
  what it did and what it read back.

**Ask Kyan in the first 0.9 chat:**
- Does the monitor connect by **HDMI or USB-C**? HDMI on a combo PHY is
  the reachable first target. USB-C means the Type-C PHY (FIA
  ownership, TC cold handshake) and DP link training, which is a much
  larger step.
- The monitor's model and native resolution.

**Reference:** Intel publishes open-source Programmer's Reference
Manuals; Volume 12 "Display Engine" and Volume 2c registers are the
ones needed. Tiger Lake (display 12) is the closest published
predecessor; check whether an Alder Lake set exists before using TGL's.
Fuchsia's `intel-display` driver is a small, readable reference that
cites PRM sections.

**Steps, each its own release, read-only first:**

| step | what | writes to the GPU? |
|---|---|---|
| 0.9.0 | **CONFIRMED ON THE HP, 11 Nov.** `gfx` inspector: map BAR0 (GTTMMADR, likely above 4 GB -- reuse `kernel/highfb.c`'s PSE-36 windows); print display version, power-well state, which pipes / transcoders / planes / DDIs are on, the panel's pipe, `PLANE_SURF` and stride, and hot-plug status per port. Also reads the VBT, so the HP says which port HDMI is on | **no** |
| 0.9.1 | **CONFIRMED ON THE HP, 11 Nov** (LG 24GN65R, 8 writes, both blocks). EDID from the monitor over GMBUS pin 2 (HDMI on DDI B, no LSPCON -- answered by 0.9.0 on the HP); DP AUX not needed for this machine | only the six GMBUS registers |
| 0.9.2 | **BUILT, NOT YET ON THE HP.** modeset behind an explicit command (`gfx plan` / `gfx on` / `gfx off`): DDI B IO well + DBUF S3/S4, DPLL0 at 148.5 MHz, DPCLKA + TRANS_CLK_SEL, transcoder B 1080p60 DVI, PHY B HDMI levels, DDI_BUF B, plane B MIRRORING pipe A's framebuffer unscaled and centred | **yes**, behind an allow-list; never at boot |
| 0.9.3 | console and desktop follow the new framebuffer (`vga_cols()`/`vga_rows()` already derive the grid); `gfx off` hands back the panel; a boot option once it is proved | yes |

**Rules for this work:**
- Never touch the panel's pipe A. The laptop must stay usable if
  pipe B fails.
- Every write step reads back and prints what it got.
- A fixture in `tests/` models the registers the driver touches, with
  injections, like the xHCI and usbmux suites.

**Standing rules for every release** (Kyan's): push each version to
MGKFN/HavenDOS (the Actions workflow publishes the release with ISO,
source and bundle when `HAVENDOS_VER_NUM` changes and
`changelogs/CHANGELOG-v<ver>.md` exists); keep the repo organised; hand
over a bundle zip. Diagnose from photos -- never ask him to downgrade --
and make failures explain themselves on screen.

---

**Read `HavenDOS-Road-to-1.0-RM1003.pdf` first** for the plan; this file
is the state of the tree. RM-1003 is regenerated by
`python3 docs/rm1003/build.py` and **supersedes RM-1002 in full** — but
see "WHAT RM-1003 ASKED OF HELIOS" below, because Helios delivered two
of its five items on purpose and the reason matters.

`changelogs/CHANGELOG-v0.8.9.9.md` is the most recent release.

**Repository layout (from 0.8.9.5).** The tree is the GitHub repo
MGKFN/HavenDOS. Changelogs are in `changelogs/`, the roadmap PDFs in
`docs/roadmap/`, old archives in `archive/`. Build outputs, test fixtures
and `include/kernel_elf.h` are in `.gitignore` -- `make` regenerates all
of them. Pushing a commit to `main` that changes `HAVENDOS_VER_NUM` makes
`.github/workflows/release.yml` build, test and publish release
`v<version>` with the ISO, source and bundle; a Claude session cannot
create releases itself (HTTP 403), so this is the only release path.

### ON THE VERSION NUMBERS: HELIOS IS TWELVE BETAS

| release | called | what it was |
|---|---|---|
| v0.8.8 | **Helios beta 1** | the console grid, and the timer tick |
| v0.8.8.1 | **Helios beta 2** | the mouse, exFAT, the bignum |
| v0.8.8.2 | **Helios beta 3** | the stretch, the stick, the primality bug |
| v0.8.8.3 | **Helios beta 4** | `rsa`, the keygen timing, and an I2C bus |
| v0.8.8.4 | **Helios beta 5** | the app guard, the viewport, Minefield |
| v0.8.8.5 | **Helios beta 6** | the grid that fits, the heap, the DER writer |
| v0.8.8.6 | **Helios beta 7** | 64x24 -- a console too small for its apps |
| v0.8.8.7 | **Helios beta 8** | the ISO that could not UEFI-boot; the chrome that assumed 80x25 |
| v0.8.8.8 | **Helios beta 9** | its own ESP; the PIT that ran at twice real time |
| v0.8.8.9 | **Helios beta 10** | `uninstall`; X.509 v3 and PKCS#1 v1.5 |
| v0.8.8.10 | **Helios beta 11** | property lists; a request bigger than a packet |
| v0.8.8.11 | **Helios beta 12** | the trackpad; the pair request; the Notepad freeze |
| v0.8.9 | **Helios** | the session: StartSession, TLS client certificates, and a pair record that is kept |
| v0.8.9.1 | **Helios** | `lockdown` is a command; the lockdown reply is printed on screen instead of into an unechoed log |
| v0.8.9.2 | **Helios** | THE USBMUX RECEIVE PATH NEVER CHECKED A SEQUENCE NUMBER -- a retransmitted packet was delivered as new data and every lockdown reply came back one request behind |

One release, twelve drops. The number has to keep going up because
`fs/update.c` compares versions with `ver_cmp()`, and an update whose
version does not look newer than the installed one **is not offered**
— so a second drop under the same number would be invisible to every
machine already running it. That is the whole reason for the extra
digit; it says nothing about size.

**Beta 5 is the first user-facing one.** Betas 1 to 4 were all under
the hood, which Kyan said plainly: *"We now only doing under the
hood."*

---

## READ THIS BEFORE BELIEVING ANYTHING BELOW

### 0.8.9 IS BUILT AND TESTED. SOME OF IT HAS NEVER TOUCHED HARDWARE.

**0.8.9.9 is built and 6130 of 6130 checks pass across 60 suites.**

### 0.8.9.9: THE PHONE'S TWO HALVES

The 0.8.9.8 photos: `pair` reached "paired", StartSession worked, then
TLS failed at "ClientHello sent" with no alert. After that, `lockdown`
got "REFUSED the port", and DHCP said "0 asked, 0 offered,
0 acknowledged". There were three faults, all ours:

1. **The USB core held one interface per device.** usbmux re-selected
   configuration 3 for interface 1. That reset the Ethernet interface to
   alt 0 and dropped its endpoints at the controller, while the NIC
   stayed registered, so every frame failed and the DISCOVER never left.
   **`usb_claim_interface()`** now adds an interface beside the ones
   held: `usb_ep_t.iface` and `.keep`, `usb_find_ep_if()`, and
   `x_configure()` leaves kept endpoints alone. Both phone drivers claim;
   neither selects.
2. **`usbmux_recv()` refused a packet bigger than the reader.** TLS reads
   5 bytes of header first; the phone's handshake flight is one packet.
   Now it serves what fits, stashes the rest and acks the whole packet.
   `test_lockdown` drives the real transport 5-then-rest; its other TLS
   checks use a fake TLS layer, which is why this slipped.
3. **One source port for ever.** The phone still held 0x4854 after the
   broken handshake and RST the next SYN. Now each connection gets a
   fresh port (`usbmux_last_sport()`).

Still unproved on the HP: whether lockdownd accepts our single cipher
suite (0x003C). If not, `pair` will now show the alert number. Also
unproved: whether the hotspot answers DHCP.

### 0.8.9.8: PAIRING APPEARS DONE; DHCP HAD NEVER WORKED

After 0.8.9.7 the iPhone shows the Personal Hotspot indicator -- the
very indicator whose ABSENCE proved on 26 October that tethering needs
pairing. iOS is tethering, which it only does for a trusted host.

But nothing routed, and the cause was older than the phone: DHCP had
never worked in this tree. ipv4.c ARPed for 255.255.255.255 (no reply,
ip_send -2, DISCOVER never on the wire -- a QEMU pcap showed only ARP);
udp.c refused >512 bytes (DHCP is 548); dhcp.c refused replies under
548 (servers send ~300). The fallback 10.0.2.15/10.0.2.2 is QEMU's own,
so in QEMU no lease looked like a lease. All three fixed, plus a
wanted-port filter on udp.c's single receive slot, unicast replies
before an address, option 53/NAK/chaddr. QEMU pcap now shows
DISCOVER/OFFER/REQUEST/ACK. tests/test_dhcp.c (23) and
tools/check_dhcp_suite.py (10) are new.

NEXT ON THE HP: `ifconfig dhcp`, `ping 172.20.10.1` (the phone), then
8.8.8.8 and a name. A failed ping now prints DHCP asked/offered/acked.

### 0.8.9.7: THE PHONE WAS TALKING, AND THE PACKET HAD NO END

On the HP the pair request now goes out on a live connection (0.8.9.5's
hang-up worked) and the phone answered with a usbmux CONTROL packet
(protocol 1). usbmux.c dropped the connection on any non-TCP protocol;
usbmuxd LOGS a CONTROL message's text (type 3 error, 7 info) and keeps
going. Now kept, sanitised, shown by `pair` as `the phone said: ...`.

What it was objecting to, almost certainly: NO ZERO-LENGTH PACKET. The
pair request's first mux packet is exactly MUX_BUF = 2048 = 4 x 512, a
full last USB packet, so the phone kept reading and glued the second
mux packet onto it. usbmuxd sends a ZLP after any multiple of
wMaxPacketSize; mux_send() does now. tests/muxdev.inc now ends a
transfer only on a short packet or a ZLP, so the suite can see it.

Unconfirmed on the HP. Next photo of `pair` shows one of: the Trust
dialog, a lockdownd reply, or the phone's own error sentence.

### 0.8.9.6: PERFORMANCE AND THE POINTER -- NOT YET ON THE HP

Kyan: trackpad dead, USB mouse "heel sloom", everything choppy, cursor
stops mid-screen at high resolution. Six causes found in code:

  1. **The framebuffer was UNCACHED.** highfb.c mapped it PWT, and the
     firmware's MTRR marks the above-4G range UC, so the effective type
     was UC: one stalled bus transaction per pixel. PAT entry 4 is now
     write-combining and framebuffer pages select it; low framebuffers
     get it too (highfb_wc_low(), which turns paging on for every
     machine with a linear framebuffer). `nowc` turns it off. The boot
     log says `Framebuffer memory: write-combining (PAT)` -- THE FIRST
     THING TO CHECK ON THE HP. Also: the PAE builder masked off the PAT
     bit, and a framebuffer over 16 MB overran its window into xHCI's.
  2. **shell/ui.c clamped the cursor to row 23** -- an 80x25 leftover.
  3. **Speed was 4 counts per CELL**, so 240 columns took three times
     the hand movement of 80, and vertical was twice horizontal in
     pixels. 320 counts per screen width now, equal pixels per count.
  4. **The desktop read the pointer once per slow pass.** ui_idle()
     pumps it every 4 ms and returns on movement.
  5. **Trackpad:** the Serial-IO controller can be in D3 (registers
     read FFFFFFFF) -- pci_set_d0() with BAR restore; and the device
     was read straight after its RESET -- ihid_power_and_reset() waits
     for the reset response. `i2chid` prints each step.
  6. **USB storms** (a flapping port rescanning the whole bus every
     second) are held off after three rescans in five seconds; a walk
     that finds nothing on an occupied bus is retried once.

And the kernel log now pins the boot (192 lines) and rings the rest
(320); it used to stop recording entirely once 160 lines were used.

QEMU cannot show the speed (its framebuffer is host memory). It does
show that paging-on-every-machine boots: harness/wc_boot.py, BIOS and
UEFI, 8/8.

### 0.8.9.5: A CONNECTION HELD OPEN ACROSS A KEYGEN

`pair` opened a lockdownd connection, fetched DevicePublicKey, and then
generated two 2048-bit RSA keys -- 54180 ms and 17090 ms on the HP --
before sending anything else. lockdownd closes an idle connection, so
the 3728-byte pair request went into a connection the device had
finished with, and the FIN came back as USB_EXFER (-3), the code for a
corrupted packet.

Two rules now:

  - **Nothing holds a lockdownd connection across a computation.**
    `pair` hangs up, generates, and calls back; `lockdown_connect()` is
    idempotent so the call back is free when the connection is still
    up. `tools/check_pair_idle.py` enforces it.
  - **A close is not a fault.** FIN returns USB_ENODEV and
    `usbmux_why()` / `lockdown_why()` say what happened in a sentence.
    A number says which layer gave up, not what the wire did.

The fixture could already send a FIN -- `queue_tcp()` takes any flags.
No check had ever asked it to. That is the third release running where
the gap was a question nobody had put to a fixture that could answer
it (0.8.9.2: a duplicate packet; 0.8.9.4: a 2048-bit key).

### 0.8.9.4: rsa_keygen_step()'s CODES ARE ALL POSITIVE

RSA_KG_WORKING is 1, RSA_KG_DONE is 2, RSA_KG_FAILED is 3.
shell/paircmd.c read them as the USB_OK/negative-errno convention this
tree uses nearly everywhere else -- `if (r < 0)` for failure and
`if (r == 1)` for done -- so it broke out of the loop after ONE step
and copied a key of zero bits. On the HP: "root key: done in 70 ms"
for something that takes 577 steps and half a second, then "a key too
small to pair with" three functions later. shell/rsacmd.c had it right
all along. tools/check_rsa_kg_loop.py refuses both shapes now.

STAGE 2 IS CONFIRMED ON HARDWARE: `GOT THE DEVICE KEY -- 431 bytes`,
`-----BEGIN RSA PUBLIC KEY-----`. Stages 1 and 2 of pairing work on
the HP as of 0.8.9.3.

**AND THE LESSON, which is bigger than the bug:** tests/test_rsa.c had
only ever generated 512-BIT keys -- quick, and the state machine is
the same at any size. Everything in it passed for three releases while
the only caller that mattered was broken. A suite that drives an API
correctly proves the API works and says NOTHING about whether anybody
else used it that way. It generates a 2048-bit key now and asserts the
bit length, because "the generator says done" and "the key is the size
asked for" are two different claims.

### 0.8.9.3: THE LOCKDOWN REPLY BUDGET WAS A POLL COUNT, NOT A TIME

`LD_POLL_TRIES 20000` -- twenty thousand empty bulk-INs finish in
UNDER TEN MILLISECONDS on the HP. A phone answers QueryType at once
and takes longer over GetValue DevicePublicKey, so stage 2 always
timed out and its reply arrived in time to be read as the answer to
the NEXT request. Every reply one behind, for ever, each perfectly
framed and containing the previous question's answer.

Fixed two ways: the budget is TICKS now (get_ticks() is 10 ms UNITS --
this project has got that wrong twice), and **a read that gives up
tears the channel down**, because lengthening a budget cannot make a
late reply impossible and the answer is still coming. ld_send_plist()
has had that rule for a partial send since 0.8.8.10; the read side
never got it.

THE FIXTURE CANNOT REPRODUCE THE SHIPPED DEFECT, and that is recorded
rather than papered over: in tests one poll costs one tick, so a poll
count and a tick count are the same number there. What the suite
checks is the behaviour the fix specifies.

### STILL OPEN AND SEEN ON THE HP, 9 Nov -- NOT FIXED

- **A USB transaction error took the whole bus down.** `xHCI slot 2
  ep0: USB Transaction Error (cc 4)`, then port 3 removed, then
  ADDRESS_DEVICE refused on ports 2, 9 and 12, then `usb: 0 devices,
  0 disks, 0 NICs after hot-plug`. One device faulting cost every
  device on the bus. NEXT THING TO LOOK AT.
- **The kernel log fills and drops lines** before the interesting part
  of a session: `(log full: later lines were dropped)`.
- **The desktop is choppy.** Undiagnosed. The hot-plug scan and the
  DHCP retry both run off the 100 Hz bottom half and both appear
  repeatedly in that log.

### THE BUG 0.8.9.2 FIXES, AND THE ONE LESSON WORTH CARRYING

`usb/usbmux.c`'s receive path never looked at a packet's SEQUENCE
NUMBER. It added the payload length to the acknowledgement, which is a
count of what this side has seen rather than a position in the
device's stream -- the same number only while every packet arrives
exactly once. So a retransmission was delivered as new data, and on
the HP every lockdown reply came back ONE REQUEST BEHIND: QueryType
answered by the GetValue reply and GetValue by the QueryType reply,
each perfectly framed and perfectly wrong.

**tests/muxdev.inc had never sent the same packet twice.** That is why
5883 checks and 65 injections could not see it. tests/test_xhci.c
records the identical lesson about controller slots -- a resource or a
property that only holds while something never happens needs a test in
which it happens -- and it had not been carried across to the
transport. It has been now: the fixture retransmits, and the checks
were written by reverting the fix and watching them fail first.

### 0.8.9: STAGE 3 IS FINISHED, AND ONE QUESTION IS LEFT

**`pair` IS THE FIRST THING TO RUN ON THE HP**, and it now goes all
the way: the Trust dialog, the record saved to `.pairrec`,
StartSession, a TLS handshake presenting our host certificate as a
CLIENT certificate, and one QueryType sent inside the encrypted
session as proof. It prints `STAGE 3 IS COMPLETE.` or the step it
stopped at.

**THE ONE THING THE TESTS CANNOT ANSWER.** This stack offers exactly
one cipher suite -- `TLS_RSA_WITH_AES_128_CBC_SHA256`, static RSA key
exchange. `openssl s_server` is happy to negotiate it; iOS lockdownd
may not be. That is the single most likely way the hardware test
fails, it is a capability limit rather than a bug in the pairing, and
`tlsinfo` is built to say so -- it prints the suite the peer chose and
the alert number beside it. Part 4 of
`docs/PAIRING-STAGE3-HARDWARE-TEST.md` says exactly what to photograph.

**`net/tls.c` TAKES A TRANSPORT NOW.** It spoke to `net/tcp.c` by name
in nine places, and the lockdown session runs over a usbmux channel
which has no fd. The transport and the client certificate belong to
the SESSION SLOT rather than to a global, because an HTTPS fetch and a
lockdown session can be open at once and a global would send one
session's records down the other's channel -- with both ends reporting
success.

**THE PAIR RECORD HOLDS TWO PRIVATE KEYS, UNENCRYPTED**, on the system
volume at `.pairrec`. There is nothing in this kernel to encrypt them
with. What they can do is bounded: they pair with phones already
paired from this machine. `pair forget` deletes it. `pair show` prints
what is stored.

**`signature_algorithms` WAS MISSING FROM THE ClientHello**, and RFC
5246 7.4.1.4.1 makes that mean "{sha1, rsa}" -- the one thing this
stack cannot sign with. It cost nothing while no CertificateVerify was
ever sent; the first client certificate would have been refused for a
reason nowhere near the certificate.

**THREE FINDINGS ABOUT THE TESTS THEMSELVES**, all in
`CHANGELOG-v0.8.9.md` and all the same shape -- a check that passed for
the wrong reason:

1. `openssl s_server -Verify` **accepts a chain it failed to verify**
   unless `-verify_return_error` is given. For one run the main case of
   the new suite was passing against a judge that was not judging. The
   negative control found it.
2. **Two harnesses existed only as prose.** `net/b64.c` records
   nineteen injections and `usb/pair.c` twenty-seven; neither was ever
   written down as a runnable harness, so none of the forty-six could
   be run again. `tools/check_b64_suite.py` and
   `tools/check_pair_suite.py` now exist.
3. **Seven injections had gone stale** in
   `tools/check_lockdown_suite.py` -- one when 0.8.8.10 replaced
   `usbmux_send()`, six when 0.8.8.11 deleted the base64 decoder they
   aimed at. `inject.py` reports a stale injection rather than counting
   it, which is the only reason any of it surfaced.

New files: `tests/test_tlscc.c`, `tools/check_tls_stages.py`,
`tools/check_tlscc_suite.py`, `tools/check_b64_suite.py`,
`tools/check_pair_suite.py`, `docs/PAIRING-STAGE3-HARDWARE-TEST.md`.

### BETA 12: THE TRACKPAD, AND THE PAIR REQUEST

**`i2chid` IS THE FIRST THING TO RUN ON THE HP.** One screen, made to
be photographed. The ACPI blocker that stopped the trackpad for five
releases turned out to be dodgeable: an I2C-HID descriptor's first
four bytes are always `1E 00 00 01`, so the descriptor register can be
PROBED rather than looked up in AML -- try the handful real hardware
uses, accept the one where what comes back IS a descriptor. If nothing
is found, `i2chid` rescans and lists every address that DID answer,
because "the bus works and the register guess was wrong" and "the bus
is dead" need different next steps.

**`pair` IS THE SECOND.** It asks the phone to trust this computer:
two 2048-bit keys, three certificates (the third certifies the
DEVICE's public key with our root), and a five-kilobyte plist. The
phone should put a Trust dialog on screen. The reply says in words
what happened. (**The record is saved as of 0.8.9** -- this paragraph
describes beta 12, where it was not.) `pair` prints the elapsed time
per key, which is the keygen measurement nobody has ever taken on the
HP.

**A USB mouse used to freeze the machine on a right-click in
Notepad.** `do { mouse_get(...) } while(mb&2);` with nothing in the
loop polling USB and nothing reading the keyboard. `mouse_get()` and
`mouse_get_clicks()` now drain both polled buses, and that loop is
bounded with an ESC out of it. A whole class of consumer -- anything
reading clicks but not keys, like `shell/chat.c` -- never saw USB
input at all.

**Four base64 implementations became one** (`net/b64.c`), and two of
the four took no output capacity at all: `cmd_base64_v3()` with a
384-character argument wrote 513 bytes into a 512-byte array.

New files: `net/b64.c`, `net/der_read.c`, `usb/hid_rd.c`,
`drivers/i2c_hid.c`, `usb/pair.c`, `shell/i2chidcmd.c`,
`shell/paircmd.c`. Five new suites, all under ASAN where a sweep makes
it meaningful.

### THE VERSION NUMBER WENT BACKWARDS ONCE, ON PURPOSE

This drop was built as **0.8.9** and renumbered to **0.8.8.10** at
Kyan's request, to keep Helios inside one version. `ver_cmp()` compares
component by component, so:

```
0.8.8.10 vs 0.8.8.9  ->  1    the update IS offered
0.8.8.10 vs 0.8.9    -> -1    a DOWNGRADE
```

**A machine that already ran `update` to 0.8.9 will not be offered
0.8.8.10 or anything else in the 0.8.8.x series.** It has to be
reinstalled from an ISO. Nothing was shipped as 0.8.9 beyond the one
bundle, so this matters only if that bundle was applied. It is written
down because the next person to renumber a release needs to know the
trap is real and which direction it bites.

### BETA 11: PROPERTY LISTS, AND A MESSAGE BIGGER THAN A PACKET

No new command and no new screen. Stage 3 pieces two and three:

* **`net/plist.c`** writes Apple property lists -- every lockdownd
  message is one, and until now they were string constants in C
  source. The pair request carries three certificates and cannot be
  a format string. Judged by **Python's `plistlib`**, because there
  is no plist reader in this tree and a writer checked against our
  own reader would prove nothing. 93 checks, 23 injected defects, 19
  caught; the four survivors are written down at the end of the file
  and all four are properties of XML rather than gaps.
* **`usbmux_send_stream()`** splits a request across packets.
  `ld_send_plist()` used to refuse anything over 2012 bytes BY NAME
  with "not written yet" -- that refusal is gone. `LD_REQ` is 12288.
  Data that arrives mid-send is stashed and returned before anything
  newer, because those bytes are already acknowledged and the device
  will not send them again.
* **The device's window is warned about, not blocked on.** The reason
  is in `usb/usbmux.c`: the device advertises 131072 bytes, so an
  enforcement path would never run, and an unexercised blocking path
  in a transport is how a working transfer becomes a hang. The
  overrun is counted and logged instead, and `usbmux` prints it.
* **A partial send tears the connection down.** Once segments are
  out, lockdownd is mid-length-prefix and every later request is read
  at the wrong offset with nothing reporting an error. A failure with
  NOTHING on the wire deliberately does the opposite: the stream is
  still aligned and the channel is kept.

**`tests/muxdev.inc` can now hold two packets in flight**, which is
what made the "do not harvest while the stash is occupied" guard
reachable at all, and the fixture now accumulates the host's whole
byte stream -- a segment sent twice with another dropped keeps the
byte count right and shows up nowhere else.

### BETA 10: `uninstall`, AND CERTIFICATES

**`uninstall` IS A SHELL COMMAND NOW.** Boot the ISO, type it. Dry-run
preview, then the word `UNINSTALL` typed in full. It finds our
partition BY TYPE GUID, restores `\EFI\BOOT\BOOTX64.EFI` from
`BOOTX64.HDB`, removes `\EFI\HAVENDOS`, clears the table entry, and
removes the ESP only if WE made it (label `HAVENBOOT` AND no
`\EFI\Microsoft`). It will not touch a fallback loader that is not
ours. It does not erase the partition's data.

New underneath: `gpt_remove_partition()` (index AND type GUID AND
first LBA must all match, or nothing is written) and `fat32_rmdir()`.
`test_installadd` is 151 checks and the headline one is a ROUND TRIP:
install, uninstall, and the foreign loader comes back byte-for-byte.

**PAIRING STAGE 3 HAS STARTED.** `net/x509.c`: X.509 v3 certificates
signed PKCS#1 v1.5 over SHA-256, which finally gives `net/der.c` a
caller. `test_x509` is 45 checks and every verdict is `openssl`'s --
`x509` to parse, `asn1parse` for DER, and `verify` for the signature.

**ONE INJECTION GOT THROUGH THE FIRST VERSION OF THAT SUITE** and is
worth knowing about: encoding the signature at its own byte length
instead of the modulus length is correct 255 times in 256, so one key
and one digest will not catch it. The suite now SEARCHES for a
signature with a zero top byte (~256 signings) and requires the
leading zero to survive. If you add a crypto suite, assume one
sample proves nothing about a 1-in-256 defect.

**STAGE 3 IS NOT FINISHED.** Certificates are one of four pieces. Still
needed: a plist WRITER, splitting a request across mux packets
(`ld_send_plist()` refuses a multi-packet request by name), the
pair-record exchange, and TLS WITH CLIENT CERTIFICATES -- `net/tls.c`
is an HTTPS client and does not do them.

### BETA 9, THE TWO THINGS TO KNOW

**1. THE PIT WAS COUNTING AT TWICE REAL TIME, AND NOW IS NOT.**
`kernel/pit.c` programs channel 0 in mode 3 (`outb(0x43,0x36)`),
where the 8254 decrements the counter by TWO per input clock.
`pit_us()` treated a counter delta of N as N clocks, so it reported
double the elapsed time -- and `sleep_ms(100)` slept about 52 ms,
`get_ticks()` ran at 200 Hz, and every `dmesg` timestamp was
inflated. Every network timeout, retransmission timer, animation
delay and the screensaver countdown was half its nominal value.
Fixed by halving one constant (54927 -> 27464). **Durations
everywhere in the tree are now twice what they were in practice**,
which is what their call sites always asked for; if something that
was tuned by eye now feels slow, that is why.

No suite caught it and none would have: every timing test in the
tree measures the PIT against itself. It was found by screenshotting
a boot with host-clock timestamps.

**2. HAVENDOS CAN NOW INSTALL ON A DISK WITH NO OTHER OS.**
`fs/fat32fmt.c` (a FAT32 formatter, there was only FAT16) and
`fs/espmake.c` (survey + create). The installer reserves 100 MB at
the FRONT of its gap, makes an EFI System Partition there and puts
HavenDOS after it. The boot entry is `\EFI\BOOT\BOOTX64.EFI`, the
firmware fallback path -- no Windows, no bcdedit.

It never consumes an existing partition. An unrecognised partition
with no filesystem signature is REPORTED as a candidate and left
alone; "we did not recognise it" is not "it is empty".

A NAMED NVRAM boot entry is NOT possible from here and the reason is
in `include/espmake.h`: `SetVariable()` is a UEFI runtime service and
a multiboot 1 kernel never receives the EFI system table. It needs
the multiboot 2 EFI handoff, which is a boot-path rewrite.
Nothing native was added in beta 8 on purpose -- every display fix in
it is a coordinate, and a native test that computes a coordinate from
the same macro the kernel uses agrees with itself by construction.
The new evidence is a harness and a control build instead.

### BETA 8: THE ISO DID NOT UEFI-BOOT, AND A CHECK SAID IT DID

Booted under OVMF, the v0.8.8.6 ISO gave `BdsDxe: failed to load
Boot0001 ... Not Found` and fell through to PXE. It carried only
`BOOTIA32.EFI`; an x86_64 machine looks for `BOOTX64.EFI` and nothing
else, and the HP has no CSM to fall back to. `grub-mkrescue` emits
whichever the installed GRUB platform packages allow, so this
depended silently on `grub-efi-amd64-bin` being present in the build
container. `check_iso_bootable.py` now reads the PE machine field out
of the loader on the EFI image and fails the build unless it is
0x8664. Four injections prove it fails for the right reason; a fifth
proved the injection wrong rather than the check and is recorded in
`CHANGELOG-v0.8.8.7.md`.

**OVMF IS INSTALLED IN THIS CONTAINER** (`/usr/share/OVMF/`), and a
previous session claimed it was not. UEFI boots CAN be tested here:
`python3 tools/uefi_boot.py <image> <out-prefix> [--secs=N]
[--keys=ret@20]` boots an image under real firmware and screenshots
it.

### BETA 8: THE gfxmode LIST NEVER REACHED THE KERNEL

GRUB honours the mode in the kernel's own multiboot header
(`boot/boot.S`, `FB_WIDTH`/`FB_HEIGHT` = 1280x800) ABOVE `gfxmode`
and `gfxpayload`. The list beta 7 added to `isodir/boot/grub/grub.cfg`
styles GRUB's menu and stops there -- measured by forcing it to
1920x1080 and still booting 1280x800.

That is the real cause of the 64x24 console: 1280/16 x 800/32 is
exactly 80x25, so it looked right everywhere that can do 1280x800.
The HP cannot, GRUB fell back to "auto", and that gave 1024x768.
Setting the header to 0 ("no preference") is WORSE -- GRUB then skips
the list and "auto" gave 800x600. Both files now say so.

### BETA 7 IS ONE FINDING, AND `layout` FOUND IT IN ONE LINE

His panel is 1024x768. The readable 16-pixel cell gives **64x24** --
SMALLER than the 80x25 every app lays out for -- and beta 6's
`resolution fit` offered it, he took it, and it was saved. A console
under 80x25 cannot be rescued by the viewport: there is nowhere to
centre an 80x25 box inside it.

Measured on a booted ISO: **21 apps draw outside at 64x24, none at
80x25.** Text Editor overflowed by the same 50 cells his machine
reported, which is as exact a reproduction as this project has had.

`vga_fb_app_grid()` is the policy now -- readable cell if the grid is
still at least 80x25, a smaller cell if that is what it takes, a
refusal if the panel cannot do it at all. 1024x768 gets **128x48**. A
saved grid under 80x25 heals itself at boot, once and loudly, because
it could only have been chosen because this OS offered it.

**AND AN ISO WITH AN EMPTY grub.cfg USED TO PASS EVERY CHECK.** Found
by deleting the file and expecting the build to regenerate it; it did
not, and `check_iso_bootable` said ok because the El Torito catalog
was intact. It reads the menu out of the ISO now. The first version
of that check failed the REAL ISO -- `xorriso -extract ... -` returns
0 and writes nothing -- which is worse than the gap it closed, and it
was caught only by extracting the file by hand.

### THE HP ANSWERED BETA 5, AND IT CLOSED THE OLDEST OPEN ITEM

`claude/havendos-0.8.8.4-on-the-hp.md` has it in full. Three findings:

1. **THE 32 GB STICK ENUMERATES.** `port 12: 0951:1666 class 08` then
   `USB MSC Kingston DataTraveler 3.0: 29560 MB`. The item that has
   been top of this list since v0.8.6 is CLOSED. **Reading it is
   still unproved** -- `FAT16: mounted` is the installed partition on
   the NVMe, not the stick.
2. **THE APP GUARD HELD ON REAL SILICON.** `appguard: Shell faulted --
   divide by zero at 001794E9`, and the prompt came back.
3. **I2C HAS NO BAR.** The firmware assigned the two Serial-IO
   controllers no memory window at all, and `00:1F.5` is the SPI
   controller sharing the class code. The trackpad is unreachable
   because there is nothing to talk through -- so the next step is
   PCI resource assignment, which this kernel has never done.

### AND THE ANSWER ON GRAPHICS AND 64-BIT

`claude/havendos-xe-graphics-and-64bit.md`, in full. The short form:

- **An Xe driver is not reachable.** Signed GuC/HuC firmware, GGTT and
  PPGTT, a command streamer, and per-generation display hardware
  whose programming guide is not published in a usable form. It is
  not a hard feature; it is a different project, and it is the one
  item that would consume everything else to find that out.
- **The GPU is already the framebuffer.** `Framebuffer 1280x800 32 bpp
  at FD000000` IS the Xe display engine, programmed by the firmware.
- **More RAM needed no 64-bit at all** and is done -- see below.
- **64-bit is tractable and is its own release.** It buys above-4 GB,
  64-bit bignum limbs, and the ecosystem. It costs a new boot path,
  4-level paging, every assembly stub, and an audit of every
  `uint32_t` used as a pointer in a tree that has been carefully
  32-bit its whole life. PAE is the wrong intermediate step for a
  single flat address space.

### WHAT BETA 5 CHANGED, AND THE FIVE BUGS BOOTING IT FOUND

`CHANGELOG-v0.8.8.4.md` has all of it. The short form:

1. **An app crash no longer panics the machine.** `kernel/appguard.c`
   plus a `crash` command that faults on purpose, because a recovery
   path is the one kind of code a native suite cannot reach.
2. **Apps are no longer nailed to 80x25.** A VIEWPORT in
   `drivers/vga.c`: `vga_cols()` lies to an unconverted app and its
   coordinates are translated into a centred box. No app was
   modified. `appreg_t.fits` marks the two that do use the real grid.
3. **The Windows key** opens the start menu. It was being discarded by
   both keyboard drivers.
4. **A loading screen** driven by `klog()` rather than a timer, with
   the current init step as its caption.
5. **Minefield**, the first app written for the real grid.
6. **The screensaver is off by default**, and `screensaver off`
   actually works now — it never did.
7. **Eight long-running loops** now run the periodic work.

The bugs, all found by booting or by injection and none by reading:

- `appguard_enter()` saved the stack **in its own frame and then
  returned**; the app's stack grew over it and the recovery jumped to
  garbage (`EIP 0x7`). It is a macro now, for the same reason `setjmp`
  is one.
- The "Program stopped" window was dismissed by **the dead app's own
  unread keystrokes** and was on screen for less than a frame. Every
  app crash looked like the app silently quitting.
- `screensaver off` **never did anything**: the desktop's trigger was
  a literal 3000 and never read the config.
- A **leftover GRUB keystroke** dismissed the loading screen before
  anyone saw it.
- Both boot harnesses broke when `verbose_boot`'s default flipped,
  because **that one flag meant two different things** and silently
  deleted the boot log in Shell mode.
- `tools/check_console_suite.py` planted "the hardware cursor is
  placed in app coordinates" and **252 checks missed it** — nothing
  had ever looked at where the caret went.
- `tools/check_mines_suite.py` planted nineteen defects; **four
  survived a suite that had passed 79 of 79**, including one a native
  run cannot see at all (a recursive flood fill, which Linux's
  eight-megabyte stack absorbs and the kernel's 256 KB would not).

### TWO INJECTIONS THAT PROVED NOT TO BE DEFECTS

Recorded, not deleted — the tree's own rule. Both in
`shell/mines_model.c`, both defensive checks against a state the
current rules make impossible, and in both cases the HARNESS is what
established that, by planting the removal and watching a correct suite
shrug:

- the mine check in `flood()`'s inner loop. A queued cell is always a
  zero, so no neighbour of one can be a mine. Measured: 1,499,471
  neighbour examinations, 0 mines.
- the flag decrement in `show_one()`. Nothing can hand it a flagged
  cell. Measured: 7700 reveals, 0 flagged.

Both stay in the model with a note, because the first feature that
queues a non-zero cell or opens a flagged one makes them live.

### WHAT TO TEST ON THE HP, IN ORDER, WITH THE EXACT KEYS

**NEW IN BETA 7 — START HERE:**

**0. Does the console come up at 80 columns or more?** That was the
whole of "some apps go off the screen": your 1024x768 panel gave a
64x24 console, and every app lays out for 80x25.

```
resolution              what grid, and what the panel can do
dmesg | grep Console    the self-heal line, if your saved 64x24 was replaced
layout                  and then: how many apps draw outside (expect none)
```

Expect `Console: the saved 64x24 grid is smaller than...` followed by
`Console: 128x48 instead, and saved`, OR a console already at 80+
columns. If `layout` still names apps after that, send the lines --
but it should name none.

GRUB also offers 1920x1080 first now, so the panel may come up at a
higher mode than 1024x768 and the grid larger than 128x48. Either is
correct.

**AND THE BETA 6 LIST:**

**A. Does the console fill your screen now?** Boot it. Nothing saved a
grid on a fresh install, so it should come up at **120x33** on a
1920x1080 panel instead of a letterboxed 80x25, and `dmesg | grep
Console` should say

```
Console: 120x33 fits this panel, up from 80x25
```

If it still says 80x25, `resolution` will say what the panel reports
and that is the thing to send back. This is proven in the suite
against a simulated 1920x1080 panel and has NEVER RUN ON A REAL ONE,
because QEMU only ever hands this project 1280x800.

**B. Which apps draw off the screen?** The machine answers this now:

```
layout                  opens every app and counts what gets clipped
dmesg | grep layout     one line per app that overflowed
```

43 of 43 apps came back clean at 80x25 in QEMU. At 120x33 each is
boxed into a centred 80x25 window, so the answer should be the same --
and if it is not, that line names the app and the furthest cell it
reached.

**C. Can it READ the stick now that it enumerates?** This is the half
that is still unproved:

```
usb                     the Kingston should be listed
fat32                   does it mount?
exfat
update                  does the updater find an ISO on it?
```

**D. How much memory does it actually see?**

```
dmesg | grep -i "PMM\|Heap"
mem
```

Expect a heap in the tens of megabytes instead of 256 KB, and a PMM
figure near 3071 MB rather than 2047 on a machine with 4 GB or more.
If it warns about the 4 GB ceiling, that is correct and expected.

---

**AND THE BETA 5 LIST, WHICH STILL APPLIES:**

Beta 5 is the first release where most of what changed is visible
without typing anything. Boot the **normal** (first) GRUB entry, not
Shell Mode -- the loading screen is only on the desktop path, because
shell and safe mode are the diagnostic entries and keep their log.

**1. The loading screen.** Right after GRUB. Expect the wordmark, a
ring of twelve dots with a bright comet going round it, and a line
underneath naming the step the kernel is on. The comet moves once per
log line, so on a fast machine it will spin hard and then stop. If it
is NOT there, press nothing and report it -- a keypress deliberately
replaces it with the scrolling log.

**2. The Windows key.** At the desktop, press it. The start menu
should open; press it again and it should close. Works from inside the
menu too. ESC still does the same.
*This has only been tested on PS/2, in QEMU. If the HP's keyboard is
USB-only it goes through a completely different path (a modifier bit,
not a scancode) that has never been exercised on hardware.*

**3. Apps use the whole screen now.** This is the one you have asked
for three times.
```
resolution fit          then ENTER to confirm
```
Then open Paint, System Monitor, Settings -- anything. Each should sit
in a **framed box in the middle** of the screen with a dotted rule
round it, not jammed in the top-left corner. The Shell and Minefield
should fill the whole screen instead, because those two are written
for the real grid.
*Only seen on a 100x50 text grid so far. A 1920x1080 framebuffer takes
the same code path but has not been looked at.*

**4. Minefield.** Start menu -> Games -> Minefield. The board should
fill the screen -- bigger resolution, bigger minefield. Mouse: left
opens, right flags. Keyboard: arrows, SPACE opens, F flags, 1-3
changes difficulty, R restarts, ESC quits.
*The HP's trackpad still does not answer the PS/2 aux port, so unless
a USB mouse is plugged in this is keyboard-only. That is the I2C work,
not this.*

**5. An app crash should NOT take the machine down.** From the desktop,
open the Shell (TAB) and type:
```
crash where          should say the guard is armed for "Shell"
crash div            should close the Shell and show "Program stopped"
```
Then press a key, and the desktop should still be there and still
working. Try `crash null` and `crash opcode` too. `dmesg` afterwards
has the exception and the EIP.

**DO NOT run `crash stack` unless you want to reboot.** It is in the
list on purpose and the command says so: it overwrites memory on its
way down, so the guard catches nothing and the machine wedges with a
garbled screen. It is the demonstration that this is not a sandbox.

```
crash where          at the BOOT CONSOLE (Shell Mode) instead
```
should say NO GUARD IS ARMED, and `crash div` there should panic. That
is correct -- there is no desktop to go back to.

**6. The screensaver should never appear.** It is off by default now.
If it does come on, that is a bug. To turn it on:
```
screensaver 60       and it should now actually work, which it never did
screensaver off
```

**7. Nothing long-running should stop the clock.** Open Tetris or a
screensaver, leave it a minute, quit, then:
```
kpoll                the tick count should have kept climbing
dmesg | grep dhcp    the retries should have kept going
```

**8. And the one that has blocked six releases.** Plug the 32 GB FAT32
stick in, then:
```
usb rescan
usb -vv
```
and report **which port number** it appears on and **exactly what it
says** beside it. `xhci_attach_why()` now names the step that refused
-- "ENABLE_SLOT was refused by the command ring", "the device did not
return the first 8 bytes of its device descriptor", and so on. That
one line is the whole blocker.

**9. And while the machine is up:**
```
i2c                  the two Serial-IO controllers should be listed
i2c scan             every address that answers -- this is the trackpad
```
`i2c scan` has never scanned anything anywhere. One boot of this turns
"the trackpad is probably at one of 0x05, 0x15, 0x2a, 0x2c or 0x4b"
into a fact, and the HID layer can then be written against an address
instead of a list.

---

### THE KEYGEN ESTIMATE IN THIS FILE WAS WRONG BY A FACTOR OF ABOUT 500

"A full RSA-2048 keygen is 15 to 25 minutes" came from the OLD
byte-wise `bn_powmod` at 0.073 s per exponent byte. Measured in QEMU
through the new `rsa keygen` command, ten runs:

| size | time | candidates |
|---|---|---|
| 512 | 0.44 s | 95 |
| 1024 | 0.83 s | 514 |
| **2048** | **1.0 - 4.8 s, median ~2 s** | 122 - 1031 |

**Seconds.** The spread is the candidate search, not the arithmetic.
Anything downstream that was scoped around a multi-minute keygen can
be re-scoped.

**But read "WHAT IS NOT VERIFIED" below before telling anyone it
works.**

- **the 8x16 font has only been seen in QEMU**, at 1280x800. The
  arithmetic is checked at fourteen panel sizes in `test_console`;
  nobody has looked at a 1920x1080 laptop.
- **the USB mouse.** Beta 2's fix has still not been confirmed. What
  Kyan reported back was the new boot line saying no PS/2 mouse
  answered, which is the fix WORKING — it is telling the truth about
  that machine. Whether a USB mouse now moves the cursor is the
  actual test and is unanswered. **The trackpad will not work and is
  not going to**: it is an I2C HID device and this kernel has no I2C
  driver. That is a release of its own, not a bug.
- **exFAT has never read a real stick**, and neither has the
  updater's new exFAT arm. Both read an image `mkfs.exfat` wrote, the
  FUSE driver populated and `fsck.exfat` called clean.
- **no TLS handshake since `rsa_public_encrypt()` moved onto
  `net/bignum.c`** in beta 2. No harness here completes one.

`docs/HELIOS-HARDWARE-TEST.md` is the five minutes on the HP that
settles them. Run it before the next release builds on any of them.

### WHAT 0.8.8.2 DID

`CHANGELOG-v0.8.8.2.md` is the long version.

**1. THE TEXT WAS STRETCHED, AND IT WAS NOT THE SCALER.**

`fbc_fit()` picked the glyph scale separately per axis: 1280x800 at
80x25 gave sx=2, sy=4, so every character was drawn sixteen pixels
wide and THIRTY-TWO tall. On 1920x1080 it was 3 and 5.

The scale factors were not the mistake. **80x25 of 8x8 cells is
640x200, an aspect ratio of 16:5**, and no panel is that shape, so no
pair of equal scales can fill one. 80x25 of **8x16** cells is 640x400
— 16:10, and 1280x800 divided by exactly two in both axes.

So: `include/font8x16.h`, generated by `tools/make_font8x16.py` from
`koi8x16.bdf` (X11 font-misc-cyrillic, "may be distributed and
modified without restrictions", quoted in the header — same
arrangement as `font8x8.h`, which is Hepper's public-domain font8x8).
And `fbc_fit()` now takes the **minimum** of the two scales and
centres the remainder, because a square cell is not negotiable and
filling the panel is.

**"Switch to real graphics" would have changed nothing.** The console
already IS a framebuffer. What was wrong was the shape of the cell.

Consequences: 240x135 no longer fits 1080p (135 rows of 16 pixels is
2160 scanlines); 2560x1440 is no longer "capped"; `resolution fit` on
1280x800 lands on exactly 80x25, which is what that panel wants.

**The text console is untouched** — its 80x50 mode uploads 8 rows
into plane 2 and that hardware wants exactly 8.

**2. THE DESKTOP ICON GRID WAS TWO COLUMNS AT ANY WIDTH.**

The literal 2 in five places in `shell/desktop.c`. The chrome already
scaled from `vga_rows()`/`vga_cols()`; the icon field did not, so 45
of 80 columns were empty and 85 of 120. One `icon_cols()` now, because
`icon_hit()` and `draw_icons()` disagreeing means clicking one icon
and launching another.

**3. THE 32 GB STICK: THE UPDATER READ FAT32 ONLY.**

Reported four releases running. `fs/update_src.c` called
`fat32_scan_volumes()` and nothing else, and `update` said so in small
print. **A stick of 32 GB or more is exFAT by default.** FAT32 is
still tried first; exFAT is the fallback. Safe for the same reason
FAT32 is and FAT16 is not: it is a separate driver with its own mount
slot, and `fs/update.c` writes the system volume through `fs/fat16.c`.

**4. A LIVE BUG IN THE PRIMALITY TEST — see the stage 3 section.**

**1. THE MOUSE WORKS — AND IT WAS NEVER THE POLLING.**

`mouse_is_ready()` returned a single flag set only by the PS/2 reset
handshake. On a laptop whose trackpad is not behind the 8042 — most of
them since about 2012 — nothing acknowledges that reset, the flag
stayed 0, and the desktop never read the pointer. **A USB mouse was
enumerated, claimed and polled correctly, and then ignored**, because
the only thing that could set the flag was a port that was not there.

Readiness now has two sources: `ps2_ready || usb_pointers > 0`, with
the USB count rebuilt from what is present on each enumeration rather
than incremented across rescans.

The boot log said `mouse polled (8042 IRQ12 off)` on a machine with no
PS/2 mouse. It now says **`no mouse answered the aux port (a USB mouse
still works)`**, which is the line that would have made this a
five-minute diagnosis instead of a release.

**The polling was wrong too, but less than it looked.**
`kernel_poll()` ran from `keyboard_waitchar()`'s idle loop and the
desktop calls `keyboard_getchar()`, so in the desktop the bottom half
never ran at all. It is now in `getchar()`. It is deliberately **not**
in `keyboard_haschar()` — that is a predicate, callers use it in tight
loops, and work that runs from a predicate runs at a depth nobody
counted.

**2. exFAT, READ-ONLY, AND THE CONSOLE GRID PERSISTS.**

`fs/exfat.c`: both cluster walks, because exFAT has two and a reader
that handles one is wrong about half the time in a way that looks like
a corrupt disk. `exfat` reuses `fat_scan_volumes()` with a
`FATTYPE_EXFAT` filter rather than walking the partition table again.
Writing needs the allocation bitmap kept in step with the FAT and is a
release of its own; `include/exfat.h` has no write function in it.

`resolution 100x50` now survives a reboot — it was applied and never
written down. Saved only on a **confirmed** mode change, because the
confirm prompt exists so an unreadable grid can be backed out of, and
saving before confirmation would persist exactly the grid that broke
the screen. `resolution fit` picks a grid with at least 16 pixels per
cell: 1280x800 → 80x50, 1920x1080 → 120x67, 3840x2160 → 240x135.

**There is still no 8x16 font in this tree** — not one byte of glyph
data for it. `fit` doubles the 8x8 and looks doubled, which is the
honest half of "make everything size better".

**This one needs a decision, not more code.** Drawing 256 glyphs is a
day's work. Taking an existing bitmap font is faster and is a
**licensing choice** — it is Kyan's to make, not mine, and I am not
going to pull a font into the tree on his behalf. Until then `fit` is
what there is.

**3. net/bignum.c — AND THE TWO DEFECTS ITS SUITE CAUGHT.**

Limb arithmetic with Montgomery reduction, checked against CPython and
`openssl genrsa`. `rsa_public_encrypt()` moved onto it, so TLS key
exchange stops pausing. **The suite did not pass first time — 273 of
277 — and both failures were real:** see "THE BIGNUM, AND WHY IT IS
TRUSTWORTHY" below. Those two are the most useful thing in this
release to read before writing any more arithmetic.

**1. THE CONSOLE CAN EXPRESS ANY GRID — CHOSEN BY THE USER, NOT AT BOOT.**

`VGA_COLS_MAX` was 90 and `VGA_ROWS_MAX` 60 because 720 pixels over an
8-dot character clock is 90 columns and 480 scanlines over an 8-line
cell is 60 rows. Those are facts about a CRTC, and `fbc_fit()` clamped
the **framebuffer** grid to them while `vga_set_mode()` refused anything
that was not one of the four text modes **before looking at which
console was active**. On a machine with no text memory, the thing
deciding how much screen HavenDOS could use was a register table that
machine cannot execute.

Now: any grid inside 320x180 and 32400 cells, on a framebuffer; the
four register sets, untouched, on VGA text memory. `resolution` takes
`CxR` and `max`, and a refusal says **which** of the four limits it hit.

**AND THE AUTO-DETECT IS DELIBERATELY ABSENT.** See "WHAT RM-1003 ASKED
OF HELIOS" below. The boot grid is still 80x25 and the desktop still
pins 25 rows, so nothing regressed — which is the whole reason the
auto-detect is not here.

**2. SOMETHING RUNS ON A TIMER.** `kpoll_tick()` in IRQ0 counts and sets
due flags; `kernel_poll()` runs the work from the keyboard's idle loop.
Three clients: DHCP retry with backoff, carrier transitions, and USB
hot-plug off the root ports.

The phrase *"nothing in this kernel runs on a timer"* is gone from this
file and from the source.

**AND IRQ0 IS CONFIRMED ARRIVING.** The tick count climbs — about 825
ticks over four seconds in QEMU, which is 100 Hz give or take a TCG
host under load. That is the first evidence this project has had that
IRQ0 reaches a handler at all; `kernel/idt.c` records that
`irq_common_stub` was missing its `push %esp` for an unknown number of
releases and nothing noticed, because nothing depended on it.

The boot log of every run now carries:

```
[   3.141]  ok  kpoll: 3 periodic task(s) at 100 Hz
[  28.874]      dhcp: no address yet, asking again (try 1 of 5)
```

That second line is a retry nobody typed, twenty-five seconds after the
one-shot at boot gave up.

**3. THE BOOT LOG'S IRQ12 CLAIM — AND THE NOTE ABOUT IT WAS WRONG TOO.**

The previous handoff said the slave PIC stays masked, so IRQ12 cannot
fire. **That is false.** `irq_enable_mouse()` unmasks IRQ12 *and* the
cascade, and `kernel/main.c` calls it on the line immediately before
printing that entry.

Three layers have to agree, and the PIC is only the middle one:

1. **the 8042 must generate it.** `drivers/mouse.c` clears bit 1 of the
   config byte — *"IRQ12 stays off, we poll instead"*. So it never does.
2. **the PIC must not mask it.** This layer was fine.
3. **something must be registered for it.** Nothing is.

A note blaming layer 2 would have sent somebody to edit the one layer
that was innocent. **A recorded gap is a hypothesis, not a finding** —
v0.8.7.6 wrote down that it could not tell `tx_seq` from `rx_seq` and
was right that the check was impossible and wrong about why.

The line reads `PS/2: keyboard on IRQ1, mouse polled (8042 IRQ12 off)`,
and `check_boot_log.py` refuses a boot log line claiming work on an IRQ
nothing registers a handler for.

### WHAT RM-1003 ASKED OF HELIOS, AND WHY TWO OF FIVE IS RIGHT

RM-1003 calls 0.8.8 *"any grid, chosen at boot"* and lists five work
items. **Do not read this release as that release.**

| RM-1003 | shipped |
|---|---|
| 1. Mode discovery — ask the firmware, enumerate VBE, choose by panel | **no** |
| 2. A console sized at runtime | **yes**, and it is most of the release |
| 3. The viewport layer | **no** |
| 4. A confirm-or-revert timer | already existed (v0.7.11), confirmed working |
| 5. An 8x16 font option | **no** |

**RM-1003's own box is the reason.** *"Without it this release is a
regression. A 240x67 console with 45 apps still drawing at 80x25 puts
every one of them in the top-left corner of a very large screen, which
is worse than the centred box they sit in today."* That is exactly
right, and it applies to choosing a big grid at boot whether or not
anything else changed.

So the half that had to come first landed: the console can **express**
any grid, `tools/check_console_grid.py` keeps the stride honest, and
`tests/test_console.c` compiles both consoles for the first time. The
other three items — discovery, the viewport, and an 8x16 font so that
240x135 on a 1080p panel is *readable* rather than merely possible —
are a console release of their own, and they belong together because
each one alone is a regression.

**RM-1003 is otherwise unchanged and still supersedes RM-1002 in full.**
It should be regenerated at the next plan revision, when 0.8.8 can be
written up as done and the remaining three given a release.

### WHAT BOOTING 0.8.8 FOUND THAT NO SUITE COULD

Four things, and `harness/helios_boot.py` exists because of them.

**A PERIODIC CLIENT'S LOG LINE LANDS ON TOP OF THE SCREEN.** The first
boot after wiring the clients up printed a DHCP retry over `dmesg`'s own
pager prompt:

```
-- more -- (any key, Q to stop)[  28.874]      dhcp: no addre
ss yet, asking again (try 1 of 5)
```

`klog`'s live echo was safe only for as long as every call came from a
driver bringing itself up, before anything was on the screen. The
clients log from `kernel_poll()`, which runs at exactly the moments the
screen belongs to somebody else. `include/klog.h` says the echo exists
so a kernel that dies halfway through init has already said how far it
got — an argument about **init** — so `kernel/main.c` calls
`klog_set_echo(0)` after "System ready" and the ring is what `dmesg`
reads.

**THE FRAMEBUFFER TEXT DECODER ASSUMED THE GRID FILLS THE SCREEN.**
`harness/fbtext.py` computed a cell as `W//cols` by `H//rows`.
`drivers/vga.c` picks an integer scale per axis and **centres** the
result. On 1280x800 at 80x25 the two agree, and that is the only panel
QEMU has been run at here. On 1366x768 the old arithmetic drifts a pixel
per column and the decode turns to noise a third of the way across. It
surfaced because `resolution 100x50` is a 1x2 scale with 240-pixel
margins, and the harness read a working screen as ASCII art.

**TWO COMMANDS PAGE, WITH TWO DIFFERENT PROMPTS.** `dmesg` stops with
`-- more -- (any key, Q to stop)`, `help` with `-- more -- press any
key --`. The harness typed the next command into the open pager twice:
`kpoll` was swallowed whole, and `resolution reset` arrived as `ution
reset` with its first three characters consumed as the keys that
dismissed three pages. **The shell then reported a command that does not
exist**, which reads nothing like an unread prompt. And the obvious fix
is wrong: `-- more --` stays visible after a key dismisses it, so it has
to be the **last** thing on screen.

**THE CONSOLE IS SLOWER AT A BIG GRID.** 100x50 on 1280x800 is 5000
cells of 8x16 physical pixels per repaint. A person types at five
characters a second and will not see it; a harness at twenty can.

---

### STAGES 0, 1 AND 2 ARE ALL CLOSED ON HARDWARE.

**Nothing in the pairing road is waiting for a boot.** 0.8.8 "Helios"
has since shipped, so the next work IS stage 3 — and the measurements
that put Helios ahead of it are kept below, because the part of them
about the bignum is still the scope of stage 3.

**31 October, second boot, v0.8.7.9:**

```
ok  lockdown: GOT DevicePublicKey -- 431 bytes
    lockdown  18516->62078  seq 620 ack 1220
            requests 2  replies 2
            reply: 918 bytes in 1 packets
            length prefix: 00 00 03 92 = 914
ok          value: 431 bytes
ok          -----BEGIN RSA PUBLIC KEY-----
```

- **`seq 620`** = 286 + 334 sent, **`ack 1220`** = 302 + 918 received.
  The byte-stream arithmetic holds across two requests on one
  connection.
- **`value: 431 bytes`** — a full 2048-bit PEM. **This was the test.**
  Base64 that stopped at the first wrapped line would have produced
  about sixty bytes under the same `-----BEGIN RSA PUBLIC KEY-----`
  heading and looked like a key.
- **No trust prompt was needed.** The phone handed its public key to a
  host it has no pairing record for, so **stage 2 does not need stage
  3** — the one result that could have reordered the road.

### STAGE 1, THE BOOT BEFORE IT

**31 October, on the HP:**

```
ok  lockdown: LOCKDOWND ANSWERED -- com.apple.mobile.lockdown
    reply: 301 bytes in 1 packets
    length prefix: 00 00 01 29 = 297
```

The first time this kernel has talked to a **service** on the phone
rather than to its mux. Four things settled with it:

- **the length prefix does not count itself** — 297 declared against a
  301-byte reply, the opposite of the mux header four bytes below it
- **`seq 286 ack 302`** = 1+285 and 1+301: the ack arithmetic is right,
  and so is acking at ISN+1 rather than usbmuxd's `tx_ack++`
- **`their window 131072`** — the `<<8` on the way in is right
- **`errs 0`**

**AND ONE CORRECTION.** `reply: 301 bytes in 1 packets`. The
accumulator in `usb/lockdown.c` was built because libimobiledevice's
`internal_plist_send()` writes the length and the body as two separate
`service_send()` calls. **The device does not** — it sends them
together, and a reader written for one packet would have worked. The
accumulator stays (it handles both, the one-packet case is tested as
the contrast, and a reply larger than the window arrives in pieces
anyway) but the stated reason was about upstream's HOST side and did
not transfer to the device. **An argument about one end of a protocol
is not evidence about the other.**

**v0.8.7.9 adds stage 2**: GetValue for DevicePublicKey, same
connection, no cryptography. `usb lockdown` runs both.

### WHY HELIOS CAME FIRST — AND THE MEASUREMENTS THAT SCOPE STAGE 3

**Decided with Kyan, 31 October, and Helios has now shipped.** Stage 3
is the pair request, and it is several releases of security-critical
code rather than one more request. Two things were established before
deciding, and they are the scope of stage 3 rather than a reason to
delay it any further:

**1. THE EXISTING BIGNUM CANNOT DO KEY GENERATION — not slowly, at
all.** `net/tls_crypto.c` has `bn_powmod()` and `rsa_public_encrypt()`
and that is all. There is **no general multiply, no division and no
modular inverse**, and keygen needs all three: `phi = (p-1)(q-1)` is a
full multiply, and `d = e^-1 mod phi` is an inverse.

What is there is BYTE-WISE double-and-add, which was fine for its one
job (e=65537 is 17 bits). Measured, compiled -O2 on a fast container
CPU, 2048-bit modulus:

```
modexp, 17-bit exponent (e=65537)      0.163 s
...per exponent BYTE                   0.073 s
=> a 2048-bit private exponent          18.6 s
=> one Miller-Rabin round, 1024-bit     ~2.3 s
```

So 30-60 s per private-key operation on the HP, and **RSA-2048 keygen
is roughly 15-25 minutes** — four 1024-bit primes, each ~35 candidates
surviving trial division into Miller-Rabin.

**2. UPSTREAM NEEDS MORE THAN ONE KEY.** libimobiledevice's
`common/userpref.c`, `pair_record_generate_keys_and_certs()`: **two
RSA-2048 key pairs** (root and host), **three X.509 v3 certificates**
with critical basicConstraints and keyUsage extensions, all **SHA-256
signed**, in a PairRecord with HostID and SystemBUID.

So stage 3 is: a limb-based bignum, Miller-Rabin, RSA keygen, a DER
encoder, an X.509 v3 builder, PKCS#1 v1.5 signing, a plist WRITER, and
splitting a request across mux packets -- `ld_send_plist()` refuses a
multi-packet request by name today. Plus suites and injection
harnesses for all of it, because **a broken RSA that looks like it
works is the worst outcome this project could produce.**

**AND THAT WAS WHY HELIOS CAME FIRST, which it now has.** A 15-25 minute keygen on a
kernel where nothing runs on a timer is a completely frozen machine:
no progress, and no way to tell a slow prime search from a hang.
0.8.8's tick and `kernel_poll()` are exactly the fix, and they exist
now: the keygen yields through `kpoll_sleep_ms()`, shows progress and
stays interruptible. Building the one
feature most likely to LOOK like a crash, on a kernel that cannot tell
you it is not one, is the wrong order.

**When stage 3 does start, the bignum is the first piece.** It is pure
logic, testable natively against published RSA test vectors with no
phone involved, and it makes TLS faster as a side effect. Nothing
about it is wasted by waiting.

### AND THE MAGIC IS 0xFACEFACE

**30 October, on the HP. Stage 1 got further than any suite could show
and was refused over one constant.**

```
usbmux: SYN -> port 62078, from 18516
warn usbmux: magic FACEFACE, expected FEEDFACE
warn usbmux: the SYN/ACK was unreadable (-3)
```

and the packet `usb mux` showed afterwards:

```
last packet: 36 bytes
00 00 00 06 00 00 00 24 FA CE FA CE 00 00 00 01
```

protocol **6 (TCP)**, length **36** = 16 header + 20 TCP, magic
**FACEFACE**, and `rx_seq 1` mirroring our SYN's `tx_seq`. **That is
the SYN/ACK.** The phone parsed our mux header, our TCP header, the
port and the sequence number, and answered.

**usbmuxd never reads the magic.** `src/device.c` has exactly two
occurrences: the struct field, and `send_packet()` writing it on the
way OUT. `device_data_input()` validates the LENGTH and nothing else.
The host writes 0xFEEDFACE, the device writes 0xFACEFACE, and nobody
notices because nobody looks.

Fixed in v0.8.7.8: the magic is read and reported, never believed.

**How it got in matters more than the fix.** The check was not written
for stage 1 — it came from v0.8.7.3 guarding the VERSION exchange, and
v0.8.7.6 correctly scoped it to the sixteen-byte header. All of that
was right. **It had simply never run against a real packet**, because
stage 0 only ever received a VERSION reply, which uses the eight-byte
header and skips it. Stage 1 is the first sixteen-byte-header packet
this kernel has ever received from a device, and the check failed on
the first one.

v0.8.7.7's changelog says every deliberate departure from usbmuxd is
marked and argued, and lists two. **This was a third, undeclared, and
it arrived by carrying a guard forward rather than by adding one. A
departure you inherit is still a departure.**

That was 30 October. The next boot closed stage 1 — see the top of
this file.

**`docs/HELIOS-HARDWARE-TEST.md` is 0.8.8's five minutes on the HP**,
and the one line in it that can change the road is the tick count: if
IRQ0 does not arrive on that chipset, the bottom half does not run on
the machine this project is built for, and stage 3's keygen is back to
being a frozen machine. Worth knowing before the bignum is written.

**`docs/LOCKDOWN-HARDWARE-TEST.md` is the five minutes that settle it.**
Read that, not this file, when you sit down at the laptop. It names the
five outcomes, what each one means, and which of two framing decisions
to doubt first if the answer is silence.

Stage 0 closed on 26 October: the phone answered a VERSION packet with
twenty bytes, the first thing it has ever sent back over any channel.
**v0.8.7.7 is stage 1** — a TCP connection over the mux, and QueryType
to lockdownd on port 62078. It needs no cryptography and changes nothing
on the phone.

### WHAT 0.8.7.7 FIXED THAT NOTHING HAD EXERCISED

**Three sequence-number rules in the mux header, all three wrong.**
`tx_seq` and `rx_seq` read like counters and neither is one:

- `tx_seq` advances only on a packet that CARRIES it, so the VERSION
  packet must not move it. 0.8.7.6 advanced unconditionally.
- the SETUP packet RESETS the pair — tx to 0, rx to 0xFFFF — and writes
  those values before advancing. 0xFFFF is "nothing received yet".
- `rx_seq` is the device's own rx_seq field mirrored straight back, not
  a tally of arrivals.

0.8.7.6 sent `tx 1 rx 1` where usbmuxd sends `tx 0 rx FFFF`.

**Why nothing caught it, and the lesson.** The only sequenced packet the
kernel had ever sent was one SETUP, and the two wrong rules happened to
produce the same number for both fields. The suite asserted 1 and 1 and
the driver obliged. The file even recorded that it could not tell the
two fields apart — **it was right that the check was impossible and
wrong about why.** Two wrong values that happen to be equal look exactly
like a field you cannot test.

`usb mux` prints the pair now. After a SETUP and nothing else it reads
`mux seq: tx 1 rx FFFF`.

**And the harness found a real bug while establishing why a fourth
injection could not fire: a SETUP that failed to send was never sent
again.** The VERSION is answered, the version becomes 2, the header
becomes sixteen bytes, the SETUP fails — and `usbmux_handshake()`
returned the known version unconditionally for ever after. A channel
permanently out of step with the device, reporting itself healthy.
`usb mux` twice in a row is the path that reaches it. The setup is owed
until it gets out.

### THE PROTOCOL IS NO LONGER A GUESS

0.8.7.3 shipped a sixteen-byte header because it **reasoned about** the
protocol. Everything added in 0.8.7.7 was read out of the two
implementations known to work against a real device — usbmuxd's
`src/device.c` for the mux and its TCP, libimobiledevice's
`common/property_list_service.c` and `src/lockdown.c` for the plists.
The interface triple FF/FE/02 matches usbmuxd's `src/usb.h`, and port
62078 is its `.port = 0xf27e`.

**Where this driver deliberately differs, the difference is marked and
argued in the source.** There are exactly two:

- **the window is what this kernel can take** (1792 bytes), not
  usbmuxd's 131072, which would invite the overflow the advertisement
  exists to prevent. Derived from `MUX_BUF` in one place.
- **the device's SYN is acked at ISN + 1.** usbmuxd does `tx_ack++` from
  zero, which is right only because the ISN has always been 0 — an
  assumption that is unfalsifiable as written. Byte-identical for ISN 0,
  correct for anything else, and LOGGED when it is not 0.

### AND THE ISO BUILDS AGAIN — THE TOOLS ARE INSTALLABLE

0.8.7.6's handoff said its container had no grub, xorriso or qemu, so
`make` had never been run end to end and the QEMU harnesses had not run
at all. **That is fixed and it is worth knowing how**, because the next
container will start the same way:

```
apt-get update
apt-get install -y --no-install-recommends xorriso mtools dosfstools \
    grub-common grub2-common grub-pc-bin grub-efi-ia32-bin \
    grub-efi-amd64-bin gdisk parted qemu-system-x86 \
    gcc-multilib nasm exfatprogs exfat-fuse openssl
pip install --break-system-packages hid-parser
```

`apt-get update` first — without it the packages are "unable to locate".
Two repositories 403 through the proxy and are ignored harmlessly.

With those present, in this container:

- **`make` completes**, fifteen build checks included.
- **`make test`: 3213 of 3213** across 40 suites.
- **the ISO builds and `check_iso_bootable` passes** — BIOS and UEFI.
- **`fsck.vfat`, `mtools`, `sgdisk` and `parted`** judge the filesystem
  suites again, which is the discipline they exist under.

### harness/lockdown_boot.py — AND IT FOUND SOMETHING

**12 of 12. The kernel boots with `usb/lockdown.c` in it.** QEMU has no
iPhone so it cannot settle stage 1, but it settles what no suite can:
that `usb lockdown` DISPATCHES rather than falling through to the plain
bus listing (0.8.6.6's lesson, which cost a round trip), that it is
documented on `usb`'s own usage list, and that with no device on the bus
it refuses in six seconds rather than spending its twenty-thousand-poll
budget — which at the keyboard is indistinguishable from a wedge.

**And the first version of the command got its own screen wrong.** With
no iPhone at all it printed the generic failure, sending the reader to
doubt the TCP framing when the framing was never reached. Three causes
behind one screen is `x_control()`'s mistake in the shell, where it
costs a trip to the laptop. Found by booting it.

### THE SUITES PASSED FIRST RUN AND WERE FULL OF HOLES

`test_usbmux` (216 checks) and `test_lockdown` (123) both passed on
their first run. The harnesses then lost **sixteen injections between
them** — 5 and 11. The twenty that survived say more than the 339
checks did.

Three of the five, and the most useful finding in the release, shared one
shape: **a refusal that is arithmetic rather than a named error code.**
Remove the length-field guard and `mux_recv()` returns `len - hdr` —
for a length of 4 and a header of 8 that is **-4, USB_ENODEV, "no
controller, or nothing on the port."** A four-byte length field would
have sent the next person to check whether the phone was plugged in. A
twenty-byte header read out of an eighteen-byte packet returns -2,
USB_ESTALL, "the device returned STALL" — it did no such thing. **Every
such test asserts the exact code now.** `x_control()` returning (3) for
six causes, in the one shape a return value can take it.

The rest were shapes this tree already has names for, and
`CHANGELOG-v0.8.7.7.md` lists all five: a fixture value that cannot
distinguish anything (`tcp_state` is 2 whether or not it reconnected —
the device counts SYNs now); a subject masked by a guard somewhere else;
a property that passed by luck (the scanner's anchoring — in the reply
used, the first "Type" sits inside "QueryType" and the next `<string>`
after it happens to be the right one); a subject that never came under
load (the poll budget, because the fixture delivered the prefix
instantly and there was one wait rather than two); and an injection that
was not a defect at all.

### ONE MODEL OF A PHONE, IN ONE FILE

**`tests/muxdev.inc`** is now the only simulated iPhone in the tree, and
both mux suites include it. Two copies of a device model drift apart,
which is what `tools/check_diskname_sync.py` exists to refuse;
`tests/blkbus.inc` is the same arrangement one layer down.

And it is **not a parrot.** It validates what arrives the way usbmuxd
does — a length field that does not match the transfer, a missing magic,
a header that is not five words, ports that are not this connection's,
**and a sequence number it was not expecting** — and records *why* it
refused. That last one is why it exists: the sequence arithmetic has no
screen of its own, and a device that shrugs at wrong arithmetic cannot
tell a correct driver from one that merely sends plausible packets.

**It is deliberately NOT stricter than the device in one place.** A zero
TCP checksum is counted, not refused, because usbmuxd never fills that
field and the device accepts it. A fixture stricter than the real thing
fails correct drivers, which is its own kind of lie.

### ANSWERED, 26 OCTOBER: "(3)" WAS THE EVENT RING

**Do not run `dmesg | grep xHCI` to chase this. It is found and fixed.**
The line would have named a completion code belonging to a different
device.

`usb cfg` reported *"the device would not describe it (3)"* for every
configuration of every device — including the webcam and the MediaTek
Bluetooth, which no driver has ever touched. The decisive photograph was
a **fresh boot of 0.8.7.4 with the phone attached, addresses 1/2/3, no
rescan**, with all six reads already failing. That killed "degrades over
rescans", and left the phone's presence as the only difference from the
healthy 10:18 boot.

**`evt_wait()` returned the next event of the right TYPE and never
checked which slot or endpoint it was for.** A transfer that times out
returns with its TRB still live; the controller finishes it later; the
event arrives with no waiter; the next synchronous caller — another
endpoint, another device — reads it as its own result. DHCP against an
untrusted phone timed out and abandoned several TRBs every boot, and the
six descriptor reads each took one.

Fixed in 0.8.7.5: `evt_pump()` is the ring's only consumer, events are
filed by owner (`ep_busy` or `ep_sync`), an event nobody owns is dropped,
and a timeout stops its endpoint instead of abandoning it. 310 tests, 82
injections. `CHANGELOG-v0.8.7.5.md` has the whole chain.

**The lesson worth keeping.** The old `evt_drain()` was written in
0.8.5.1 *because* the event ring is shared, and its comment says so. It
got the async direction right and then argued the synchronous direction
was safe because `x_data()` "runs to completion before any poll happens"
— while the comment forty lines above it stated that a timed-out
`x_data()` leaves its TRB live. **The tree contained both halves of the
proof and never put them together.** When two comments in one file
disagree, one of them is a bug.

Also: the two tests that proved `evt_drain()` left a foreign event alone
each ended by consuming it with an explicit `evt_wait()` so the next test
"starts clean". That hand cleanup was exactly what the real system never
does, and it hid this for three releases. **A test that tidies up after
the thing it is testing is testing the tidying.**

**Not the slot leak.** `out->addr` is read from slot context dword 3 --
the address the CONTROLLER assigned -- and an xHCI does not reclaim
addresses until reset, so a rescan handing out 4, 5, 6 after a boot
used 1, 2, 3 is expected rather than a leak.

### ANSWERED, 26 OCTOBER: THE PHONE NEEDS PAIRING

With the phone attached, **every `usb rescan` re-prompted for trust**
and **the hotspot indicator never appeared**. Both say the same thing:
the pairing is never completed, so iOS never activates tethering. It
was not sending frames. There was nothing wrong with the receive path
-- there was nothing on the link.

So the standing question of three releases is closed. The Ethernet
interface is OFFERED without a trust handshake and is NOT USABLE
without one. The phone accepting SET_CONFIGURATION, accepting
SET_INTERFACE and returning a real MAC does not turn it on.

**v0.8.7.3 is stage 0 of the road there**: `usb mux`, the transport for
the channel pairing runs over. The one boot that matters:

```
usb mux
```

If the device answers a VERSION packet, the channel works and stages 1
to 4 are a long but known road. If it does not, the last line of that
screen is the raw packet, and it is what says the framing is wrong.

Decided with Kyan, 26 October: attempt the pairing stack; if it does
not come off, an old Android (RNDIS or CDC-NCM, no pairing at all) or a
Wi-Fi-to-Ethernet bridge plus a USB adapter. He cannot run cable across
the room, which is what rules out the adapter on its own.

### ANSWERED, 26 OCTOBER: 0.8.7.5 AND 0.8.7.6 BOTH LANDED

**The event-ring fix is confirmed on hardware.** `usb cfg` described
every configuration of every device — the webcam, all four of the
phone's, the Bluetooth with its seven alternate settings. No `(3)`.

The detail that matters: DHCP **still ran and still timed out** on that
boot (1.600 → 3.806). Transfers were abandoned, and nothing downstream
noticed. That is the fix proving itself rather than the situation
avoiding it.

**And `usb mux` found the interface and the phone ANSWERED** — twenty
bytes, the first thing it has sent back over any channel in any release:

```
00 00 00 00   protocol 0, VERSION
00 00 00 14   length 20
00 00 00 02   major 2       <- the "magic 2" the driver complained about
00 00 00 00   minor 0
00 00 00 00   padding
```

An **eight**-byte header, not sixteen. The magic and the sequence
numbers are a version-2 addition and cannot be on the packet that
establishes the version. Fixed in 0.8.7.6, along with a second bug
behind it: the version was read at offset 16, the padding, so a phone
answering "2" would have been filed as version 0 anyway.

**The phone speaks usbmux 2.0.** That is a yes.

### AND THE TWO INTERFACES WERE NEVER IN COMPETITION

This file used to say the USB core claims one interface per device, so
usbmux and Ethernet cannot be held at once. The core's limit is real.
But `usb cfg` showed configuration 3 carries **both**:

```
interface 1  class FF/FE/02   Apple Mobile Device
interface 2  class FF/FD/01   APPLE USB ETHERNET
```

`usbmux_open()` took the first configuration with a mux interface —
index 2, which has no Ethernet — so claiming the channel threw away the
configuration tethering needs, every time it ran. It now prefers the one
carrying both. **Nobody had looked at the descriptors before asserting
the constraint.**

### CONFIRMED ON THE HP, 26 OCTOBER 13:52 — THE CHANNEL WORKS

```
Kyan@havendos:~# usb mux
Opening the Apple Mobile Device interface...
     usbmux: 05AC:12A8 cfg 3 if 1 is Apple Mobile Device, with Ethernet
ok   usbmux: open, ep 85 in / 04 out, 512/512 bytes
Sending VERSION...
ok   usbmux: THE DEVICE ANSWERED -- version 2
     usbmux: SETUP sent
     usbmux  05AC:12A8  if 1  ep 85/04
             version 2  tx 2  rx 1  errs 0
```

`tx 2 rx 1` is exactly right: VERSION and SETUP out, one reply in.
`errs 0`. **Three stages closed in one afternoon** — the event ring, the
framing, and the configuration choice.

**STAGE 1 IS WRITTEN. v0.8.7.7. It is waiting for one boot.**

This section used to say "START HERE: STAGE 1" and list the four steps.
All four are built:

1. `usbmux_connect(MUX_PORT_LOCKDOWN)` — SYN, SYN/ACK, ACK over
   `MUX_PROTO_TCP`, with a twenty-byte BSD tcphdr and a window in
   256-byte units. `usb/usbmux.c`.
2. Length-prefixed XML plists, **and the length does not count
   itself** — the opposite of the mux header four bytes below it in the
   same byte stream. `usb/lockdown.c`.
3. `QueryType`, and the answer scanned for
   `<key>Type</key><string>com.apple.mobile.lockdown</string>`.
4. `GetValue` for `DevicePublicKey` — **stage 2, NOT written.** One more
   request on the same connection, still no cryptography.

Run `usb lockdown`. `docs/LOCKDOWN-HARDWARE-TEST.md` names the five
outcomes.

Stage 3 — the pair request — is where RSA and X.509 arrive and is the
hard one. **Do not start stage 3 before 1 and 2 answer.**

Two things to know before writing stage 2:

- **the request still goes out as ONE mux packet.** Stage 3's pair
  request carries a certificate, which is more than one packet and more
  than `LD_BUF`; `ld_send_plist()` refuses it **by name** rather than
  half-sending it. Splitting a request across packets is correct and is
  not written.
- **there is no XML parser**, only a bounded scanner that finds
  `<key>NAME</key>` and reads the `<string>` after it. Stage 2 needs a
  base64 key out of a plist, and that is where a real reader has to
  arrive.

### THE OTHER THING THE LAPTOP HAS NOT ANSWERED

**Does an Ethernet frame cross?** v0.8.7.1 raised the xHCI buffers past
a frame's size and no boot since has had the phone attached, so `rx`
and `tx` on `usb eth` have never been seen moving. Everything else in
this release is downstream of that.

The sequence, with the phone unlocked, trusted and hotspot ON:

```
usb rescan           it asks for an address now, and says what it got
usb eth              rx and tx -- are they still 0/0/N and 0/N?
ifconfig             does it say "address from DHCP"?
ping 172.20.10.1     the phone itself, before anything else
```

`usb eth`'s hex line is readable now; v0.8.7 printed `%04X` literally.

### WHAT 26 OCTOBER SETTLED

- **`usb cfg` is healthy.** Every device describes itself in full,
  including the MediaTek Bluetooth's ten interfaces and alternates. The
  "would not describe it (3)" of v0.8.7 is gone.
- **The stick enumerates and mounts**, and no port reports `no answer`.
  The v0.8.6.7 SuperSpeed fix is holding.
- **The probe works on the real phone.** `SET_CONFIGURATION` to the
  tethering configuration, `SET_INTERFACE` to alt 1, and a real MAC
  back (`0A:C7:B5:93:8C:B1`). No pairing handshake was needed to get
  that far, which answers the open question of the last three releases.

### v0.8.7 RAN ON THE HP, AND EVERYTHING IT ADDED WAS REFUSED

26 October, first boot. The probe WORKED -- `SET_CONFIGURATION` to the
tethering configuration, `SET_INTERFACE` to alt 1, and a real MAC back
from the phone (`0A:C7:B5:93:8C:B1`, which `ifconfig` shows). Then:

```
carrier 0   rx 0/0/19440   tx 0/48
```

Nineteen thousand receive failures, forty-eight refused frames, not one
byte on the wire. **Neither was the driver's fault.** `usb/xhci_hc.c`
copies every transfer through a fixed buffer and refuses anything
longer, before the controller is touched -- 1024 bytes synchronous,
**64** asynchronous. An Ethernet frame is 1514. Both are 2048 in
v0.8.7.1.

And `usb eth` printed `%04X` literally, because klog implements `%4x`
and not `%04X`, and an unsupported specifier consumes no argument -- so
`if 1452 alt 4776` was the vendor and product ids two columns right.
The one diagnostic the release depends on, broken by its own format
string. Fixed, with a build check.

**And `usb cfg` reported *"the device would not describe it (3)"* for
EVERY configuration of EVERY device**, including the MediaTek Bluetooth
that has nothing to do with tethering.

**That is answered: it was the event ring, fixed in 0.8.7.5.** See the
first section of this file. The reasoning recorded here at the time --
that both bugs above refuse locally, so nothing reached the controller
and it could not have been wedged by this driver -- was correct about
those two bugs and wrong about the conclusion. Something else *was*
reaching the controller: DHCP, writing to a phone that never answered,
abandoning a live TRB on every retry.

Worth keeping for the shape of the mistake: three releases of theories
about `usb cfg` all assumed the fault was in the path that *reads*
descriptors. It was in a path that had nothing to do with descriptors
and simply shared a queue with them.



**v0.8.6.7 is the last release this laptop exercised, and it PASSED.**
On 25 October, after switching the HP's default bootloader to GRUB:
`update` from a USB stick works, and the SuperSpeed fix landed. Four of
the previous handoff's unproved items closed in one boot.

**What the HP has now exercised**, across 0.8.7 to 0.8.7.4:

| What 0.8.7 adds | On the HP? |
|---|---|
| `net/netdev.c` — one NIC table and dispatch | yes, probe and registration |
| alternate settings in `usb/core.c` | yes, cfg 3 / if 2 / alt 1 accepted |
| Configure Endpoint DROP flags in `usb/xhci_hc.c` | yes |
| `usb/ethernet.c` — Apple USB Ethernet | yes, MAC and endpoints read |
| `usb eth`, and the raw framing dump | yes |
| a frame actually crossing | **no** |

**Every bug in 0.8.7.1 through 0.8.7.5 was found by this laptop, and
none by QEMU.** The klog format bug, the transfer-buffer sizing, the
DHCP that never retried, and the event ring: four for four. The suites
were green the whole time. That is the argument for `docs/USB-ETHERNET-
HARDWARE-TEST.md` being the first thing read, not this file.

**`docs/USB-ETHERNET-HARDWARE-TEST.md` is the five minutes that settle
it.** Read that, not this section, when you sit down at the laptop.

### The first five minutes, in order

Phone unlocked, trusted, **Personal Hotspot ON**, plugged in BEFORE
boot. Boot installed, not live.

```
ver                  0.8.7 took
dmesg | grep NIC     the one line that says whether any of it worked
usb eth              THE TEST -- the raw first transfer
net
ping 8.8.8.8
```

**`usb eth`'s last line is the important one.** It prints the first
transfer **exactly as it arrived, before the driver stripped
anything**, because the framing in `usb/ethernet.c` is read off the
published Linux `ipheth` driver and no Apple document confirms it. An
Ethernet frame starts with a six-byte destination and a fresh tethered
link is full of broadcasts, so:

- **two bytes, then `FF FF FF FF FF FF`** → the framing is right.
- **`FF FF` immediately** → there is no prefix; set `IPHETH_RX_SKIP` to 0.
- **anything else** → that is the prefix length, and nobody has written
  it down.

---

## Where this is

**HavenDOS dual-boots beside Windows 11 on a real laptop** (18 October,
v0.8.3), and **as of v0.8.4 it can be upgraded on that laptop without
reinstalling.**

**IT RUNS ON THE HP, AND IT INSTALLS AGAIN.** As of v0.8.5.4 the
additive install completes on real hardware on two different laptops —
Kyan's HP (NVMe, beside Windows) and a friend's older HP (SATA, beside
Linux Mint). What remains on both is making the partition bootable by
hand. That is 0.9.2 "Prometheus".

**IT READS A USB STICK, AND AS OF 25 OCTOBER IT UPDATES FROM ONE.**
0.8.6 read the Kingston on the HP; 0.8.6.7 fixed SuperSpeed enumeration
and `update` from a stick was confirmed working on the laptop.

The guarantee, unchanged and re-proved every release:

> Outside the new partition, **four sectors** are written: the two GPT
> headers and one sector of each entry array. Their LBAs are printed on
> screen before anything is written. Inside the new partition,
> everything — it is free space. On the EFI System Partition, files are
> **added**; nothing is deleted and nothing is overwritten without a
> verified copy.

0.8.6's second guarantee, and why the block layer registers removable
disks last:

> **A USB stick cannot renumber a fixed disk.** `tests/test_blkdev.c`
> holds it.

0.8.7 adds no guarantee of that kind. It adds a NIC, and a NIC cannot
lose data — which is why its preference order is about predictability
rather than safety, and why that is written down in `include/netdev.h`
rather than left to be inferred.

Seven releases got here:

- **0.8.2 "Bedrock"** — FAT32.
- **0.8.3 "Lodger"** — the additive installer; the first end-to-end UEFI boot.
- **0.8.3.1** — AHCI, NVMe writing, the MMIO seam, and six bugs found on metal.
- **0.8.4 "Hermes"** — `update` from the EFI System Partition.
- **0.8.5 "Atlas"** — the USB core with two back-ends, xHCI, HID.
- **0.8.5.1–.6** — the four reasons 0.8.5 did not work, and `make test`
  learning to fail.
- **0.8.6 "Argo"** — USB mass storage, hubs, and one block layer under
  what were three bus-dispatch switches.
- **0.8.6.1–.7** — everything the HP said, ending in the SuperSpeed
  `bMaxPacketSize0` exponent.
- **0.8.7 "Iris"** — the NIC layer, alternate settings, and Apple USB
  Ethernet. Below.
- **0.8.7.3–.9** — usbmux stage 0 and lockdownd stages 1 and 2, all
  three proved on the HP on 31 October.
- **0.8.8 "Helios"** — any grid the user asks for, and the tick. Top of
  this file.

## 0.8.7, and what the grep found

0.8.6 closed by telling its successor to grep `net/` for the
bus-dispatch shape. **`net/ethernet.c` was clean.** The shape was one
layer below it, in `net/net.c`: three switches on one `static int
nic_type`, a fourth place deciding the probe order, and the numbering
written as a comment.

So the table came before the driver. `net/netdev.c` owns the table, the
dispatch, the bus word, both orders and a MAC cached at registration —
on a USB NIC `get_mac()` is a control transfer and `net/arp.c` asks
twice per reply. `tools/check_nic_dispatch.py` refuses a driver call
outside it.

**Carry this into 0.8.8.** The pattern has now held three times:
`fs/blkdev.c` for disks, `net/netdev.c` for NICs, and in both cases the
grep found the dispatch one layer below where the previous release
guessed it would be. 0.8.8 "Helios" adds no bus — it is the console —
but 0.9.x adds a sound device and an input device, and **neither
`drivers/speaker.c` nor the mouse path has been grepped for the same
shape.**

## Next: PAIRING STAGE 3 — from Miller-Rabin on

Scoped and measured below under "WHY HELIOS CAME FIRST". Nothing
blocks it, the tick it needed exists, and **the bignum is done**.

### THE BIGNUM, AND WHY IT IS TRUSTWORTHY

`include/bignum.h` + `net/bignum.c`, 0.8.8.1. 32-bit limbs, Montgomery
multiplication for `bn_modexp`, binary long division for `bn_divmod`,
Stein for `bn_gcd`, and the **division** form of extended Euclid for
`bn_modinv`. `tests/test_bignum.c` is 299 checks and
`tools/check_bignum_suite.py` catches all 18 planted defects.

`rsa_public_encrypt()` runs on it now. The old byte-wise
implementation is still in `net/tls_crypto.c`, renamed `bn_*` →
`obn_*` and marked unused on purpose — two bignums in one file both
called `bn_` is how the wrong one gets called, and it stays because it
is the only independent implementation of a modular exponentiation in
this tree. **It must not acquire a caller.**

**READ THESE TWO BEFORE WRITING ANY MORE ARITHMETIC.** The suite
failed on its first run, 273 of 277, and both failures were real:

1. **`bn_modexp` refused every 2048-bit modulus.** It formed
   Montgomery's `R² = 2^(32·2n)` as a literal; for a 2048-bit modulus
   that is `2^4096`, needing limb index 128 when `BN_LIMBS` is 128 and
   the top index is 127. A bound check turned it into an honest
   refusal rather than a write into the next static. **1024-bit modexp
   passed** — a suite that stopped there would have shipped green.
   `BN_BITS` is 4096 so that the *product* of two 2048-bit numbers
   fits **exactly**, with nothing to spare; anything that wants
   `2^BN_BITS` has the same problem.

2. **`bn_modinv` could not do the one inverse RSA needs.** It was the
   binary extended Euclid, which requires an **odd** modulus — and
   `d = e⁻¹ mod lcm(p-1, q-1)`, where the lcm of two even numbers is
   always even. **And the vectors agreed with the restriction**,
   because the generator wrote `| 1` on every modulus it produced. The
   generator now refuses to emit vectors unless at least one has an
   invertible value modulo an even modulus.

Both are the same shape: arithmetic correct on every size and parity
the fixture happened to contain. **That is the shape to watch for in
Miller-Rabin and keygen**, where the fixture is whatever candidate the
RNG produced.

Two more things worth carrying forward:

- **The expected answers come from CPython and `openssl genrsa`, never
  from `net/bignum.c`.** Regenerate with
  `python3 tools/make_bignum_vectors.py tests`. Wrong arithmetic here
  produces numbers that look exactly as random as right arithmetic,
  and RSA is self-consistent under a broken implementation: if modexp
  is wrong the same way in both directions, `m → m^e → ^d` still
  returns `m` and every server on the internet rejects the
  ciphertext. **The round-trip check is not what protects this. The
  known-answer vectors are.**
- **The generator caught a defect before the suite ran.** It asserted
  `d·e ≡ 1 (mod φ(n))` and OpenSSL failed it: RFC 8017 defines `d`
  against `λ(n) = lcm(p-1, q-1)`. `e⁻¹ mod φ` is also a working
  private exponent, so checking against φ would have failed a
  perfectly correct extended Euclid and sent the hunt into the kernel.
- **`bn_divmod` is binary long division because 64-bit division is a
  LINK ERROR here.** `__udivmoddi4` is in libgcc and libgcc is not
  linked into a freestanding 32-bit kernel. `fs/exfat.c` hit it in
  this same release and `make` caught it, not a suite — native builds
  divide 64-bit values for free. `check_bignum_suite.py` plants one
  and passes `make` as a build check, because that is the only place
  it shows up.

### MILLER-RABIN AND KEYGEN ARE DONE — AND READ THIS BEFORE TRUSTING
### ANY SUITE IN THIS AREA

`include/rsa.h` + `net/rsa.c`: trial division against the primes to
997, Miller-Rabin on top of `bn_modexp`, and RSA key generation as a
**state machine** that steps rather than blocking, so a keygen shows
progress and stays interruptible. `tests/test_rsa.c` is 361 checks
and `tools/check_rsa_suite.py` catches all 18 planted defects.

**IT SHIPPED WITH A LIVE BUG AND A SUITE THAT COULD NOT SEE IT.**

```c
    if(rounds == 0) rounds = 1;
    for(r = 0; r < 1; r++){        /* should be r < rounds */
```

`rsa_is_probable_prime(n, 64)` was a ONE-ROUND test. Measured on
2284453 = 1069 x 2137: 37 of 200 runs called it prime at one round,
29 of 200 at sixty-four. The extra witnesses were never drawn. Key
generation was unaffected — `rsa_keygen_step()` has its own witness
loop — so keys already made are sound.

**Why nothing caught it is the part to carry forward.** The suite
passed 295 of 295 and the harness reported TEN of eighteen injections
undetected. All ten lived in code the suite never ran:
`rsa_is_probable_prime()` proves primality below **997 x 997** by
trial division alone, and every Carmichael number and pseudoprime in
the vectors was below that bound. Miller-Rabin was unreachable.

`tools/make_rsa_vectors.py` now CONSTRUCTS the hard cases —
Carmichael numbers from Chernick's formula and strong pseudoprimes
built as p(2p-1), every factor above 997 — and refuses to emit any
that trial division could catch. **If you add a primality vector, it
has to be above 994009 or it tests a division table.**

Three more things that cost time here:

- **A strong pseudoprime to base 2 PASSES a Miller-Rabin round with
  witness 2.** That is what the words mean. A check that pins the
  entropy source at 2 and demands "composite" is asserting something
  false; it passed only because trial division refused the small
  vectors first.
- **A Carmichael number survives ONE random witness about a third of
  the time.** A one-round group demanding "composite" passes or fails
  with the PRNG.
- **A harness that cannot finish has proved nothing.** The p == q
  test arranges a collision by replaying the found prime, so every
  candidate survives all 64 witnesses before rejection, 20000 times —
  1.28 million 256-bit modexps. It took the suite from 30 s to NINE
  MINUTES and the harness past three hours, where it was killed. One
  witness in that block; the round count is asserted where it belongs.

**And never background an injection harness.** It was backgrounded
here because the tool call times out at ten minutes, and a `make`
that overlapped it built from an injected tree. The ISO was rebuilt
afterwards and `net/rsa.c` verified pristine, but that is luck, not
process.

### WHAT IS LEFT OF STAGE 3

A DER encoder, X.509 v3, PKCS#1 signing, and a plist writer, plus
PEM->DER base64 (the third base64 decoder in the tree, and the
release where they should become one). **A phone sharing its connection is not
promised by any of this** —
`docs/havendos-iphone-tethering-needs-pairing.md` is still the
accurate description of where tethering stands.

**And this is what `kpoll_sleep_ms()` was built for.** A keygen on a
kernel where nothing ran on a timer was a frozen machine with no way
to tell a slow prime search from a hang. The keygen yields through the
polling sleep, shows progress, and stays interruptible. That was the
whole argument for doing Helios first and it still holds.

**The 15-25 minute figure is now wrong, in the good direction**, and
has not been re-measured. It came from the byte-wise `obn_powmod` at
0.073 s per exponent byte. Montgomery changes the inner loop
completely; a Miller-Rabin round on a 1024-bit candidate was about
2.3 s and will not be. **Measure it rather than quoting either
number.**

## What 0.8.8 "Helios" closed, and what it left

Closed:

- **The console could not express a 1080p grid.** It can. Any grid
  inside 320x180 and 32400 cells on a framebuffer.
- **Nothing ran on a timer.** Something does, and IRQ0 is confirmed
  arriving.
- **USB hot-plug.** Root ports only — a hub's change endpoint is not
  polled, and the HP appears to have no hub to test one on.
- **DHCP retry.** Five attempts with backoff, replacing
  v0.8.7.2's one-shot-at-boot-plus-one-on-rescan.
- **Carrier polling.** For the one NIC whose driver can answer; see
  below.
- **The boot log's IRQ12 claim**, and the note that explained it.

Left, and each has its reason:

- **Mode discovery, the viewport layer and an 8x16 font.** RM-1003's
  other three items. Together, or not at all — see above.
- **Carrier on the PCI NICs.** `usb/ethernet.c`'s `un_link()` issues
  `IPHETH_REQ_CARRIER` and reports the device's answer.
  `drivers/e1000.c` and `drivers/rtl8139.c` have **no `link_up` op at
  all**, and `netdev_link_up()` returns 1 for a NIC with none —
  documented in `include/netdev.h` as "this NIC cannot say". So a
  carrier poll of a PCI NIC reads a constant. A client watching that
  would be a fixture that cannot distinguish anything, in the kernel
  rather than in a test. Reading link state out of those two status
  registers is a DRIVER change, not a timer change.
- **Hot-plug behind a hub.** A control transfer per hub per interval,
  on a path the HP cannot exercise. 0.8.7 shipped a NIC layer nothing
  could test and the next release was spent finding out what was wrong
  with it.

### WHAT THE NEXT PERSON SHOULD KNOW ABOUT kpoll

- **The tick sets flags. It does no work.** `include/kpoll.h` has the
  argument, and it comes down to every layer in this tree sharing
  module-level buffers that are not reentrant.
- **`kernel_poll()` may be called from two files**, and
  `tools/check_kpoll_sites.py` refuses a third. `kpoll_sleep_ms()` may
  not appear in `drivers/`, `usb/`, `net/` or `fs/` at all;
  `sleep_ms()` is the driver-safe wait and is unchanged.
- **Six entry points bracket themselves** with
  `kpoll_enter()`/`kpoll_leave()`, as four-line wrappers round
  unchanged inner functions. `tools/check_kpoll_guard.py` holds the
  list and refuses one that loses its bracket or returns before the
  leave.
- **If you add a client, register it from `kernel/main.c`** — the one
  place, so the list of everything this machine does on a timer is four
  lines in one file. The check refuses registration elsewhere.
- **`kpoll` prints the refusals by reason.** "a driver holds a shared
  buffer" is normal. "already polling" should stay at zero.

## The plan, in order

```
  0.8.4 HERMES ...... every later release reaches the HP     [done]
    |
  0.8.5 ATLAS ....... xHCI, the USB core, HID               [done]
    |
  0.8.6 ARGO ........ USB mass storage, hubs, blkdev        [done]
    |
  0.8.7 IRIS ........ netdev, alt settings, Apple Ethernet  [done, UNPROVED]
    |
  0.8.7.3-.9 ........ usbmux stage 0, lockdownd stages 1-2
                      [ALL THREE PROVED ON THE HP, 31 Oct]
    |
  0.8.8 HELIOS ...... any grid + the tick, bottom half      [done]
    |                 chosen BY THE USER, not at boot -- the
    |                 auto-detect needs the viewport, see above
    |
  pairing stage 3 ... bignum, keygen, X.509, plists, a request
    |                 bigger than a packet, DER reading, the PAIR
    |                 REQUEST, the pair RECORD on disk, StartSession
    |                 and TLS WITH CLIENT CERTIFICATES.    [done]
    |                 UNPROVED on hardware, and the one open question
    |                 is whether lockdownd negotiates static RSA --
    |                 see docs/PAIRING-STAGE3-HARDWARE-TEST.md Part 4.
    |
  pairing stage 4 ... the request that brings up the personal
    |                 hotspot interface. Needs an encrypted session,
    |                 which is what stage 3 just delivered.   [next]
    |
  the trackpad ...... I2C-HID over drivers/i2c.c, with the    [done]
    |                 descriptor register PROBED rather than read
    |                 out of ACPI. Never run on hardware: `i2chid`.
    |
  the rest of HELIOS  mode discovery + viewport + 8x16 font
    |                 (RM-1003 items 1, 3 and 5; together or not)
    |
  DAEDALUS --> 0.9.0 HEPHAESTUS
    wave 1          wave 2

  NOTE: the roadmap had DAEDALUS at 0.8.9, and 0.8.9 shipped as
  Helios instead -- it finishes what Helios started. The version
  number is driven by ver_cmp() -- every drop has to compare newer
  than the installed one or `update` will not offer it -- so it ran
  ahead of the codename. DAEDALUS keeps its place in the sequence and
  will take whatever number it reaches. Renaming a release is one line
  in include/version.h, so this is Kyan's to change at any point.

  0.9.1 GAIA, 0.9.2 PROMETHEUS, 0.9.3 ORPHEUS -- float
  0.9.4 MIDAS -- only if the trackpad is I2C

  1.0 OLYMPUS --> 1.1 AEGIS --> 1.2 JANUS
```

## What is NOT done, in the order it matters

0. **0.8.8.2 ON THE HP — THE FONT, THE MOUSE, exFAT, AND TLS.** Five
   minutes, `docs/HELIOS-HARDWARE-TEST.md`.

   - **the font.** Boot it. The text should look like text, not like
     text stretched vertically. If it still looks wrong, say WHAT is
     wrong — too tall, too small, too few columns, bars down the
     sides — because those are four different fixes.
   - **the USB mouse.** Still the unanswered one from beta 2. The
     trackpad will not work: it is I2C and there is no driver. A USB
     mouse should.
   - **the 32 GB stick, for UPDATING.** Stage an update on it and run
     `update`. It reads exFAT now.
   - **TLS**, which has not been exercised since `rsa_public_encrypt()`
     moved onto the new bignum.

   The old beta-2 list, still open:
   `docs/HELIOS-HARDWARE-TEST.md`, and it settles three things this
   release only reasoned about. Do it before building on any of them.

   - **the mouse.** Boot and move it. The fix is a reading of the
     code; "both dead" became "both should work" with no laptop in
     between, and the new boot line tells you which path is live:
     `no mouse answered the aux port` means PS/2 is absent and a USB
     mouse is the only pointer, which is the normal case on that
     machine.
   - **exFAT.** Plug in the big stick and type `exfat`, then
     `exfat ls 0:`, then `exfat cat 0:<something>`. If it names the
     volume but will not mount it, the refusal is **named** — report
     the name, not "it didn't work".
   - **TLS.** Anything that makes an HTTPS request. The key exchange
     runs on `net/bignum.c` now and no harness in this tree completes
     a real handshake. If it fails, `obn_powmod` in
     `net/tls_crypto.c` is the independent implementation to compare
     against on the same inputs — that is why it was kept.

   **And the one still unanswered from 31 October:** `resolution`
   "works but is bugged" — nobody ever said what the bugged part
   looked like. Grid persistence and `fit` are in this release and may
   or may not be what that meant. Ask what it does on screen.

   **Also still open:** the next time a FAT32 stick is not
   recognised, run `usb -vv`, then `disk`, then `fat32`, and report
   what each one says. Three different failures look identical from
   the outside and those three commands tell them apart.

1. **EVERY LINE OF 0.8.7, ON HARDWARE.**
   `docs/USB-ETHERNET-HARDWARE-TEST.md`. The driver's refusals are
   named individually on purpose — `SET_CONFIGURATION refused` and
   `GET_MACADDR refused` have different fixes, and v0.8.6.5's lesson
   was that "it only found the ESP" was four reasons wearing one face.

2. **PAIRING STAGE 3 — the pair request. THIS IS NEXT.** Stages 0, 1
   and 2 are closed on hardware; this is all that is left of the road,
   and it is much the largest part. Scoped and measured at the top of
   this file under "WHY HELIOS CAME FIRST".

   **The bignum is DONE** — `net/bignum.c`, 299 checks against CPython
   and `openssl genrsa`, 18 of 18 injections caught. Start at
   **Miller-Rabin**. Read "THE BIGNUM, AND WHY IT IS TRUSTWORTHY"
   above first: both defects its suite caught were arithmetic that was
   correct on every size and parity the fixture happened to contain,
   and a prime-candidate fixture is whatever the RNG produced.

   The pairing question itself is CLOSED: 26 October settled that the
   Ethernet interface is offered without a trust handshake and is not
   usable without one — every `usb rescan` re-prompted for trust and the
   hotspot indicator never appeared. Stage 0 then proved the channel.
   What is open is everything above the transport.

   The five outcomes and what each means are in the test plan. The two
   worth knowing here:
   - **QueryType returns `com.apple.mobile.lockdown`** → stage 1 closed,
     and stage 2 is one more request on the same connection.
   - **`no reply at all`** → either the length prefix is wrong by four
     (it must NOT count itself) or lockdownd insists on the two-write
     split libimobiledevice uses. Those two, in that order, and neither
     is expensive to change.

   An `Error` reply mentioning pairing or trust would mean **stage 1
   needs stage 3**, which is the one answer that would reorder the road.

3. **THERE ARE TWO BASE64 DECODERS NOW**, and they should be one.
   `shell/shell_v073.c`'s `b64_decode_buf()` is `static` inside a
   three-thousand-line shell file and walks a NUL-terminated string,
   stopping at the first character outside the alphabet. A plist
   `<data>` element is wrapped across lines with tabs INSIDE it, so
   that one would return a sixth of a key — still beginning
   `-----BEGIN RSA PUBLIC KEY-----`, and therefore still looking like
   a key.

   `usb/lockdown.c`'s `ld_b64()` is length-bounded, skips whitespace
   and refuses rubbish. Neither can be used by the other.

   The fix has a precedent: v0.8.6 moved the disk table OUT of
   `shell/iso_installer.c` into `fs/blkdev.c` so a suite could LINK it
   rather than copy it, and `tools/check_diskname_sync.py` records why.
   The same move for base64 means lifting it out of a file full of VGA
   drawing. **Do it when a third caller appears**, not before — and
   note that stage 3 needs a second decode (PEM to DER), so the third
   caller is probably the next release.

4. **ELEVEN INJECTION HARNESSES STILL CARRY THEIR OWN LOOP.**
   `tools/inject.py` states that *"every harness declares a HARMLESS
   change, it is run last, and the harness FAILS if it is reported as
   caught"*. It was extracted in 0.8.6 and only six harnesses were
   moved onto it. Without the harmless injection a harness cannot show
   that `MISSED` is reachable at all, or that its damaging injections
   were fully restored — which is the specific bug
   `check_xhci_suite.py`'s first version had, where eleven injections
   "caught" a leftover and one real miss hid in the pile.

   Still open: `ahci`, `esp`, `fat16fmt`, `fat16gpt`, `fat32`,
   `gptwrite`, `installadd`, `machine`, `nvmerw`, `update`, `xhci`.

   A bounded mechanical job, and it wants a build check that refuses a
   harness without one — which cannot be added until the eleven are
   moved.

5. **Alt 2 of the Ethernet interface is not used.** On a recent iOS it
   is NCM framing, which is a different driver. Choosing between the two
   by trying each is not something to do to somebody's phone before the
   simpler one is known to work.

6. **Interrupt endpoints on a hub-attached device have still never been
   exercised.** A USB NIC's `link_up` over an interrupt IN endpoint
   will be the first `0` this tree's NIC layer can produce. The route
   string is in the slot context so it should simply work, but "should
   simply work" is what 0.8.5 said about the above-4G BAR.

7. **The HUB path has not run on the HP and may not be able to.** Two
   boots, 25 October, both had the Kingston on root port 0 directly, and
   `usb -vv` shows no hub anywhere — this laptop's side sockets appear
   to be wired straight to the xHCI root ports. Testing it needs an
   external hub.

   What it should look like: `class 09/00/00 hub` with the device
   indented under it and a `route` line. A wrong route string is a VALID
   address to a different socket, so the symptom is silence.

8. **`fat16 cp` and the deliberate mid-copy yank.** Still not done on
   the laptop. `tests/test_fat16borrow.c` is the only thing that has
   checked `fat16_return()`'s flush ordering.

9. **The end-to-end ESP update is not proved on hardware.**
   `harness/esp_update.py` is written and has never completed a run.

10. **No firmware boot entry.** Still added by hand from Windows with
   `bcdedit /copy {bootmgr}`. 0.9.2 "Prometheus".

11. **An installed system cannot install HavenDOS** — the two-pass
    build means its kernel carries no installable image. Also 0.9.2.

12. **AHCI's status is uncertain, in a good way.** It has never
    knowingly run on real silicon, but HavenDOS is installed on a
    friend's SATA laptop which he uses daily. **One line of `dmesg`
    from that machine settles it.**

13. **`fat16 ls` walks the root only.** `fat16 cat` does take a path.

14. **exFAT and NTFS are not read at all**, which is what a stick over
    32 GB usually is.

15. **USB storage writes to a non-512-byte-block device are refused.**

16. **One LUN.** A card reader with four slots shows the first.

17. **USB hot-plug: root ports only, as of 0.8.8.** A device plugged
    into a root port after boot is noticed within a second and the bus
    is re-walked without anybody typing anything. **A device behind a
    HUB is not** — that needs the hub's change endpoint, which is a
    control transfer per hub per interval, and the HP appears to have
    no hub to test it on (see item 7). Nor is an unplug-and-replug
    inside one interval: the connected-port bitmap is the same before
    and after. `usb rescan` is still there and still the answer for
    both.

    The sequence lives ONCE, in `usb/hotplug.c`'s `usb_rescan_all()`,
    and the ORDER is its whole content — every step is there because of
    a specific bug, all named in that file.

18. **The console can express any grid — if you ask.** 0.8.8. What it
    does NOT do is choose one at boot, and that is deliberate: see
    "WHAT RM-1003 ASKED OF HELIOS" at the top. The boot grid is 80x25,
    the desktop pins 25 rows, and the auto-detect cannot land before
    the viewport layer without being a regression.

19. ~~Partitions are capped at 2047 MB.~~ Done in 0.9.3 "Gaia": FAT16 up
    to 2047 MB, FAT32 above, capped at 32 GB.

20. **The idle panic is unexplained** and has not recurred. If it does,
    take the EIP and run `nm -n havendos.elf`.

21. **A read-only ACPI reporter is not written.** `poweroff` works on
    the HP, which means one of three hardcoded emulator addresses
    happens to be live on that chipset. Three hardcoded addresses that
    match one laptop is the same bug class as nine reset sites that
    matched QEMU. Find the RSDP, walk the RSDT/XSDT, print
    `PM1a_CNT_BLK`, `RESET_REG` and `RESET_VALUE` from the FADT. Write
    nothing.

22. **THE REST OF HELIOS: mode discovery, the viewport, an 8x16 font.**
    RM-1003's items 1, 3 and 5 for 0.8.8. They go together or not at
    all — a console that picks 240x67 at boot while 45 apps still draw
    at 80x25 puts every one of them in the top-left corner of a very
    large screen, which is worse than the centred box they are in
    today. And 240x135 at 8 physical pixels a glyph is unreadable on a
    1080p panel, which is what the font item is for.

23. **CARRIER ON THE PCI NICs.** `drivers/e1000.c` and
    `drivers/rtl8139.c` have no `link_up` op, so `netdev_link_up()`
    returns 1 for them — "this NIC cannot say". 0.8.8's carrier client
    therefore watches a constant on anything that is not the tethered
    phone. A driver change, not a timer change.

24. **`tests/test_console.c` CANNOT REACH THE 8-LINE TEXT MODES.** A
    successful 80x50 or 90x60 calls `vga_font_load8x8()`, which writes
    the font plane through a raw pointer at `0xA0000`, and the `io.h`
    seam does not cover a memory window. What closes it is a second
    seam for the plane, the same shape as v0.8.8's `VGA_MEM_PTR` — NOT
    a stub for the font functions, which would remove the thing worth
    testing: that the BIOS 8x16 plane is saved before the first
    overwrite and restored for a 16-pixel cell, which is the v0.7.11
    bug.

25. **`isodir/` IS in the source archive now** — `isodir/version.txt`,
    `isodir/boot/grub/grub.cfg`, `isodir/update.inf`. Whether that
    `grub.cfg` is the real boot menu or `tools/make_isodir.py`'s
    reconstruction has not been checked; the previous handoff said the
    shipped ISOs were built with the reconstruction.

## The discipline this tree runs on

- **A suite that passes on its first run is the least trustworthy result
  available.** 0.8.7's three new suites all passed first time and their
  harnesses found **sixteen holes** between them; 0.8.8's two did the
  same and its four harnesses found **thirteen**. Two releases running,
  and the shapes repeat:
  - **A guard that cannot fire**, which no suite can report. Two in
    0.8.8: a refusal code no input could reach, and a flag nothing
    could set.
  - **A fixture that cannot produce the before-state**, so the
    transition it claims to test never happens.
  - **A fixture that cannot distinguish anything.** NICs registered with
    unit equal to index; two NICs sharing one bus word; a static
    transmit buffer that is already zero, so a missing `memset` is
    invisible until a real frame dirties it.
  - **A property masked by a guard somewhere else**, failing only in
    pairs — v0.8.6.7's two bugs again. Four of `test_netdev`'s seven
    were this, and the answer was to read the table directly and say so.
- **Count the WIRE, not the outcome.** 0.8.6's lesson and it kept
  earning its place: a two-byte receive yields a zero-length frame
  whether the driver refused it or counted it, so the counter is the
  test; a send to a receive-only NIC and a send the hardware refuses
  both return -1, so the driver's call count is the test.
- **A harness you trust instead of thinking has to be checked itself.**
  Every harness that uses `tools/inject.py` runs a *harmless* injection
  last and fails if it is reported as caught. **Eleven do not use it.**
- **An injection that proves not to be a defect is RECORDED, not
  deleted.** v0.8.6.3 proved two of ten; 0.8.7 proved two more. An
  injection deleted without a word is one somebody writes again.
- **Our code agreeing with itself is not evidence.** `fsck.vfat`,
  mtools, sgdisk, parted and `zlib.crc32` judge the results.
- **Byte-identity, not "it looks right."**
- **Simulation answers only the questions you thought to ask.**
- **When you add a bus, grep for every place that chooses one** — and
  make the grep mechanical. Three releases running, the dispatch was one
  layer below where the previous release guessed.

## Things that will bite you

- **A GUARD THAT CANNOT FIRE IS NOT A GUARD, AND A SUITE CANNOT TELL
  YOU SO.** v0.8.8's biggest finding and it came from an injection
  harness, twice in one release.

  `VGA_CELLS_MAX` was exactly `VGA_COLS_MAX * VGA_ROWS_MAX`, so no grid
  could be inside both axis limits and over the budget: `VGA_MODE_EBUDGET`
  was unreachable and `fbc_fit()`'s area clamp was dead code. 124 checks
  "covered" both and could not reach either. And `vga_grid_capped()`
  asked "was the last fit clamped" when `vga_set_mode()` validates
  everything BEFORE calling `fbc_fit()` — a flag that is never set
  cannot fail to be cleared, so the injection that stopped it being
  cleared was missed.

  Both were found by deleting the thing and watching the suite shrug.
  **A green suite over a guard says nothing about whether the guard is
  reachable.**

- **TWO WRITES THAT EACH MASK THE OTHER ARE TWO UNTESTABLE WRITES.**
  `usb/hotplug.c` recorded the port bitmap inside the change loop AND
  re-read it after the rescan. Delete either alone and the behaviour is
  identical, so an injection into either was missed. v0.8.6.7's
  failing-only-in-pairs shape, and four of `test_netdev`'s seven holes.
  The redundant one is gone; putting it back is recorded in
  `check_hotplug_suite.py` as **not a defect**, because the post-rescan
  reading overwrites it either way.

- **A FIXTURE THAT CANNOT PRODUCE THE BEFORE-STATE CANNOT TEST THE
  TRANSITION.** Two checks in v0.8.8 called `net_dhcp_retry_reset()`
  and then asserted the retry counter was zero, which it had never
  left. Both passed. Both were vacuous. The same shape as a wrap test
  starting at `0xFFFFFF00`, where `+100` does not cross zero.

- **A FIXTURE'S OWN REPORTING CAN CHANGE WHAT IT MEASURES.**
  `ck(..., kernel_poll() == KPOLL_EOFF, kernel_poll())` evaluates the
  `got` argument too, so it polls TWICE — and then asserted a refusal
  count of 2. It passed.

- **A LIVE LOG ECHO IS SAFE ONLY WHILE NOTHING ELSE OWNS THE SCREEN.**
  `klog`'s echo was fine for as long as every call came from a driver
  bringing itself up before anything was drawn. The moment a periodic
  client could log, a DHCP retry appeared on top of `dmesg`'s pager
  prompt. The echo is off after "System ready" now. **If you add
  anything that logs from `kernel_poll()`, it goes to the ring and
  `dmesg` is the view of it.**

- **A PAGER EATS THE NEXT COMMAND.** Two commands page and they use two
  different prompt strings: `dmesg` says `-- more -- (any key, Q to
  stop)`, `help` says `-- more -- press any key --`. A harness that
  does not page through leaves one open, and the next command's
  characters are consumed as the keys that dismiss it — `resolution
  reset` arrived as `ution reset` and the shell reported a command that
  does not exist, which reads nothing like an unread prompt. And
  testing for `-- more --` anywhere on screen is wrong: it stays
  visible after a key dismisses it, so it has to be the LAST line.

- **A SCREEN READER THAT DIVIDES THE PANEL BY THE GRID IS WRONG ON ANY
  PANEL THAT IS NOT AN EXACT MULTIPLE.** `harness/fbtext.py` computed a
  cell as `W//cols` by `H//rows`; `drivers/vga.c` picks an integer
  scale per axis and CENTRES the result. They agree on 1280x800 at
  80x25, which is the only panel QEMU has been run at here. On 1366x768
  the sampling point drifts a pixel per column.

- **AN ARGUMENT ABOUT ONE END OF A PROTOCOL IS NOT EVIDENCE ABOUT THE
  OTHER.** `usb/lockdown.c` accumulates a reply across packets because
  libimobiledevice's `internal_plist_send()` writes the length and the
  body as two separate `service_send()` calls. That is true, it is in
  the source, and it is about the HOST. **The device sends them
  together** — `reply: 301 bytes in 1 packets` on the HP — so the
  reason given for the code did not apply to the code's actual input.
  The code was right anyway, which is the uncomfortable part: a correct
  decision resting on a reason that does not hold is one nobody will
  re-examine. Same shape as the magic, one release earlier.

- **AN INJECTION IS A POINTER INTO SOURCE THAT MOVES.** Three releases
  running, a rewrite has left injections matching nothing or matching
  twice. v0.8.7.9's `lockdown_get_value()` builds its request instead
  of using a fixed string, so `<key>Label</key>`, the Request key and
  the not-connected guard each appear TWICE in the file now, and four
  previously-unique injections started matching both. `tools/inject.py`
  reports stale and multiply-matching injections rather than counting
  them as passes, and **that is the only reason they were not silently
  lost**. When you add a second caller of anything, re-run the harness
  before believing the suite.

- **AN INJECTION BEING CAUGHT SAYS NOTHING ABOUT WHETHER THE BEHAVIOUR
  IS RIGHT.** The most expensive lesson in the 0.8.7.x line, and it is
  about the harnesses rather than the code.

  `check_usbmux_suite.py` carried "a wrong magic is parsed around" for
  three releases. It was caught every run. **The guard it protected was
  wrong** — the device sends 0xFACEFACE where this host writes
  0xFEEDFACE, usbmuxd never reads the field at all, and v0.8.7.7
  refused the phone's SYN/ACK over it.

  A harness can only ask *would we notice if this changed*. It can
  never ask *should it be this way*. Both the suite and the fixture
  agreed the guard was right because both had taken the value from the
  same header — and the suite's own blurb listed "the magic really is
  0xFEEDFACE" among the things it pinned down.

  **So a green harness is not evidence about correctness, only about
  sensitivity.** When a guard has never run against real data, say so
  where it is written, and go and get the real data.

- **A GUARD YOU CARRY FORWARD IS STILL A GUARD YOU ADDED.** The magic
  check came from v0.8.7.3, was correctly re-scoped in v0.8.7.6, and
  had never once run against a packet from a device — stage 0 only ever
  received VERSION replies, which use the short header and skip it.
  v0.8.7.7's changelog lists two deliberate departures from usbmuxd and
  says every departure is marked and argued. This was a third,
  undeclared, because nobody re-examines a check that was already
  there. **When a new path makes an old guard reachable for the first
  time, it is a new guard.**

- **A SPURIOUS WARNING IS A DEFECT, NOT A STYLE POINT.** `dmesg | grep
  usbmux` is how every hardware question in this line has been
  answered. A line printed on every healthy packet buries the one that
  matters. Both mux suites count KLOG_WARN separately from log lines
  now and assert that a complete stage-1 exchange emits **none** —
  which is also the only thing that can still catch a magic check
  running during the VERSION exchange, where bytes 8..11 are the major
  version and the warning would read `magic 00000002` on every boot
  there has ever been.

- **A HARNESS IS NOT EXEMPT FROM THE RULES IT PROTECTS.**
  `harness/lockdown_boot.py` compared the screen against a version
  LITERAL and broke on the first bump. `make_version.py --check`
  refuses version literals in C sources for exactly that reason. It
  reads `include/version.h` now.

- **A REFUSAL MUST BE A NAMED ERROR CODE, NOT ARITHMETIC THAT WENT
  NEGATIVE.** The most useful thing 0.8.7.7's harnesses found, three
  times over. Remove a length-field guard and `mux_recv()` returns
  `len - hdr`: for a length of 4 and a header of 8 that is **-4, which
  is USB_ENODEV — "no controller, or nothing on the port."** A four-byte
  length field would have sent the next person to check whether the
  phone was plugged in. A twenty-byte header read out of an eighteen-
  byte packet returns -2, USB_ESTALL, "the device returned STALL" — it
  did no such thing.

  Every caller treats negative as failure, so the suite passed and the
  guard looked unreachable. **Assert the exact code.** This is
  `x_control()` returning (3) for six different causes, in the one shape
  a return value can take it, and it is invisible precisely because the
  wrong answer is still an error.

- **TWO WRONG VALUES THAT HAPPEN TO BE EQUAL LOOK EXACTLY LIKE A FIELD
  YOU CANNOT TEST.** `tests/test_usbmux.c` recorded, in so many words,
  that it could not tell `tx_seq` from `rx_seq` because both were 1 on
  the only packet carrying them, and said the check belonged at stage 1.
  It was right that the check was impossible and **wrong about why**:
  the two values are not 1 and 1 at all, they are 0 and 0xFFFF, and
  0.8.7.6 was writing two wrong numbers that coincided. A recorded gap
  is a hypothesis, not a finding — re-derive the expected values before
  trusting the explanation for why a field is untestable.

- **A FIXTURE STRICTER THAN THE DEVICE IS ITS OWN KIND OF LIE.** The
  mock-that-cannot-refuse is the famous half of this, and 0.8.7's
  Ethernet suite is its monument. The other half costs just as much: a
  simulated device that rejected a zero TCP checksum would fail a
  correct driver, because usbmuxd never fills that field and the phone
  accepts it. `tests/muxdev.inc` COUNTS the checksum and refuses the
  things usbmuxd refuses. Model what the device does, in both
  directions.

- **COPY WHAT WORKS; ARGUE EVERY DEPARTURE IN THE SOURCE.** usbmuxd is
  the only implementation known to work against this device. Its
  mux-level `rx_seq` handling looks pointless — it mirrors a field
  straight back and the device may well ignore it — and it is copied
  anyway, because a field nobody has PROVED is ignored is a field to
  copy. 0.8.7.7 departs from usbmuxd twice, and both departures are
  marked, reasoned and (for the ISN) logged at runtime. "More correct
  than the thing that works" is the position that cost 0.8.7.3 a
  release.

- **RUN THE HARNESS EVEN WHEN EVERY RESULT WILL BE A SHRUG.** One
  0.8.7.7 injection was genuinely unreachable — masked by the SETUP's
  reset. Establishing *why* meant asking what happens when the SETUP
  does not send, and the answer was that it was never sent again: a
  channel claiming a version the device had never agreed, reporting
  itself healthy for ever. **The bug was found by investigating a
  non-finding.**

- **BOOT IT. A SCREEN IS A DELIVERABLE AND IT CAN BE WRONG.**
  `harness/lockdown_boot.py` found that `usb lockdown` printed TCP-
  framing guidance on a machine with no iPhone at all — sending the
  reader to doubt a framing that was never reached. No suite checks what
  a shell screen says, and `x_control()`'s mistake is just as expensive
  in the shell as in the driver, because there it costs a trip to the
  laptop. 0.8.7 and 0.8.7.6 both shipped without the ISO being built;
  the tools install, and the command is at the top of this file.

- **A fixture written from the same misunderstanding as the driver
  agrees with it perfectly.** `test_usbmux` passed 79 of 79 against a
  sixteen-byte header the phone has never used, because the simulated
  device and the code under test were written by the same person on the
  same afternoon from the same guess. A suite can only disagree with the
  code; it cannot disagree with the world. **Where a protocol comes from
  outside this tree, get bytes off the wire into the fixture** —
  `test_usbmux.c` now has the literal twenty bytes the HP printed, and
  those cannot be wrong. The same hazard applies to anything modelling a
  device nobody here has read the specification for.

- **An ordering that makes a bug untestable is not a fix for it.** The
  0.8.7.6 `survey_cb()` first matched the Ethernet interface and
  returned, which meant a class-only match on the mux interface could no
  longer reach the wrong one. The existing injection went from caught to
  missed while the guard still read as present. `check_usbmux_suite.py`
  found it. **Run the harness after moving code, not only after
  changing behaviour.**

- **A shared queue makes any timeout everybody's problem.** One event
  ring serves every endpoint of every device plus the command ring, and
  until 0.8.7.5 a waiter took the next event of the right *type* without
  checking whose it was. A transfer that times out leaves its TRB live,
  so its event arrives later with no waiter and the next caller reads it
  as its own result. One unanswered DHCP write broke descriptor reads on
  a webcam. The rule now: an event is consumed before anything judges it,
  and filed only against an owner that said it was waiting (`ep_busy` or
  `ep_sync`). **If you add a third kind of waiter to that ring, it must
  declare ownership the same way.**

- **The compile-time IP default is QEMU's, and it looks like a working
  configuration.** `10.0.2.15` behind a gateway at `10.0.2.2`. DHCP ran
  once, at boot, and only if a NIC was already registered -- so a USB
  NIC plugged in afterwards came up holding an address its network had
  never heard of, with `ifconfig` reporting `Status: UP` over the top
  of it. The only symptom was `dns: resolution failed`.
  `usb rescan` asks for an address now, and `net_config_source()` makes
  every report say whether the address was negotiated or invented.

- **The xHCI back-end refuses a transfer bigger than its buffer, before
  the controller is touched.** `x_data()` bounds at `sizeof g_bounce[0]`
  and `x_intr_poll()` at `XHCI_ABUF_SZ`; both are 2048 now and were 1024
  and 64. A driver that asks for more does not fail slowly on the wire --
  it never reaches the device, and every counter it keeps reads like a
  dead link. `tools/check_usb_buffers.py` compares the driver constants
  and the simulated bounds against both.

- **A simulated back-end must be at least as STRICT as the real one.**
  `tests/test_usbnet.c` accepted a transfer of any length, so a driver
  that could not move a single frame passed 110 checks. That is the
  mock-that-cannot-refuse mistake `include/usb.h` has warned about since
  v0.8.5, one layer down: not a device that always succeeds, a
  CONTROLLER that always succeeds.

- **klog is not printf.** It does `%d %u %x %s %c %%` and ONE pad digit
  1-8, so `%4x` prints 00c1. Anything else -- `%02X`, `%04X`, `%ld` --
  is printed LITERALLY and its argument is NOT consumed, so every later
  specifier on the line silently takes the wrong one.
  `tools/check_klog_fmt.py` refuses them.

- **NEVER run the injection harnesses in a background process.** A
  harness DAMAGES the source on purpose and restores it in a `finally`.
  Kill the process part-way -- a timeout, a closed session, a container
  reaping background jobs -- and the restore never runs, so an INJECTED
  DEFECT is left sitting in the tree looking like real code.

  v0.8.7 shipped nothing because of it, but only just. The whole sweep
  was backgrounded, it was killed during `check_nvmerw_suite.py`, and
  `drivers/nvme.c` was left with the NVMe WRITE opcode changed from
  0x01 to 0x02 -- which is READ. `make` built it, the ISO built, and
  `make test` caught it: 66 of 83, with `nvme_write()` returning
  success while the controller logged reads.

  Two things saved it. `make test` can fail (v0.8.5.6), and the suite
  checks the WIRE rather than the return value -- the write "succeeded"
  on every one of those 17 failures.

  Run them in the FOREGROUND, one at a time, and if a run is ever cut
  short, diff the tree against the last source zip before trusting it:

  ```
  for f in tools/check_*_suite.py; do python3 $f; done
  ```

- **Two modules' `static int` of the same name MERGE, silently.** An
  uninitialised `static int g_ndev;` is a tentative definition, and C
  permits any number of them for the same object in one translation
  unit — so a suite that `#include`s both files gets ONE VARIABLE, with
  no error and no warning at any `-W` level. `usb/core.c`'s device count
  and `net/netdev.c`'s NIC count were the same `int` for an afternoon,
  and it took a sanitiser to place. `tools/check_statics.py` refuses it
  now. The arrays clashed loudly and took a minute.
- **A driver that collapses many faults into one error number blinds
  whoever reads it.** `x_control()` returned USB_EXFER -- which prints
  as "(3)" -- for every xHCI completion code but success, short-packet
  and stall. Six different causes, one number, and it sends you to the
  wrong one. `cc_name()` covers all 36 the specification defines.
  Rate-limit the data path (once per endpoint, cleared on success); do
  not rate-limit the control path, which is rare and is the one that
  answers questions.

- **A build-check opt-out marker must not be tested with `\s*\S`.** In C
  the character after a bare `/* foo-ok: */` is the `*` of the closing
  delimiter, which is non-space — so a bare marker silenced
  `check_blk_dispatch.py` and `check_bus_label.py` from 0.8.6 until
  0.8.7. `tools/csource.py::has_reason()` owns that now and all three
  checks call it.
- **A build check must not classify lines with `line.split("/*")[0]`.**
  `tools/csource.py` owns that too.
- **A file that does not include its own header has no prototype
  checking at all.**
- **A header can name a test file that does not exist.**
  `include/usb.h` refers to `tests/test_usb.c`; the walk is tested in
  `tests/test_xhci.c`.
- **Configure Endpoint is called twice now.** Anything added to
  `x_configure()` runs on a slot that already has rings. Drop flags,
  ring freeing and ring re-laying all exist because of that, and all
  three were invisible until the simulated controller was taught to
  honour the drop flags — which is the Disable Slot situation of
  v0.8.6.1 verbatim.
- **SOMETHING runs on a timer now, and it still does no work in the
  IRQ.** v0.8.8. `kpoll_tick()` counts and sets due flags;
  `kernel_poll()` runs the work from the keyboard's idle loop, and
  `tools/check_kpoll_sites.py` refuses a third call site. The bounded
  polls are all still there and still the right thing inside a driver:
  a receive that blocks is a shell that stops answering,
  `usb_bulk_poll()` exists for that, and `intr_poll` is endpoint-type
  agnostic so one op serves both.

  **`sleep_ms()` DOES NOT POLL AND MUST NOT.** It is the driver-safe
  wait. `kpoll_sleep_ms()` is the one that polls, and the build check
  refuses it anywhere in `drivers/`, `usb/`, `net/` or `fs/`.

  v0.8.7.7 adds three more bounded polls — the SYN/ACK wait, and
  lockdownd's reply — and the lockdownd one **resets its budget on
  progress**, because the reply arrives in at least two packets and a
  single budget spent across the whole exchange gives up part way
  through. A bounded poll that spends its whole budget is, at the
  keyboard, indistinguishable from a wedge: `harness/lockdown_boot.py`
  times `usb lockdown` for exactly that reason.
- **bConfigurationValue is not a descriptor index.** A device may number
  its configurations 1, 3, 4, 7 at indices 0, 1, 2, 3.
  `usb_dev_t::cfgidx` exists because deriving one from the other is
  guessing at a mapping the device never promised.
- **The pager key is `spc`, not `space`.**
- **Page with SPACE only.** `q` quits the shell to the desktop.
- **A QEMU USB stick needs a partition table.**
- **q35 + `if=ide` is AHCI, not IDE.**
- **A firmware set to RAID/RST mode hides NVMe entirely.**
- **Secure Boot must be off** — the loader is unsigned GRUB.
- **`-no-pie` on the driver suites.**
- **`-Iinclude` makes `<string.h>` the kernel's.**
- **A suite that compiles `fs/fat16.c` or `fs/fat32.c` needs
  `fs/blkdev.c` too**; include `tests/blkbus.inc` before the filesystem.
- **`BLK_NO_HW` / `NET_NO_HW`** keep the real back-ends out of
  `fs/blkdev.c` and `net/netdev.c` for a suite that registers its own.
- **A positional initialiser for a struct of function pointers**
  silently rebinds everything after an inserted member. Both
  `usb_hc_ops_t` tables are designated; keep them that way.
- **VM scripts must run in the background** (`nohup ... &`) and be polled.
- **Never `pkill -f` anything from a script** — walk `/proc/*/comm`.
- **Disk images fill the container.** Delete them between runs.

## Build checks that fail the build

`make` runs eighteen, beyond `make test`. **All eighteen were RUN at
0.8.8, including the two that need the ISO** — `check_iso_version` and
`check_iso_bootable`, which no container since 0.8.6.7 could run:

| check | what it refuses |
|---|---|
| `check_efi_embed.py` | a kernel with no UEFI loader in it, or only one copy |
| `check_screen_width.py` | a string literal written past column 80 |
| `check_boot_log.py` | invented boot output |
| `check_help.py` | a command that dispatches but is not documented |
| `check_iso_version.py` | an ISO whose kernel and version.txt disagree |
| `check_iso_bootable.py` | an ISO with no BIOS or no UEFI boot image |
| `check_update_size.py` | a kernel too big for `update` to stage |
| `check_bus_label.py` | a disk-bus name written outside `fs/blkdev.c` |
| `check_blk_dispatch.py` | a raw sector call outside `fs/blkdev.c` |
| `check_nic_dispatch.py` | a NIC driver call outside `net/netdev.c` |
| `check_statics.py` | two modules one suite includes sharing a static object |
| `check_klog_fmt.py` | a klog format specifier klog does not implement |
| `check_usb_buffers.py` | a transfer constant its own back-end would refuse |
| `check_diskname_sync.py` | the suite carrying a copy instead of linking |
| `check_machine_reset.py` | a reset or power-off port outside `kernel/machine.c` (by VALUE since 0.9.0) |
| `check_gfx_readonly.py` | any write in `drivers/xedisp.c`, `shell/gfxcmd.c` or `drivers/edid.c`; in `drivers/xegmbus.c`, any write outside `gmbus_wr()` or a `gmbus_wr()` without its range guard; in `drivers/xemode.c`, any write outside `xm_wr()`, an `xm_wr()` that writes before asking `xm_allowed()`, or an `xm_allowed()` that names an offset of pipe A's path (0.9.0-0.9.2) |
| `check_harnesses.py` | an injection harness whose baseline will not build |
| `check_kpoll_sites.py` | `kernel_poll()` outside two named files; a polling sleep in a driver; a client registered outside four |
| `check_migrate_names.py` | (0.9.6) a file name the source uses that is not 8.3 and not in `MIG_LONG_NAMES` -- `migrate` would copy it under its FAT16 name and the moved system would not find it |
| `check_task_sites.py` | (0.9.6) a task call in `drivers/ usb/ net/ fs/`; `task_switch_stack()` outside `kernel/task.c`; `sleep_ms()` in a `TK_RUN` app |
| `check_kpoll_guard.py` | an entry point that loses its `kpoll_enter()`/`kpoll_leave()` bracket, or returns before the leave; a second copy of the rescan sequence |
| `check_console_grid.py` | a compile-time constant used as a stride in `drivers/vga.c`; a cell buffer not sized by the budget; the two grid maxima collapsing into one |

Plus `make_version.py --check`, which refuses a version literal anywhere
outside `include/version.h`.

## Testing, as of 0.9.6

**7401 of 7401 checks across 71 suites** (0.9.6.5: `test_window` 25 new, `test_kbdinit` 42 -> 49, `test_uimouse` 51 -> 53).

**7367 of 7367 checks across 70 suites** (0.9.6.4: `test_xemode` 274 -> 285).

**7356 of 7356 checks across 70 suites** (0.9.6.3: `test_uimouse` 51 new, `test_xemode` 236 -> 274, `test_i2c_hid` 84 -> 90, `test_usbhid` 36 -> 39).

**7258 of 7258 checks across 69 suites** (0.9.6.2: `test_xemode` 226 -> 236).

**7248 of 7248 checks across 69 suites** (0.9.6.1: `test_console` 326,
`test_xemode` 226; 0.9.6: `test_task` 99 new,
`test_migrate` 63 new, `test_fat32sys` 112 -> 125,
`test_console` 292 -> 309, `test_kpoll` 156 -> 158, `test_usbhid` 30 -> 36;
`check_task_suite.py` 19/19, `check_migrate_suite.py` 15/15,
`check_fat32sys_suite.py` 23/23, `check_console_suite.py` 35/35,
`check_kpoll_suite.py` 17/17; QEMU `appguard_boot.py` 19/19,
`helios_boot.py` 32/32, `migrate_fat32.py` 76/76 and 76/76 with `--gap`).

## Testing, as of 0.9.5

**6964 of 6964 checks across 66 suites** (0.9.5: `test_cmddb` 22 new, `test_accounts` 27 -> 50,
`test_theme` 41 -> 44; `check_help.py` rewritten against `cmddb.c`).

## Testing, as of 0.9.4

**6916 of 6916 checks across 65 suites** (0.9.4: `test_installadd`
180 -> 200; `check_installadd_suite.py` 34/34; QEMU `selfhost.py` 14/14).
As of 0.9.3: **6896 of 6896 checks across 65 suites** (0.9.3: `test_fat32sys` 112 new,
`test_installadd` 151 -> 180, `test_wholedisk_size` 76 -> 124,
`test_fat16gpt` 44 -> 56; `check_fat32sys_suite.py` 18/18,
`check_installadd_suite.py` 30/30; QEMU `uefi_dualboot.py` at 7/8/12 GB,
`wholedisk_fat32.py` at 1 and 6 GB, `esp_update.py` FAT16 and FAT32).
As of 0.9.2.2: **6695 of 6695 checks across 64 suites** (0.9.2.2: `test_xemode` 209,
`test_hub` 99, `test_xhci` 344; `check_hub_suite.py` 18/18,
`check_xhci_suite.py` 93/93, `check_xemode_suite.py` 30/30).
As of 0.9.2.1: **6668 of 6668 checks across 64 suites** (0.9.2.1: `test_usbhid` 30 new,
`test_xemode` 195 -> 199; `check_usbhid_suite.py` 7/7,
`check_xemode_suite.py` 28/28; `harness/hid_boot.py` 3/3).
As of 0.9.2: **6634 of 6634 checks across 63 suites** (0.9.2: `test_xemode` 195 new,
`test_gfx` 199 -> 203, `test_edid` 101 -> 106;
`tools/check_xemode_suite.py` 27/27; `harness/gfx_boot.py` 13/13).
As of 0.9.1: **6428 of 6428 checks across 62 suites** (0.9.1: `test_edid` 99 new,
`test_gfx` 174 -> 199 with the HP fixture). As of 0.9.0:
**6304 of 6304 checks across 61 suites** (`make test`, run, not
reasoned about); `test_fat16path` still skips without `BOOTDISK=`. New:
`test_gfx` (174), with `tools/check_gfx_suite.py` 31/31 and
`harness/gfx_boot.py` 9/9 in QEMU. 0.8.9.9 was 6130 across 60.

### As of 0.8.9

**5883 of 5883 checks**, across the 60 suites `make test` invokes — 59
report and `test_fat16path` skips without a `BOOTDISK=` image, as it
always has. Up from 5641 at 0.8.8.11, 5271 at 0.8.8.10 and 5066 at
0.8.8.9. **`make test` was RUN, not reasoned about.**

New in 0.8.9: `test_tlscc` (64) — TLS client certificates, with
`openssl s_server -Verify -verify_return_error` as the judge and no
mock server anywhere in it. `test_lockdown` 233 → 334 for the session
and the routing, `test_pair` 78 → 149 for the record store, `test_b64`
51 → 57 for two gaps an injection found.

**Two injection harnesses were created for code that already claimed
to have been injection-tested**: `tools/check_b64_suite.py` (16, all
caught) and `tools/check_pair_suite.py` (35, all caught, under ASAN).
`net/b64.c` and `usb/pair.c` each record their injection counts in a
comment and neither had a harness, so none of those runs could be
repeated. If a file's header claims an injection count, check there is
a `tools/check_*_suite.py` to match before believing it.

### The dependencies `make test` needs, which are not obvious

Three suites SKIP rather than fail when a tool is missing, and a skip
is not a pass:

| suite | needs |
|---|---|
| `test_espmake` | `sgdisk` (`gdisk`) |
| `test_hid_rd` | `hid_parser` (`pip install hid-parser`) |
| `test_update` | `mkfs.exfat` and `mount.exfat-fuse` (`exfatprogs`, `exfat-fuse`) |

Plus `openssl` for `test_x509`, `test_pair` and `test_tlscc`, and
`python3` with `plistlib` for `test_plist`. A fresh container reports
58 of 59 suites until those are installed, and the two missing ones
are the ones that judge geometry and HID descriptors against outside
implementations.

### The older figure, for the record

**4514 of 4514 checks across 46 suites** as of 0.8.8.1.

New in beta 3: `test_rsa` (361) — which **existed in the tree with its
own suite and harness and was never wired into `make test`**, so it
did not run. That is the v0.8.5.6 disease and it is the second time
this project has found it. `test_console` grew 196 → 217 and
`test_update` 133 → 159 for the cell size and the exFAT arm.

`test_bignum` and `test_rsa` are the two to read first: their expected
answers come from CPython and `openssl genrsa` rather than from the
code under test, and they are the only suites in the tree whose
numbers nobody here wrote.

| suite | checks | what it is for |
|---|---|---|
| `test_console` | 154 | the console grid, on BOTH consoles, at sizes no VGA card has |
| `test_kpoll` | 146 | the tick, the bottom half, the four refusals, and the three clients |
| `test_netdev` | 121 | one NIC layer, its two orders, and what it refuses |
| `test_usbnet` | 118 | Apple USB Ethernet, against a phone that answers |
| `test_usbmux` | 231 | the mux channel, its TCP, the sequence rules, and the magic |
| `test_lockdown` | 194 | lockdownd stages 1 and 2, over the real mux and its TCP |
| `test_xhci` | 310 | xHCI: alternate settings, the drop path, and one owner for the event ring |

`tests/muxdev.inc` holds the ONE simulated iPhone both mux suites use.
`tests/kpollguard.inc` gives the fifteen suites that compile a guarded
module their `kpoll_enter()`/`kpoll_leave()` — **counting**, not empty,
so a suite can assert `kpollguard_depth() == 0` after the work it
drives, and `tests/test_kbdinit.c` uses its counting `kernel_poll()` to
assert that the keyboard's idle loop polls at all.

**Twenty-four injection harnesses.** Running them takes several minutes
and is a deliberate act, not part of `make`:

```
for f in tools/check_*_suite.py; do python3 $f; done
```

**NEVER in a background process.** A harness patches the tree and
restores it in a `finally`; if the container kills it, the restore never
runs and an injected defect is left in the source. That happened once —
an NVMe WRITE silently turned into a READ, through a clean `make` and a
clean ISO.

| harness | result |
|---|---|
| `check_console_suite.py` | **14 of 14**, harmless correctly missed |
| `check_kpoll_suite.py` | **16 of 16**, harmless correctly missed |
| `check_hotplug_suite.py` | **10 of 10**, harmless correctly missed |
| `check_nettick_suite.py` | **13 of 13**, harmless correctly missed |
| `check_netdev_suite.py` | **30 of 30**, re-run at 0.8.8 |
| `check_usbnet_suite.py` | **28 of 28**, re-run at 0.8.8 |
| `check_usbmux_suite.py` | **66 of 66**, re-run at 0.8.8 |
| `check_lockdown_suite.py` | **50 of 50**, re-run at 0.8.8 |
| `check_xhci_suite.py` | **82 of 82**, re-run at 0.8.8 — `usb/core.c` changed |

**The five existing ones were re-run because usb/core.c, fs/blkdev.c and
net/ethernet.c all gained a wrapper**, and `check_xhci_suite.py` has
injections into `usb/core.c` by name. When you add a second caller of
anything, re-run the harness before believing the suite.

`tools/inject.py` is the loop, once — for the ten harnesses that use
it. The four added at 0.8.8 all do. See the open item above for the
eleven that do not.

### THE TWO NEW SUITES PASSED FIRST RUN AND THE HARNESSES FOUND THIRTEEN HOLES

Which is this tree's rule working exactly as written. `CHANGELOG-v0.8.8.md`
lists all thirteen; the shapes worth carrying forward are in "Things
that will bite you" above, and the two biggest were **a guard that
could not fire** and **two writes that each masked the other**.

### AND TWO BOOT HARNESSES

```
python3 harness/helios_boot.py      32 of 32
python3 harness/lockdown_boot.py    12 of 12
```

`helios_boot.py` is not redundant with 300 suite checks.
`tests/test_kpoll.c` drives `kpoll_tick()` BY HAND — which is what lets
it produce the interleavings — and therefore proves nothing whatever
about IRQ0 arriving. The harness asks `kpoll` twice, four seconds
apart, and requires the tick count to have **moved**: a static non-zero
number would be a counter incremented once during init.

It found four things no suite could, all listed at the top of this
file. **Boot it. A screen is a deliverable and it can be wrong.**

## The release bundle

```
make && make test
python3 tools/make_release_bundle.py
```

It reads the version from `include/version.h` and refuses to build if
the ISO is not bootable, the manifest does not describe the kernel, or
the changelog for this version is missing.

**v0.8.8's ISO IS BUILT, `make` ran end to end, `make test` is 3601 of
3601, and BOTH boot harnesses ran against the ISO this release
produced.** The tools install; the command is in the "AND THE ISO
BUILDS AGAIN" section earlier in this file, and `apt-get update` has to
come first or every package is "unable to locate".

What that means for the next container: **install them before believing
any claim about what could not be checked.** 0.8.7 and 0.8.7.6 both
shipped with the ISO unbuilt and the boot untested;
`harness/lockdown_boot.py` then found a wrong screen in 0.8.7.7's own
new command on the first try, and `harness/helios_boot.py` found four
more in 0.8.8 — including a log line printed on top of another
screen, which no suite in this tree could ever have seen.

## Credentials, unchanged

admin=Admin@123, bootos=BootOS2026, guest=(empty).
