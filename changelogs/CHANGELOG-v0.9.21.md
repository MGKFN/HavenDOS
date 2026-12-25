# HavenDOS v0.9.21 "Dionysus" — Slides, films, the camera, weather and alarms

Released 24 December 2026. **Beta.** Tested in QEMU, **not tested on a real machine**.

This is a Beta: only systems set to Beta in Settings > Updates get it. The
Stable version is still 0.9.20.4. 0.9.21 becomes Stable after it has been
tested on a real PC.

## New in the App Library

- **Slides** makes presentations and shows them full screen: ten designs,
  layouts, lists, pictures, tables, shapes, drawing by hand and notes for the
  speaker. It opens and saves PowerPoint files (.pptx) and makes PDFs. With
  Writer and Sheets, Haven Office is complete.
  Not there yet: animations, moving from slide to slide with an effect, and
  charts (one from PowerPoint shows as a grey box and stays in the file).
- **Video Player** plays MP4, M4V and MOV (H.264 with AAC sound), MPEG-1 and
  moving GIFs, in a window or on the full screen, also straight from a USB
  stick. Not H.265, AV1, MKV, WebM or AVI, and no bought films with copy
  protection. The processor does all the work: 720p needs a reasonably fast PC.
- **Weather**: now, hour by hour and the next seven days for the places you
  choose. The weather comes from Open-Meteo.com, which is sent the places you
  look up.

These three need this version. Install them in the App Library, or with
`app install slides`, `app install video` and `app install weather`.

## Camera

- **The new Camera app** (Start > Media) shows the webcam, takes photos and
  saves them in Pictures. A 3-second timer, the camera's own picture sizes,
  and Space takes a photo.
- The picture is a mirror, as on a phone; the photo is the way others see
  you, unless you tick Mirror photos.
- It works with webcams, built in or USB, that send MJPEG or YUY2 pictures
  over USB 3 ports' controllers (xHCI): nearly all of them.
- **The camera is on only while you see the Camera app.** Closing or
  minimising it, or locking the screen, turns the camera and its light off.
  Nothing is sent anywhere.
- Not there yet: recording video.

## Clock: alarms

- **Alarms ring**, once or on the days you choose, with a panel to stop or
  snooze over whatever is open, also when Clock is closed.
- The timer keeps running when you close Clock.
- The PC has to be on. An alarm wakes HavenDOS's own sleep, but can't turn a
  PC on. A muted PC shows the panel without a sound.

## Files, pictures and the Terminal

- **Zip files in File Manager**: open one to look inside, extract it, or
  right-click files and folders to pack them. `zip` and `unzip` do the same in
  the Terminal.
- **Images opens JPEG and GIF** as well as PNG and BMP, and so do wallpapers
  and Discord. **Edit** turns, mirrors, crops and resizes a picture and saves
  the result as a copy; the original stays as it was.
- **Tabs in the Terminal**: the + in the title bar or Ctrl+Shift+T. Every tab
  is in its own folder.

## Fixes

- Messages such as "Not enough memory" or "Saved as ..." never showed in apps
  that are drawn in pixels. Now they do.
- A click in a menu that came together with the pointer's movement chose the
  first line instead of the one under the pointer.
- In a virtual machine, letters typed right after a click could go missing or
  come out small.
- `cp` of a folder made an empty file and said "Copied". It now says that it's
  a folder.
- A USB 3 device that refused one question didn't answer any more until it was
  plugged in again.

### Fixed after the first Beta (25 December 2026)

- Images said "This file is too big (over 48 MB)" about any picture opened
  from a folder other than Pictures, Home or the top of a USB stick.
- Camera stayed on "Opening..." in the Classic look and couldn't be closed,
  and went dark when it had the whole screen (F11).
- Weather 1.0.1 (App Library): on an installed system it found no places
  any more after its first use.

## For developers

- `hv_path_read_at()` reads a piece from the middle of a big file, and
  `hv_is_fullscreen()` says whether the app has the full screen.
