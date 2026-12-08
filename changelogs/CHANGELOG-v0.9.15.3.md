# HavenDOS v0.9.15.3 Beta "Chronos" — Discord, live

The next step of the Discord plan from 0.9.15.1: the **gateway**,
Discord's own connection that pushes what happens. Messages no longer
wait for a 20-second refresh.

> **Not tested on a real machine, and not against the real Discord.** In
> QEMU, against a stand-in for Discord's gateway and API
> (`harness/discord_mock.py`), `harness/discord_gw_09153.py` passes 12/12
> twice: once over plain connections, and once with everything over TLS
> (`https://` and `wss://`), which is how discord.com works. `make test`
> passes. Also still waiting: the first real QR login from 0.9.15.2.

## What you see

- **New messages appear by themselves**, in the channel you have open.
- **"Sam is typing..."** above the message field.
- **Edits and deletes** show at once; an edited message says *(edited)*.
- **Online dots** for your friends at Home: green online, yellow idle,
  red Do Not Disturb, grey offline.
- **Unread marks:** a white pip beside a channel, server or Home that has
  something new, and a red count where you were mentioned or got a DM.
  Opening the channel clears it.
- **A notification** when someone DMs you or mentions you, wherever you
  are in the app.
- A green **Live** dot in the top right corner. Without it, the app works
  the old way and refreshes every 20 seconds. In its place you will see
  "Reconnecting...", "Not live: retrying" or "Not live: token refused".
- A message you send shows at once, and only once.

## How

- **The gateway** (`shell/discord.c`): `wss://gateway.discord.gg`, API v10,
  JSON, no compression. HELLO, then IDENTIFY. An account sends its
  online status. A bot sends intents, and if Message Content or Presence
  are not turned on for it, it connects again without them. Heartbeats
  go out at the interval Discord gives. If one goes unanswered, the
  connection is dropped and resumed.
- **Coming back after a drop:** RESUME with the session and the last
  sequence number, so nothing sent meanwhile is lost. It waits 2 s, then
  4 s, and so on up to 60 s. A resume address that fails twice means
  starting over. A refused token (close code 4004) and refused settings
  (4010–4014) are final, with no retry loop. HavenDOS closes with 4000
  so Discord keeps the session, and with 1000 when you leave the app.
- **Three secure connections at once** (`net/tls_bear.c`). Until now
  HavenDOS could have only one TLS connection open. Discord keeps the
  gateway open while sending a message needs a second one. Each of the
  three slots has its own BearSSL engine and buffer (about 110 KB in
  all). Closing a connection that has already died no longer waits 15 s.
- **WebSocket** (`net/ws.c`): the close code the server sent
  (`ws_close_code`), whether a message was longer than the buffer
  (`ws_truncated`), and closing with a code (`ws_shutdown`).
- **READY** on a large account can be megabytes. The app keeps up to 2
  MB of it, and fewer on a machine with less memory. Anything past that
  is dropped and logged. Servers and channels still come from the API,
  as before, so nothing depends on READY fitting.
- **For a photo:** `dmesg | grep discord` shows each gateway connect,
  close code and READY.

## Testing

- `harness/discord_mock.py` plays the gateway on `:8767`. It answers
  HELLO and READY (with friends' presences), then follows a script:
  Sam types and posts, edits, deletes, mentions Kyan, sends a DM and goes
  Do Not Disturb. Then it sends op 7 RECONNECT and replays on RESUME what
  was sent in between. With `MOCK_TLS=<dir>` it serves https:// and
  wss://.
- `harness/discord_gw_09153.py` checks:
  - one IDENTIFY;
  - heartbeats;
  - RESUME with the right session and sequence number;
  - one reconnect, not a loop;
  - no REST polling while live;
  - a sent message shown once;
  - 4004 is final;
  - nothing is left open after Esc.

## Next

Step 2 of the plan: replies, editing and deleting your own messages,
reactions, threads, pins, and mentions into the bell.
