/* ════════════════════════════════════════════════════════════════════
   shell/music.c -- the Music app, v0.9.17.

   A library of every MP3 and WAV on the USB stick, a CD and the system
   disk (folders included, four deep), and a player under it: the title
   and artist from the file's tag, a progress bar to click to seek,
   previous / play-pause / next, shuffle, repeat and the volume.

   The playing is not done here. shell/player.c decodes from
   kernel_poll(), so closing this window does not stop the music; the
   next time it opens it shows what is playing. Double click or Enter on
   a song plays the library from that song on.

   Keys: Space play/pause, Enter play, N next, P previous, Left/Right
   10 s back/forward, + and - volume, S shuffle, R repeat, F5 rescan,
   Tab Library/Radio, Ctrl+F find a song, Esc closes (the music goes on).

   v0.9.18.9: the Radio tab -- genres, a search by name, the stations
   radio-browser.info knows (shell/radio.c); double click plays one.

   v0.9.21.3: the library is in order of name, with a Find box that looks
   at the folder too; favourite stations, which the Radio tab opens with.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/string.h"
#include "../include/toast.h"
#include "../include/sound.h"
#include "../include/player.h"
#include "../include/radio.h"
#include "../include/vga.h"
#include "../include/keys.h"
#include "../include/theme.h"
#include "../include/ring3app.h"

extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern int   usbv_present(void);
extern int   cdv_present(void) __attribute__((weak));
extern uint32_t get_ticks(void);
extern void  kpoll_sleep_ms(uint32_t ms);
extern void  cfg_save(void);
extern int   chrome_take_close(void);

#define LIB_MAX PLAYER_QMAX
#include "../include/fmpath.h"
static char  g_lib[LIB_MAX][FM_PATH];
static char  g_row[LIB_MAX][96];
static int   g_vis[LIB_MAX], g_vn;         /* the songs the Find box leaves, by their place in g_lib */
static char  g_lq[48];
static int   g_lfocus;
static int   g_n, g_scanned;
static char  g_open[FM_PATH];              /* a file to play when the window opens */

void music_set_open(const char *path)
{
    strncpy(g_open, path ? path : "", sizeof g_open - 1);
    g_open[sizeof g_open - 1] = 0;
}
#ifdef RING3_APP
extern int music_take_open(char *path);
#else
int music_take_open(char *path) { int r = g_open[0] != 0; strcpy(path, g_open); g_open[0] = 0; return r; }      /* for ring 3 */
#endif

/* ── the library ─────────────────────────────────────────────────── */
#define DIRS_MAX 24
static char  g_dirs[DIRS_MAX][FM_PATH];
static int   g_nd;
static const char *g_scan_at;

static void scan_cb(const char *name, int isdir, uint32_t size)
{
    (void)size;
    if (!name[0] || name[0] == '.') return;
    char p[FM_PATH];
    if (g_scan_at[0]) { strncpy(p, g_scan_at, FM_PATH - 2); p[FM_PATH - 2] = 0; strcat(p, "/"); }
    else p[0] = 0;
    strncat(p, name, FM_PATH - 1 - strlen(p));
    if (isdir) {
        /* not the system's own folders */
        if (!strcmp(name, "TRASH") || !strcmp(name, "BOOT") || !strcmp(name, "EFI")
            || !strcmp(name, "FIRMWARE") || !strcmp(name, "SYSTEM")) return;
        /* bus-label-ok: the folder /USB, a path, walked on its own */
        if (!g_scan_at[0] && !strcmp(name, "USB")) return;
        if (!g_scan_at[0] && !strcmp(name, "CD")) return;
        if (g_nd < DIRS_MAX) strcpy(g_dirs[g_nd++], p);
        return;
    }
    if (g_n < LIB_MAX && player_can_play(name)) strcpy(g_lib[g_n++], p);
}

static void walk(const char *dir, int depth)
{
    int first = g_nd;
    g_scan_at = dir;
    vfs_list_dir(dir, scan_cb);
    int last = g_nd;
    if (depth >= 4) { g_nd = first; return; }
    /* the folders found here, copied out: the walk below reuses g_dirs */
    static char sub[4][DIRS_MAX][FM_PATH];
    int ns = 0;
    for (int i = first; i < last && ns < DIRS_MAX; i++) strcpy(sub[depth][ns++], g_dirs[i]);
    g_nd = first;
    for (int i = 0; i < ns && g_n < LIB_MAX; i++) walk(sub[depth][i], depth + 1);
}

static int g_mark = -1;                /* the row marked as playing */

