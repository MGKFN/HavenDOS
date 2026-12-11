HavenDOS browser demo
=====================

Upload this whole folder to the website as

    /products/havendos/demo/

so the page is at techhavenstudios.com/products/havendos/demo/ . Then link
to it from the HavenDOS page, for example a "Try it in your browser" button.

Everything runs in the visitor's browser. The x86 emulator (v86, compiled
to WebAssembly) runs the real HavenDOS on their own CPU, on a PC or a phone.
No server code is involved.

Files
  index.html      the page
  libv86.js       the emulator
  v86.wasm        the emulator
  bios/           SeaBIOS and the VGA BIOS the emulator starts from
  havendos.iso    HavenDOS, demo build (boots straight to the desktop)
  state.bin.zst   the machine saved at the desktop, so it starts in seconds
  poster.png      picture for the start screen
  LICENSE-v86.txt v86's licence (BSD-2); SeaBIOS is LGPL-3

What the web server must do (almost every host already does this)
  - Serve .wasm as  application/wasm
  - Allow byte-range requests ("Accept-Ranges: bytes"). The ISO is read in
    pieces, only the parts that are needed.
  - Don't run anything through a minifier. Upload the files as they are.

Updating for a new HavenDOS release
  The saved machine (state.bin.zst) only fits the exact ISO, BIOS files and
  memory size it was made with. For a new version, rebuild the whole folder:

      python3 tools/webdemo/build_webdemo.py out/webdemo

  Then upload all of it again.

On phones
  Tap = click; long-press = right-click.
  The ⌨ button opens the phone's keyboard.
  The key strip adds Esc, Tab, ⊞ (Start), Ctrl, Alt, arrows, ⌫ and Enter.
  Turn the phone sideways for a bigger screen.
