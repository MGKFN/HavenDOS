# HavenDOS v0.9.18.6

From Kyan's `save` files on the HP (0.9.18.5): deep rest (C10) and Speed
Shift are on, the background tasks use 3% of the CPU, yet the machine was
69% busy. "Everything else" was 66%.

## The trackpad no longer keeps the processor busy

The I2C trackpad was read on every turn of every wait loop, about once a
millisecond. Each read clocks a whole input report over the I2C bus at
400 kHz, which keeps the processor waiting for close to a millisecond. It
is now read every 6 ms while a finger is on it (the trackpad itself
reports about every 7-8 ms) and every 16 ms once it has been quiet for a
quarter of a second. `kpoll` shows a "trackpad (I2C)" line with its reads
and CPU share.

## Bluetooth: an empty answer is not an answer

When the HP's Bluetooth card has nothing to say, it answers the "read
event" request with 64 zero bytes, not an error. 0.9.18.5 took those for
answers: dozens of "dropped" zero reads, then a zero "answer" to "turn
Bluetooth on". Only a real WMT event (0xE4) counts now.

## Battery reads

The HP's firmware keeps saying "the battery changed", and one battery
read there takes about 52 ms. Those events now cause a read every 5 s at
most (was 2 s).
