# HavenDOS v0.9.18.3

A fix for 0.9.18.2 on Kyan's HP laptop, where the battery icon kept
disappearing and reappearing.

## Nothing read through a failing embedded controller is believed

When the firmware said "the battery information changed", HavenDOS marked
the battery as gone and read it again. If the embedded controller (EC)
failed during that read, the firmware's code got zeros, the battery
stayed "gone", and the icon vanished until the next good read.

- Every EC access that fails is counted. A battery, charger or lid answer
  computed while one failed is thrown away, and the last good value stays.
- "The battery information changed" no longer hides the battery while it
  is read again.
- "No battery" must be answered twice in a row before the icon goes.
- A wrong lid reading can't put the laptop to sleep any more.

## Fewer EC timeouts

HavenDOS asked the EC for an event every time the event interrupt had
fired, even when the EC's own status said nothing was queued. An EC with
nothing queued may never answer, so each of those was a timeout. It now
asks only when the EC's status says it has an event, as Linux does.
