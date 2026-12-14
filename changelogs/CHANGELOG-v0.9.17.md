# HavenDOS v0.9.17 "Orpheus": sound

> **Not tested on a real machine yet.** In QEMU, sound was captured and
> checked by frequency: HD Audio, a USB headset, MP3, WAV, a CD, the Music
> app and the volume keys (`harness/sound_0917.py`, 22/22). `make test`
> passes, with three new suites (codec walk 31, headset setting 8, player
> decoders 20).

Until now HavenDOS could only beep through the PC speaker. 0.9.17 plays real
sound.

## Sound cards

- **Intel HD Audio.** The sound chip in almost every PC since 2006, the HP's
  included (Alder Lake, 8086:51C8). HavenDOS finds the codec, walks it from
  the speaker and headphone pins back to a converter, and plays 48 kHz 16-bit
  stereo. Plug headphones in and the speakers go quiet; take them out and the
  speakers come back.
- **USB headsets and speakers** (USB Audio Class 1, on USB 3 ports). Plug one
  in and sound moves to it; unplug it and sound goes back to the speakers.
  It needs a setting for 48 kHz 16-bit stereo, which nearly all have.
- **Choose the output** in quick settings (click "Output") or in
  Settings > Sound.

## Volume

- **The laptop's volume keys** (up, down, mute) work everywhere, with a
  small "Volume 65%" note on screen and a tick so you hear the new level.
- **Quick settings** (the sliders button on the taskbar) has a volume bar:
  drag it, click the label to mute.
- **Settings > Sound:** volume, mute, system sounds on or off, the output,
  and "Play a test sound". It also names the sound card and codec.
- Volume and mute are saved and come back after a restart.

## System sounds

The startup tune, notifications and errors now play through the speakers
instead of beeping. The games' level-up and game-over jingles too. Turn them
off in Settings > Sound (the games and the volume tick still play).

## Music

- **The Music app** (Start > Media > Music, or open an MP3 or WAV in Files).
  It lists the music on USB sticks, a CD and the PC's own disk. Enter or a
  click plays a song and queues the rest. Play/pause, previous, next, a
  progress bar you can click to jump, shuffle, repeat, and a volume bar.
  Keys: Space, N, P, Left/Right (10 s), + and -, M, S, R.
- **It keeps playing when you close the window**, and moves on to the next
  song by itself.
- **MP3** (any bitrate, VBR too, with the title, artist and album from the
  ID3 tag), decoded by minimp3 (public domain). **WAV** in 8, 16, 24 and
  32-bit, and float.
- **`play`** in the terminal: `play song.mp3`, `play pause`, `play next`,
  `play stop`. `play` alone still plays the start-up tune.
- **`sound`**: what card and codec were found, the outputs, the volume.
  `sound test`, `sound volume 40`, `sound mute`, `sound use 1`,
  `sound pins` (the codec's pins, for when there is no sound).

## CDs

- **A CD shows up as the folder `/CD`** in Files, the terminal and Music,
  from a USB CD/DVD drive or an older PC's IDE drive. ISO 9660 with Joliet,
  so long names and lower case come through.
- **Audio CDs** show their tracks as `Track01.wav`, `Track02.wav`... and play
  like files (on IDE drives that can read audio).
- Read only, as a CD is.

## Not in this release

- A SATA CD drive inside a PC (AHCI) is not read yet; a USB one is.
- The microphone (built in or on a headset) is not opened.
- A long MP3 is read whole before it plays: up to 48 MB, about 50 minutes at
  128 kb/s.
- A USB headset on an old USB 1.1 port (UHCI) cannot play; it needs xHCI.
- Digital microphones and HDMI/DisplayPort audio are not used.

## For the HP

What to look at first: `sound` (does it find 8086:51C8 and a codec?),
`sound pins`, `sound test`, the volume keys, and an MP3 from a USB stick in
Music. If there is no sound, a photo of `sound` and `sound pins` says why.
