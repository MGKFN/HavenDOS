# HavenDOS v0.9.18.12

## Radio no longer freezes

On Kyan's HP, choosing a station in Music > Radio could hang on
"Connecting to ..." and freeze the desktop.

- Closing an https connection waited for the server to say goodbye. A
  radio station never stops sending, so stopping or switching an https
  station hung forever. HavenDOS now says goodbye and closes without
  waiting.
- Opening a station now gives up after 20 s instead of possibly several
  minutes, and reading its headers is bounded too.
- Reading a stream never waits for a whole encrypted block to arrive.

## Bluetooth

`bt start` works on the HP (Bluetooth 5.2). The chip answers "switch
Bluetooth on" with a status HavenDOS called "not done", although it
switches on fine. Linux doesn't check that answer on this chip either.
The line now reads "Bluetooth switched on." and the raw answer goes to
`dmesg`.

## Tests

- `make test` all suites; QEMU: radio 14/14, radio over https 8/8,
  https 3/3, power 10/10.
