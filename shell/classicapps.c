/* ================================================================
   shell/classicapps.c -- two apps of the Classic look (v0.9.19.7)

   v0.9.4.1 had a Dashboard and a System Monitor, and its desktop (Kyan's
   photo, 22 Dec) has an icon for each. Today both are pages of System;
   the Classic look gets the old two screens back. The layout is the old
   one. The numbers are not: the old Dashboard printed a fixed network
   address and three made-up processes, and the old Monitor's processor
   bar was an animation. These read the real thing.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "vga.h"
#include "version.h"
#include "theme.h"
#include "rtc.h"
#include "netdev.h"
#include "net.h"
#include "task.h"

extern int         keyboard_getchar(void);
extern void        kpoll_sleep_ms(uint32_t ms);
extern uint32_t    get_ticks(void);
extern uint32_t    pmm_total_blocks(void);
extern uint32_t    pmm_free_blocks(void);
extern int         cpu_busy_pct(void);
extern const char *current_username(void);
extern int         current_user_admin(void);
extern void        utoa(uint32_t v, char *s, int base);

#define BG VGA_BLACK

/* `s` at (x, y), padded with spaces to w cells so an older, longer value
   does not show through */
static void at(int x, int y, int w, const char *s, vga_color_t fg)
{
    for (int i = 0; i < w; i++) vga_putchar_at(*s ? *s++ : ' ', x + i, y, fg, BG);
}
static void num(char *o, uint32_t v, const char *unit){ utoa(v, o, 10); strcat(o, unit); }
static void hms(char *o, uint32_t h, uint32_t m, uint32_t s)
{
    uint32_t v[3] = { h % 100, m, s };
    for (int i = 0; i < 3; i++) {
        o[i * 3] = (char)('0' + v[i] / 10); o[i * 3 + 1] = (char)('0' + v[i] % 10);
        o[i * 3 + 2] = i < 2 ? ':' : 0;
    }
}
static void uptime(char *o)
{
    uint32_t up = get_ticks() / 100;
    hms(o, up / 3600, up / 60 % 60, up % 60);
}
static void ip(char *o, uint32_t a)
{
    o[0] = 0;
    for (int i = 0; i < 4; i++) { utoa((a >> (8 * i)) & 255, o + strlen(o), 10); if (i < 3) strcat(o, "."); }
}
static void bar(int x, int y, int w, uint32_t pct)
{
    int f = (int)(pct * (uint32_t)w / 100);
    vga_color_t c = pct > 80 ? VGA_LIGHT_RED : pct > 50 ? VGA_YELLOW : VGA_LIGHT_GREEN;
    for (int i = 0; i < w; i++) vga_putchar_at(i < f ? '#' : '.', x + i, y, i < f ? c : VGA_DARK_GREY, BG);
}
static uint32_t mem_pct(void)
{
    uint32_t t = pmm_total_blocks(), f = pmm_free_blocks();
    return t ? (t - f) / (t / 100 + 1) : 0;
}

/* Wait up to a second for a key; 27 and Q leave. */
static int left(void)
{
    for (int i = 0; i < 50; i++) {
        int k = keyboard_getchar();
        if (k == 27 || k == 'q' || k == 'Q') return 1;
        if (k != -1) return 0;
        kpoll_sleep_ms(20);
    }
    return 0;
}

static void band(int y, const char *s)
{
    vga_fill_row(y, ' ', VGA_WHITE, VGA_DARK_GREY);
    vga_puts_at(s, 1, y, VGA_WHITE, VGA_DARK_GREY);
}

