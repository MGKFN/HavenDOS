# HavenDOS v0.9.18.4

Kyan's HP showed 45-65% "busy" at rest with its fans on all the time, with
or without ACPI. The embedded controller is fixed (0.9.18.3: 0 timeouts,
ACPI at 2.8% of the CPU), so this release goes after how HavenDOS rests.

## The processor rests deeper

HavenDOS rested only with `hlt`, the lightest rest an Intel core has (C1).
On Intel processors it now uses MWAIT and asks for the deepest C-state the
processor lists (C6, C8 or C10 on recent laptops), as Windows and Linux do.
Deep states are used only where the processor says its APIC timer keeps
running in them (ARAT), because that timer is the tick on the HP since
0.9.18.1. Boot with `nomwait` to go back to `hlt`.

## The processor picks its own speed

Intel's Speed Shift (HWP) is switched on where the processor has it, with
the "balanced" preference, so the clock drops when there is little to do.
Boot with `nohwp` to leave it off.

## What uses the CPU

`kpoll` has a CPU column: what each background task (Wi-Fi, USB, sound,
power...) used since the last `kpoll`, plus the total busy time and what
is left for everything else (the desktop and apps). `irq` shows how the
processor rests and whether Speed Shift is on.
