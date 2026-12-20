# HavenDOS v0.9.18.8

From Kyan's `save` file at his grandma's (Ziggo router), and his friend's
Realtek USB stick that said it found no adapter.

## Wi-Fi at home (MT7902)

The log showed three problems in a row:

- The first scan heard the Ziggo network on 5 GHz (channel 44, -46 dBm),
  but the next three scans missed it, so only the 2.4 GHz side (channel
  11) was ever tried.
- The router never answered the 2.4 GHz join ("No answer to
  authentication, 0 frames heard").
- After that, every scan took 6.8 s and heard only channels 10 and 11.
  The card had been told to stay on the router's channel for the join
  and was never told it could leave.

What changed:

- **The channel is given back.** After a join that fails, HavenDOS now
  undoes it the way Linux does: the "stay on this channel" request is
  cancelled (UNI_ROC_ABORT), and the half-made network and station records
  are removed. The same happens after a successful join and on
  `wifi disconnect`.
- **Every router with the network's name is tried.** `wifi join <name>`
  and auto-join pick the best one first: 5 GHz when its signal is -70 dBm
  or better, otherwise the strongest. When a router does not answer, the
  next one with that name is tried, up to three. A wrong password or a
  router that refuses does not move on.
- **Scans remember for 2 minutes.** Networks an earlier scan heard stay
  in the list for 2 minutes, shown as "(heard N s ago)", so one unlucky
  scan does not hide the 5 GHz network.
- Auto-join tries each saved name once per round (it used to try the same
  name again for each of its routers).

## Realtek USB Wi-Fi (RTL8821CU)

- A stick that first shows up as its "driver CD" (0bda:1a2b) is now told
  to eject through the USB storage driver, which already owns that
  interface. Before, two drivers sent commands on the same pipe, and the
  eject could get lost. It now waits up to 9 s for the stick to come back
  as Wi-Fi.
- When no Wi-Fi adapter is found, `wifi` lists every USB device HavenDOS
  sees, with its ID, and marks Realtek ones, including Realtek chips it
  doesn't know yet. `save wifi start` puts that list on a USB stick.

## Tests

- test_mt7902: 134 checks (11 new): the channel is given back after no
  answer, the 5 GHz router first and the other one after it, a refusal
  does not move on, and the scan memory lasts 2 minutes.
- test_rtw8821cu: 105/105.
