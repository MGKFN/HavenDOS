# The HavenDOS SDK

Everything needed to write a program for HavenDOS in C, on Windows, Linux or
macOS. The program gets its own window, sound, keyboard, files and Start
entry, and one build runs on 32-bit and 64-bit HavenDOS (0.9.20 and later).

DOOM, Chess and Pinball in [`apps/`](../apps) are made with it.

If C is not needed, write the app in Python instead: it is shorter, it runs in
a sandbox, and it needs no SDK. See [`apps/README.md`](../apps/README.md).

## Your first app

1. **Python 3 and a compiler.** The easiest compiler, the same on all three
   systems:

   ```
   pip install ziglang
   ```

   `clang` with `ld.lld` works too, and on Linux so does `gcc` with 32-bit
   support (`gcc-multilib`). `python3 sdk/hvbuild.py --check` says which one
   it found.

2. **Start from the template.** The folder's name is the app's id: 1 to 8
   lower-case letters or digits, starting with a letter.

   ```
   python3 sdk/hvbuild.py new myapp
   ```

3. **Build it.**

   ```
   python3 sdk/hvbuild.py myapp
   ```

   This makes `myapp/build/myapp.hap`, the whole app in one file.

4. **Try it.** Copy `myapp.hap` to a USB stick, and in HavenDOS's Terminal:

   ```
   app add /USB/MYAPP.HAP
   ```

   HavenDOS says that nobody checked this package and asks first. After that
   the app is in Start. Do the same again after every change; `app remove
   myapp` takes it off.

## A program

```c
#include <haven.h>

int main(void)
{
    hv_input in;
    int n = 0;
    while (hv_frame(&in)) {                 /* 0 once the window is closed */
        hv_theme t = hv_get_theme();
        hv_clear(t.bg);
        hv_text(20, 20, "Hello", 28, 1, t.text, t.bg);
        if (hv_button(20, 70, 140, 36, "Click me", 1)) n++;
        hv_textf(20, 120, 0, 0, t.muted, t.bg, "%d clicks", n);
    }
    return 0;
}
```

Every frame draws the whole window again. A control draws itself and says at
once whether it was used. [`include/haven.h`](include/haven.h) is the
reference: every function is there, with a line about what it does.