void app_classic_dashboard(void)
{
    vga_clear();
    ui_draw_taskbar("Dashboard");
    cpu_busy_pct();
    do {
        char b[48], n[16];
        uint8_t h, m, s, d, mo; uint16_t yr;
        rtc_get_time(&h, &m, &s); rtc_get_date(&d, &mo, &yr);
        band(1, "System");
        at(2, 2, 9, "OS:", VGA_LIGHT_GREY);      at(11, 2, 50, "HavenDOS " HAVENDOS_VER " (TechHaven Studios)", VGA_LIGHT_CYAN);
        num(b, d, "/"); num(n, mo, "/"); strcat(b, n); num(n, yr, ""); strcat(b, n);
        at(2, 3, 9, "Date:", VGA_LIGHT_GREY);    at(11, 3, 14, b, VGA_YELLOW);
        hms(b, h, m, s);
        at(40, 3, 9, "Time:", VGA_LIGHT_GREY);   at(49, 3, 10, b, VGA_YELLOW);
        uptime(b);
        at(2, 4, 9, "Uptime:", VGA_LIGHT_GREY);  at(11, 4, 10, b, VGA_LIGHT_GREEN);
        strncpy(b, current_username(), 24); b[24] = 0;
        if (current_user_admin()) strcat(b, ".admin");
        at(40, 4, 9, "User:", VGA_LIGHT_GREY);   at(49, 4, 30, b, VGA_LIGHT_GREEN);

        uint32_t t = pmm_total_blocks() / 256, f = pmm_free_blocks() / 256, p = mem_pct();
        band(6, "Memory");
        num(b, f, " MB");     at(2, 7, 9, "Free:", VGA_LIGHT_GREY);   at(11, 7, 12, b, VGA_LIGHT_GREEN);
        num(b, t - f, " MB"); at(28, 7, 7, "Used:", VGA_LIGHT_GREY);  at(35, 7, 12, b, VGA_YELLOW);
        num(b, t, " MB");     at(52, 7, 8, "Total:", VGA_LIGHT_GREY); at(60, 7, 12, b, VGA_WHITE);
        bar(2, 8, 60, p); num(b, p, "%"); at(64, 8, 5, b, VGA_WHITE);

        band(10, "Network");
        if (netdev_count() <= 0) at(2, 11, 76, "No network adapter found", VGA_LIGHT_GREY);
        else {
            int up = netdev_link_up(netdev_active());
            at(2, 11, 9, "Adapter:", VGA_LIGHT_GREY); at(11, 11, 16, netdev_bus_name(netdev_active()), VGA_WHITE);
            ip(b, net_get_ip());
            at(28, 11, 4, "IP:", VGA_LIGHT_GREY);     at(32, 11, 17, b, VGA_LIGHT_CYAN);
            at(52, 11, 8, "Status:", VGA_LIGHT_GREY); at(60, 11, 12, up ? "UP" : "no link", up ? VGA_LIGHT_GREEN : VGA_LIGHT_RED);
        }

        int busy = cpu_busy_pct();
        band(13, "Processor and apps");
        if (busy >= 0) { bar(2, 14, 60, (uint32_t)busy); num(b, (uint32_t)busy, "%"); at(64, 14, 5, b, VGA_WHITE); }
        at(2, 16, 60, " ID  Name                     State", VGA_DARK_GREY);
        int y = 17;
        for (int i = 0; i < TASK_MAX && y < vga_rows() - 1; i++) {
            int st = task_state(i);
            if (st != TS_READY && st != TS_WAIT) continue;
            num(b, task_id(i), "");
            at(3, y, 4, b, VGA_WHITE); at(7, y, 24, task_name(i), VGA_WHITE);
            at(32, y, 14, task_state_name(i), VGA_LIGHT_GREY);
            y++;
        }
        while (y < vga_rows() - 1) at(2, y++, 60, "", BG);
        ui_kit_footer("ESC or Q closes");
    } while (!left());
}

