/* bench.c -- a benchmark for a game: counts its pictures during a fixed run
   and shows how fast they came. See hv_bench in haven.h. */
#include <haven.h>
#include <stdio.h>
#include <string.h>

#define SAVED "bench.dat"

static int again, was_full;                       /* the window goes back to what it was before the first run */

void hv_bench_begin(hv_bench *b)
{
    memset(b, 0, sizeof *b);
    if (!again) was_full = hv_has(4) ? hv_sys->is_fullscreen() : 0;
    again = 0;
    hv_pointer(HV_PTR_HIDDEN);
    hv_fullscreen(1);
}
void hv_bench_stop(hv_bench *b)
{
    b->running = 0;
    hv_pointer(HV_PTR_ARROW);
    if (!was_full) hv_fullscreen(0);
}
void hv_bench_part(hv_bench *b, const char *name)
{
    b->running = 0;
    if (b->parts < HV_BENCH_PARTS) b->part[b->parts++].name = name;
}
void hv_bench_frame(hv_bench *b)
{
    uint32_t now = hv_ms(), ms = now - b->last;
    b->last = now;
    if (!b->parts) return;
    if (!b->running) { b->running = 1; return; }              /* the clock starts with the first picture */
    b->w = hv_width(); b->h = hv_height();
    b->part[b->parts - 1].frames++;
    b->part[b->parts - 1].ms += ms;
    b->took[ms < HV_BENCH_SLOWEST ? ms : HV_BENCH_SLOWEST - 1]++;
}

/* pictures a second, times ten */
static int rate(uint32_t frames, uint32_t ms) { return ms ? (int)(((uint64_t)frames * 10000 + ms / 2) / ms) : 0; }
int hv_bench_fps10(const hv_bench *b)
{
    uint32_t f = 0, ms = 0;
    for (int i = 0; i < b->parts; i++) { f += b->part[i].frames; ms += b->part[i].ms; }
    return rate(f, ms);
}
/* the same for the slowest hundredth of the pictures: how much it stutters */
int hv_bench_low10(const hv_bench *b)
{
    uint32_t all = 0, left, n = 0, ms = 0;
    for (int i = 0; i < b->parts; i++) all += b->part[i].frames;
    left = (all + 99) / 100;
    for (int i = HV_BENCH_SLOWEST - 1; i >= 0 && left; i--) {
        uint32_t k = b->took[i] < left ? b->took[i] : left;
        n += k; ms += k * (uint32_t)i; left -= k;
    }
    return ms ? rate(n, ms) : hv_bench_fps10(b);
}

/* The result of last time, from the app's own folder, and this one into it */
static int before(int *fps, int *low, int *w, int *h, char *quality)
{
    char s[64];
    int n = hv_read(SAVED, s, sizeof s - 1);
    if (n <= 0) return 0;
    s[n] = 0;
    *quality = 0;
    return sscanf(s, "%d %d %d %d %15s", fps, low, w, h, quality) >= 4;
}

int hv_bench_result(hv_bench *b, const char *game)
{
    char s[64], oq[16];
    const char *q = b->quality ? b->quality : "";
    int fps = hv_bench_fps10(b), low = hv_bench_low10(b), of, ol, ow, oh, code, down, answer = 0;
    int had = before(&of, &ol, &ow, &oh, oq);
    hv_input in;

    snprintf(s, sizeof s, "%d %d %d %d %s\n", fps, low, b->w, b->h, q);
    hv_write(SAVED, s, (uint32_t)strlen(s));
    hv_gl_resolution(0, 0);
    hv_pointer(HV_PTR_ARROW);                                  /* a game may have taken it */
    for (;;) {
        if (!hv_frame(&in)) { answer = -1; break; }
        hv_theme t = hv_get_theme();
        int w = hv_width(), h = hv_height(), rows = b->parts > 1 ? b->parts : 0;
        int cw = 440, ch = 262 + (rows + (*q != 0)) * 24, x = (w - cw) / 2, y = (h - ch) / 2, r = x + cw - 28;
        hv_clear(t.bg);
        hv_round(x, y, cw, ch, 14, t.panel);
        x += 28; y += 24;
        hv_textf(x, y, 15, 0, t.muted, t.panel, "%s benchmark", game);
        hv_textf(x, y + 26, 40, 1, t.text, t.panel, "%d.%d fps", fps / 10, fps % 10);
        y += 86;
#define ROW(name, ...) do { hv_text(x, y, name, 15, 0, t.muted, t.panel); snprintf(s, sizeof s, __VA_ARGS__); \
                            hv_text(r - hv_text_w(s, 15, 0), y, s, 15, 0, t.text, t.panel); y += 24; } while (0)
        for (int i = 0; i < rows; i++) {
            int p = rate(b->part[i].frames, b->part[i].ms);
            ROW(b->part[i].name, "%d.%d fps", p / 10, p % 10);
        }
        ROW("Slowest 1%", "%d.%d fps", low / 10, low % 10);
        if (*q) ROW("Graphics", "%s", q);
        ROW("Picture", "%d x %d", b->w, b->h);
        if (had && ow == b->w && oh == b->h) ROW("Last time", "%d.%d fps%s%s", of / 10, of % 10, strcmp(q, oq) && *oq ? ", " : "", strcmp(q, oq) ? oq : "");
        else if (had) ROW("Last time", "%d.%d fps at %d x %d%s%s", of / 10, of % 10, ow, oh, *oq ? ", " : "", oq);
        else ROW("Last time", "none yet");
        y += 14;
        if (hv_button(x, y, 120, 36, "Done", 1) || in.key == HV_KEY_ENTER || in.key == HV_KEY_ESC) break;
        if (hv_button(x + 132, y, 120, 36, "Run again", 0)) { answer = 1; break; }
    }
    while (hv_key_event(&code, &down)) { }                    /* not for the game */
    if (answer == 1) again = 1;
    else if (!answer) hv_bench_stop(b);
    return answer;
}
