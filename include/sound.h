#pragma once
#include "types.h"

/* ════════════════════════════════════════════════════════════════════
   include/sound.h -- sound, v0.9.17.

   ONE OUTPUT, ONE MIXER, FED FROM kernel_poll()

   The card plays a ring of PCM in memory, 48 kHz, 16-bit stereo, over
   and over. kernel/sound.c keeps the part of the ring just ahead of the
   card's read position filled ("sound" kpoll client, every 10 ms) by
   mixing what is playing:

     - one STREAM: the music player (a pull callback, any rate, mono or
       stereo; resampled here);
     - up to SND_VOICES short EFFECTS: system sounds and `beep`,
       copied in whole, mixed over the stream.

   v0.9.18.9: the work is split in two (kernel/sound.c has the
   argument). The DECODE half runs from kernel_poll() and keeps a FIFO
   of SND_FIFO_MS of ready 48 kHz sound; the FEED half copies from it
   into the ring from the timer interrupt (snd_irq) for an output that
   allows it (irq_feed), SND_IRQ_AHEAD_MS ahead of the card. So the main
   path may be away for two seconds -- a USB read, an app opening, a
   Wi-Fi scan -- before anything is heard. If the card ever does reach
   unfed ring, the part it has already played is zeroed as it goes, so
   a stall is a gap, never the last half second again.

   Volume is applied in software, after mixing (0..100, a curve that
   sounds even), and mute is a flag beside it, so unmuting comes back at
   the same volume.

   The outputs: Intel HD Audio (drivers/hda.c) first, then a USB Audio
   Class 1 device (usb/uaudio.c) when one is plugged in and chosen.
   ════════════════════════════════════════════════════════════════════ */

#define SND_RATE        48000
#define SND_AHEAD_MS    250       /* how far ahead of the card we fill   */
#define SND_IRQ_AHEAD_MS 200      /* ...when the timer interrupt fills it */
#define SND_FIFO_MS     2000      /* decoded sound kept ready             */

/* the back-end a card driver gives the mixer */
typedef struct {
    const char *name;                         /* "Speakers", "USB headset" */
    uint8_t   *ring;                          /* the DMA ring the card plays */
    uint32_t   ring_bytes;                    /* a multiple of 4 (one frame) */
    uint32_t (*pos)(void);                    /* the card's read offset, bytes */
    void     (*service)(void);                /* jack sense etc., ~2x a second */
    void     (*stop)(void);
    int      (*start)(void);
    int        irq_feed;   /* v0.9.18.9: 1 = pos() is a register read, safe
                              to call from the timer interrupt (HD Audio);
                              0 = fed from snd_work() only (USB) */
} snd_out_t;

/* drivers register their output; the mixer plays through the chosen one */
int  snd_register(const snd_out_t *o);        /* the index, or -1        */
void snd_unregister(const snd_out_t *o);
int  snd_output_count(void);
const char *snd_output_name(int i);
int  snd_output_current(void);                /* -1 when there is none   */
int  snd_output_select(int i);

int  snd_init(void);                          /* probe cards, register kpoll */
int  snd_ready(void);                         /* an output is playing        */
void snd_work(void);                          /* the kpoll client            */
void snd_irq(void);                           /* v0.9.18.9: the timer's feed */

/* volume 0..100, mute; saved with the settings */
int  snd_volume(void);
void snd_set_volume(int v);
int  snd_muted(void);
void snd_set_muted(int m);
void snd_volume_step(int delta);              /* the laptop keys: +-, and a toast */

/* the stream (one at a time). pull() writes up to `frames` frames of
   `channels` 16-bit samples at `rate` and returns how many it wrote;
   0 means the stream has ended. */
typedef int (*snd_pull_fn)(int16_t *out, int frames, void *ctx);
void snd_stream_start(snd_pull_fn pull, void *ctx, int rate, int channels);
void snd_stream_stop(void);
int  snd_stream_active(void);
void snd_stream_pause(int p);
int  snd_stream_paused(void);
uint32_t snd_stream_frames_out(void);         /* source frames consumed so far */
/* called from snd_work() (not from pull) once a stream's pull returned 0 */
void snd_stream_on_end(void (*fn)(void));

/* effects: the PCM is COPIED (mono or stereo, any rate). 1 = queued. */
int  snd_effect(const int16_t *pcm, uint32_t frames, int rate, int channels);

/* the system sounds (off with Settings > Sound > System sounds) */
#define SND_SYS_STARTUP  0
#define SND_SYS_NOTIFY   1
#define SND_SYS_ERROR    2
#define SND_SYS_LOGIN    3
#define SND_SYS_VOLUME   4
#define SND_SYS_LEVELUP  5
#define SND_SYS_GAMEOVER 6
#define SND_SYS_TEST     7
#define SND_SYS_ALARM    8         /* v0.9.21: one round of it, 1.6 s */
#define SND_SYS_COUNT    9
int  snd_system(int which);                   /* 1 if played on the card */
int  snd_system_sounds(void);
void snd_set_system_sounds(int on);
/* a tone through the card (sine with a soft attack and release) */
int  snd_tone(uint32_t hz, uint32_t ms);

/* counters for `sound status` */
uint32_t snd_underruns(void);
uint32_t snd_fills(void);
uint32_t snd_ahead_ms(void);                  /* how much is queued now */
uint32_t snd_fifo_ms(void);                   /* v0.9.18.9: decoded, waiting */
uint32_t snd_irq_feeds(void);                 /* times the timer fed the card */
void     snd_busy_decode(void);               /* v0.9.18.10: fs/blkdev.c, after a sector */
uint32_t snd_busy_decodes(void);              /* ... and how often it decoded */
