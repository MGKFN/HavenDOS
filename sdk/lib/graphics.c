/* graphics.c -- the graphics settings of a game: a panel with Low, Medium,
   High and Ultra and a row for each setting, the same in every game. What was
   chosen stays in the app's own folder. See hv_setting in haven.h. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAVED "graphics.dat"

static const char *const level_name[HV_LEVELS] = { "Low", "Medium", "High", "Ultra" };

static void set_level(hv_setting *s, int n, int level)
{
    for (int i = 0; i < n; i++) if (s[i].level[level] >= 0) s[i].now = s[i].level[level];
}
int hv_graphics_level(const hv_setting *s, int n)
{
    for (int k = 0; k < HV_LEVELS; k++) {
        int i = 0;
        while (i < n && (s[i].level[k] < 0 || s[i].level[k] == s[i].now)) i++;
        if (i == n) return k;
    }
    return -1;
}
const char *hv_graphics_name(const hv_setting *s, int n)
{
    int k = hv_graphics_level(s, n);
    return k < 0 ? "Custom" : level_name[k];
}

/* The file is a number for every setting, in their order. A newer version of
   the game may have more of them: those begin at the level. */
void hv_graphics_load(hv_setting *s, int n, int level)
{
    char t[256], *p = t, *end;
    int len = hv_read(SAVED, t, sizeof t - 1);
    set_level(s, n, level);
    if (len <= 0) return;
    t[len] = 0;
    for (int i = 0; i < n; i++, p = end) {
        long v = strtol(p, &end, 10);
        if (end == p) break;
        if (v >= 0 && v < s[i].n) s[i].now = (int)v;
    }
}
static void save(const hv_setting *s, int n)
{
    char t[256];
    int len = 0;
    for (int i = 0; i < n && len < (int)sizeof t - 12; i++) len += snprintf(t + len, sizeof t - (size_t)len, "%d ", s[i].now);
    hv_write(SAVED, t, (uint32_t)len);
}

int hv_graphics(const char *game, hv_setting *s, int n)
{
    hv_input in;
    int row = 0, changed = 0, answer = 0, code, down;            /* row 0: the levels */
    hv_pointer(HV_PTR_ARROW);                                    /* a game may have taken it */
    for (;;) {
        if (!hv_frame(&in)) { answer = -1; break; }
        hv_theme t = hv_get_theme();
        int w = hv_width(), h = hv_height(), level = hv_graphics_level(s, n), step = 0, on = -1;
        int gap = h < 200 + n * 40 ? 32 : 40, cw = w < 500 ? w - 20 : 480, ch = 178 + n * gap;
        int x = (w - cw) / 2, y = (h - ch) / 2, r = x + cw - 24;
        if (y < 0) y = 0;

        if (in.key == HV_KEY_ESC || in.key == HV_KEY_ENTER) break;
        if (in.key == HV_KEY_UP) row = (row + n) % (n + 1);
        if (in.key == HV_KEY_DOWN) row = (row + 1) % (n + 1);
        if (in.key == HV_KEY_LEFT) step = -1;
        if (in.key == HV_KEY_RIGHT) step = 1;
        if (step) on = row;

        hv_clear(t.bg);
        hv_round(x, y, cw, ch, 14, t.panel);
        x += 24; y += 20;
        hv_textf(x, y, 20, 1, t.text, t.panel, "%s graphics", game);
        y += 42;
        int bw = (r - x - 3 * 8) / HV_LEVELS;
        for (int k = 0; k < HV_LEVELS; k++)
            if (hv_button(x + k * (bw + 8), y, bw, 34, level_name[k], k == level)) { set_level(s, n, k); changed = 1; row = 0; }
        if (on == 0) {
            int k = level < 0 ? 1 : level + step;
            if (k >= 0 && k < HV_LEVELS) { set_level(s, n, k); changed = 1; }
        }
        y += 48;
        for (int i = 0; i < n; i++, y += gap) {
            int vw = 150, vx = r - 28 - vw, ty = y + (30 - hv_text_h(15)) / 2, go = on == i + 1 ? step : 0;
            hv_text_max(x, ty, s[i].name, 15, row == i + 1, row == i + 1 ? t.text : t.muted, t.panel, vx - 36 - x);
            if (s[i].now > 0 ? hv_button(vx - 28, y, 28, 30, "<", 0) : hv_button_off(vx - 28, y, 28, 30, "<")) { go = -1; row = i + 1; }
            if (s[i].now < s[i].n - 1 ? hv_button(r - 28, y, 28, 30, ">", 0) : hv_button_off(r - 28, y, 28, 30, ">")) { go = 1; row = i + 1; }
            if (go && s[i].now + go >= 0 && s[i].now + go < s[i].n) { s[i].now += go; changed = 1; }
            hv_text_center(vx, ty, vw, s[i].choice[s[i].now], 15, 0, t.text, t.panel);
        }
        y += 8;
        if (hv_button(r - 110, y, 110, 34, "Done", 1)) break;
        hv_text_max(x, y + 9, level < 0 ? "Custom" : "Arrow keys work too", 13, 0, t.muted, t.panel, r - 120 - x);
    }
    while (hv_key_event(&code, &down)) { }                      /* not for the game */
    if (changed) { save(s, n); if (!answer) answer = 1; }
    return answer;
}

/* ── how many pictures a second, in the corner ── */
void hv_fps(int x, int y)
{
    static uint32_t since;
    static int frames, fps;
    uint32_t now = hv_ms(), ms = now - since;
    char s[16];
    frames++;
    if (ms >= 500) { fps = ms < 3000 ? (int)(((uint32_t)frames * 1000 + ms / 2) / ms) : 0; frames = 0; since = now; }
    snprintf(s, sizeof s, "%d fps", fps);
    hv_round(x, y, 86, 30, 9, 0x16181d);
    hv_text(x + 12, y + 6, s, 15, 1, 0xffffff, 0x16181d);
}
