# HavenDOS v0.9.18 "Hypnos"

Power, speed and Bluetooth: the laptop knows its battery and its lid, it
can sleep and wake, a bad update undoes itself, USB reacts on interrupts,
and the Bluetooth half of the MediaTek card comes up.

## Battery, charger, lid and power key

- **HavenDOS reads the firmware's ACPI tables properly now.** It uses
  uACPI (MIT licence, `third_party/uacpi`) to run the machine's own ACPI
  code, the way Windows and Linux do, so it sees what the HP describes:
  the battery, the charger, the lid, the power button and the embedded
  controller that sits behind them. `noacpi` on the boot line turns it off.
- **The battery is in the taskbar**, beside quick settings: how full it
  is, red at 10% and below, and a mark while it charges. Warnings come at
  20%, 10% and 5% while it runs down.
- `battery` gives the level, charging or not, and the time left.
- `power` shows everything the firmware said: battery details, charger,
  lid, power-button presses, whether the firmware also offers S3, how
  often the machine slept and what woke it, and the lid and key settings.
  `power lid sleep|screen|nothing` and `power key sleep|nothing` change
  them (kept in `.power`). `power log` sends ACPI's own messages to `dmesg`.

## Sleep and wake

- **Start > Sleep**, closing the lid, the power key or the `sleep`
  command puts the laptop to sleep: the screen goes dark (backlight off),
  sound is muted, Wi-Fi leaves its network, the firmware is told (the Low
  Power S0 device, so it can drop lights and fans), the timer slows from
  1000 to 100 ticks a second and the processor halts between them.
- **Opening the lid, the power key or any key wakes it**, to the lock
  screen; Wi-Fi rejoins by itself.
- This is the "s2idle" kind of sleep, which every modern laptop supports;
  `power` says whether the firmware offers the older S3 as well.
- In the text shell, the screen is blanked the same way.

## Safe updates

- **The previous kernel is kept, and used if the new one fails.** After an
  update, the next start is a trial. If HavenDOS does not reach the
  desktop or the shell twice in a row, the third start goes back to the
  previous version by itself and says so ("HavenDOS X did not start twice,
  so this PC went back to vY"). This works on UEFI installs (like the
  HP's): the boot menu is updated once, at the first start of 0.9.18. The
  first update this can protect is the one after 0.9.18.
- The boot menu has a new entry, **HavenDOS (previous version)**, to start
  the kept kernel by hand.

## Interrupts and idle

- **USB and the Wi-Fi card signal by interrupt (MSI or MSI-X)** instead of
  only being polled. The local APIC is switched on for this. Keyboards and
  mice on USB are only read when the controller says something arrived
  (with a check: if data turns up without an interrupt 20 times, it goes
  back to polling and says so in `dmesg`).
- `irq` shows which devices interrupt and how often; `irq poll` goes back
  to polling USB, `irq on` undoes it.
- Waiting for a key no longer spins the processor: it halts until the next
  tick, as the rest of HavenDOS already did.

## Bluetooth, step 1 of 4

- **The MT7902's Bluetooth (USB 0E8D:1EDE) comes up.** `bt firmware`
  downloads MediaTek's Bluetooth firmware from this release (SHA-256
  checked) into `/FIRMWARE`, `bt start` loads it into the card and turns
  Bluetooth on, and `bt scan` lists the devices in range, classic and
  Bluetooth LE, with names, signal and what kind of device each is
  (keyboard, mouse, headphones ...). `bt` shows the state.
- Next steps: pairing (2), mice and keyboards (3), headphones with A2DP (4).

## Tested

- `make test` passes, with a new suite, `test_bt` (36 checks: the firmware
  download, start-up and a scan against a pretend MT7902).
- `harness/power_0918.py` in QEMU, with a battery, charger and lid added
  by a test ACPI table: 10/10 on 32-bit and on 64-bit (battery 70%, 4 h 12
  min left; `sleep`, the power key and waking; xHCI interrupts).
- Not yet run on the HP: the embedded controller, the real lid and
  battery, sleep on real hardware, Wi-Fi interrupts and Bluetooth.
