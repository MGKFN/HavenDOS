# Ring 3 programs

A ring 3 program runs in memory of its own. It cannot read or change the
kernel, another program or the hardware; it asks the kernel for everything.
If it does something it may not, the program ends and HavenDOS goes on.

This is the start of app protection. The desktop's apps, and the apps of the
App Library, do **not** run this way yet: they are still part of the kernel's
world. A ring 3 program has text output, keys, memory and files. It has no
windows, no sound and no network.

The first memory manager and ring 3 code are by JSplashh (#70).

## Try it

The app **Ring 3 Demo** (Start > System) runs the same small program without
ring 3 and in ring 3, and shows the difference. In the Terminal:

    ring3 test

runs small programs that try to break out, and says whether each was stopped.

## Make one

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
- Four programs can run at once, each with a kernel stack of 64 KB.
- `kernel/userelf.c`: the loader. Fixed addresses, no shared libraries.
- A 32-bit PC without page tables (a text-mode screen, `nohighfb`, or a CPU
  without PSE) has no ring 3. `dmesg` says `ring 3: off`.

Tests: `make test` (test_vmm), `ring3 test`, and `harness/ring3_09203.py`.
Not tested on a real PC yet.