/* ── v0.9.18.9: the Radio tab ────────────────────────────────────── */
KEEP static int g_tab;                     /* 0 the library, 1 the radio */
static char g_rrow[RADIO_MAX][140];
static const char *g_ritems[RADIO_MAX];
static int  g_rn, g_rsel, g_rtop, g_rfocus;
static char g_rquery[48];
static char g_rstatus[120] = "Pick a genre, or search for a station by name.";
static int  g_rfavs;                       /* the list shows the favourites */
static const char *const g_genres[] = { "Metal", "Rock", "Pop", "Hip hop", "Dance", "Lo-fi", "Jazz", "Classical", "Dutch" };
#define NGENRES ((int)(sizeof g_genres / sizeof g_genres[0]))

static void radio_rows(void)
{
    g_rn = radio_count();
    for (int i = 0; i < g_rn; i++) {
        const radio_station_t *st = radio_get(i);
        strcpy(g_rrow[i], player_is_radio() && !strcmp(player_radio_station(), st->name) ? "> " : "");
        strncat(g_rrow[i], st->name, 70);
        strcat(g_rrow[i], "    ");
        strncat(g_rrow[i], st->info, 139 - 16 - strlen(g_rrow[i]));
        if (st->fav && !g_rfavs) strcat(g_rrow[i], "    (favourite)");
        g_ritems[i] = g_rrow[i];
    }
}

/* kind 0 genre, 1 name, 2 country; the window says so first, as it blocks */
static void radio_find(int kind, const char *what)
{
    int n = radio_search(kind, what);
    g_rsel = 0; g_rtop = 0;
    g_rfavs = 0;
    radio_rows();
    if (n < 0) { strcpy(g_rstatus, "Could not get the station list: "); strncat(g_rstatus, radio_error(), 80); }
    else if (n == 0) { strcpy(g_rstatus, "No MP3 stations found for \""); strncat(g_rstatus, what, 40); strcat(g_rstatus, "\"."); }
    else {
        utoa((uint32_t)n, g_rstatus, 10);
        strcat(g_rstatus, n == 1 ? " station" : " stations");
        strcat(g_rstatus, ", most listened-to first. Double click one to play it.");
    }
}

/* the favourites, which need no network */
static void radio_favs(void)
{
    int n = radio_search(RADIO_FAVS, "");
    g_rsel = 0; g_rtop = 0;
    g_rfavs = 1;
    radio_rows();
    strcpy(g_rstatus, n > 0 ? "Your favourites. Double click one to play it."
                            : "No favourites yet. Pick a station and press Add to favourites.");
}
static void radio_keep(int i)
{
    int r = radio_fav(i);
    if (r < 0) { char m[140]; strcpy(m, "Not kept: "); strncat(m, radio_error(), 100); toast_error(m); }
    else {
        strcpy(g_rstatus, r ? "Added to your favourites: " : "Taken out of your favourites: ");
        strncat(g_rstatus, radio_get(i)->name, 80);
    }
    radio_rows();
}

static void radio_start(int i)
{
    if (!snd_ready()) { toast_error("No sound card is working: `sound` in the Shell says why"); return; }
    if (radio_play(i) < 0) {
        char m[140]; strcpy(m, "Cannot play this station: "); strncat(m, radio_error(), 100);
        toast_error(m);
        strncpy(g_rstatus, m, sizeof g_rstatus - 1);
    } else {
        strcpy(g_rstatus, "Playing ");
        strncat(g_rstatus, radio_get(i)->name, 80);
    }
    radio_rows();
}

static void row_text(int i)
{
    const char *p = g_lib[i], *b = p;
    for (const char *q = p; *q; q++) if (*q == '/') b = q + 1;
    char where[32];
    /* bus-label-ok: where a song is, by its path under /USB, as Files says it */
    if (!strncmp(p, "USB", 3) && (p[3] == '/' || !p[3])) strcpy(where, "USB stick");
    else if (!strncmp(p, "CD", 2) && (p[2] == '/' || !p[2])) strcpy(where, "CD");
    else strcpy(where, "this PC");
    char name[64]; int k = 0;
    while (b[k] && k < 63) { name[k] = b[k]; k++; }
    name[k] = 0;
    for (int j = k - 1; j > 0; j--) if (name[j] == '.') { name[j] = 0; break; }
    strcpy(g_row[i], i == g_mark ? "> " : "");
    strcat(g_row[i], name);
    strcat(g_row[i], "    (");
    strncat(g_row[i], where, 95 - strlen(g_row[i]) - 2);
    strcat(g_row[i], ")");
}

static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static const char *base(const char *p)
{
    const char *b = p;
    for (; *p; p++) if (*p == '/') b = p + 1;
    return b;
}
/* the order of the list: the file's name, a number in it as a number
   ("2 - Two" before "10 - Ten"); the same name twice, by the folder */
