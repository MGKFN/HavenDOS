/* shell/soundcmd.c -- `sound` and `play <file>`, v0.9.17.

   sound                  the card, the codec, the output, the volume
   sound test             the test chime
   sound volume <0-100>   set the volume (no number: say it)
   sound mute | unmute
   sound outputs          what can play; `sound use <n>` picks one
   sound codec            every widget of the codec, for a photo
   sound pins             the output pins and the path to each
   sound tone <hz> [ms]   a tone through the card
   sound system on|off    the startup, notification and error sounds
   play <file>            an MP3 or WAV, in the background
   play stop | pause | next | prev */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/sound.h"
#include "../include/hda.h"
#include "../include/player.h"
#include "../include/pci.h"

extern void vga_puts(const char *s);
extern void vga_printf(const char *fmt, ...);
extern void cfg_save(void);

static const char *const s_type[16] = {
    "DAC", "ADC", "mixer", "selector", "pin", "power", "knob", "beep",
    "?8", "?9", "?A", "?B", "?C", "?D", "?E", "vendor" };

static void status(void)
{
    const pci_dev_t *p = (const pci_dev_t *)hda_pci();
    if (!p) vga_puts("  No HD Audio controller was found (`lspci` lists class 04 devices).\n");
    else vga_printf("  HD Audio %x:%x at %x:%x.%u, class %x/%x%s\n", p->vendor, p->device, p->bus, p->dev, p->fn,
                    p->class, p->subclass, hda_immediate() ? ", immediate commands" : "");
    const hda_codec_t *c = hda_codec();
    if (c) vga_printf("  Codec %d: %x, %d widgets, %d output pins\n", c->cad, c->vendor, c->nw, c->npins);
    int n = snd_output_count(), cur = snd_output_current();
    if (!n) vga_puts("  Nothing to play through: no sound card is working.\n");
    for (int i = 0; i < n; i++)
        vga_printf("  %s %d: %s\n", i == cur ? "*" : " ", i, snd_output_name(i));
    vga_printf("  Volume %d%%%s, system sounds %s\n", snd_volume(), snd_muted() ? " (muted)" : "",
               snd_system_sounds() ? "on" : "off");
    if (snd_ready())
        vga_printf("  Queued %u ms, %u fills, %u underruns, card at %u, %u codec timeouts\n",
                   snd_ahead_ms(), snd_fills(), snd_underruns(), hda_position(), hda_timeouts());
    if (snd_ready())
        vga_printf("  Decoded ahead %u ms; the timer fed the card %u times, %u decodes during disk work\n",
                   snd_fifo_ms(), snd_irq_feeds(), snd_busy_decodes());
    { extern int uaudio_present(void) __attribute__((weak));
      extern uint32_t uaudio_sent(void) __attribute__((weak));
      extern int uaudio_queued(void) __attribute__((weak));
      /* bus-label-ok: names the headset output, as Settings does */
      if (uaudio_present && uaudio_present())
          vga_printf("  USB headset: %u ms sent, %d ms queued\n", uaudio_sent(), uaudio_queued()); }
    if (player_state() != PLAYER_STOPPED)
        vga_printf("  %s: %s  %u:%02u / %u:%02u  (%s)\n", player_state() == PLAYER_PAUSED ? "Paused" : "Playing",
                   player_title(), player_pos_ms() / 60000, player_pos_ms() / 1000 % 60,
                   player_len_ms() / 60000, player_len_ms() / 1000 % 60, player_format());
}

