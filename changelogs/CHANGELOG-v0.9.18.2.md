# HavenDOS v0.9.18.2

A fix for 0.9.18.1 on Kyan's HP laptop, where the CPU sat at 80% or more
with ACPI on and everything felt laggy.

## The embedded controller can no longer eat the CPU

`power` on the HP showed 507 embedded controller (EC) timeouts and 435
firmware events within minutes. Every EC wait was allowed about 100 ms of
spinning, and the firmware's battery events made HavenDOS read the
battery (dozens of EC reads) several times a second.

- One EC wait is now 20 ms at most.
- A byte left in the EC's output buffer is read away before each
  transaction, so a timed-out transaction can't put the next ones out of
  step.
- After 3 failed transactions in a row the EC is left alone for 5 s.
- "The battery changed" events lead to one battery read every 2 s at most.
- All ACPI work is measured. After a slow round the next one waits 20x
  as long as it took, so the firmware's methods get about 5% of the CPU
  at most.
- `power` shows where EC waits fail, the stale bytes read away, and what
  the ACPI work costs (share of the CPU, slowest round and which part).
- `dmesg | grep power` logs the first slow rounds.
