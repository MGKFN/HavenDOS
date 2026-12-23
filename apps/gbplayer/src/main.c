/* GB Player for HavenDOS: plays Game Boy games.
 *
 * The Game Boy itself is Peanut-GB (peanut_gb.h) and its sound chip
 * minigb_apu, both under the MIT licence. This file is the rest: the
 * shelf of games, the screen, the keys, the sound, saving.
 *
 * Files. With the app: tobu.gb and friends, and for each a NAME.pic, its
 * picture on the shelf. In the app's DATA folder: games the person added
 * (NAME.gb), what the game itself saves (NAME.sav), the saved moment
 * (NAME.sta), pictures (NAME.pic) and set.txt. */
#include <haven.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "minigb_apu.h"
static struct minigb_apu_ctx g_apu;
#define ENABLE_SOUND 1
#define ENABLE_LCD 1
static uint8_t audio_read(uint16_t a)             { return minigb_apu_audio_read(&g_apu, a); }
static void    audio_write(uint16_t a, uint8_t v) { minigb_apu_audio_write(&g_apu, a, v); }
#include "peanut_gb.h"

#define GW 160
#define GH 144
#define PIC (GW * GH / 4)                  /* a picture: four shades, two bits each */
#define MAXGAME 64

/* ── the shelf ───────────────────────────────────────────────────── */

typedef struct { char base[9], title[40], by[48]; int own; uint8_t *pic; } game_t;
static game_t g_g[MAXGAME];
static int g_n;
static const struct { const char *base, *title, *by; } BUILTIN[] = {
    { "tobu",    "Tobu Tobu Girl",            "Tangram Games, 2017" },
    { "libbet",  "Libbet and the Magic Floor", "Damian Yerrick, 2018" },
    { "squishy", "Squishy the Turtle",        "cppchriscpp, 2015-2017" },
    { "sushi",   "Sushi Nights",              "Zalo and friends, 2021" },
};
#define NBUILTIN ((int)(sizeof BUILTIN / sizeof BUILTIN[0]))

static char *file_of(const char *base, const char *ext)
{
    static char f[16];
    snprintf(f, sizeof f, "%s.%s", base, ext);
    return f;
}
static uint8_t *load_pic(const char *base)
{
    uint8_t *p = malloc(PIC);
    if (p && hv_read(file_of(base, "pic"), p, PIC) != PIC) { free(p); p = 0; }
    return p;
}
static int by_title(const void *a, const void *b) { return strcasecmp(((const game_t *)a)->title, ((const game_t *)b)->title); }

/* The name a cartridge gives itself, as "Name Like This" */
static void rom_title(const uint8_t *hdr, char *o, int cap)
{
    int k = 0;
    for (int i = 0; i < 15 && k < cap - 1; i++) {
        char c = (char)hdr[0x134 + i];
        if (c < 32 || c > 126) break;
        o[k++] = c;
    }
    while (k && o[k - 1] == ' ') k--;
    o[k] = 0;
    for (int i = 1; i < k; i++) if (o[i - 1] != ' ' && o[i] >= 'A' && o[i] <= 'Z') o[i] += 32;
}
static void shelf(void)
{
    for (int i = 0; i < g_n; i++) free(g_g[i].pic);
    g_n = 0;
    for (int i = 0; i < NBUILTIN; i++) {
        game_t *g = &g_g[g_n++];
        memset(g, 0, sizeof *g);
        strcpy(g->base, BUILTIN[i].base); strcpy(g->title, BUILTIN[i].title); strcpy(g->by, BUILTIN[i].by);
        g->pic = load_pic(g->base);
    }
    char f[48];
    for (int i = 0; g_n < MAXGAME && hv_sys->file_list(i, f, sizeof f); i++) {
        int k = (int)strlen(f);
        if (k < 4 || k > 11 || strcasecmp(f + k - 3, ".gb")) continue;
        game_t *g = &g_g[g_n];
        memset(g, 0, sizeof *g);
        for (int j = 0; j < k - 3; j++) g->base[j] = f[j] >= 'A' && f[j] <= 'Z' ? (char)(f[j] + 32) : f[j];
        /* the title is kept beside it: reading megabytes for a name is slow */
        int n = hv_read(file_of(g->base, "nam"), g->title, sizeof g->title - 1);
        g->title[n > 0 ? n : 0] = 0;
        if (!g->title[0]) strcpy(g->title, g->base);
        strcpy(g->by, "Added by you");
        g->own = 1; g->pic = load_pic(g->base); g_n++;
    }
    qsort(g_g + NBUILTIN, (size_t)(g_n - NBUILTIN), sizeof g_g[0], by_title);
}