static void codec_dump(int pins_only)
{
    const hda_codec_t *c = hda_codec();
    if (!c) { vga_puts("  No codec is working.\n"); return; }
    vga_printf("  Codec %d, vendor %x, function group at node %x\n", c->cad, c->vendor, c->afg);
    if (!pins_only) {
        for (int i = 0; i < c->nw; i++) {
            const hda_widget_t *w = &c->w[i];
            char cn[64]; int k = 0; cn[0] = 0;
            for (int j = 0; j < w->nconn && k < 56; j++) {
                const char *h = "0123456789ABCDEF";
                if (j) cn[k++] = ',';
                cn[k++] = h[w->conn[j] >> 4]; cn[k++] = h[w->conn[j] & 15];
            }
            cn[k] = 0;
            if (w->type == HDA_W_PIN)
                vga_printf("  %x %s%s cfg %x caps %x <- %s\n", w->nid, s_type[w->type & 15],
                           w->digital ? " dig" : "", w->config, w->pincaps, cn);
            else
                vga_printf("  %x %s%s%s%s <- %s\n", w->nid, s_type[w->type & 15], w->digital ? " dig" : "",
                           (w->caps & 4) ? " outamp" : "", (w->caps & 2) ? " inamp" : "", cn);
        }
    }
    for (int i = 0; i < c->npins; i++) {
        const hda_pin_t *p = &c->pins[i];
        vga_printf("  pin %x: %s%s%s, path", p->nid, hda_device_name(p->dev), p->jack ? ", jack" : ", built in",
                   p->sense ? ", senses plugs" : "");
        for (int j = 0; j < p->len; j++) vga_printf(" %x", p->path[j]);
        if (p->sense) {
            uint32_t r = hda_verb(p->nid, 0xF09, 0);
            vga_printf(r != HDA_NORESP && (r & 0x80000000u) ? "  (plugged in)" : "  (empty)");
        }
        vga_puts("\n");
    }
}

void sound_cmd(const char *a1, const char *a2)
{
    if (!a1[0] || !strcmp(a1, "status")) { status(); return; }
    if (!strcmp(a1, "test")) {
        if (!snd_ready()) { vga_puts("  No sound card is playing. `sound` says why.\n"); return; }
        snd_system(SND_SYS_TEST);
        vga_printf("  Playing the test chime through %s at %d%%%s.\n", snd_output_name(snd_output_current()),
                   snd_volume(), snd_muted() ? " (muted! `sound unmute`)" : "");
        return;
    }
    if (!strcmp(a1, "volume") || !strcmp(a1, "vol")) {
        if (a2[0]) { snd_set_volume(atoi(a2)); cfg_save(); }
        vga_printf("  Volume %d%%%s\n", snd_volume(), snd_muted() ? " (muted)" : "");
        return;
    }
    if (!strcmp(a1, "mute"))   { snd_set_muted(1); cfg_save(); vga_puts("  Muted.\n"); return; }
    if (!strcmp(a1, "unmute")) { snd_set_muted(0); cfg_save(); vga_printf("  Volume %d%%\n", snd_volume()); return; }
    if (!strcmp(a1, "outputs")) {
        for (int i = 0; i < snd_output_count(); i++)
            vga_printf("  %s %d: %s\n", i == snd_output_current() ? "*" : " ", i, snd_output_name(i));
        if (!snd_output_count()) vga_puts("  None.\n");
        return;
    }
    if (!strcmp(a1, "use")) {
        if (snd_output_select(atoi(a2)) < 0) vga_puts("  No such output (see `sound outputs`).\n");
        else vga_printf("  Playing through %s.\n", snd_output_name(snd_output_current()));
        return;
    }
    if (!strcmp(a1, "codec")) { codec_dump(0); return; }
    if (!strcmp(a1, "pins"))  { codec_dump(1); return; }
    if (!strcmp(a1, "tone")) {
        uint32_t hz = a2[0] ? (uint32_t)atoi(a2) : 440u, ms = 500;
        const char *sp = a2; while (*sp && *sp != ' ') sp++;
        if (*sp) ms = (uint32_t)atoi(sp + 1);
        if (!snd_tone(hz, ms)) vga_puts("  No sound card is playing.\n");
        return;
    }
    if (!strcmp(a1, "system")) {
        if (!strcmp(a2, "on")) snd_set_system_sounds(1);
        else if (!strcmp(a2, "off")) snd_set_system_sounds(0);
        vga_printf("  System sounds are %s.\n", snd_system_sounds() ? "on" : "off");
        return;
    }
    vga_puts("  sound [test|volume <n>|mute|unmute|outputs|use <n>|codec|pins|tone <hz> [ms]|system on|off]\n");
}

