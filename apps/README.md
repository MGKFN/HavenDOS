# Making an app for the HavenDOS App Library

The App Library (Start > System > App Library, from HavenDOS 0.9.19.1) lists
community-made apps, installs them over the internet, keeps them up to date
and removes them. Every app in it is a folder here, `apps/<id>/`.

There are two kinds of app, and one kind of driver file:

- **Python** (below): MicroPython with an icon, in a sandbox. The way to
  start, and enough for most games and tools.
- **Native** (from HavenDOS 0.9.20): written in C with the
  [SDK](../sdk/README.md), for what needs the speed. No sandbox, and the App
  Library says so before it installs one. `"kind": "native"`, the program in
  `src/`; it is built here, never sent in as a binary.
- **Firmware** (from 0.9.20): the `.bin` files a Wi-Fi or Bluetooth chip
  needs. `"kind": "firmware"`, category `Drivers`.

A Python app runs in its own window and draws with the `haven` module. It
cannot reach memory, the system's files or other
apps' files: its imports come from its own folder, `haven.read()` and
`haven.write()` work in its own `DATA` folder, and `haven.get()` only works
if its `app.json` asks for the network. That holds on 32-bit and 64-bit
HavenDOS alike, and the same app runs on both.

## Send one in

1. Copy `apps/hello/` to `apps/<your id>/` (1-8 lower-case letters or
   digits, starting with a letter: `chess`, `notes2`).
2. Edit `app.json`, `main.py` and `icon.png` (below).
3. Open a pull request that changes only your folder. The **App Library
   catalogue** check tells you within a minute whether the app is valid.
4. When the pull request is merged, the catalogue is rebuilt, signed and
   published, and the app shows up in every HavenDOS's App Library (press
   **Refresh** or F5 there).

To change an app later, raise `version` in its `app.json`: installed copies
then show **Update**.

## The folder

| File | What |
|---|---|
| `app.json` | name, version, author, category, summary, description, permissions |
| `main.py` | the program (another name: set `"main"`) |
| `icon.png` | square, 256x256 recommended, Apple-style: a rounded square (about 22% corner radius) filling ~88% of the canvas, a soft vertical gradient, one simple white glyph |
| anything else | more `.py` modules (`import mymod`), pictures, data |

File names are 8.3 and lower case (`main.py`, `tiles.png`, `levels.txt`),
because HavenDOS may be installed on FAT16. Not `data.py`: an installed disk
can't tell it from the app's `DATA` folder. No sub-folders yet (`src/` of a
native app is the exception, and is not in the package). A Python app is 4 MB
at most, a native one 40 MB.

```json
{
  "name": "Dice",
  "version": "1.0.0",
  "author": "Your name",
  "category": "Games",
  "summary": "One line for the list, 60 characters at most",
  "description": "Lines for the details page.\nA second line.",
  "permissions": [],
  "min_havendos": "0.9.19.1",
  "main": "main.py"
}
```