| You want | Look at |
|---|---|
| an app that changes only when it is used | `hv_frame()`: waits for a key or the mouse |
| a game | `hv_tick()`: 60 frames a second |
| your own pixels | `hv_canvas()`: 0x00RRGGBB, `w * h` |
| pictures | `hv_image_load("pic.png")`, `hv_draw()`, `hv_image_scaled()` |
| keys held down, and let go | `hv_key_event()` with `HV_SC_...` codes |
| the mouse to look around with | `hv_mouse_motion()`: how far it moved. From 0.9.20.2 the pointer is hidden meanwhile; Esc, the Windows key or `hv_pointer(HV_PTR_ARROW)` gives it back |
| the right or middle mouse button, held | `hv_buttons()`, from 0.9.20.4 |
| no mouse pointer over the app | `hv_pointer(HV_PTR_HIDDEN)`; does nothing before 0.9.20.2 |
| 3D | `<GL/gl.h>` between `hv_gl_begin()` and `hv_gl_end()`: see [3D](#3d) |
| sound | `hv_audio_open()`, `hv_audio_write()`: 16-bit stereo |
| to keep something | `fopen("score.txt", "w")`, or `hv_write()` |
| the person's documents | `hv_pick_open()`, `hv_pick_save()`: see [Documents](#documents) |
| Shift, Ctrl and Alt | `hv_mods()`, from 0.9.20.2 |
| a caret that blinks | `hv_frame_ms(&in, 500)`: goes on after half a second by itself. From 0.9.20.2 |
| the internet | `hv_http_get()`, and `"permissions": ["net"]` in app.json |
| the clipboard | `hv_copy()`, `hv_paste()` |

`string.h`, `stdlib.h`, `stdio.h`, `math.h`, `ctype.h`, `time.h` and
`setjmp.h` are there, as far as a game or a tool needs them. There are no
threads, no sockets and no folders: a file name is just `"save.dat"`. What
the app writes goes to its own `DATA` folder; removing the app removes it.

## 3D

HavenDOS 0.9.20.2 and later draw 3D themselves, with the processor: OpenGL 1,
the calls that older games and most tutorials use. It needs no graphics driver
and works on every PC.

```c
#include <haven.h>
#include <GL/gl.h>
#include <GL/glu.h>

int main(void)
{
    hv_input in;
    while (hv_tick(&in)) {
        if (!hv_gl_begin()) return 1;       /* no memory for it */
        glClearColor(0.1f, 0.12f, 0.2f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        gluPerspective(60, (double)hv_width() / hv_height(), 0.1, 100);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glTranslatef(0, 0, -3); glRotatef(hv_ms() * 0.05f, 0, 1, 0);
        glBegin(GL_TRIANGLES);
        glColor3f(1, 0, 0); glVertex3f(-1, -1, 0);
        glColor3f(0, 1, 0); glVertex3f(1, -1, 0);
        glColor3f(0, 0, 1); glVertex3f(0, 1, 0);
        glEnd();
        hv_gl_end();
        hv_text(10, 10, "on top of it", 0, 0, 0xffffff, 0x1a1f33);
    }
    return 0;
}
```

- **What is there:** textures of any size up to 4096 with mipmaps, up to eight
  lights, fog, blending, alpha test, stencil, vertex arrays, vertex buffers,
  display lists, and from GLU the camera, the projections, spheres, cylinders
  and discs. [`include/GL/gl.h`](include/GL/gl.h) has all of it.
- **What is not:** shaders, more than one texture at a time, and drawing into
  a texture other than with `glCopyTexSubImage2D()`. A texture is as smooth
  as its nearest mipmap (no trilinear filter), and there is no antialiasing.
- **What it costs:** pixels, mostly. `hv_gl_resolution(w / 2, h / 2)` draws a
  quarter of them and stretches the picture. Draw what is near first, switch
  `GL_CULL_FACE` on, and use display lists or buffers for what does not change.
- One app gets 256 MB at most for textures, buffers and its depth buffer; then
  `glGetError()` says `GL_OUT_OF_MEMORY`. Everything is given back when the app
  ends.
- An app that uses it needs `"min_havendos": "0.9.20.2"`.

- **Every processor core draws**, from HavenDOS 0.9.21.1. Triangles wait until
  `hv_gl_end()`, so text, buttons and your own pixels come after it, and
  `glFinish()` before you look at `hv_canvas()` in between. A lot of small
  draw calls no longer costs more than one large one.
- For as many pictures as the PC can make, use `hv_poll()` and, once a
  picture, `hv_sleep(0)`: it does not rest, but gives the other tasks a turn.

[`apps/tour3d`](../apps/tour3d) shows most of it: a landscape, chrome, a
mirror, and planets with rings.

## A benchmark in your game

```c
static hv_bench b;
do {
    hv_bench_begin(&b);                         /* full screen */
    hv_bench_part(&b, "Forest");                /* once, or for every scene */
    for (uint32_t t0 = hv_ms(); hv_ms() - t0 < 10000; ) {
        if (!hv_poll(&in)) return 0;
        draw_forest(hv_ms() - t0);              /* the way comes from the time, not from the keys */
        hv_bench_frame(&b);
        hv_sleep(0);
    }
} while (hv_bench_result(&b, "My Game") == 1);  /* 1: once more */
```

It shows the pictures a second, the slowest hundredth of them (how much it
stutters) and the result of last time, which it keeps in `bench.dat` in the
app's folder. `hv_bench_stop()` is for a person who presses Esc. It works on
every HavenDOS the app runs on. 3D Tour, DOOM, ClassiCube and Castle 3D have
one.

## Graphics settings in your game

What is smooth on one PC is slow on the next, so let people choose. You list
the settings and what Low, Medium, High and Ultra make of them; the SDK draws
the panel, for the mouse and the keys, and keeps the answer in `graphics.dat`
in the app's folder.

```c
static const char *const off_on[] = { "Off", "On" }, *const far[] = { "Near", "Normal", "Far" };
static hv_setting gfx[] = {
    { "View distance", far, 3, 0, { 0, 1, 2, 2 } },      /* its number in Low, Medium, High, Ultra */
    { "Shadows", off_on, 2, 0, { 0, 0, 1, 1 } },
    { "Show fps", off_on, 2, 0, { -1, -1, -1, -1 } },    /* not part of the levels */
};

hv_graphics_load(gfx, 3, HV_MEDIUM);                     /* at the start */
if (key == 'g') hv_graphics("My Game", gfx, 3);          /* waits until it is closed */
draw(gfx[0].now, gfx[1].now);
if (gfx[2].now) hv_fps(10, 10);
```

The setting that helps most is the resolution: `hv_gl_resolution()` for a
fixed one, `hv_gl_auto(30)` once for each picture to lower it only while there
are fewer than 30 pictures a second. In a benchmark, set
`b.quality = hv_graphics_name(gfx, 3)` after `hv_bench_begin()`: the result
then says which settings it is for. 3D Tour, DOOM and Castle 3D use this
panel.

## Documents

From 0.9.20.2 an app can open and save files anywhere: in the person's own
folder, on the computer, on a USB stick. The person picks them, in a window
that HavenDOS shows:

```c
char path[HV_PATH_MAX] = "";
if (hv_pick_open("Open a list", "txt csv", path, sizeof path)) {
    int n = hv_path_size(path);
    char *text = malloc(n + 1);
    if (hv_path_read(path, text, n) == n) { text[n] = 0; /* ... */ }
}
strcpy(path, "List.txt");                       /* the name to suggest */
if (hv_pick_save("Save the list", "txt", path, sizeof path))
    if (hv_path_write(path, text, n) != n) hv_message("Not saved", "The disk is full.");
```

- **Only what was picked.** `hv_path_size()`, `hv_path_read()` and
  `hv_path_write()` take a path that came out of one of those two windows, or
  the document the app was opened with, for as long as this run of the app
  lasts. Every other path gives -1. So a path the app remembered from last time
  has to be picked again. The app's own files (`hv_read()`, `fopen()`) need no
  picking.
- `hv_path_read_at()` (from 0.9.21) reads a piece from the middle of a file, for
  one that is too big for the memory: a film, a disk image.
- `hv_pick_save()` asks before it replaces a file, and puts the first ending
  of the list behind a name that has none.
- `hv_opened_path()` says where the document is that the app was opened with
  (`opens` in app.json), and again when another one is opened from File
  Manager while the app runs: ask it every frame.
- `hv_title("list.txt - My App")` sets the window's title.
- Set `"min_havendos": "0.9.20.2"`.

[Writer](../apps/writer/src/main.c) and [Sheets](../apps/sheets/src/main.c)
do all of this.

## Porting a program that exists

- **C or C++.** Put the `.c` and `.cpp` files in `src/`; `"cflags"` in
  `app.json` holds its defines. C++ is C++17 with classes, templates and
  `new`, without the standard library (`<string>`, `<vector>` ...), exceptions
  and RTTI.
- **Files.** `fopen()` and `open()`, `read()`, `lseek()` work inside the app's
  own folder. File names are 8.3 and there are no folders in it.
- **SDL.** There is no SDL, but games use little of it.
  [`apps/castle3d/src/haven_sdl.cpp`](../apps/castle3d/src/haven_sdl.cpp) is
  the part that Wolfenstein 3D's engine needs, in 330 lines: a window, keys,
  mouse, sound. It is a good start for another game.
- **Data.** Only put a game's files in an app if its licence lets you share
  them. Otherwise let people open their own with `"opens"`, as Castle 3D does.
- [`apps/doom`](../apps/doom) (C), [`apps/gbplayer`](../apps/gbplayer) (C, one
  header) and `apps/castle3d` (C++) are ports to look at.

## Things to know

- **Tasks take turns.** `hv_frame()`, `hv_tick()` and `hv_sleep()` let the
  rest of HavenDOS run. A program that calculates for long should call one of
  them now and then (Chess does, while it thinks).
- **The stack is 256 KB.** For more: `HV_STACK(1024 * 1024);` in one file.
- **There is no wall around it.** A native app runs in the same memory as
  HavenDOS. A mistake in it is caught when it can be, and then the app stops
  and HavenDOS says where; but it can also take the system down. HavenDOS
  tells people so before they install one.

## app.json

```json
{
  "name": "My App",
  "version": "1.0.0",
  "author": "You",
  "category": "Games",
  "summary": "One line for the list, 60 characters at most",
  "description": "More about it.\nA second line.",
  "kind": "native",
  "permissions": [],
  "opens": ["sav"],
  "min_havendos": "0.9.20",
  "build": { "cflags": ["-DSOMETHING=1"], "sources": ["src/a.c", "src/b.c"] }
}
```

`opens` (file types the app can open) and `build` can be left out: without
`sources` every `.c` file in `src/` is built. A file somebody opened the app
with comes from `hv_opened()` and `hv_opened_read()`, or from
`hv_opened_path()` if the app also saves it (see [Documents](#documents)).
A source may be another app's (`"../writer/src/zip.c"`), so two apps can share
code.

Files beside `app.json` (pictures, levels) go into the package; names are 8.3
and lower case. `src/` and `build/` do not. `icon.png` is square, 256x256,
like the ones in `apps/`.

## Put it in the App Library

Copy the folder to `apps/<id>/` without `build/` and open a pull request. The
check builds it from `src/`, for both processors; the catalogue holds what
that build made, never a program somebody sent in. The rest is in
[`apps/README.md`](../apps/README.md).

## How it fits together

- An app is a position-independent ELF file with a 16-byte note in front
  (`.hx`), which says for which table it was built and how much stack it
  wants. `kernel/apploader.c` checks it, puts it in memory and moves its
  addresses; `tests/test_apploader.c` tests that with damaged files.
- The app is entered with one pointer, to a table of functions
  ([`include/haven_abi.h`](include/haven_abi.h)). That table only grows, so an
  app built today keeps working on later versions. `shell/nativeapp.c` is
  HavenDOS's side of it.
- `lib/` is what is linked into the app: the start-up code, the small C
  library, lines, circles and PNG pictures.
- 3D: [`include/haven_gl.h`](include/haven_gl.h) is a second table like the
  first, `lib/gl.c` passes the `gl...` calls on to it, and `kernel/gl.c` draws.