/* ── colours ─────────────────────────────────────────────────────── */

/* lightest to darkest, for the background and the two sets of sprites */
static const struct { const char *name; uint32_t c[3][4]; } PAL[] = {
    { "Pea green", { { 0x9bbc0f, 0x8bac0f, 0x306230, 0x0f380f }, { 0x9bbc0f, 0x8bac0f, 0x306230, 0x0f380f }, { 0x9bbc0f, 0x8bac0f, 0x306230, 0x0f380f } } },
    { "Grey",      { { 0xf4f4f0, 0xaeb0ac, 0x5c5e5e, 0x141618 }, { 0xf4f4f0, 0xaeb0ac, 0x5c5e5e, 0x141618 }, { 0xf4f4f0, 0xaeb0ac, 0x5c5e5e, 0x141618 } } },
    { "Colours",   { { 0xf6f3e6, 0x9ccbd6, 0x3f7a9c, 0x14283c }, { 0xffe9d6, 0xf59a6c, 0xb8402f, 0x3a1016 }, { 0xf2ffe0, 0x8fd16a, 0x2f7d4a, 0x0d2a24 } } },
    { "Night",     { { 0x1a1c2c, 0x3b4a76, 0x7f9bd1, 0xe8eefc }, { 0x1a1c2c, 0x7a4a7c, 0xd88aa8, 0xffe6ee }, { 0x1a1c2c, 0x7a5a30, 0xe0b45c, 0xfff2cc } } },
    { "Sepia",     { { 0xf7e7c6, 0xd6a96c, 0x8c5a35, 0x33201a }, { 0xf7e7c6, 0xd6a96c, 0x8c5a35, 0x33201a }, { 0xf7e7c6, 0xd6a96c, 0x8c5a35, 0x33201a } } },
};
#define NPAL ((int)(sizeof PAL / sizeof PAL[0]))
static int g_pal = 2, g_mute;
static void settings(int save)
{
    char b[24];
    if (save) { int n = snprintf(b, sizeof b, "%d %d\n", g_pal, g_mute); hv_write("set.txt", b, (uint32_t)n); return; }
    int n = hv_read("set.txt", b, sizeof b - 1);
    if (n <= 0) return;
    b[n] = 0;
    g_pal = atoi(b); if (g_pal < 0 || g_pal >= NPAL) g_pal = 0;
    char *s = strchr(b, ' '); g_mute = s && atoi(s + 1);
}

/* ── one game running ────────────────────────────────────────────── */

static struct gb_s g_gb;
static uint8_t *g_rom, *g_ram;
static uint32_t g_romn, g_ramn;
static size_t   g_battery;                 /* how much of g_ram the cartridge keeps */
static uint8_t  g_scr[GH][GW];             /* shade | 4 * which palette */
static int      g_dirty;                   /* the cartridge's memory changed */
static jmp_buf  g_stop;
static char     g_why[96];

