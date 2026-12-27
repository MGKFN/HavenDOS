# Ring 3 programs

A ring 3 program runs in memory of its own. It cannot read or change the
kernel, another program or the hardware; it asks the kernel for everything.
If it does something it may not, the program ends and HavenDOS goes on.

Two kinds of program run this way: small programs with text output (below),
and native apps of the App Library, with their windows, sound, files,
internet and 3D, and Python apps. The desktop's own apps do **not** yet, nor
do the Python prompt and what Haven Code runs: they are still part of the
kernel's world.

The first memory manager and ring 3 code are by JSplashh (#70).

## Try it

The app **Ring 3 Demo** (Start > System) runs the same small program without
ring 3 and in ring 3, and shows the difference. In the Terminal:

    ring3 test

runs small programs that try to break out, and says whether each was stopped.

## App Library apps

Settings > Security has one switch, "Run apps in ring 3", for all App Library
apps and the built-in apps below. It is off by default, only an administrator
can change it, and it counts from the next time an app opens. It is kept as
`ring3_apps` in the settings file, so a settings reset turns it off.

An app needs no change and no rebuild. `app ring3` in the Terminal shows for
each app where it runs, and changes it for one app. That goes before the
switch:

    app ring3 doom on       memory of its own, from the next time it opens
    app ring3 doom off      part of the system
    app ring3 doom auto     what the switch says. With the switch off, ring 3
                            is for the apps in ring3_apps[] in
                            shell/nativeapp.c (now: Chess)

An app that uses memory that is not its own is stopped, and says so in its
window. One that hangs for three seconds closes with its X. The log
(`dmesg`) has the exception, the place in the program and the address; the
program starts at 0x40000000 (32-bit) or 0x8000000000 (64-bit).

How it works:

- An app reaches the system only through the table of functions it is started
  with (`sdk/include/haven_abi.h`). In ring 3 it gets a table in its own
  memory, whose functions are `mov eax, 0x100 + place; int 0x80; ret`.
- `shell/appgate.inc` is where those arrive. It copies text, numbers and data
  in and out, and calls the same functions of `shell/nativeapp.c` as for an
  app in ring 0. **A new function in the table needs a case there.**
- The canvas is not copied: the pages of the window's own pixels are lent to
  the app (`user_canvas()`). The window manager takes them back before it
  frees them (`user_unshare()`); an app that still draws then draws in a page
  nobody sees.
- Limits: six apps, 512 MB each and never the last 8 MB of the PC, a stack of
  4 MB at most, 64 MB for one file or download.

### 3D

The renderer (`kernel/gl.c`) stays in the kernel, where the other processor
cores can draw as well. Its functions are called for every corner of every
triangle, too often for a switch to the kernel each time, so they are written
down in the app's own memory and handed over together:

- `ring3/glapp.c` is the app's side: `gl()` gives a table of these functions.
  It is a small program of its own, carried in the kernel as bytes and put at
  a fixed place in the app (`GLAPP_AT` in `ring3/glwire.h`).
- `ring3/glwire.h` says how a call is written down. Pictures and corners over
  16 KB are not copied into that list, only their address is.
- `shell/glgate.inc` is the kernel's side. It copies the list first, checks
  every number and address in it, and calls the renderer. An app that writes
  nonsense there is stopped like one that touches other memory.
- Every call that shows, reads or draws in the window first finishes the 3D
  that waits. **A new function in the 3D table needs a line in all three.**
- A drawing that takes over three seconds lets the desktop go on, and closes
  with the X (`gl3d_watch()` in `kernel/gl.c`).
- One thing is different from ring 0: indices in a buffer together with
  corners in the app's own memory give `GL_INVALID_OPERATION`. Put both in
  buffers, or neither.

### Python apps

A Python app cannot reach memory by itself, but the interpreter can, and a
mistake in it was a mistake in the kernel. In ring 3 the interpreter is a
program like any other, one for each open app:

- `tools/make_ring3.py` builds `third_party/micropython` a second time, as
  a native app. The kernel carries it as bytes (about 200 KB).
- `ring3/pyhost.c` stands in the place of the kernel there: the functions
  MicroPython and the `haven` module call, made of the native apps' table and
  the calls of `ring3/pywire.h`, which `py_gate()` in `shell/appgate.inc`
  answers for the interpreter only.
- So `haven` is one source for both. **A kernel function that `modhaven.c`
  did not call before needs a line in `ring3/pyhost.c`**; without it the link
  fails and names it.
- Pictures (`haven.load_image()`) are decoded in the app, not in the kernel.
- Different from ring 0: Ctrl+C does not stop a program that hangs, its X
  does, after three seconds.

### Built-in apps

A built-in app is part of the kernel. In ring 3 it is the same source, built
a second time into one program for all of them. These 23 can run there:

- the games 2048, Tetris, Snake, Memory, Tic-Tac-Toe, Breakout, Pong and
  Minefield;
- Calculator, Reminders, Notes, Calendar, Clock, Stopwatch, User Guide,
  Manual, Terms and Privacy;
- Images, Event Log, Music, Text Editor, Haven Code and the Python prompt.

They follow the switch in Settings > Security; `app ring3 snake on` or `off`
chooses for one app. `APPS/RING3` keeps that: `snake` is on, `-snake` is off.

- `tools/make_ring3.py` builds it; the kernel carries it.
- `ring3/builtin.c` stands in the place of the kernel there, with
  `ring3/host.inc`, which it shares with Python. Shapes are drawn in the app
  (`drivers/px_shapes.inc`, the kernel's own code), letters and icons by the
  kernel.
- `ring3/syswire.h` has the calls that go beyond the native apps' table;
  `sys_gate()` in `shell/sysgate.inc` answers them, for built-in apps only.
- `app_run_inline()` in `shell/desktop.c` asks `shell/ring3apps.c` first. An
  app that is not in the list, or that cannot start in ring 3, runs as before.
- What was one variable in the kernel is one for each open app here. A
  variable marked `KEEP` is still there the next time the app opens. The
  Stopwatch goes on with the Clock's, and the Text Editor with Haven Code's.

`shell/ring3apps.c` has the list, with what each app may use:

- Files. `X` is a file in the person's own folder, `/X` one in the top folder,
  `*.png` that kind of file anywhere, `*` every file. The passwords, the
  accounts, the sign-in log, the settings, Discord's sign-in and `APPS/RING3`
  are refused to all of them. `dmesg` says what was refused.
- `MAY_ALARMS`, `MAY_FOLDERS` (look in folders), `MAY_NET`, `MAY_WALL` (set
  the wallpaper), `MAY_LOG` (read the log), `MAY_MUSIC` (the player).

To move an app: its source in `tools/make_ring3.py`, its name in
`ring3/builtin.c` and `shell/ring3apps.c`. The link names what it calls and
`ring3/builtin.c` does not have yet. A new kernel function in one of these
apps needs the same.

What this does and does not protect:

- A mistake in an app cannot change the kernel or another app, and a hung app
  can be closed.
- The Text Editor, Haven Code and Python may open any file but the ones above.
  To allow only the file a person picked, the kernel would have to show the
  file picker itself.
- Music's decoder still runs in the kernel; only its window moved.

These stay part of the system, because their work is the system's own:

| App | Why |
| --- | --- |
| Terminal | runs the commands, which are the kernel's |
| Settings, User Manager | change the settings, the accounts and the passwords |
| System | reads all hardware and stops other apps |
| Updates, App Library | install and start software |
| Install HavenDOS, Disk Utility | write to whole disks |
| Self Test, Crash Tester, Ring 3 Demo | test the kernel itself |
| The desktop, taskbar, notifications, screensaver, the Classic look | draw and run the apps |

These could move later, each with a gate and checks of its own:

| App | What it takes |
| --- | --- |
| File Manager, with Trash | its code has to come out of `shell/desktop.c` first; it needs every file |
| Discord | encrypted connections, work in the background, notifications |
| Retro PC | reading real disks; the emulators themselves can move |
| Camera | a way to the USB camera |

Not measured on a real PC yet.

## Make a small program


`sdk/ring3/hello.c` is the example. On Linux, with `gcc-multilib`:

    python3 sdk/ring3/build.py sdk/ring3/hello.c

makes `hello32.elf` and `hello64.elf`. Copy the one for your HavenDOS to a
USB stick (`ver` says 32-bit or 64-bit), and in the Terminal:

    ring3 /USB/HELLO64.ELF

Ctrl+C stops a program, also one that never calls the kernel.

## The calls

`ring3.h` has a function for each. By hand: `int 0x80`, with the number in
eax/rax, the arguments in ebx, ecx, edx (32-bit) or rdi, rsi, rdx (64-bit),
and the answer in eax/rax. All other registers are kept.

| Nr | Call | Answer |
|---|---|---|
| 0 | ping | 0x4841564E ("HAVN") |
| 1 | exit(code) | |
| 2 | log(number): a line in `dmesg` | 0 |
| 3 | write(text, bytes), 4096 at a time | bytes |
| 4 | putchar(character) | 0 |
| 5 | clear the screen | 0 |
| 6 | getchar | a key, or -1 when none waits |
| 7 | ticks since the start, 10 ms each | ticks |
| 8 | milliseconds since the start | ms |
| 9 | sleep(ms), 60000 at most | 0 |
| 10 | alloc(bytes), 16 MB a piece, 64 MB in all | address, or 0 |
| 11 | free(address from alloc) | 0 |
| 12 | read file(name, buffer, bytes) | bytes read |
| 13 | write file(name, data, bytes) | 0 or more |
| 14 | file exists(name) | 1 or 0 |

-1 means no. Files are names without a folder; they are all in `RING3` on
the system disk.

## How it works

- `kernel/vmm.c`: page tables. Every program has its own, with a window of
  1 GB (at 1 GB on 32-bit, at 512 GB on 64-bit) in 4 KB pages. Nothing of
  the kernel ever gets the user bit. On 64-bit, data and stack cannot be run.
- `kernel/userland.c`: the way in and out, and the calls. A pointer from a
  program is never used as one: `vmm_copy_in()` and `vmm_copy_out()` look
  every page up in the program's own tables first.
- The kernel loads its own page tables on every entry from ring 3
  (`kernel/idt.c`). On 32-bit it has to, because it uses the addresses of the
  window itself; on 64-bit it also keeps the two sides simple.
- Seven programs can run at once, apps included, each with a kernel stack of
  96 KB.
- `kernel/userelf.c`: the loader. Fixed addresses, no shared libraries.
- A 32-bit PC without page tables (a text-mode screen, `nohighfb`, or a CPU
  without PSE) has no ring 3. `dmesg` says `ring 3: off`.

Tests: `make test` (test_vmm, test_apploader, test_gl through ring 3,
test_glgate), `ring3 test`,
`harness/ring3_09203.py`, and for apps `harness/ring3apps_0922.py` with
`tests/ring3app`, `tests/ring3py` and `tests/ring3net`; the built-in games with
`--only=games`, and what they may not do with `--only=gate` on a kernel made
with `R3TEST=1` (`tests/ring3builtin.inc`).
Not tested on a real PC yet.