static int by_name(const char *x, const char *y)
{
    const char *a = base(x), *b = base(y);
    for (;;) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            uint32_t m = 0, n = 0;
            while (*a >= '0' && *a <= '9') m = m * 10 + (uint32_t)(*a++ - '0');
            while (*b >= '0' && *b <= '9') n = n * 10 + (uint32_t)(*b++ - '0');
            if (m != n) return m < n ? -1 : 1;
            continue;
        }
        char c = low(*a), d = low(*b);
        if (c != d) return (unsigned char)c < (unsigned char)d ? -1 : 1;
        if (!c) return strcmp(x, y);
        a++; b++;
    }
}
static void sort_lib(void)
{
    static char t[FM_PATH];
    for (int gap = g_n / 2; gap > 0; gap /= 2)
        for (int i = gap; i < g_n; i++) {
            int k = i;
            strcpy(t, g_lib[i]);
            for (; k >= gap && by_name(t, g_lib[k - gap]) < 0; k -= gap) strcpy(g_lib[k], g_lib[k - gap]);
            strcpy(g_lib[k], t);
        }
}

/* every word of q somewhere in the path: the song, or the folder it is in */
static int matches(const char *path, const char *q)
{
    while (*q) {
        while (*q == ' ') q++;
        int n = 0, hit = 0;
        while (q[n] && q[n] != ' ') n++;
        for (const char *p = path; n && *p && !hit; p++) {
            int k = 0;
            while (k < n && low(p[k]) == low(q[k])) k++;
            hit = k == n;
        }
        if (n && !hit) return 0;
        q += n;
    }
    return 1;
}
static void find_songs(void)
{
    g_vn = 0;
    for (int i = 0; i < g_n; i++) if (matches(g_lib[i], g_lq)) g_vis[g_vn++] = i;
}
static const char *shown_row(void *ctx, int k) { (void)ctx; return g_row[g_vis[k]]; }
/* where song i is in the list; the Find box makes way when it hides it */
static int shown_at(int i)
{
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < g_vn; k++) if (g_vis[k] == i) return k;
        g_lq[0] = 0; g_lfocus = 0;
        find_songs();
    }
    return 0;
}

/* the playing song gets a mark in the list */
static void mark_playing(void)
{
    int k = -1;
    if (player_state() != PLAYER_STOPPED && player_index() >= 0) {
        const char *pp = player_queue_path(player_index());
        for (int i = 0; i < g_n; i++) if (!strcmp(g_lib[i], pp)) { k = i; break; }
    }
    if (k == g_mark) return;
    int old = g_mark; g_mark = k;
    if (old >= 0 && old < g_n) row_text(old);
    if (k >= 0) row_text(k);
}

static void scan(void)
{
    g_n = 0; g_nd = 0;
    /* bus-label-ok: the folder /USB, a path */
    if (usbv_present()) walk("USB", 1);
    if (cdv_present && cdv_present()) walk("CD", 1);
    walk("", 0);
    sort_lib();
    find_songs();
    g_mark = -1;
    for (int i = 0; i < g_n; i++) row_text(i);
    g_scanned = 1;
}

static int lib_find(const char *path)
{
    for (int i = 0; i < g_n; i++) if (!strcmp(g_lib[i], path)) return i;
    return -1;
}

/* play the library from song i: the queue becomes the library */
static void play_from(int i)
{
    if (!snd_ready()) {
        toast_error("No sound card is working: `sound` in the Shell says why");
        return;
    }
    player_queue_clear();
    for (int k = 0; k < g_n; k++) player_queue_add(g_lib[k]);
    if (player_play_index(i) < 0) {
        char m[140]; strcpy(m, "Cannot play this file: "); strncat(m, player_error(), 100);
        toast_error(m);
    }
}

/* ── drawing ─────────────────────────────────────────────────────── */
static void tri(int x, int y, int h, uint32_t c, int left)
{
    for (int i = 0; i < h; i++) {
        int w = (i < h / 2 ? i : h - 1 - i) + 1;
        if (left) px_fill(x + h / 2 - w, y + i, w, 1, c);
        else px_fill(x, y + i, w, 1, c);
    }
}