static uint8_t rom_read(struct gb_s *gb, const uint_fast32_t a) { (void)gb; return a < g_romn ? g_rom[a] : 0xFF; }
static uint8_t ram_read(struct gb_s *gb, const uint_fast32_t a) { (void)gb; return a < g_ramn ? g_ram[a] : 0xFF; }
static void ram_write(struct gb_s *gb, const uint_fast32_t a, const uint8_t v)
{
    (void)gb;
    if (a < g_ramn && g_ram[a] != v) { g_ram[a] = v; g_dirty = 1; }
}
static void on_error(struct gb_s *gb, const enum gb_error_e e, const uint16_t at)
{
    (void)gb;
    snprintf(g_why, sizeof g_why, "The game did something a Game Boy can't (%s at %04x).",
             e == GB_INVALID_OPCODE ? "an unknown instruction" : e == GB_INVALID_READ ? "a wrong read" : "a wrong write", at);
    longjmp(g_stop, 1);
}
static void on_line(struct gb_s *gb, const uint8_t *px, const uint_fast8_t y)
{
    (void)gb;
    if (y >= GH) return;
    for (int x = 0; x < GW; x++) {
        int from = px[x] & LCD_PALETTE_ALL;
        g_scr[y][x] = (uint8_t)((px[x] & 3) | (from == LCD_PALETTE_BG ? 0 : from ? 8 : 4));
    }
}
static void clock_set(void)
{
    hv_date d = hv_now();
    struct tm t;
    memset(&t, 0, sizeof t);
    t.tm_sec = d.second; t.tm_min = d.minute; t.tm_hour = d.hour;
    /* the cartridge's clock counts days: any fixed start will do */
    static const int M[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    t.tm_yday = (M[(d.month + 11) % 12] + d.day - 1 + (d.month > 2 && d.year % 4 == 0)) % 366;
    gb_set_rtc(&g_gb, &t);
}

/* hdr is good for 0x150 bytes. 0, or why it cannot be played */
static const char *cannot(const uint8_t *hdr, int n)
{
    int sum = 0;
    if (n < 0x8000) return "This file is too small for a Game Boy game.";
    for (int i = 0x134; i <= 0x14C; i++) sum = sum - hdr[i] - 1;
    if ((sum & 255) != hdr[0x14D]) return "This is not a Game Boy game, or the file is damaged.";
    if (hdr[0x143] == 0xC0) return "This game needs a Game Boy Color. GB Player only plays the ones for the first Game Boy.";
    return 0;
}
static int game_load(const char *base)
{
    int n = 0;
    g_why[0] = 0;
    uint8_t *f = hv_load(file_of(base, "gb"), &n);
    if (!f) { strcpy(g_why, "The game's file could not be read."); return 0; }
    const char *no = cannot(f, n);
    if (no) { snprintf(g_why, sizeof g_why, "%s", no); free(f); return 0; }
    g_rom = f; g_romn = (uint32_t)n;
    static const uint32_t RAM[6] = { 0, 2048, 8192, 32768, 131072, 65536 };
    g_ramn = f[0x149] < 6 ? RAM[f[0x149]] : 0;
    if (f[0x147] == 5 || f[0x147] == 6) g_ramn = 512;              /* MBC2 has its own */
    g_ram = calloc(1, g_ramn ? g_ramn : 1);
    if (!g_ram) { free(f); g_rom = 0; strcpy(g_why, "Not enough memory for this game."); return 0; }
    enum gb_init_error_e e = gb_init(&g_gb, rom_read, ram_read, ram_write, on_error, 0);
    if (e != GB_INIT_NO_ERROR) {
        strcpy(g_why, e == GB_INIT_CARTRIDGE_UNSUPPORTED ? "GB Player does not know this kind of cartridge." : "This is not a Game Boy game, or the file is damaged.");
        free(g_rom); free(g_ram); g_rom = g_ram = 0;
        return 0;
    }
    g_battery = 0;
    gb_get_save_size_s(&g_gb, &g_battery);
    if (g_battery > g_ramn) g_battery = g_ramn;
    if (g_battery) hv_read(file_of(base, "sav"), g_ram, (uint32_t)g_battery);
    memset(&g_apu, 0, sizeof g_apu);
    minigb_apu_audio_init(&g_apu);
    gb_init_lcd(&g_gb, on_line);
    memset(g_scr, 0, sizeof g_scr);
    clock_set();
    g_dirty = 0;
    return 1;
}
static void keep(const char *base)            /* what a real cartridge would remember */
{
    if (g_battery && g_dirty && hv_write(file_of(base, "sav"), g_ram, (uint32_t)g_battery) < 0) hv_toast("The game's progress could not be saved");
    g_dirty = 0;
}
static void keep_pic(const char *base)
{
    static uint8_t p[PIC];
    memset(p, 0, sizeof p);
    for (int i = 0; i < GW * GH; i++) p[i / 4] |= (uint8_t)((g_scr[i / GW][i % GW] & 3) << (i % 4 * 2));
    hv_write(file_of(base, "pic"), p, sizeof p);
}

/* A saved moment: everything the machine is made of. The pointers in it
   are this run's own, so they are put back after loading. */
typedef struct { char magic[4]; uint32_t gb, apu, ram, sum; } moment_t;
static moment_t moment_now(void)
{
    moment_t h = { { 'G', 'B', 'M', '1' }, sizeof g_gb, sizeof g_apu, g_ramn, 0 };
    h.sum = (uint32_t)(g_rom[0x14E] << 8 | g_rom[0x14F]) | (uint32_t)g_rom[0x14D] << 16;
    return h;
}
static void moment_save(const char *base)
{
    moment_t h = moment_now();
    uint32_t n = sizeof h + h.gb + h.apu + h.ram;
    uint8_t *b = malloc(n), *p = b;
    if (b) {
        memcpy(p, &h, sizeof h); p += sizeof h;
        memcpy(p, &g_gb, h.gb); p += h.gb;
        memcpy(p, &g_apu, h.apu); p += h.apu;
        memcpy(p, g_ram, h.ram);
    }
    hv_toast(b && hv_write(file_of(base, "sta"), b, n) >= 0 ? "Saved this moment" : "This moment could not be saved");
    free(b);
}
static int moment_load(const char *base)
{
    int n = 0;
    uint8_t *b = hv_load(file_of(base, "sta"), &n), *p = b;
    moment_t h = moment_now();
    if (!b) { hv_toast("No moment saved yet"); return 0; }
    if (n != (int)(sizeof h + h.gb + h.apu + h.ram) || memcmp(b, &h, sizeof h)) {
        free(b); hv_toast("That moment was saved by another version of GB Player");
        return 0;
    }
    static struct gb_s was;
    was = g_gb;
    p += sizeof h;
    memcpy(&g_gb, p, h.gb); p += h.gb;
    g_gb.gb_rom_read = was.gb_rom_read; g_gb.gb_cart_ram_read = was.gb_cart_ram_read; g_gb.gb_cart_ram_write = was.gb_cart_ram_write;
    g_gb.gb_error = was.gb_error; g_gb.gb_serial_tx = was.gb_serial_tx; g_gb.gb_serial_rx = was.gb_serial_rx;
    g_gb.gb_bootrom_read = was.gb_bootrom_read;
    g_gb.display.lcd_draw_line = was.display.lcd_draw_line;
    g_gb.direct.priv = was.direct.priv;
    memcpy(&g_apu, p, h.apu); p += h.apu;
    memcpy(g_ram, p, h.ram);
    free(b);
    g_dirty = 1;
    return 1;
}

static void draw_screen(int w, int h)
{
    int cw, ch;
    uint32_t *cv = hv_canvas(&cw, &ch);
    if (!cv || w < GW || h < GH) return;
    int s = w / GW < h / GH ? w / GW : h / GH;
    int x0 = (w - GW * s) / 2, y0 = (h - GH * s) / 2;
    uint32_t c[12];
    for (int i = 0; i < 12; i++) c[i] = PAL[g_pal].c[i / 4][i % 4];
    uint32_t edge = 0x101114;
    hv_fill(0, 0, w, y0, edge); hv_fill(0, y0 + GH * s, w, h - y0 - GH * s, edge);
    hv_fill(0, y0, x0, GH * s, edge); hv_fill(x0 + GW * s, y0, w - x0 - GW * s, GH * s, edge);
    for (int y = 0; y < GH; y++) {
        uint32_t *row = cv + (y0 + y * s) * cw + x0, *d = row;
        for (int x = 0; x < GW; x++) {
            uint32_t v = c[g_scr[y][x]];
            for (int k = 0; k < s; k++) *d++ = v;
        }
        for (int k = 1; k < s; k++) memcpy(row + k * cw, row, (size_t)(GW * s) * 4);
    }
}

static uint8_t button_of(int sc)
{
    switch (sc) {
    case HV_SC_UP:    return JOYPAD_UP;
    case HV_SC_DOWN:  return JOYPAD_DOWN;
    case HV_SC_LEFT:  return JOYPAD_LEFT;
    case HV_SC_RIGHT: return JOYPAD_RIGHT;
    case HV_SC_X: case HV_SC_SPACE: return JOYPAD_A;
    case HV_SC_Z: case HV_SC_LCTRL: return JOYPAD_B;
    case HV_SC_ENTER: return JOYPAD_START;
    case HV_SC_BACK: case HV_SC_RSHIFT: return JOYPAD_SELECT;
    }
    return 0;
}

/* The game until it is left: 0 back to the shelf, 1 the window was closed */
static int play(game_t *g)
{
    hv_input in;
    if (!game_load(g->base)) { hv_message(g->title, g_why); return 0; }
    hv_log("playing %s (%s)", g->base, g->title);
    int sound = hv_audio_open(AUDIO_SAMPLE_RATE), paused = 0, sel = 0;
    volatile int closed = 1, frames = 0;                         /* looked at after a longjmp */
    uint32_t last = hv_ms(), saved = last;
    float due = 0;
    const char *volatile fail = 0;
    for (int c, d; hv_key_event(&c, &d);) ;                          /* the Enter that opened it */
    g_gb.direct.joypad = 0xFF;
    while (hv_poll(&in)) {
        int w, h, toggle = 0;
        if (!hv_canvas(&w, &h)) continue;
        for (int c, d; hv_key_event(&c, &d);) {
            uint8_t b = button_of(c);
            if (b && !paused) { if (d) g_gb.direct.joypad &= (uint8_t)~b; else g_gb.direct.joypad |= b; }
            else if (b && !d) g_gb.direct.joypad |= b;
            if (!d) continue;
            if (c == HV_SC_ESC || c == HV_SC_P) toggle = 1;
            if (!paused && c == HV_SC_F1 + 4) moment_save(g->base);                      /* F5 */
            if (!paused && c == HV_SC_F1 + 7) moment_load(g->base);                      /* F8 */
        }
        if (toggle) {
            paused = !paused; sel = 0;
            if (paused) { keep(g->base); g_gb.direct.joypad = 0xFF; }
        }
        hv_pointer(paused ? HV_PTR_ARROW : HV_PTR_HIDDEN);

        uint32_t now = hv_ms();
        due += (float)(now - last) * (float)(VERTICAL_SYNC / 1000.0);
        last = now;
        if (paused) due = 0;
        if (due > 4) due = 4;                                        /* it was away */
        if (due < 1 && !paused) hv_sleep(2);
        if (setjmp(g_stop)) { fail = g_why; break; }
        while (due >= 1) {
            /* the sound card's clock has the last word: a frame more when
               it is about to run dry, one less when too much waits */
            static int16_t s[2048];                                  /* 738 pairs at 44100 */
            int q = sound ? hv_audio_queued() : 0;
            due -= 1;
            if (sound && q > AUDIO_SAMPLE_RATE / 6) continue;
            for (int k = sound && q < AUDIO_SAMPLE_RATE / 20 ? 2 : 1; k > 0; k--) {
                gb_run_frame(&g_gb);
                minigb_apu_audio_callback(&g_apu, s);
                if (g_mute) memset(s, 0, sizeof s);
                if (sound) hv_audio_write(s, AUDIO_SAMPLES);
                frames++;
            }
        }
        if (g_dirty && now - saved > 5000) { keep(g->base); saved = now; }
        draw_screen(w, h);
        if (!paused) {
            if (frames < 60 * 8) {                                   /* the keys, for the first eight seconds */
                const char *k = "Arrows   X = A   Z = B   Enter = Start   Backspace = Select   Esc = menu";
                int tw = hv_text_w(k, 0, 0), th = hv_text_h(0);
                hv_round((w - tw) / 2 - 14, h - th - 22, tw + 28, th + 12, 8, 0x24262b);
                hv_text((w - tw) / 2, h - th - 16, k, 0, 0, 0xe8e8ea, 0x24262b);
            }
            continue;
        }
        /* the menu over it */
        hv_theme t = hv_get_theme();
        char pal[40]; snprintf(pal, sizeof pal, "Colours: %s", PAL[g_pal].name);
        const char *item[7] = { "Continue", "Save this moment   F5", "Go back to it   F8", pal, g_mute ? "Sound: off" : "Sound: on", "Start over", "Back to the shelf" };
        int bh = hv_text_h(0) + 16, pw = 300, ph = 7 * (bh + 6) + hv_text_h(20) + 42, x = (w - pw) / 2, y = (h - ph) / 2, use = -1;
        if (y < 4) y = 4;
        hv_round(x, y, pw, ph, 12, t.panel);
        hv_text_max(x + 20, y + 16, g->title, 20, 1, t.text, t.panel, pw - 40);
        y += hv_text_h(20) + 28;
        if (in.key == HV_KEY_UP) sel = (sel + 6) % 7;
        if (in.key == HV_KEY_DOWN || in.key == HV_KEY_TAB) sel = (sel + 1) % 7;
        for (int i = 0; i < 7; i++) if (hv_button(x + 20, y + i * (bh + 6), pw - 40, bh, item[i], i == sel)) use = i;
        if (in.key == HV_KEY_ENTER) use = sel;
        if (use >= 0) sel = use;
        if (use == 0) paused = 0;
        if (use == 1) moment_save(g->base);
        if (use == 2 && moment_load(g->base)) paused = 0;
        if (use == 3) { g_pal = (g_pal + 1) % NPAL; settings(1); }
        if (use == 4) { g_mute = !g_mute; settings(1); }
        if (use == 5) { gb_reset(&g_gb); minigb_apu_audio_init(&g_apu); paused = 0; }
        if (use == 6) { closed = 0; break; }
        if (!paused) { last = hv_ms(); for (int c, d; hv_key_event(&c, &d);) ; }
        hv_sleep(8);
    }
    if (fail) closed = 0;
    if (sound) hv_audio_close();
    hv_pointer(HV_PTR_ARROW);
    keep(g->base);
    if (frames > 120) keep_pic(g->base);
    free(g_rom); free(g_ram); g_rom = g_ram = 0;
    if (fail) { hv_poll(&in); hv_message(g->title, fail); }
    return closed;
}

/* ── adding a game ───────────────────────────────────────────────── */

/* The file the app was opened with, copied onto the shelf. Its place
   there, or -1 (why is in g_why) */
static int add_opened(void)
{
    char name[64], base[9] = "";
    if (!hv_opened(name, sizeof name)) { g_why[0] = 0; return -1; }
    /* HavenDOS before 0.9.20.2 does not know the size of a file opened
       from File Manager: then there is room for the biggest */
    int n = hv_opened_size(), room = n > 0 ? n : 8 * 1024 * 1024;
    if (room > 8 * 1024 * 1024) { strcpy(g_why, "This file is too big for a Game Boy game."); return -1; }
    uint8_t *f = malloc((size_t)room + 1);
    n = f ? hv_opened_read(f, (uint32_t)room + 1) : -1;
    if (n <= 0) { free(f); strcpy(g_why, "The file could not be read."); return -1; }
    const char *no = cannot(f, n);
    if (no) { snprintf(g_why, sizeof g_why, "%s", no); free(f); return -1; }
    int k = 0;
    for (int i = 0; name[i] && name[i] != '.' && k < 8; i++) {
        char c = name[i] >= 'A' && name[i] <= 'Z' ? (char)(name[i] + 32) : name[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) base[k++] = c;
    }
    base[k] = 0;
    if (!k) strcpy(base, "game");
    /* the same game again keeps its place and its progress; another one
       with that name gets a number */
    for (int t = 2; t < 100; t++) {
        int m = 0;
        uint8_t *old = hv_load(file_of(base, "gb"), &m);
        int same = old && m == n && !memcmp(old, f, (size_t)n);
        free(old);
        if (!old || same) break;
        k = (int)strlen(base);
        if (t > 2) k -= t > 10 ? 2 : 1;
        if (k > 6) k = 6;
        snprintf(base + k, sizeof base - (size_t)k, "%d", t);
    }
    if (hv_file_size(file_of(base, "gb")) != n) {
        char title[40];
        rom_title(f, title, sizeof title);
        if (!title[0]) { strncpy(title, name, sizeof title - 1); title[sizeof title - 1] = 0; }
        if (hv_write(file_of(base, "gb"), f, (uint32_t)n) < 0) { free(f); strcpy(g_why, "There is no room to keep this game."); return -1; }
        hv_write(file_of(base, "nam"), title, (uint32_t)strlen(title));
    }
    free(f);
    shelf();
    for (int i = 0; i < g_n; i++) if (!strcmp(g_g[i].base, base)) return i;
    return -1;
}
static void remove_game(game_t *g)
{
    static const char *const yes[2] = { "Remove", "Cancel" };
    char m[120];
    snprintf(m, sizeof m, "%s and the progress saved in it?", g->title);
    if (hv_dialog("Remove from the shelf", m, yes, 2) != 0) return;
    static const char *const E[5] = { "gb", "nam", "sav", "sta", "pic" };
    for (int i = 0; i < 5; i++) hv_delete(file_of(g->base, E[i]));
    shelf();
}

/* ── the shelf on the screen ─────────────────────────────────────── */

static void draw_card(const game_t *g, int x, int y, int w, int h, int on, int hot, const hv_theme *t, int top)
{
    int cw, ch;
    uint32_t *cv = hv_canvas(&cw, &ch), bg = hot ? t->raised : t->panel;
    if (on) hv_round(x - 3, y - 3, w + 6, h + 6, t->radius + 9, t->accent);
    hv_round(x, y, w, h, t->radius + 6, bg);
    int px = x + (w - GW) / 2, py = y + 14;
    for (int yy = 0; yy < GH; yy++) {
        int dy = py + yy;
        if (dy < top || dy >= ch) continue;
        for (int xx = 0; xx < GW; xx++) {
            int i = yy * GW + xx, dx = px + xx;
            if (dx < 0 || dx >= cw) continue;
            cv[dy * cw + dx] = PAL[g_pal].c[0][g->pic ? g->pic[i / 4] >> (i % 4 * 2) & 3 : 1];
        }
    }
    if (!g->pic) hv_text_center(px, py + GH / 2 - hv_text_h(28) / 2, GW, "GB", 28, 1, PAL[g_pal].c[0][3], PAL[g_pal].c[0][1]);
    int lh = hv_text_h(0);
    hv_text_max(x + 12, py + GH + 10, g->title, 0, 1, t->text, bg, w - 24);
    hv_text_max(x + 12, py + GH + 12 + lh, g->by, 0, 0, t->muted, bg, w - 24);
}

int main(void)
{
    hv_input in;
    int sel = 0, scroll = 0, again = 1;
    settings(0);
    shelf();
    g_why[0] = 0;
    int first = add_opened();
    if (first >= 0) { sel = first; if (play(&g_g[sel])) return 0; shelf(); }
    else if (g_why[0]) { hv_poll(&in); hv_message("GB Player", g_why); }
    while (again ? hv_poll(&in) : hv_frame(&in)) {
        again = 0;
        int w, h;
        if (!hv_canvas(&w, &h)) continue;
        hv_theme t = hv_get_theme();
        int lh = hv_text_h(0), pad = 20, top = pad + hv_text_h(28) + lh + 24, cw = 200, gap = 16, ch = GH + 2 * lh + 40;
        int cols = (w - 2 * pad + gap) / (cw + gap);
        if (cols < 1) cols = 1;
        cw = (w - 2 * pad - (cols - 1) * gap) / cols;
        if (cw > 260) cw = 260;
        int rows = (g_n + cols - 1) / cols, all = rows * (ch + gap) + pad, vis = h - top - lh - 20;
        int start = -1, was = sel;
        if (in.key == HV_KEY_RIGHT) sel++;
        if (in.key == HV_KEY_LEFT) sel--;
        if (in.key == HV_KEY_DOWN) sel += cols;
        if (in.key == HV_KEY_UP) sel -= cols;
        if (in.key == HV_KEY_HOME) sel = 0;
        if (in.key == HV_KEY_END) sel = g_n - 1;
        if (sel >= g_n) sel = g_n - 1;
        if (sel < 0) sel = 0;
        if (sel != was || in.key == HV_KEY_HOME) {
            int y = sel / cols * (ch + gap);
            if (y < scroll) scroll = y;
            if (y + ch + 8 > scroll + vis) scroll = y + ch + 8 - vis;
        }
        scroll -= in.wheel * 60;
        if (scroll > all - vis) scroll = all - vis;
        if (scroll < 0) scroll = 0;
        if (in.key == HV_KEY_ENTER) start = sel;
        hv_clear(t.bg);
        for (int i = 0; i < g_n; i++) {
            int x = pad + i % cols * (cw + gap), y = top + i / cols * (ch + gap) - scroll;
            if (y + ch < top || y >= h) continue;
            int hot = in.inside && in.my >= top && in.my < top + vis && in.mx >= x && in.mx < x + cw && in.my >= y && in.my < y + ch;
            draw_card(&g_g[i], x, y, cw, ch, i == sel, hot, &t, top);
            if (hot && in.pressed) { sel = i; start = i; again = 1; }
        }
        hv_fill(0, 0, w, top - 6, t.bg);                               /* over what scrolled under it */
        hv_text(pad, pad, "GB Player", 28, 1, t.text, t.bg);
        hv_text_max(pad, pad + hv_text_h(28) + 4, "Games for the first Game Boy. Open a .gb file in File Manager to add your own.", 0, 0, t.muted, t.bg, w - 2 * pad - 130);
        hv_fill(0, h - lh - 16, w, lh + 16, t.panel);
        hv_text_max(pad, h - lh - 8, g_g[sel].own ? "Arrows choose   Enter plays   Delete removes the game" : "Arrows choose   Enter plays   Esc closes   C changes the colours", 0, 0, t.muted, t.panel, w - 2 * pad);
        if (hv_button(w - pad - 120, pad + 2, 120, lh + 14, PAL[g_pal].name, 0) || in.key == 'c' || in.key == 'C') { g_pal = (g_pal + 1) % NPAL; settings(1); again = 1; }
        if (in.key == HV_KEY_DEL && g_g[sel].own) { remove_game(&g_g[sel]); again = 1; continue; }
        if (in.key == HV_KEY_ESC) break;
        if (start >= 0) { if (play(&g_g[start])) break; shelf(); again = 1; }
    }
    return 0;
}