`category` is one of `Apps`, `Games`, `Media`, `System` (where Start lists
it). `"opens": ["txt", "csv"]` names file types the app opens (from 0.9.20).
A native app can also show HavenDOS's own Open and Save As windows (from
0.9.20.2); it gets the files the person picks there and no others:
[sdk/README.md](../sdk/README.md#documents).
`permissions` is `[]` or `["net"]`; HavenDOS asks the user before
installing an app that uses the internet.

## The haven module

A frame loop: draw everything each frame; controls say whether they were used.

```python
import haven
on = False
while haven.frame():              # False once the window is closed
    haven.clear()
    haven.text(16, 16, "Hello", size=28, bold=True)
    if haven.button(16, 60, 120, 36, "Click me", True):
        haven.toast("Hi!")
    on = haven.toggle(16, 110, 220, 32, "Dark", on)
    haven.present()
```

| Call | Does |
|---|---|
| `frame(wait=True)` | starts a frame. `True` waits for a key, click or pointer move (apps that change only when used); `False` runs about 60 frames a second (games). Returns `False` when the window closes. |
| `present()` | shows the frame |
| `size()` | `(w, h)` of the window's inside |
| `key()` | this frame's key or -1; `haven.KEY_UP`, `KEY_DOWN`, `KEY_LEFT`, `KEY_RIGHT`, `KEY_ENTER`, `KEY_ESC`, `KEY_TAB`, `KEY_BACKSPACE`, `KEY_DELETE`, `KEY_HOME`, `KEY_END`; letters as their character code (`ord('a')`), Space 32 |
| `mouse()` | `(x, y, down, pressed, released, inside, double, right, wheel)` |
| `wheel(True)` | the wheel comes in `mouse()` instead of as arrow keys |
| `pointer(kind)` | from 0.9.20.2: the mouse pointer over the app: `"hidden"` for a game played with the keys, `"arrow"`, `"text"`, or a resize arrow (`"ew"`, `"ns"`, `"nwse"`, `"nesw"`). It is an arrow again over the title bar, menus and dialogs. To run on older versions too: `if hasattr(haven, "pointer"): haven.pointer("hidden")` |
| `theme()` | the theme's colours (`bg`, `panel`, `raised`, `field`, `text`, `muted`, `border`, `accent`, `on_accent`, `sel`, `sel_text`, `danger`) and `size`, `radius` |
| `clear(color=None)` | fills the window |
| `fill(x, y, w, h, color)` | a rectangle |
| `panel(x, y, w, h, color=None, radius=None)` | a rounded box |
| `circle(cx, cy, r, color)` | a circle |
| `text(x, y, s, color=None, bg=None, size=0, bold=False, maxw=0)` | text; pass `bg=` the colour behind it so its edges blend |
| `text_w(s, size=0, bold=False)`, `line_h(size=0)` | measuring |
| `load_image(name)` | a PNG or BMP from the app's folder: `(w, h, pixels)` |
| `image(x, y, w, h, pixels)` | draws `w*h` 0xAARRGGBB pixels (from `load_image`, or your own `bytearray`) |
| `button(x, y, w, h, label, primary=False, enabled=True)` | `True` when clicked |
| `toggle(...)`, `checkbox(x, y, w, h, label, on)` | the new state |
| `textfield(x, y, w, h, text, focused, hint="")` | `(text, focused, entered)` |
| `listbox(x, y, w, h, items, sel, top, focused=True)` | `(sel, top, opened)` |
| `progress(x, y, w, h, percent)` | a bar |
| `menu(x, y, items)` | the index chosen, or -1 (waits) |
| `dialog(title, message, buttons=["OK"])` | the button's index (waits) |
| `toast(message, kind="info")` | `info`, `success`, `warning`, `error` |
| `copy(text)`, `paste()` | the clipboard every app shares |
| `read(name)`, `write(name, data)`, `exists(name)`, `remove(name)`, `files()` | the app's own `DATA` folder; `read` gives `bytes` or `None` |
| `get(url)` | an `http(s)://` download as `bytes` (needs `"net"`) |

Also there: `math`, `random`, `time` (`time.sleep`, `time.ticks_ms`), and
`print()` (shown if the app stops with an error).

## 3D

From HavenDOS 0.9.20.2 (`"min_havendos": "0.9.20.2"`), `haven3d` draws 3D in
the window, with the processor. What comes after `end()` goes on top.

```python
import haven, haven3d as d3
a = 0
while haven.frame(False):
    d3.begin(0x203050)                    # the colour of the sky
    d3.camera(0, 2, 5, 0, 0, 0)           # from there, looking at that
    d3.light(1, 2, 1)                     # comes from that side
    d3.turn(a, 0, 1, 0)
    d3.color(0xff9f0a)
    d3.cube()
    d3.end()
    haven.text(10, 10, "A cube", bg=0x203050, color=0xffffff)
    haven.present()
    a += 1
```

x goes to the right, y up, z towards you. Everything is drawn where `move`,
`turn` and `scale` have brought you since `camera()`.

| Call | Does |
|---|---|
| `begin(sky=0, fov=60, near=0.1, far=500)`, `end()` | around the 3D of one frame; `fov` is how wide the lens is, in degrees |
| `camera(ex, ey, ez, x, y, z)` | stand at `e`, look at the other |
| `move(x, y, z)`, `turn(degrees, x=0, y=1, z=0)`, `scale(x, y=x, z=x)` | where the next things go |
| `push()`, `pop()` | remember this place, and go back to it |
| `color(0xRRGGBB, alpha=1)` | under 1 is see-through: draw that last |
| `light(x, y, z, ambient=0.3)`, `light()` | light from that side; off |
| `fog(near, far)`, `fog()` | things fade into the sky; off |
| `cube(size=1)`, `ball(radius=0.5, parts=16)`, `plane(size=10, tiles=1)` | shapes; the plane lies flat |
| `triangles(points, colors=None, uvs=None, normals=None)` | your own: `points` is `x, y, z, x, y, z, ...`, three corners a triangle, as a list or an `array("f")`; one colour, two texture numbers (0 to 1) and three for the normal a corner |
| `mesh(...)` | the same, kept: gives a number for `draw(number)`, which is much faster. `free_mesh(number)` |
| `texture(w, h, pixels, smooth=True)` | a picture, as from `load_image`: gives a number for `use(number)`; `use(None)` for none. `smooth=False` keeps the pixels sharp. `free_texture(number)` |
| `where(x, y, z)` | `(x, y, distance)` of a point in the window, for a name above something; `None` behind you |

Make textures and meshes once, before the loop. The preview on a PC
(`tryapp.py`) is rough: whole triangles in one colour, no pictures on them.

## Trying an app on your PC

`python sdk/tryapp.py apps/myapp` opens it in a window that looks like
HavenDOS's (it needs Python with Pillow and Tk). It also points out what the
Python in HavenDOS does not have, like f-strings. Without a screen:
`python sdk/tryapp.py apps/myapp --do "click 100 80; key a; shot out.png"`.

## Trying an app on HavenDOS before sending it

Put the folder on a USB stick, then in the Terminal:
`cd /USB/myapp` and `python main.py`. (A native app: `app add
/USB/MYAPP.HAP`, see the SDK.) Started that way it has no sandbox
(files are the current folder's), so check it once more from the App Library
after it is merged.

## How the trust works

The workflow `.github/workflows/apps-catalog.yml` builds `catalog.txt`
(`tools/apps/build_catalog.py`), signs it with the same Ed25519 key that
signs HavenDOS updates (message `havendos-apps-v1`, so it can never pass for
an update), and publishes both in one file, `catalog.signed`, on the branch
`apps-catalog` (and as two files, for 0.9.19). HavenDOS trusts a
catalogue only with that signature, refuses one older than the newest it has
seen, and installs a package or icon only if its size and SHA-512 are the
catalogue's. Only apps merged into `main` can be in it.