/* a round control button with a drawn symbol; 1 when clicked */
static int ctl(prect_t r, int sym, int primary, const pxui_in_t *in)
{
    const pxui_theme_t *t = pxui_theme();
    int hot = pxui_hit(r, in);
    uint32_t bg = primary ? t->accent : (hot ? t->raised : t->panel);
    uint32_t fg = primary ? t->on_accent : t->text;
    if (hot && primary) bg = t->sel;
    px_round(r.x, r.y, r.w, r.h, r.h / 2, bg, t->panel);
    int s = r.h * 2 / 5, cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    switch (sym) {
    case 0: tri(cx - s / 3, cy - s / 2, s, fg, 0); break;                  /* play */
    case 1: px_fill(cx - s / 2, cy - s / 2, s / 3, s, fg);                   /* pause */
            px_fill(cx + s / 6, cy - s / 2, s / 3, s, fg); break;
    case 2: tri(cx - s / 2 + 2, cy - s / 2, s, fg, 0);                       /* next */
            px_fill(cx + s / 2 - 1, cy - s / 2, 3, s, fg); break;
    case 3: tri(cx - s / 2 + 3, cy - s / 2, s, fg, 1);                       /* prev */
            px_fill(cx - s / 2 - 1, cy - s / 2, 3, s, fg); break;
    case 4: px_fill(cx - s / 2, cy - s / 2, s, s, fg); break;               /* stop */
    }
    return in && in->released && hot;
}

static void tstr(uint32_t ms, char *o)
{
    uint32_t s = ms / 1000;
    char a[12]; utoa(s / 60, o, 10); strcat(o, ":");
    utoa(s % 60, a, 10); if (s % 60 < 10) strcat(o, "0"); strcat(o, a);
}

/* wait for input, a change in the player, or `ms` */
static int wait_tick(pxui_in_t *in, uint32_t ms, uint32_t ch0)
{
    static int lmx = -1, lmy = -1;
    uint32_t t0 = get_ticks();
    for (;;) {
        pxui_poll(in);
        if (in->key >= 0 || in->pressed || in->released || in->wheel || in->right) break;
        if ((in->down || in->in) && (in->mx != lmx || in->my != lmy)) break;
        if (player_changes() != ch0) break;
        if ((get_ticks() - t0) * 10u >= ms) break;
        kpoll_sleep_ms(8);
    }
    lmx = in->mx; lmy = in->my;
    return in->key;
}

#ifndef RING3_APP
/* v0.9.19.5: the Classic look and Shell only -- the library as a list of
   text rows, the same player under it */
static void music_text(void)
{
    extern void vga_begin_frame(void); extern void vga_end_frame(void);
    extern void vga_clear_to_eol(void) __attribute__((weak));
    extern int  keyboard_getchar(void);
    extern int  chrome_take_close(void);
    int sel = 0, top = 0;
    uint32_t drawn = 0, ch = 0; int again = 1;
    if (!g_scanned) {                       /* v0.9.19.7: it reads the disks first; say so */
        ui_kit_begin("Music", "");
        vga_puts_at("Looking for music...", 3, 3, VGA_LIGHT_GREY, VGA_BLACK);
        vga_flush();
        scan();
    }
    if (g_open[0]) {
        int k = lib_find(g_open);
        if (k < 0) { scan(); k = lib_find(g_open); }
        if (k >= 0) { sel = k; play_from(k); }
        g_open[0] = 0;
    }
    for (;;) {
        if (again || ch != player_changes() || get_ticks() - drawn >= 50u) {
            mark_playing();
            int st = player_state(), W = vga_cols(), H = vga_rows(), rows = H - 9;
            char l[160], a[16], b[16];
            if (sel >= g_n) sel = g_n ? g_n - 1 : 0;
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
            vga_begin_frame();
            ui_kit_begin("Music", "Enter play  Space pause  N next  P previous  +/- volume  R rescan  ESC close");
            if (!g_n) vga_puts_at("No music found. Put MP3 or WAV files on a USB stick or CD, then press R.", 3, 3, VGA_LIGHT_GREY, VGA_BLACK);
            for (int r = 0; r < rows && top + r < g_n; r++) {
                strncpy(l, g_row[top + r], 150); l[150] = 0;
                if ((int)strlen(l) > W - 8) l[W - 8] = 0;
                ui_kit_row(2, 2 + r, W - 4, top + r == sel, l);
            }
            strcpy(l, st == PLAYER_STOPPED ? "Nothing playing" : player_title());
            l[W - 8 < 150 ? W - 8 : 150] = 0;
            vga_puts_at(l, 3, H - 5, VGA_WHITE, VGA_BLACK);
            tstr(player_pos_ms(), a); tstr(player_len_ms(), b);
            strcpy(l, st == PLAYER_PLAYING ? "Playing  " : st == PLAYER_STOPPED ? "Stopped  " : "Paused   ");
            strcat(l, a); strcat(l, " / "); strcat(l, player_is_radio() ? "LIVE" : b); strcat(l, "    Volume ");
            utoa((uint32_t)snd_volume(), a, 10); strcat(l, a); strcat(l, "%");
            vga_puts_at(l, 3, H - 4, VGA_LIGHT_GREY, VGA_BLACK);
            uint32_t len = player_len_ms(); int bw = W - 6;
            int f = len ? (int)((uint64_t)bw * player_pos_ms() / len) : 0;
            for (int x = 0; x < bw; x++) vga_putchar_at(' ', 3 + x, H - 3, VGA_WHITE, x < f ? VGA_CYAN : VGA_DARK_GREY);
            vga_end_frame(); vga_flush();
            drawn = get_ticks(); ch = player_changes(); again = 0;
        }
        int k = keyboard_getchar();
        if (k < 0) { kpoll_sleep_ms(15); continue; }
        again = 1;
        if (k == 27) { chrome_take_close(); break; }
        if (k == 'q' || k == 'Q') break;
        if (k == KEY_UP && sel) sel--;
        if (k == KEY_DOWN && sel < g_n - 1) sel++;
        if ((k == '\n' || k == '\r') && g_n) play_from(sel);
        if (k == ' ') player_toggle();
        if (k == 'n' || k == 'N') player_next();
        if (k == 'p' || k == 'P') player_prev();
        if (k == '+' || k == '=') snd_set_volume(snd_volume() + 5);
        if (k == '-') snd_set_volume(snd_volume() - 5);
        if (k == 'r' || k == 'R') scan();
    }
}

