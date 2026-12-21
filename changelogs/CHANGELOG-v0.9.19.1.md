# HavenDOS v0.9.19.1 "Aphrodite"

## The App Library

Kyan asked for "an App Library for community made apps". Start > System >
App Library lists apps made by other people and installs them over the
internet, in one click.

- **Discover, Installed, Updates.** Cards with each app's icon, who made
  it and what it does; search; a details page with Install, Open, Update
  and Remove and the permissions it asks for. Keyboard: arrows, Enter,
  Tab between the tabs, Esc back, F5 refreshes.
- **Installed apps are real apps.** They get a Start menu entry with
  their own icon, a taskbar button and a window, like the built-in ones.
  Each lives in `APPS/<id>/`, and its saved data in `APPS/<id>/DATA/`,
  which an update keeps.
- **Signed.** The catalogue is signed with the same key as HavenDOS
  updates (with a different label, so it can never pass for an update),
  and every package and icon has its size and SHA-512 in it. A catalogue
  signed by any other key, or a package that differs by one byte, is
  refused. An older catalogue can't replace a newer one.

## Apps are Python

Kyan chose Python apps first. An app is a `main.py` that uses the new
`haven` module:

- windows drawn in pixels with the system's theme: text, panels with
  rounded corners, circles, pictures, buttons, toggles, checkboxes, text
  boxes, lists, progress bars, menus, dialogs, toasts
- the keyboard and the mouse, the clipboard (copy and paste)
- files only in its own folder; a name with `..` or a leading `/` is
  refused
- the internet (`haven.get`) only if the app asks for it in its
  manifest, and the App Library shows that before you install

**Several Python programs at once.** Until now HavenDOS had one Python
interpreter, so a second Python window said "already open". Up to four
Python programs (apps or the Python prompt) now run side by side, each
with its own memory.

## Making an app

`apps/README.md` is the guide: an app is a folder `apps/<id>/` with
`app.json`, `main.py` and a 256x256 `icon.png`, sent in as a pull
request. A check runs on the pull request; when Kyan merges it, the
"App Library catalogue" workflow builds and signs the catalogue and
publishes it on the branch `apps-catalog`, where every HavenDOS reads it.

Two apps to start with: **Hello** (buttons, a toggle, a text box, saving
a file) and **Dice**.

## Tests

- `make test` all suites.
- QEMU, 32-bit and 64-bit, with a test key (`harness/applib_0919.py`,
  12/12 each): catalogue signature good, install and run Dice, APP.INF
  from the catalogue, the sandbox can't write outside its folder or go
  online, a changed package and a catalogue from another key are
  refused, the Python prompt opens beside a running app, Hello saves in
  its own DATA folder.
- Not tested on a real machine.
