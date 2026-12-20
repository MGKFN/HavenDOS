# HavenDOS v0.9.18.10

## The pointer moves smoothly

Moving the mouse used to redraw every window layer under the pointer.
HavenDOS now keeps a copy of the screen without the pointer, so a move
only puts back the 16x16 square the pointer left. In QEMU's `perf bench`
a pointer move takes 6 microseconds instead of 7.6 ms.

## Music keeps playing during big copies

`cp` reads and writes a whole file in one go, and nothing else ran in the
meantime, so the 2 s of music decoded ahead could run out partway through
a big copy. The disk layer now lets the music decoder catch up after each
sector (decoding only, at most every 10 ms). The underrun counter in
`sound` no longer counts the wait for a song's first sound.

## Tests

- test_sound 39/39 and the rest of `make test`.
- QEMU: pointer 5/5, radio 14/14 (no underruns during an 8 MB copy),
  menus 8/8, sound 22/22, power 10/10.