/* `play` with a resolved path, or one of the words */
void play_cmd(const char *path, const char *word)
{
    if (!strcmp(word, "stop"))  { player_stop(); vga_puts("  Stopped.\n"); return; }
    if (!strcmp(word, "pause") || !strcmp(word, "resume")) { player_toggle(); return; }
    if (!strcmp(word, "next"))  { player_next(); }
    else if (!strcmp(word, "prev")) { player_prev(); }
    else {
        if (!snd_ready()) { vga_puts("  No sound card is playing, so nothing can be heard. `sound` says why.\n"); return; }
        if (player_play_file(path) < 0) { vga_printf("  Cannot play %s: %s.\n", path, player_error()); return; }
    }
    if (player_state() != PLAYER_STOPPED)
        vga_printf("  Playing %s%s%s (%u:%02u, %s). `play stop` stops it.\n", player_title(),
                   player_artist()[0] ? " by " : "", player_artist(),
                   player_len_ms() / 60000, player_len_ms() / 1000 % 60, player_format());
}

/* v0.9.18.9: `radio` -- internet radio from the Shell.
     radio <genre>          search a genre and list what it finds
     radio find <name>      search by name
     radio country <NL>     the most listened-to stations of a country
     radio <n>              play station n of the last list
     radio url <address>    play an MP3 stream by its address
     radio                  what is playing
     radio stop             stop */
#include "../include/radio.h"
void radio_cmd(const char *a1, const char *a2)
{
    if (!a1[0]) {
        if (!player_is_radio()) { vga_puts("  No radio playing. `radio metal` finds metal stations; `help radio` says more.\n"); return; }
        vga_printf("  %s: %s%s%s\n  %s, %u KB received, %u ms of sound ready%s\n",
                   player_radio_station(), player_artist(), player_artist()[0] ? " - " : "",
                   player_title(), player_format(), radio_bytes() / 1024u, snd_fifo_ms(),
                   radio_connected() ? "" : " (disconnected)");
        return;
    }
    if (!strcmp(a1, "stop")) { player_stop(); vga_puts("  Stopped.\n"); return; }
    if (!strcmp(a1, "url")) {
        if (!a2[0]) { vga_puts("  radio url <address>: an http:// or https:// MP3 stream\n"); return; }
        vga_printf("  Connecting to %s ...\n", a2);
        if (radio_play_url("Radio", a2) < 0) { vga_printf("  Could not play it: %s.\n", radio_error()); return; }
        vga_puts("  Connected. It starts in a second or two; `radio stop` stops it.\n");
        return;
    }
    if (a1[0] >= '0' && a1[0] <= '9') {
        int i = 0;
        for (const char *p = a1; *p >= '0' && *p <= '9'; p++) i = i * 10 + (*p - '0');
        if (!radio_get(i - 1)) { vga_puts("  No such station in the last list: search first, e.g. `radio rock`.\n"); return; }
        vga_printf("  Connecting to %s ...\n", radio_get(i - 1)->name);
        if (radio_play(i - 1) < 0) { vga_printf("  Could not play it: %s.\n", radio_error()); return; }
        vga_puts("  Connected. It starts in a second or two; `radio stop` stops it.\n");
        return;
    }
    int kind = 0; const char *what = a1;
    if (!strcmp(a1, "favourites") || !strcmp(a1, "favorites") || !strcmp(a1, "fav")) kind = RADIO_FAVS;
    else if (!strcmp(a1, "find")) { kind = 1; what = a2; }
    else if (!strcmp(a1, "country")) { kind = 2; what = a2; }
    if (!what[0]) { vga_puts("  What to search for? e.g. `radio find bbc`, `radio country NL`\n"); return; }
    if (kind != RADIO_FAVS) vga_puts("  Asking radio-browser.info ...\n");
    int n = radio_search(kind, what);
    if (!n && kind == RADIO_FAVS) { vga_puts("  No favourites yet. Music > Radio has a button to keep a station.\n"); return; }
    if (n <= 0) { vga_printf("  %s.\n", radio_error()); return; }
    for (int i = 0; i < n && i < 30; i++)
        vga_printf("  %2d  %s   (%s)\n", i + 1, radio_get(i)->name, radio_get(i)->info);
    if (n > 30) vga_printf("  ... and %d more in Music > Radio\n", n - 30);
    vga_puts("  `radio <number>` plays one.\n");
}