#endif
/* the song Files or Search asked for */
static void asked(int *sel)
{
#ifdef RING3_APP
    if (!g_open[0]) music_take_open(g_open);
#endif
    if (g_open[0]) {
        int k = lib_find(g_open);
        if (k < 0) { scan(); k = lib_find(g_open); }
        if (k >= 0) { *sel = shown_at(k); play_from(k); }
        else if (player_play_file(g_open) < 0) {
            char m[140]; strcpy(m, "Cannot play this file: "); strncat(m, player_error(), 100); toast_error(m);
        }
        g_open[0] = 0;
    }
}
void app_music(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in);
    if (!pxui_begin()) {
#ifndef RING3_APP
        music_text();
#endif
        return;
    }
    pxui_end();
    if (!g_scanned) scan();
    int sel = 0, top = 0, dragging_vol = 0;
    if (player_index() >= 0) { int k = lib_find(player_queue_path(player_index())); if (k >= 0) sel = shown_at(k); }
    uint32_t ch = player_changes();
#ifdef RING3_APP
    if (g_tab == 1 && radio_count()) radio_rows();
#endif
    if (g_tab == 1 && !g_rn) radio_favs();
    for (;;) {
        asked(&sel);                     /* also a song opened in Files while this window was open */
        mark_playing();
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), pad = 14;
        px_fill(0, 0, W, H, t->bg);

        /* header */
        pxui_text_px(pad, pad, "Music", lh + 8, 1, t->text, t->bg, W / 2);
        if (g_tab == 0) {
            char s[80]; utoa((uint32_t)g_n, s, 10);
            strcat(s, g_n == 1 ? " song" : " songs");
            if (!snd_ready()) strcat(s, "   -   no sound card is working");
            if (g_lq[0]) { char f[24]; utoa((uint32_t)g_vn, f, 10); strcat(f, " of "); strcat(f, s); strcpy(s, f); }
            pxui_text(pad, pad + lh + 32, s, t->muted, t->bg, W - 2 * pad - 270);
        }
        prect_t b_scan = { W - pad - 120, pad + 4, 120, lh + 14 };
        int act_scan = g_tab == 0 ? pxui_button(b_scan, "Rescan", 0, 1, &in) : 0;
        /* v0.9.18.9: Library | Radio */
        int tabw = pxui_text_w("Library") + 30;
        int tabx = pad + pxui_text_w("Music") * 2 + 40;
        prect_t b_lib = { tabx, pad + 4, tabw, lh + 14 }, b_rad = { tabx + tabw + 6, pad + 4, tabw, lh + 14 };
        int act_lib = pxui_button(b_lib, "Library", g_tab == 0, 1, &in);
        int act_rad = pxui_button(b_rad, "Radio", g_tab == 1, 1, &in);

        /* the now-playing panel at the bottom */
        int ph = lh * 4 + 70;
        prect_t panel = { 0, H - ph, W, ph };
        pxui_fill(panel, t->panel);
        px_fill(0, H - ph, W, 1, t->border);

        /* the library */
        int fy = pad + lh + 26, ly = fy + lh + 12 + 8;          /* the Find box, the list */
        int keyed = in.key, act_favs = 0, act_keep = 0;         /* the key, also when a field took it */
        prect_t lr = { pad, ly, W - 2 * pad, H - ph - ly - pad };
        int opened = 0, r_opened = 0, act_genre = -1, act_search = 0;
        if (g_tab == 1) {
            /* the genres, a search box, what was found */
            int gx = pad, gy = pad + lh + 26;           /* under the tabs */
            int sy = gy + lh + 20;                       /* the status line */
            prect_t fb = { gx, gy, pxui_text_w("Favourites") + 22, lh + 12 };
            act_favs = pxui_button(fb, "Favourites", g_rfavs, 1, &in);
            gx += fb.w + 6;
            for (int gi = 0; gi < NGENRES; gi++) {
                int bw = pxui_text_w(g_genres[gi]) + 22;
                if (gx + bw > W - pad - 260) break;
                prect_t gb = { gx, gy, bw, lh + 12 };
                if (pxui_button(gb, g_genres[gi], 0, 1, &in)) act_genre = gi;
                gx += bw + 6;
            }
            prect_t tf = { W - pad - 250, gy, 160, lh + 12 };
            int done = pxui_textfield(tf, g_rquery, sizeof g_rquery, &g_rfocus, "Station name", &in);
            prect_t sb = { W - pad - 82, gy, 82, lh + 12 };
            act_search = pxui_button(sb, "Search", 1, g_rquery[0] != 0, &in) || (done && g_rquery[0]);
            /* keep the station that is picked, or let it go */
            int kw = pxui_text_w("Remove from favourites") + 22;
            int isfav = g_rsel >= 0 && g_rsel < g_rn && radio_get(g_rsel)->fav;
            prect_t kb = { W - pad - kw, sy, kw, lh + 12 };
            if (g_rn) act_keep = pxui_button(kb, isfav ? "Remove from favourites" : "Add to favourites", 0, 1, &in);
            pxui_text(pad, sy + 6, g_rstatus, t->muted, t->bg, W - 3 * pad - kw);
            prect_t rl = { pad, sy + lh + 20, W - 2 * pad, H - ph - sy - lh - 20 - pad };
            if (g_rn) r_opened = pxui_list(rl, g_ritems, g_rn, &g_rsel, &g_rtop, !g_rfocus, &in);
            else px_fill(rl.x, rl.y, rl.w, rl.h, t->bg);
        } else if (g_n) {
            char was[sizeof g_lq]; strcpy(was, g_lq);
            prect_t tf = { W - pad - 250, fy, 250, lh + 12 };
            pxui_textfield(tf, g_lq, sizeof g_lq, &g_lfocus, "Find a song or folder", &in);
            if (strcmp(was, g_lq)) { find_songs(); sel = 0; top = 0; }
            if (g_lfocus && (in.key == KEY_HOME || in.key == KEY_END)) in.key = -1;
            if (g_vn) opened = pxui_list_get(lr, shown_row, 0, g_vn, &sel, &top, 1, &in);
            else pxui_text(pad, ly + 8, "No song or folder has that in its name.", t->muted, t->bg, W - 2 * pad);
        } else {
            pxui_text(pad, ly + 8, "No music found. Put MP3 or WAV files on a USB stick, a CD or this PC,", t->muted, t->bg, W - 2 * pad);
            pxui_text(pad, ly + 8 + lh + 4, "then press Rescan, or listen to the Radio.", t->muted, t->bg, W - 2 * pad);
        }

        /* now playing: title, artist, format */
        int st = player_state();
        int y = H - ph + 12;
        const char *title = st == PLAYER_STOPPED ? "Nothing playing" : player_title();
        pxui_text_px(pad, y, title, lh + 4, 1, t->text, t->panel, W - 2 * pad);
        y += lh + 10;
        {
            char sub[160]; sub[0] = 0;
            if (st != PLAYER_STOPPED) {
                if (player_artist()[0]) { strncat(sub, player_artist(), 60); strcat(sub, "   "); }
                if (player_album()[0]) { strncat(sub, player_album(), 50); strcat(sub, "   "); }
                strncat(sub, player_format(), 50);
            } else strcpy(sub, g_n ? "Double click a song, or press Enter, to play it" : "");
            pxui_text(pad, y, sub, t->muted, t->panel, W - 2 * pad);
        }
        y += lh + 8;

        /* progress: click to seek */
        uint32_t pos = player_pos_ms(), len = player_len_ms();
        char a[16], b[16]; tstr(pos, a); tstr(len, b);
        int live = player_is_radio();
        if (live) strcpy(b, "LIVE");
        int tw = pxui_text_w("00:00") + 8;
        prect_t bar = { pad + tw, y + lh / 2 - 3, W - 2 * pad - 2 * tw, 6 };
        pxui_text(pad, y, a, t->muted, t->panel, tw);
        pxui_text(W - pad - tw + 8, y, b, t->muted, t->panel, tw);
        px_round(bar.x, bar.y, bar.w, bar.h, 3, t->raised, t->panel);
        int fill = live ? bar.w : len ? (int)((uint64_t)bar.w * pos / len) : 0;
        if (fill > 0) px_round(bar.x, bar.y, fill, bar.h, 3, t->accent, t->panel);
        px_round(bar.x + fill - 6, bar.y - 4, 13, 13, 6, t->accent, t->panel);
        prect_t barhit = { bar.x, bar.y - 8, bar.w, bar.h + 16 };
        int seek = -1;
        if (len && in.pressed && pxui_hit(barhit, &in))
            seek = (int)((uint64_t)len * (uint32_t)(in.mx - bar.x) / (uint32_t)bar.w);
        y += lh + 10;

        /* controls: shuffle and repeat on the left, previous / play /
           next in the middle, the volume on the right -- narrower
           pieces when the window is narrow */
        int bs = lh + 22;
        static const char *const rep[3] = { "Repeat: off", "Repeat: all", "Repeat: one" };
        int sw = pxui_text_w("Repeat: one") + 24;
        int vt = pxui_text_w("Muted") + 12;
        int vw = W >= 900 ? 180 : W >= 700 ? 110 : 70;
        int mid = bs * 3 + 40;
        if (2 * sw + 8 + mid + vt + vw + 4 * pad > W) sw = (W - mid - vt - vw - 4 * pad - 8) / 2;
        int cx = pad + 2 * sw + 8 + (W - 2 * pad - (2 * sw + 8) - (vt + vw)) / 2;
        prect_t b_prev = { cx - mid / 2, y, bs, bs }, b_play = { cx - bs / 2 - 4, y - 4, bs + 8, bs + 8 },
                b_next = { cx + mid / 2 - bs, y, bs, bs };
        int act_prev = ctl(b_prev, 3, 0, &in);
        int act_play = ctl(b_play, st == PLAYER_PLAYING ? 1 : 0, 1, &in);
        int act_next = ctl(b_next, 2, 0, &in);
        int act_stop = 0;

        prect_t b_shuf = { pad, y, sw, bs }, b_rep = { pad + sw + 8, y, sw, bs };
        int act_shuf = pxui_button(b_shuf, player_shuffle() ? "Shuffle: on" : "Shuffle: off", player_shuffle(), 1, &in);
        int act_rep = pxui_button(b_rep, rep[player_repeat()], player_repeat() != 0, 1, &in);

        /* volume: a bar to click or drag */
        prect_t vbar = { W - pad - vw, y + bs / 2 - 3, vw, 6 };
        {
            char v[24];
            if (snd_muted()) strcpy(v, "Muted");
            else { utoa((uint32_t)snd_volume(), v, 10); strcat(v, "%"); }
            px_fill(vbar.x - vt - 4, y, vt, bs, t->panel);
            pxui_text(vbar.x - vt - 4, y + (bs - lh) / 2, v, t->muted, t->panel, vt);
            px_round(vbar.x, vbar.y, vbar.w, vbar.h, 3, t->raised, t->panel);
            int vf = vw * snd_volume() / 100;
            uint32_t vc = snd_muted() ? t->muted : t->accent;
            if (vf > 0) px_round(vbar.x, vbar.y, vf, vbar.h, 3, vc, t->panel);
            px_round(vbar.x + vf - 6, vbar.y - 4, 13, 13, 6, vc, t->panel);
        }
        prect_t vhit = { vbar.x - 6, vbar.y - 10, vbar.w + 12, vbar.h + 20 };
        if (in.pressed && pxui_hit(vhit, &in)) dragging_vol = 1;
        if (!in.down) dragging_vol = 0;
        int newvol = -1;
        if (dragging_vol && in.in) {
            int v = (in.mx - vbar.x) * 100 / vw;
            newvol = v < 0 ? 0 : v > 100 ? 100 : v;
        }

        pxui_present();
        pxui_end();

        /* acting on this frame's input */
        int key = keyed;
        memset(&in, 0, sizeof in);
        if (act_lib || (key == '\t' && g_tab == 1)) { g_tab = 0; g_rfocus = 0; continue; }
        if (act_rad || (key == '\t' && g_tab == 0)) {
            g_tab = 1; g_lfocus = 0;
            if (radio_count()) radio_rows(); else radio_favs();
            continue;
        }
        if (act_favs) { radio_favs(); continue; }
        if (act_keep) { radio_keep(g_rsel); continue; }
        if (key == 6) { if (g_tab == 0) g_lfocus = 1; else g_rfocus = 1; continue; }                /* Ctrl+F */
        if (g_tab == 1 && (act_genre >= 0 || act_search)) {
            /* say so before the window waits on the network */
            strcpy(g_rstatus, "Asking radio-browser.info for stations...");
            if (pxui_begin()) {
                const pxui_theme_t *t2 = pxui_theme();
                int ly2 = pad + lh + 26 + lh + 20;
                prect_t st = { pad, ly2, pxui_w() - 2 * pad, lh + 4 };
                pxui_fill(st, t2->bg);
                pxui_text(pad, ly2, g_rstatus, t2->accent, t2->bg, pxui_w() - 2 * pad);
                pxui_present_rect(st);
                pxui_end();
            }
            if (act_genre == NGENRES - 1) radio_find(2, "NL");
            else if (act_genre >= 0) radio_find(0, g_genres[act_genre]);
            else { radio_find(1, g_rquery); g_rfocus = 0; }
            continue;
        }
        if (g_tab == 1 && (r_opened || ((key == '\r' || key == '\n') && !g_rfocus)) && g_rn) {
            strcpy(g_rstatus, "Connecting to "); strncat(g_rstatus, radio_get(g_rsel)->name, 80); strcat(g_rstatus, "... (up to 20 s)");
            if (pxui_begin()) {
                const pxui_theme_t *t2 = pxui_theme();
                int ly2 = pad + lh + 26 + lh + 20;
                prect_t st = { pad, ly2, pxui_w() - 2 * pad, lh + 4 };
                pxui_fill(st, t2->bg);
                pxui_text(pad, ly2, g_rstatus, t2->accent, t2->bg, pxui_w() - 2 * pad);
                pxui_present_rect(st);
                pxui_end();
            }
            radio_start(g_rsel);
            continue;
        }
        if (act_scan || key == 0x13F) { scan(); if (sel >= g_vn) sel = 0; continue; }
        if (opened || (g_tab == 0 && (key == '\r' || key == '\n'))) { if (sel >= 0 && sel < g_vn) { g_lfocus = 0; play_from(g_vis[sel]); } continue; }
        /* a letter for a field is no shortcut */
        if (g_tab == 1 ? g_rfocus : g_lfocus) { if (key != 0x1B) key = -1; }
        if (act_play || key == ' ') {
            int k = g_vn && sel >= 0 && sel < g_vn ? g_vis[sel] : 0;
            if (st == PLAYER_STOPPED && g_n && player_queue_count() == 0) play_from(k);
            else if (st == PLAYER_STOPPED && g_n && player_index() < 0) play_from(k);
            else player_toggle();
            continue;
        }
        if (act_next || key == 'n' || key == 'N') { player_next(); continue; }
        if (act_prev || key == 'p' || key == 'P') { player_prev(); continue; }
        if (act_stop) { player_stop(); continue; }
        if (act_shuf || key == 's' || key == 'S') { player_set_shuffle(!player_shuffle()); continue; }
        if (act_rep || key == 'r' || key == 'R') { player_set_repeat((player_repeat() + 1) % 3); continue; }
        if (seek >= 0) { player_seek_ms((uint32_t)seek); continue; }
        if (key == 0x14B || key == 0x14D) {                      /* Left / Right */
            int p = (int)player_pos_ms() + (key == 0x14D ? 10000 : -10000);
            player_seek_ms(p < 0 ? 0 : (uint32_t)p);
            continue;
        }
        if (key == '+' || key == '=') { snd_set_volume(snd_volume() + 5); if (snd_muted()) snd_set_muted(0); cfg_save(); continue; }
        if (key == '-') { snd_set_volume(snd_volume() - 5); cfg_save(); continue; }
        if (key == 'm' || key == 'M') { snd_set_muted(!snd_muted()); cfg_save(); continue; }
        if (newvol >= 0) { snd_set_volume(newvol); if (snd_muted()) snd_set_muted(0); continue; }
        ch = player_changes();
        if (wait_tick(&in, dragging_vol ? 30 : 250, ch) == 0x1B) {
            /* Esc leaves a field first; the window's X never waits for that */
            int *f = g_tab ? &g_rfocus : &g_lfocus;
            if (chrome_take_close() || (!*f && (g_tab || !g_lq[0]))) break;
            if (!g_tab) { int k = sel >= 0 && sel < g_vn ? g_vis[sel] : 0; g_lq[0] = 0; find_songs(); sel = shown_at(k); }
            *f = 0;
            memset(&in, 0, sizeof in); in.key = -1;
        }
    }
    cfg_save();
}