void app_classic_monitor(void)
{
    vga_clear();
    ui_draw_taskbar("System Monitor");
    ui_draw_window(4, 2, 72, 20, "System Monitor  [ESC=Close]");
    vga_puts_at("CPU activity", 8, 4, VGA_LIGHT_CYAN, BG);
    vga_puts_at("Memory", 8, 9, VGA_LIGHT_CYAN, BG);
    vga_puts_at("Uptime", 8, 14, VGA_LIGHT_CYAN, BG);
    vga_puts_at("Open apps", 44, 14, VGA_LIGHT_CYAN, BG);
    cpu_busy_pct();
    do {
        char b[48], n[16];
        int c = cpu_busy_pct();
        if (c < 0) c = 0;
        bar(8, 6, 60, (uint32_t)c);
        num(b, (uint32_t)c, "% busy"); at(8, 7, 20, b, VGA_WHITE);
        bar(8, 11, 60, mem_pct());
        num(b, pmm_free_blocks() / 256, " MB free of "); num(n, pmm_total_blocks() / 256, " MB"); strcat(b, n);
        at(8, 12, 40, b, VGA_LIGHT_GREEN);
        uptime(b); at(8, 15, 12, b, VGA_WHITE);
        num(b, (uint32_t)(task_count() - 1), ""); at(44, 15, 6, b, VGA_WHITE);
    } while (!left());
}

/* ── AN APP THAT ONLY DRAWS IN PIXELS ────────────────────────────────
   Images, Discord, the App Library and its apps, Updates and the Trash
   came after v0.9.4.1 and have no text version. The Classic look has no
   windows for them, so each gets the whole screen under the same bar the
   text apps have: ESC=Close, its name, the time. No Alt+Tab meanwhile:
   the screen is in pixels only as long as the app is open. */
#include "wm.h"
extern void     mouse_get_px(int *x, int *y);
extern int      mouse_buttons_raw(void);
extern void     wm_pointer_update(void);
extern uint32_t vga_palette_rgb(int i);

static const char *g_name;             /* the app on the stage, or 0 */
static int         g_min, g_down, g_esc;

static void strip(void)
{
    static char t[VGA_COLS_MAX]; static uint8_t acc[VGA_COLS_MAX];
    const theme_t *th = ui_theme();
    int W = vga_phys_cols(), n = (int)strlen(g_name), x = (W - n) / 2;
    uint8_t h, m, s;
    rtc_get_time(&h, &m, &s);
    g_min = m;
    memset(t, ' ', (size_t)W); memset(acc, 0, (size_t)W);
    memcpy(t, g_esc ? " ESC=Close" : " Close    ", 10);
    if (x < 12) x = 12;
    for (int i = 0; i < n && x + i < W - 7; i++) { t[x + i] = g_name[i]; acc[x + i] = 1; }
    char c[9]; hms(c, h, m, 0);
    for (int i = 0; i < 5; i++) { t[W - 6 + i] = c[i]; acc[W - 6 + i] = 1; }
    vga_stage_set_strip(t, W, acc, vga_palette_rgb(th->bar_fg), vga_palette_rgb(th->accent), vga_palette_rgb(th->bar_bg));
}

/* esc: Esc closes it. An app from the App Library has Esc for itself (DOOM's
   menu, a piece put back in Chess), so its bar only says Close. */
int classic_stage_begin(const char *name, int esc)
{
    if (g_name || !vga_stage_begin()) return 0;
    task_lock();
    g_name = name ? name : "App"; g_down = 1; g_esc = esc;
    strip();
    /* until its first picture: Images looks through the disks first */
    int w, h; uint32_t *cv = vga_wm_canvas(&w, &h);
    if (cv) {
        px_canvas_begin(cv, w, h);
        px_text(16, 12, "Opening...", vga_wm_font_px(), 0, vga_palette_rgb(VGA_LIGHT_GREY), 0, 0);
        px_canvas_end();
        vga_wm_present(0, 0, w, h);
    }
    return 1;
}
void classic_stage_end(void)
{
    if (!g_name) return;
    g_name = 0;
    vga_stage_end();
    task_unlock();
}
int classic_stage_on(void){ return g_name != 0 && vga_stage_on(); }

/* Every keyboard poll of that app (shell/chrome.c). 27: Close was clicked. */
int classic_stage_poll(void)
{
    int x, y, hit;
    uint8_t h, m, s;
    wm_pointer_update();
    rtc_get_time(&h, &m, &s);
    if (m != g_min) strip();
    mouse_get_px(&x, &y);
    int down = mouse_buttons_raw() & 1;
    hit = down && !g_down && y < vga_stage_strip() && x < vga_cell_w() * 11;
    g_down = down;
    return hit ? 27 : -1;
}
