/* shell/startmenu.c -- the Start menu, in pixels (v0.9.8)
 *
 * The 0.9.7 menu was two columns of characters: categories, and a
 * cascade of the apps in one, fifty of them in All Apps, taller than the
 * screen. This one is a panel above the taskbar's Start button:
 *
 *   +------------------------------------------------+
 *   | (Q) Type to search                             |
 *   |  All apps     | All apps                    50 |
 *   |  Favourites   |  [icon] 2048                   |
 *   |  Recent       |  [icon] ASCII Art            | |
 *   |  Apps         |  ...                         | |
 *   |  System ...   |                                |
 *   |------------------------------------------------|
 *   | (o) admin                         [lock] [pwr] |
 *   +------------------------------------------------+
 *
 * TYPING SEARCHES: any letter goes into the search field and the list
 * becomes every app whose name contains it, case ignored, A to Z. All
 * apps is A to Z too; a category keeps the registry's order, which is
 * the curated one. The list scrolls, by wheel, keys or its scrollbar,
 * instead of growing past the screen.
 *
 * Keys: Up/Down choose, Left/Right between categories and the list,
 * Enter opens, PgUp/PgDn/Home/End, Esc clears the search or closes,
 * Ctrl+D puts the chosen app on the desktop, Ctrl+F in Favourites (D and
 * F alone did that in the old menu; a letter now searches). The mouse:
 * hover chooses, click opens, the wheel scrolls, a click outside closes.
 *
 * It is modal: it runs its own loop in whichever task opened it (from the
 * taskbar or the Windows key, through shell/chrome.c's hook), painting
 * through drivers/wm_core.inc's popup layer, and opens what was chosen
 * the same way a desktop icon does.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/wm.h"
#include "../include/keys.h"

extern int         desktop_app_count(void);
extern const char *desktop_app_id(int i);
extern const char *desktop_app_name(int i);
extern int         desktop_app_cat(int i);
extern int         desktop_fav_count(void);
extern int         desktop_fav_app(int k);
extern int         desktop_open_app(const char *id);
extern int         desktop_app_pin_toggle(const char *id, int fav);
extern int         desktop_app_pinned(const char *id, int fav);
extern void        desktop_lock_screen(void);
extern const char *current_username(void);
extern int         keyboard_getchar(void);
extern int         kbd_ctrl(void);
extern void        mouse_get_px(int *x, int *y);
extern int         mouse_take_wm_clicks(int *x, int *y);
extern int         mouse_get_wheel(void);
extern void        kpoll_sleep_ms(uint32_t ms);
extern void        wm_pointer_update(void);
extern void        wm_busy(int on);
extern void        chrome_leave_front(void);
extern void        toast_info(const char *m);
extern void        machine_reset(void);
extern void        machine_poweroff(void);

#define NCATS 9
static const char *const cat_name[NCATS] = {
    "All apps", "Favourites", "Recent", "Apps", "System", "Hardware", "Games", "Media", "Settings" };
static const char *const cat_icon[NCATS] = {
    "_start", "_star", "_history", "_app", "system", "pci", "pong", "music", "settings" };
#define C_ALL 0
#define C_FAV 1
#define C_REC 2

#define MAXL 96
static int  g_list[MAXL], g_nlist;
static int  g_cat, g_sel, g_top, g_focus;          /* focus 0 list, 1 categories */
static char g_q[32]; static int g_qn;
static int  g_hrow = -1, g_hcat = -1, g_hbtn = 0;  /* what the pointer is over */
static char g_recent[8][16]; static int g_nrecent;
/* v0.9.8.2: the power button opens a flyout, not the "Power and Reboot"
   app (Kyan: "Why are those apps???") */
#define NPWR 5
static const char *const pwr_name[NPWR] = { "Lock", "Switch user", "Sleep", "Restart", "Shut down" };
static const char *const pwr_icon[NPWR] = { "_lock", "_user", "_bright", "_restart", "power" };
static int  g_pwr, g_pwsel, g_pwh = -1;            /* open, chosen, under the pointer */

/* geometry, from the screen */
static int P_x, P_y, P_w, P_h, fp, pad, rh, catw, sb_h, foot_h, list_x, list_y, list_w, list_rows;

static uint32_t mixc(uint32_t a, uint32_t b, int k)
{
    uint32_t r = (((a >> 16) & 0xFF) * (uint32_t)k + ((b >> 16) & 0xFF) * (uint32_t)(255 - k)) / 255u;
    uint32_t g = (((a >> 8) & 0xFF) * (uint32_t)k + ((b >> 8) & 0xFF) * (uint32_t)(255 - k)) / 255u;
    uint32_t bl = ((a & 0xFF) * (uint32_t)k + (b & 0xFF) * (uint32_t)(255 - k)) / 255u;
    return (r << 16) | (g << 8) | bl;
}
static uint32_t panel_bg(void){ return mixc(0xffffffu, wm_rgb(WMC_PANEL), 20); }

static void geometry(void)
{
    int rx0, rx1, H = vga_screen_h(), bh = vga_wm_bar_h();
    vga_wm_reach(&rx0, &rx1);           /* where the pointer can go */
    int W = rx1 - rx0;
    fp = vga_wm_font_px();
    pad = fp;
    rh = fp * 2 + fp / 2;                 /* v0.9.8.2: room for bigger icons */
    P_w = fp * 40; if (P_w > W - 2 * pad) P_w = W - 2 * pad;
    P_h = fp * 34; if (P_h > H - bh - 2 * pad) P_h = H - bh - 2 * pad;
    P_x = rx0 + pad / 2; P_y = H - bh - pad / 2 - P_h;
    sb_h = fp * 2 + fp / 2;
    foot_h = fp * 3;
    catw = P_w * 32 / 100;
    list_x = P_x + pad + catw + pad / 2;
    list_y = P_y + pad + sb_h + pad + fp * 2;
    list_w = P_x + P_w - pad - list_x;
    list_rows = (P_y + P_h - foot_h - pad / 2 - list_y) / rh;
    if (list_rows < 1) list_rows = 1;
}

static char lc(char c){ return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int contains(const char *s, const char *q)
{
    for (; *s; s++) {
        int k = 0;
        while (q[k] && s[k] && lc(s[k]) == lc(q[k])) k++;
        if (!q[k]) return 1;
        /* v0.9.19.1: a plural finds the word -- "wallpapers" found nothing */
        if (k >= 3 && lc(q[k]) == 's' && !q[k + 1]) return 1;
    }
    return 0;
}
static int name_cmp(int a, int b)
{
    const char *x = desktop_app_name(a), *y = desktop_app_name(b);
    while (*x && lc(*x) == lc(*y)) { x++; y++; }
    return lc(*x) - lc(*y);
}
static void sort_az(void)
{
    for (int i = 1; i < g_nlist; i++) {
        int v = g_list[i], j = i;
        while (j > 0 && name_cmp(g_list[j - 1], v) > 0) { g_list[j] = g_list[j - 1]; j--; }
        g_list[j] = v;
    }
}
static int find_id(const char *id)
{
    for (int i = 0; i < desktop_app_count(); i++) if (!strcmp(desktop_app_id(i), id)) return i;
    return -1;
}

/* v0.9.15.1: in Settings > Appearance now, not in the menu (`open
   wallpapers` still opens the picker) */
/* v0.9.21.1: the Trash is a folder in File Manager. The search finds it. */
static int menu_hidden(int i){ return !strcmp(desktop_app_id(i), "trash"); }

/* v0.9.20: a category with nothing in it is not listed (Hardware emptied
   when its apps went into System). The r-th row's category, or -1. */
static int cat_shown(int c)
{
    if (c <= C_REC) return 1;
    for (int i = 0; i < desktop_app_count(); i++) if (!menu_hidden(i) && desktop_app_cat(i) == c - 3) return 1;
    return 0;
}
static int cat_at(int r)
{
    for (int c = 0; c < NCATS; c++) if (cat_shown(c) && r-- == 0) return c;
    return -1;
}
static int cat_step(int c, int d)
{
    for (int n = c + d; n >= 0 && n < NCATS; n += d) if (cat_shown(n)) return n;
    return c;
}

/* ── v0.9.19: search everywhere ───────────────────────────────────────
   Kyan's roadmap item "search everywhere": typing in Start found an app
   only by the letters of its name ("files" found nothing -- the app is
   called File Manager). Now a search also matches what an app is for,
   the Settings pages, and files in your home folder and on the stick.
   A list entry is an app's index, V_SET + a Settings page, or V_FILE +
   a file found. */
static void remember(const char *id);
#define V_SET  1000
#define V_FILE 2000
extern void settings_next(const char *section);
extern int  desktop_find_files(const char *q, char (*out)[224], int max);   /* FM_PATH */
extern int  desktop_open_path(const char *path);
static const struct { const char *words, *sect, *label; } g_setq[] = {
    { "wifi wi-fi wireless internet hotspot ssid",                 "wifi",       "Wi-Fi" },
    { "display screen resolution scale size dpi bigger smaller animations", "display",    "Display and size" },
    { "appearance theme dark light mode colour color accent wallpaper background picture night light", "appearance", "Wallpaper, theme and dark mode" },
    { "desktop icons info strip",                                  "desktop",    "Desktop icons" },
    { "sound volume audio speaker headphones mute",                "sound",      "Sound" },
    { "accounts user password login sign people administrator",    "accounts",   "Accounts" },
    { "security safety lock password auto-lock away privacy sign-ins protect ring 3 ring3 sandbox isolate apps crash", "security", "Security" },
    { "reset factory restore wipe erase remove everything start again reinstall format", "reset", "Reset HavenDOS" },
    { "power battery lid sleep charger energy",                    "power",      "Power and battery" },
    { "bluetooth headphones mouse keyboard pair",                  "bluetooth",  "Bluetooth" },
    { "network ethernet ip dhcp tethering cable",                  "network",    "Network" },
    { "updates update upgrade new version rollback",               "updates",    "Updates" },
    { "screensaver matrix starfield stars pipes idle",             "saver",      "Screensaver" },
    { "startup boot autostart hostname computer name",                                    "startup",    "Startup" },
    { "about version system info havendos",                        "about",      "About this computer" },
    /* '@': a tab of the System app; '!': a part of another app, by the name
       it had when it was one (desktop.c's moved[]) */
    { "converter convert units miles kilometres pounds celsius fahrenheit", "!convert", "Convert units" },
    { "devices hardware pci usb lspci",                            "@devices",   "Devices" },
    { "task manager processes end kill",                           "@tasks",     "Task Manager" },
    { "network info adapter mac traffic",                          "@network",   "Network adapters" },
    { "neofetch computer specs cpu",                               "@overview",  "This computer" },
    { "terminal shell prompt console",                             "shell",      "Terminal" },
};
#define NSETQ ((int)(sizeof g_setq / sizeof g_setq[0]))
static const struct { const char *id, *words; } g_appq[] = {
    { "files",    "files folders explorer finder documents browse" },
    { "shell",    "terminal console command cmd prompt bash" },
    { "edit",     "notepad text write txt document" },
    { "calc",     "maths math sum add calculate" },
    { "system",   "task manager processes monitor cpu memory performance storage" },
    { "code",     "ide programming editor develop hex viewer bytes binary" },
    { "music",    "radio mp3 songs audio player stations" },
    { "images",   "photos pictures viewer png jpg crop edit" },
    { "camera",   "webcam photo selfie video picture" },
    { "defender", "antivirus virus malware security scan ransomware quarantine protection shield" },
    { "trash",    "bin recycle deleted" },
    { "clock",    "time alarm timer" },
    { "todo",     "tasks todo list" },
    { "discord",  "chat messages friends" },
    { "settings", "preferences options control panel" },
    { "events",   "boot log dmesg errors problems sign-ins login audit viewer" },
    { "disk",     "disk info storage partitions drive usb stick ssd nvme" },
};
#include "../include/fmpath.h"
static char g_fres[8][FM_PATH]; static int g_nf;
static char g_fq[32]; static uint32_t g_fwant;   /* the query the files are for; when it was typed */
extern uint32_t get_ticks(void);
static const char *app_words(const char *id)
{
    for (int i = 0; i < (int)(sizeof g_appq / sizeof g_appq[0]); i++) if (!strcmp(g_appq[i].id, id)) return g_appq[i].words;
    return "";
}
static const char *it_id(int v)
{
    if (v >= V_FILE) return "";
    if (v >= V_SET) { char c = g_setq[v - V_SET].sect[0]; return c == '@' ? "system" : c == '!' ? "calc" : "settings"; }
    return desktop_app_id(v);
}
static const char *it_name(int v)
{
    if (v >= V_FILE) { const char *b = g_fres[v - V_FILE]; for (const char *p = b; *p; p++) if (*p == '/' && p[1]) b = p + 1; return b; }
    if (v >= V_SET) return g_setq[v - V_SET].label;
    return desktop_app_name(v);
}
static int it_icon(int v)
{
    if (v >= V_FILE) {
        extern int vfs_is_dir(const char *p);
        return wm_icon_find(vfs_is_dir(g_fres[v - V_FILE]) ? "_folder" : "_file");
    }
    int ic = wm_icon_find(it_id(v));
    return ic < 0 ? wm_icon_find("_app") : ic;
}
/* where a result is: "Settings", or the folder of a file */
static const char *it_where(int v, char *buf)
{
    if (v >= V_FILE) {
        const char *f = g_fres[v - V_FILE]; int l = 0, cut = 0;
        for (int i = 0; f[i] && i < 40; i++) { if (f[i] == '/') cut = i; }
        for (l = 0; l < cut && l < 40; l++) buf[l] = f[l];
        buf[l] = 0;
        if (!l) strcpy(buf, "This computer");
        return buf;
    }
    if (v >= V_SET) { char c = g_setq[v - V_SET].sect[0]; return c == '@' ? "System" : c == '!' ? "Calculator" : "Settings"; }
    if (!strcmp(desktop_app_id(v), "trash")) return "File Manager";
    return "";
}
static void open_item(int v)
{
    chrome_leave_front();
    if (v >= V_FILE) { desktop_open_path(g_fres[v - V_FILE]); return; }
    if (v >= V_SET && g_setq[v - V_SET].sect[0] == '@') {
        extern void system_next(const char *tab);
        system_next(g_setq[v - V_SET].sect + 1); desktop_open_app("system"); return;
    }
    if (v >= V_SET && g_setq[v - V_SET].sect[0] == '!') { desktop_open_app(g_setq[v - V_SET].sect + 1); return; }
    if (v >= V_SET) { settings_next(g_setq[v - V_SET].sect); desktop_open_app("settings"); return; }
    if (!menu_hidden(v)) remember(desktop_app_id(v));
    desktop_open_app(desktop_app_id(v));
}

static void build(void)
{
    int n = desktop_app_count();
    g_nlist = 0;
    if (g_qn) {
        for (int i = 0; i < n && g_nlist < MAXL; i++)
            if ((contains(desktop_app_name(i), g_q) || (g_qn > 2 && (contains(desktop_app_id(i), g_q) || contains(app_words(desktop_app_id(i)), g_q)))))
                g_list[g_nlist++] = i;
        sort_az();
        /* the name starting with it first */
        for (int a = 1; a < g_nlist; a++) {
            int v = g_list[a];
            if (lc(desktop_app_name(v)[0]) != lc(g_q[0])) continue;
            int j = a; while (j > 0 && lc(desktop_app_name(g_list[j - 1])[0]) != lc(g_q[0])) { g_list[j] = g_list[j - 1]; j--; }
            g_list[j] = v;
        }
        if (g_qn >= 2)
            for (int i = 0; i < NSETQ && g_nlist < MAXL; i++)
                if (contains(g_setq[i].label, g_q) || contains(g_setq[i].words, g_q)) g_list[g_nlist++] = V_SET + i;
        /* files: looked for once typing pauses (see startmenu_run) */
        if (g_qn < 2) { g_nf = 0; g_fq[0] = 0; }
        else if (strcmp(g_fq, g_q)) { g_nf = 0; g_fwant = get_ticks(); }
        for (int i = 0; i < g_nf && g_nlist < MAXL; i++) g_list[g_nlist++] = V_FILE + i;
    } else if (g_cat == C_ALL) {
        for (int i = 0; i < n && g_nlist < MAXL; i++) if (!menu_hidden(i)) g_list[g_nlist++] = i;
        sort_az();
    } else if (g_cat == C_FAV) {
        for (int k = 0; k < desktop_fav_count() && g_nlist < MAXL; k++) {
            int r = desktop_fav_app(k);
            if (r >= 0) g_list[g_nlist++] = r;
        }
    } else if (g_cat == C_REC) {
        for (int k = 0; k < g_nrecent; k++) { int r = find_id(g_recent[k]); if (r >= 0) g_list[g_nlist++] = r; }
    } else {
        for (int i = 0; i < n && g_nlist < MAXL; i++) if (!menu_hidden(i) && desktop_app_cat(i) == g_cat - 3) g_list[g_nlist++] = i;
    }
    if (g_sel >= g_nlist) g_sel = g_nlist - 1;
    if (g_sel < 0) g_sel = 0;
}
static void keep_visible(void)
{
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + list_rows) g_top = g_sel - list_rows + 1;
    if (g_top > g_nlist - list_rows) g_top = g_nlist - list_rows;
    if (g_top < 0) g_top = 0;
}

static void remember(const char *id)
{
    int k, j = 0;
    char keep[8][16]; int nk = 0;
    for (k = 0; k < g_nrecent; k++) if (strcmp(g_recent[k], id)) { memcpy(keep[nk++], g_recent[k], 16); }
    strncpy(g_recent[0], id, 15); g_recent[0][15] = 0;
    for (k = 0; k < nk && j < 7; k++) memcpy(g_recent[++j], keep[k], 16);
    g_nrecent = j + 1;
}

/* the flyout: above the power button, right-aligned with the panel */
static void pwr_rect(int *x, int *y, int *w, int *h)
{
    *w = fp * 13; *h = NPWR * rh + fp;
    *x = P_x + P_w - pad / 2 - *w;
    *y = P_y + P_h - foot_h - *h - fp / 4;
}

/* ── painting ───────────────────────────────────────────────────────── */
static void sm_paint(int x0, int y0, int x1, int y1)
{
    uint32_t bg = panel_bg(), fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF), acc = wm_rgb(WMC_ACCENT);
    uint32_t edge = mixc(0xffffffu, bg, 40), field = mixc(0xffffffu, bg, 16);
    (void)x0; (void)y0; (void)x1; (void)y1;
    int r = fp / 2;
    px_round(P_x, P_y, P_w, P_h, r + 2, edge, wm_rgb(WMC_PANEL));
    px_round(P_x + 1, P_y + 1, P_w - 2, P_h - 2, r + 1, bg, edge);

    /* the search field */
    int sx = P_x + pad, sy = P_y + pad, sw = P_w - 2 * pad;
    px_round(sx, sy, sw, sb_h, sb_h / 2, g_qn ? mixc(0xffffffu, bg, 26) : field, bg);
    int isz = px_icon_size(sb_h * 2 / 3);
    px_icon(sx + sb_h / 3, sy + (sb_h - isz) / 2, wm_icon_find("_search"), isz, g_qn ? mixc(0xffffffu, bg, 26) : field);
    {
        int tx = sx + sb_h / 3 + isz + fp / 2, ty = sy + (sb_h - px_text_h(fp, 0)) / 2;
        uint32_t fb = g_qn ? mixc(0xffffffu, bg, 26) : field;
        if (g_qn) {
            int w = px_text(tx, ty, g_q, fp, 0, fg, fb, sw - (tx - sx) - fp);
            px_fill(tx + w + 1, ty, 2, px_text_h(fp, 0), acc);        /* the caret */
        } else px_text(tx, ty, "Search apps, settings and files", fp, 0, dim, fb, 0);
    }

    /* the categories */
    int cy = P_y + pad + sb_h + pad;
    int cisz = px_icon_size(rh * 3 / 5);
    for (int r = 0, c; (c = cat_at(r)) >= 0; r++) {
        int ry = cy + r * rh;
        if (ry + rh > P_y + P_h - foot_h) break;
        int on = !g_qn && c == g_cat, hov = c == g_hcat;
        uint32_t b = bg, t = on ? fg : dim;
        if (on) b = g_focus ? acc : mixc(0xffffffu, bg, 28);
        else if (hov) b = mixc(0xffffffu, bg, 16);
        if (on && g_focus) t = 0xffffffu;
        if (b != bg) px_round(P_x + pad / 2, ry, catw, rh - 2, fp / 3, b, bg);
        px_icon(P_x + pad / 2 + fp / 2, ry + (rh - 2 - cisz) / 2, wm_icon_find(cat_icon[c]), cisz, b);
        px_text(P_x + pad / 2 + fp / 2 + cisz + fp / 2, ry + (rh - 2 - px_text_h(fp, 0)) / 2, cat_name[c],
                fp, on, t, b, catw - cisz - fp * 2);
    }
    px_fill(list_x - pad / 4 - 1, cy, 1, P_y + P_h - foot_h - cy - pad / 2, edge);

    /* the list's heading */
    {
        char hd[48], num[8];
        const char *h = g_qn ? "Results" : cat_name[g_cat];
        int n = g_nlist, k = 0;
        while (*h && k < 40) hd[k++] = *h++;
        hd[k] = 0;
        px_text(list_x + fp / 2, cy + (rh - px_text_h(fp, 1)) / 2, hd, fp, 1, fg, bg, list_w - fp * 4);
        k = 0;
        if (n >= 10) num[k++] = (char)('0' + n / 10);
        num[k++] = (char)('0' + n % 10); num[k] = 0;
        px_text(list_x + list_w - fp - px_text_w(num, fp, 0), cy + (rh - px_text_h(fp, 0)) / 2, num, fp, 0, dim, bg, 0);
    }

    /* the list */
    int lisz = px_icon_size(rh * 4 / 5);
    for (int k = 0; k < list_rows; k++) {
        int i = g_top + k, ry = list_y + k * rh;
        if (i >= g_nlist) break;
        int sel = i == g_sel, hov = i == g_hrow;
        uint32_t b = bg, t = fg;
        if (sel) { b = g_focus ? mixc(0xffffffu, bg, 28) : acc; t = g_focus ? fg : 0xffffffu; }
        else if (hov) b = mixc(0xffffffu, bg, 16);
        if (b != bg) px_round(list_x, ry, list_w - fp / 2, rh - 2, fp / 3, b, bg);
        int v = g_list[i];
        const char *id = it_id(v);
        px_icon(list_x + fp / 2, ry + (rh - 2 - lisz) / 2, it_icon(v), lisz, b);
        int tx = list_x + fp / 2 + lisz + fp * 3 / 4;
        char wb[48]; const char *wh = it_where(v, wb);
        int ww = *wh ? px_text_w(wh, fp * 3 / 4 + 1, 0) : 0;
        if (ww > list_w / 2) ww = list_w / 2;
        int w = px_text(tx, ry + (rh - 2 - px_text_h(fp, 0)) / 2, it_name(v), fp, 0, t, b,
                        list_w - (tx - list_x) - fp * 3 - ww);
        if (*wh) px_text(list_x + list_w - fp * 3 / 2 - ww, ry + (rh - 2 - px_text_h(fp * 3 / 4 + 1, 0)) / 2, wh, fp * 3 / 4 + 1, 0,
                         sel && !g_focus ? 0xffffffu : dim, b, ww);
        if (v < V_SET && desktop_app_pinned(id, 1))
            px_icon(tx + w + fp / 2, ry + (rh - 2 - px_icon_size(fp)) / 2, wm_icon_find("_star"), px_icon_size(fp), b);
    }
    if (!g_nlist) {
        const char *m = g_qn ? "Nothing matches that" : (g_cat == C_FAV ? "Nothing in Favourites yet -- Ctrl+F adds one"
                                                     : g_cat == C_REC ? "Apps you open show up here" : "Nothing here");
        px_text(list_x + fp / 2, list_y + rh / 2, m, fp, 0, dim, bg, list_w - fp);
    }
    /* the scrollbar, when the list is longer than the panel */
    if (g_nlist > list_rows) {
        int tx = list_x + list_w - fp / 3, th = list_rows * rh;
        int kh = th * list_rows / g_nlist, ky = list_y + th * g_top / g_nlist;
        if (kh < fp) kh = fp;
        px_round(tx, list_y, fp / 4 + 1, th, fp / 8 + 1, mixc(0xffffffu, bg, 14), bg);
        px_round(tx, ky, fp / 4 + 1, kh, fp / 8 + 1, mixc(0xffffffu, bg, 80), bg);
    }

    /* the foot: who is signed in, lock and power */
    int fy = P_y + P_h - foot_h;
    px_fill(P_x + pad / 2, fy, P_w - pad, 1, edge);
    int uisz = px_icon_size(foot_h / 2);
    px_icon(P_x + pad, fy + (foot_h - uisz) / 2, wm_icon_find("_user"), uisz, bg);
    px_text(P_x + pad + uisz + fp / 2, fy + (foot_h - px_text_h(fp, 1)) / 2, current_username(), fp, 1, fg, bg, P_w / 3);
    px_text(P_x + P_w / 2 - px_text_w("Right-click to pin  Ctrl+D/T/F", fp * 3 / 4, 0) / 2 + fp * 2,
            fy + (foot_h - px_text_h(fp * 3 / 4, 0)) / 2, "Right-click to pin  Ctrl+D/T/F", fp * 3 / 4, 0, dim, bg, 0);
    for (int k = 0; k < 2; k++) {
        int bw = foot_h - fp / 2, bx = P_x + P_w - pad - (2 - k) * (bw + fp / 4), by = fy + fp / 4;
        uint32_t b = g_hbtn == k + 1 ? mixc(0xffffffu, bg, 22) : bg;
        if (b != bg) px_round(bx, by, bw, bw, fp / 3, b, bg);
        int bs = px_icon_size(bw * 2 / 3);
        px_icon(bx + (bw - bs) / 2, by + (bw - bs) / 2, wm_icon_find(k ? "power" : "_lock"), bs, b);
    }

    if (g_pwr) {
        int x, y, w, h;
        pwr_rect(&x, &y, &w, &h);
        uint32_t fbg = mixc(0xffffffu, bg, 12);
        px_round(x - 1, y - 1, w + 2, h + 2, fp / 2 + 1, edge, bg);
        px_round(x, y, w, h, fp / 2, fbg, edge);
        int isz2 = px_icon_size(rh * 5 / 8);
        for (int k = 0; k < NPWR; k++) {
            int ry = y + fp / 2 + k * rh;
            uint32_t b = fbg;
            if (k == g_pwsel) b = acc;
            else if (k == g_pwh) b = mixc(0xffffffu, fbg, 18);
            if (b != fbg) px_round(x + fp / 3, ry, w - fp * 2 / 3, rh - 2, fp / 3, b, fbg);
            px_icon(x + fp, ry + (rh - 2 - isz2) / 2, wm_icon_find(pwr_icon[k]), isz2, b);
            px_text(x + fp + isz2 + fp * 3 / 4, ry + (rh - 2 - px_text_h(fp, 0)) / 2, pwr_name[k], fp, 0,
                    k == g_pwsel ? 0xffffffu : fg, b, w - isz2 - fp * 3);
        }
    }
}

/* Restart / Shut down: the screen says so, in pixels, then it happens */
static const char *g_bye;
static void bye_paint(int x0, int y0, int x1, int y1)
{
    (void)x0; (void)y0; (void)x1; (void)y1;
    int W = vga_screen_w(), H = vga_screen_h(), f = vga_wm_font_px() * 3 / 2;
    px_fill(0, 0, W, H, wm_rgb(WMC_PANEL));
    int isz = px_icon_size(f * 3);
    px_icon((W - isz) / 2, H / 2 - isz - f, wm_icon_find(g_bye[0] == 'R' ? "_restart" : "power"), isz, wm_rgb(WMC_PANEL));
    px_text((W - px_text_w(g_bye, f, 1)) / 2, H / 2, g_bye, f, 1, wm_rgb(WMC_TEXT), wm_rgb(WMC_PANEL), 0);
}
static void power_do(int k)
{
    if (k <= 1) { desktop_lock_screen(); return; }   /* Lock, Switch user: the sign-in screen */
    if (k == 2) {                                    /* v0.9.18: Sleep (shell/powermgr.c) */
        extern void powermgr_sleep(const char *why);
        powermgr_sleep("Start > Sleep");
        return;
    }
    k--;                                             /* 2 Restart, 3 Shut down, as before */
    g_bye = k == 2 ? "Restarting HavenDOS..." : "Shutting down HavenDOS...";
    vga_wm_set_popup(0, 0, vga_screen_w(), vga_screen_h(), bye_paint);
    kpoll_sleep_ms(700);
    if (k == 2) machine_reset(); else machine_poweroff();
    vga_wm_set_popup(0, 0, 0, 0, 0);           /* it did not: back to the desktop */
    toast_info(k == 2 ? "This machine did not restart" : "This machine did not switch off");
}

/* v0.9.19.3: the same choices on their own, in the middle of the screen,
   for "Power" opened from a pin or a search (it is no longer an app) */
extern int pxmenu_run(int x, int y, const char *title, const char *const *items, int n);
void startmenu_power_menu(void)
{
    int k = pxmenu_run(vga_screen_w() / 2 - 90, vga_screen_h() / 3, "Power", pwr_name, NPWR);
    if (k >= 0) power_do(k);
}

static void repaint(void){ vga_wm_repaint_popup(P_x - 2, P_y - 2, P_x + P_w + 2, P_y + P_h + 2); }

/* v0.9.8.1: what the pointer lights or unlights is repainted alone -- a
   row, a category, a button -- not the whole menu for every pixel it
   moves (in QEMU that was seconds a frame, and the pointer seemed stuck) */
static int g_dx0, g_dy0, g_dx1, g_dy1, g_dirty_part;
static void dirty_add(int x, int y, int w, int h)
{
    if (!g_dirty_part) { g_dx0 = x; g_dy0 = y; g_dx1 = x + w; g_dy1 = y + h; g_dirty_part = 1; return; }
    if (x < g_dx0) g_dx0 = x;
    if (y < g_dy0) g_dy0 = y;
    if (x + w > g_dx1) g_dx1 = x + w;
    if (y + h > g_dy1) g_dy1 = y + h;
}
static void dirty_row(int i)
{
    if (i < g_top || i >= g_top + list_rows) return;
    dirty_add(list_x, list_y + (i - g_top) * rh, list_w, rh);
}
static void dirty_cat(int c)
{
    if (c < 0) return;
    dirty_add(P_x + pad / 2, P_y + pad + sb_h + pad + c * rh, catw, rh);
}
static void dirty_btns(void)
{
    dirty_add(P_x + P_w / 2, P_y + P_h - foot_h, P_w / 2, foot_h);
}

/* what is under (x,y): 1 a list row (*i), 2 a category (*i), 3 lock, 4 power, 5 the panel, 0 outside */
static int sm_hit(int x, int y, int *i)
{
    if (g_pwr) {                                  /* 6: a flyout item (*i) */
        int fx, fy2, fw, fh;
        pwr_rect(&fx, &fy2, &fw, &fh);
        if (x >= fx && x < fx + fw && y >= fy2 && y < fy2 + fh) {
            int k = (y - fy2 - fp / 2) / rh;
            if (y >= fy2 + fp / 2 && k >= 0 && k < NPWR) { *i = k; return 6; }
            return 5;
        }
    }
    if (x < P_x || y < P_y || x >= P_x + P_w || y >= P_y + P_h) return 0;
    int cy = P_y + pad + sb_h + pad, fy = P_y + P_h - foot_h;
    if (y >= fy) {
        for (int k = 0; k < 2; k++) {
            int bw = foot_h - fp / 2, bx = P_x + P_w - pad - (2 - k) * (bw + fp / 4);
            if (x >= bx && x < bx + bw) return 3 + k;
        }
        return 5;
    }
    if (x < list_x - pad / 4 && y >= cy) {
        int c = (y - cy) / rh;
        c = c >= 0 ? cat_at(c) : -1;
        if (c >= 0) { *i = c; return 2; }
        return 5;
    }
    if (x >= list_x && y >= list_y && y < list_y + list_rows * rh) {
        int r = g_top + (y - list_y) / rh;
        if (r < g_nlist) { *i = r; return 1; }
    }
    return 5;
}


/* v0.9.20: where the click landed that closed a flyout, for shell/chrome.c:
   on another taskbar button it opens that one at once. */
static int g_out_x = -1, g_out_y;
int flyout_outside(int *x, int *y)
{
    if (g_out_x < 0) return 0;
    *x = g_out_x; *y = g_out_y; g_out_x = -1;
    return 1;
}

void startmenu_run(void)
{
    int done = 0, launch = -1, lock = 0, pwr = -1, mx = -1, my = -1, lx = -2, ly = -2;
    if (!vga_wm_on()) return;
    wm_busy(1);
    geometry();
    g_qn = 0; g_q[0] = 0; g_fq[0] = 0; g_nf = 0; g_fwant = 0; g_focus = 0; g_sel = 0; g_top = 0; g_hrow = g_hcat = -1; g_hbtn = 0; g_dirty_part = 0;
    g_pwr = 0; g_pwh = -1;
    if (g_cat == C_REC && !g_nrecent) g_cat = C_ALL;
    build();
    mouse_take_wm_clicks(0, 0);                   /* the click that opened it */
    vga_wm_set_popup(P_x, P_y, P_w, P_h, sm_paint);
    while (!done) {
        int k = keyboard_getchar(), dirty = 0, i = -1, what;
        if (k == -1 && g_qn >= 2 && g_fwant && get_ticks() - g_fwant >= 25u) {
            g_fwant = 0;
            g_nf = desktop_find_files(g_q, g_fres, 8);
            strcpy(g_fq, g_q);
            if (g_nf) { int keep = g_sel; build(); g_sel = keep; dirty = 1; }
        }
        wm_pointer_update();
        mouse_get_px(&mx, &my);
        if (mx != lx || my != ly) {
            lx = mx; ly = my;
            what = sm_hit(mx, my, &i);
            int hr = what == 1 ? i : -1, hc = what == 2 ? i : -1, hb = what == 3 ? 1 : what == 4 ? 2 : 0;
            if (hr != g_hrow) { dirty_row(g_hrow); dirty_row(hr); g_hrow = hr; }
            if (hc != g_hcat) { dirty_cat(g_hcat); dirty_cat(hc); g_hcat = hc; }
            if (hb != g_hbtn) { dirty_btns(); g_hbtn = hb; }
            if (g_pwr) { int ph = what == 6 ? i : -1; if (ph != g_pwh) { int a, b, w, h; pwr_rect(&a, &b, &w, &h); dirty_add(a, b, w, h); g_pwh = ph; } }
        }
        {
            int w = mouse_get_wheel();
            if (w) { g_top -= 3 * w; if (g_top > g_nlist - list_rows) g_top = g_nlist - list_rows; if (g_top < 0) g_top = 0; dirty = 1; }
        }
        int cx, cy, c = mouse_take_wm_clicks(&cx, &cy);
        if (c & 1) {
            what = sm_hit(cx, cy, &i);
            if (g_pwr && what != 6 && what != 4) { g_pwr = 0; dirty = 1; if (what) what = -1; }
            if (what == -1) ;                                     /* it closed the flyout */
            else if (what == 6) { pwr = i; done = 1; }
            else if (what == 0) { g_out_x = cx; g_out_y = cy; done = 1; }   /* outside: close */
            else if (what == 1) { launch = g_list[i]; done = 1; }
            else if (what == 2) { g_cat = i; g_qn = 0; g_q[0] = 0; g_sel = 0; g_top = 0; build(); dirty = 1; }
            else if (what == 3) { lock = 1; done = 1; }
            else if (what == 4) { g_pwr = !g_pwr; g_pwsel = 4; g_pwh = -1; dirty = 1; }
        } else if (c) {
            what = sm_hit(cx, cy, &i);
            if (what == 0) done = 1;
            else if (what == 1 && (c & 2) && g_list[i] >= V_SET) { launch = g_list[i]; done = 1; }
            else if (what == 1 && (c & 2)) {
                /* v0.9.10: right-click an app -- open it, or pin it to the
                   desktop, the taskbar, Favourites (Kyan: "pinning stuff to
                   task bar can't be done"; it was Ctrl+D/Ctrl+F, keys only,
                   and the taskbar not at all) */
                extern int pxmenu_run(int x, int y, const char *title, const char *const *items, int n);
                extern int desktop_app_pinned(const char *id, int fav);
                extern int desktop_tb_pinned(const char *id);
                extern int desktop_tb_pin_toggle(const char *id);
                const char *id = desktop_app_id(g_list[i]);
                const char *items[4];
                items[0] = "Open";
                items[1] = desktop_app_pinned(id, 0) ? "Remove from the desktop" : "Pin to the desktop";
                items[2] = desktop_tb_pinned(id) ? "Unpin from the taskbar" : "Pin to the taskbar";
                items[3] = desktop_app_pinned(id, 1) ? "Remove from Favourites" : "Add to Favourites";
                g_sel = i;
                int m = pxmenu_run(cx + 2, cy + 2, desktop_app_name(g_list[i]), items, 4);
                if (m == 0) { launch = g_list[i]; done = 1; }
                else if (m == 1) {
                    int r = desktop_app_pin_toggle(id, 0);
                    toast_info(r > 0 ? "Pinned to the desktop" : r == 0 ? "Taken off the desktop" : "The desktop is full");
                } else if (m == 2) {
                    int r = desktop_tb_pin_toggle(id);
                    toast_info(r > 0 ? "Pinned to the taskbar" : r == 0 ? "Unpinned from the taskbar" : "The taskbar holds 8 pins -- unpin one first");
                } else if (m == 3) {
                    int r = desktop_app_pin_toggle(id, 1);
                    toast_info(r > 0 ? "Added to Favourites" : r == 0 ? "Taken out of Favourites" : "Favourites is full");
                    if (g_cat == C_FAV) build();
                }
                dirty = 1;
            }
        }
        if (k != -1 && g_pwr) {
            dirty = 1;
            if (k == 27) g_pwr = 0;
            else if (k == 0x148) { if (g_pwsel > 0) g_pwsel--; }
            else if (k == 0x150) { if (g_pwsel < NPWR - 1) g_pwsel++; }
            else if (k == '\n' || k == '\r') { pwr = g_pwsel; done = 1; }
            else if (k == KEY_SUPER) done = 1;
            k = -2;                                   /* taken */
        }
        if (k >= 0 || k < -2) {
            dirty = 1;
            if (k == 27) { if (g_qn) { g_qn = 0; g_q[0] = 0; g_sel = 0; g_top = 0; build(); } else done = 1; }
            else if (k == KEY_SUPER) done = 1;
            else if (k == '\n' || k == '\r') { if (g_focus) { g_focus = 0; } else if (g_nlist) { launch = g_list[g_sel]; done = 1; } }
            else if (k == 0x148) { if (g_focus) { int nc = cat_step(g_cat, -1); if (nc != g_cat) { g_cat = nc; g_sel = 0; g_top = 0; build(); } } else if (g_sel > 0) g_sel--; }
            else if (k == 0x150) { if (g_focus) { int nc = cat_step(g_cat, 1); if (nc != g_cat) { g_cat = nc; g_sel = 0; g_top = 0; build(); } } else if (g_sel < g_nlist - 1) g_sel++; }
            else if (k == 0x14B) { if (!g_qn) g_focus = 1; }
            else if (k == 0x14D || k == '\t') { g_focus = !g_focus && k == '\t' && !g_qn ? 1 : 0; }
            else if (k == 0x149) { g_sel -= list_rows; if (g_sel < 0) g_sel = 0; }
            else if (k == 0x151) { g_sel += list_rows; if (g_sel > g_nlist - 1) g_sel = g_nlist - 1; }
            else if (k == 0x147) g_sel = 0;
            else if (k == 0x14F) g_sel = g_nlist - 1;
            else if (k == 8) { if (g_qn) { g_q[--g_qn] = 0; g_sel = 0; g_top = 0; build(); } }
            else if ((k == 4 || (kbd_ctrl() && (k == 'd' || k == 'D'))) && g_nlist && g_list[g_sel] < V_SET) {
                int r = desktop_app_pin_toggle(desktop_app_id(g_list[g_sel]), 0);
                toast_info(r > 0 ? "Put on the desktop" : r == 0 ? "Taken off the desktop" : "The desktop is full");
            }
            else if ((k == 20 || (kbd_ctrl() && (k == 't' || k == 'T'))) && g_nlist && g_list[g_sel] < V_SET) {     /* v0.9.10 */
                extern int desktop_tb_pin_toggle(const char *id);
                int r = desktop_tb_pin_toggle(desktop_app_id(g_list[g_sel]));
                toast_info(r > 0 ? "Pinned to the taskbar" : r == 0 ? "Unpinned from the taskbar" : "The taskbar holds 8 pins -- unpin one first");
            }
            else if ((k == 6 || (kbd_ctrl() && (k == 'f' || k == 'F'))) && g_nlist && g_list[g_sel] < V_SET) {
                int r = desktop_app_pin_toggle(desktop_app_id(g_list[g_sel]), 1);
                toast_info(r > 0 ? "Added to Favourites" : r == 0 ? "Taken out of Favourites" : "Favourites is full");
                if (g_cat == C_FAV) build();
            }
            else if (k >= 32 && k < 127 && g_qn < (int)sizeof g_q - 1) {
                g_q[g_qn++] = (char)k; g_q[g_qn] = 0; g_focus = 0; g_sel = 0; g_top = 0; build();
            }
            if (g_sel < 0) g_sel = 0;
            keep_visible();
        }
        if (dirty) { repaint(); g_dirty_part = 0; }
        else if (g_dirty_part) { vga_wm_repaint_popup(g_dx0, g_dy0, g_dx1, g_dy1); g_dirty_part = 0; }
        if (k == -1 && !c) kpoll_sleep_ms(10);
    }
    g_pwr = 0;
    vga_wm_set_popup(0, 0, 0, 0, 0);
    wm_busy(0);
    if (launch >= 0) open_item(launch);
    else if (lock) desktop_lock_screen();
    else if (pwr >= 0) power_do(pwr);
}

/* ── v0.9.8.2: the bell's flyout ──────────────────────────────────────
   The bell opened the "Notifications" app, in a window, its 80x25 drawer
   laid out for the desktop and so standing at the right of the window
   (Kyan's photo: "Why are those apps???"). Now it is a panel above the
   bell, like the Start menu above Start: newest first, "Clear all" in its
   header, closed by Esc, the bell, or a click anywhere else. */
extern int         notif_get_count(void);
extern const char *notif_msg(int i);
extern void        notif_read_all(void);
extern void        notif_clear_all(void);
extern void        notif_seed(void);

/* ═══ v0.9.15: THE CLOCK'S CALENDAR AND THE QUICK PANEL ═══════════════════
   Kyan, 7 Dec: the clock is "time and date ... a flyout when pressed", and
   "RAM free / up" left the desktop for something you tap. Both are panels
   above the taskbar like the notifications one: Esc, the same button or a
   click anywhere else closes them. */
extern void     rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s);
extern void     rtc_get_date(uint8_t *d, uint8_t *mo, uint16_t *yr);
extern uint32_t get_ticks(void);
extern uint32_t pmm_free_blocks(void);
extern uint32_t pmm_total_blocks(void);
extern int      cpu_busy_pct(void);
extern const char *sys_volume_space(uint32_t *total_kb, uint32_t *free_kb);
extern int      mouse_buttons_raw(void);
#include "../include/backlight.h"

static int F_x, F_y, F_w, F_h;
static void fly_frame(uint32_t *bgp)
{
    uint32_t bg = panel_bg(), edge = mixc(0xffffffu, bg, 40);
    px_round(F_x, F_y, F_w, F_h, fp / 2 + 2, edge, wm_rgb(WMC_PANEL));
    px_round(F_x + 1, F_y + 1, F_w - 2, F_h - 2, fp / 2 + 1, bg, edge);
    *bgp = bg;
}
static void fly_place(int w, int h)
{
    int rx0, rx1, H = vga_screen_h(), bh = vga_wm_bar_h();
    vga_wm_reach(&rx0, &rx1);
    fp = vga_wm_font_px(); pad = fp;
    F_w = w; if (F_w > rx1 - rx0 - 2 * pad) F_w = rx1 - rx0 - 2 * pad;
    F_h = h; if (F_h > H - bh - 2 * pad) F_h = H - bh - 2 * pad;
    F_x = rx1 - pad / 2 - F_w; F_y = H - bh - pad / 2 - F_h;
}
static void num(char *b, uint32_t v)
{
    char t[12]; int n = 0, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) b[k++] = t[--n];
    b[k] = 0;
}
static void two2(char *b, int v){ b[0] = (char)('0' + v / 10 % 10); b[1] = (char)('0' + v % 10); b[2] = 0; }

/* ── the notifications, over the calendar ─────────────────────────────
   v0.9.20, Kyan: "notifications should open when u click time and date".
   Newest first, as many as the screen has room for. */
static int N_h, N_hd, N_rows, N_clr_x, N_clr_w, g_nhov;
static void nf_measure(void)
{
    int n = notif_get_count(), room = vga_screen_h() - vga_wm_bar_h() - 2 * pad - fp * 24;
    rh = fp * 2 + fp / 2; N_hd = fp * 3;
    N_rows = n < 1 ? 1 : n > 5 ? 5 : n;
    while (N_rows > 1 && N_hd + N_rows * rh + pad / 2 > room) N_rows--;
    N_h = N_hd + N_rows * rh + pad / 2;
}
static void nf_section(uint32_t bg)
{
    uint32_t fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF);
    uint32_t edge = mixc(0xffffffu, bg, 40), card = mixc(0xffffffu, bg, 10);
    int n = notif_get_count(), y = F_y + N_hd;
    px_text(F_x + pad, F_y + (N_hd - px_text_h(fp, 1)) / 2, "Notifications", fp, 1, fg, bg, F_w / 2);
    N_clr_w = px_text_w("Clear all", fp, 0) + fp; N_clr_x = F_x + F_w - pad / 2 - N_clr_w;
    if (n) {
        uint32_t b = g_nhov ? mixc(0xffffffu, bg, 22) : bg;
        if (b != bg) px_round(N_clr_x, F_y + fp / 2, N_clr_w, N_hd - fp, fp / 3, b, bg);
        px_text(N_clr_x + fp / 2, F_y + (N_hd - px_text_h(fp, 0)) / 2, "Clear all", fp, 0, dim, b, 0);
    } else px_text(F_x + pad, y + (rh - px_text_h(fp, 0)) / 2, "Nothing new", fp, 0, dim, bg, 0);
    int isz = px_icon_size(rh * 5 / 8), left = N_rows;
    for (int i = n - 1; i >= 0 && left > 0; i--, left--, y += rh) {
        px_round(F_x + pad / 2, y + 2, F_w - pad, rh - 4, fp / 3, card, bg);
        px_icon(F_x + pad, y + (rh - isz) / 2, wm_icon_find("_bell"), isz, card);
        px_text(F_x + pad + isz + fp * 3 / 4, y + (rh - px_text_h(fp, 0)) / 2, notif_msg(i), fp, 0, fg, card,
                F_w - pad * 2 - isz - fp);
    }
    px_fill(F_x + pad / 2, F_y + N_h - 1, F_w - pad, 1, edge);
}

/* ── an alarm rings ────────────────────────────────────────────────────
   v0.9.21, for shell/alarms.c: Stop and Snooze over whatever is on the
   screen. Someone may be typing when it comes, so for a second no key
   counts, and after that only Enter, Esc and S do. */
static const char *A_when, *A_name; static int A_timer, A_hov, A_b1x, A_b2x, A_by, A_bw, A_bh;
static void alarm_btn(int x, const char *t, int main, int hov, uint32_t bg)
{
    uint32_t c = main ? wm_rgb(WMC_ACCENT) : mixc(0xffffffu, bg, 40);
    if (hov) c = mixc(0xffffffu, c, 40);
    px_round(x, A_by, A_bw, A_bh, A_bh / 2, c, bg);
    px_text(x + (A_bw - px_text_w(t, fp, 1)) / 2, A_by + (A_bh - px_text_h(fp, 1)) / 2, t, fp, 1, main ? 0xffffffu : wm_rgb(WMC_TEXT), c, A_bw);
}
static void alarm_paint(int x0, int y0, int x1, int y1)
{
    uint32_t bg, fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF);
    (void)x0; (void)y0; (void)x1; (void)y1;
    fly_frame(&bg);
    int big = fp * 3, y = F_y + pad, isz = px_icon_size(fp * 5 / 2);
    px_icon(F_x + (F_w - isz) / 2, y, wm_icon_find("_bell"), isz, bg);
    y += isz + pad / 2;
    px_text(F_x + (F_w - px_text_w(A_when, big, 1)) / 2, y, A_when, big, 1, fg, bg, 0);
    y += px_text_h(big, 1) + fp / 4;
    int w = px_text_w(A_name, fp, 0); if (w > F_w - 2 * pad) w = F_w - 2 * pad;
    px_text(F_x + (F_w - w) / 2, y, A_name, fp, 0, dim, bg, F_w - 2 * pad);
    if (!A_timer) alarm_btn(A_b1x, "Snooze 5 min", 0, A_hov == 1, bg);
    alarm_btn(A_b2x, "Stop", 1, A_hov == 2, bg);
}
/* ── HavenDefender says something ──────────────────────────────────────
   v0.9.21.6, for shell/defender.c: what it stopped, or a question about a
   file, over whatever is on the screen. As with an alarm, no key counts in
   the first second. 1: the first button, 0: the second, Esc or Enter. */
static const char *D_t, *D_a, *D_b, *D_c, *D_yes, *D_no;
static int D_bad, D_ch, D_sel;                           /* D_sel: 1 or 2 has the keys, 0 before Tab */
static int panel_wrap(int x, int y, const char *s, int w, int lines, uint32_t c, uint32_t bg, int draw)
{
    int y0 = y, lh = px_text_h(fp, 0) + 2;
    while (*s && lines-- > 0) {
        char l[160]; int n = 0, cut = 0;
        while (s[n] && n < 159) { l[n] = s[n]; l[n + 1] = 0; n++; if (px_text_w(l, fp, 0) > w) { n--; break; } if (!s[n] || s[n] == ' ') cut = n; }
        if (!cut) cut = n ? n : 1;
        memcpy(l, s, (size_t)cut); l[cut] = 0;
        if (draw) px_text(x, y, l, fp, 0, c, bg, w);
        y += lh; s += cut; while (*s == ' ') s++;
    }
    return y - y0;
}
static void shield_paint(int x0, int y0, int x1, int y1)
{
    uint32_t bg, fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF);
    (void)x0; (void)y0; (void)x1; (void)y1;
    fly_frame(&bg);
    int isz = px_icon_size(fp * 3), x = F_x + pad + isz + pad, w = F_w - isz - 3 * pad, y = F_y + pad;
    px_icon(F_x + pad, y, wm_icon_find("defender"), isz, bg);
    px_text(x, y, D_t, fp + 4, 1, D_bad ? mixc(0xff453au, fg, 200) : fg, bg, w); y += px_text_h(fp + 4, 1) + fp / 2;
    px_text(x, y, D_a, fp, 1, fg, bg, w); y += px_text_h(fp, 1) + 2;
    y += panel_wrap(x, y, D_b, w, 2, fg, bg, 1) + 2;
    panel_wrap(x, y, D_c, w, 4, dim, bg, 1);
    alarm_btn(A_b1x, D_yes, 0, A_hov == 1 || D_sel == 1, bg);
    alarm_btn(A_b2x, D_no, 1, A_hov == 2 || D_sel == 2, bg);
}
int shield_panel_run(const char *title, const char *a, const char *b, const char *c, const char *yes, const char *no, int bad)
{
    int r = -1; uint32_t t0 = get_ticks();
    wm_busy(1);
    D_t = title; D_a = a; D_b = b; D_c = c; D_yes = yes; D_no = no; D_bad = bad; A_hov = 0; D_sel = 0;
    fp = vga_wm_font_px(); pad = fp;
    int w = fp * 32, isz = px_icon_size(fp * 3), tw = w - isz - 3 * pad;
    D_ch = px_text_h(fp + 4, 1) + fp / 2 + px_text_h(fp, 1) + 4 + panel_wrap(0, 0, b, tw, 2, 0, 0, 0) + panel_wrap(0, 0, c, tw, 4, 0, 0, 0);
    if (D_ch < isz) D_ch = isz;
    A_bh = fp * 5 / 2;
    fly_place(w, pad + D_ch + pad + A_bh + pad);
    { int l, q; vga_wm_reach(&l, &q); F_x = (l + q - F_w) / 2; F_y = pad * 2; }
    A_by = F_y + F_h - pad - A_bh;
    A_bw = (F_w - 3 * pad) / 2;
    A_b1x = F_x + pad; A_b2x = A_b1x + A_bw + pad;
    mouse_take_wm_clicks(0, 0);
    vga_wm_set_popup(F_x, F_y, F_w, F_h, shield_paint);
    while (r < 0) {
        int k = keyboard_getchar(), cx, cy, mx, my, hov;
        wm_pointer_update();
        mouse_get_px(&mx, &my);
        hov = my < A_by || my >= A_by + A_bh ? 0 : mx >= A_b2x && mx < A_b2x + A_bw ? 2 : mx >= A_b1x && mx < A_b1x + A_bw ? 1 : 0;
        if (hov != A_hov) { A_hov = hov; vga_wm_repaint_popup(F_x, A_by, F_x + F_w, A_by + A_bh); }
        if ((mouse_take_wm_clicks(&cx, &cy) & 1) && cy >= A_by && cy < A_by + A_bh) {
            if (cx >= A_b2x && cx < A_b2x + A_bw) r = 0;
            else if (cx >= A_b1x && cx < A_b1x + A_bw) r = 1;
        }
        /* Tab or an arrow goes to the other button; Enter alone and Esc are the careful answer */
        if (k == '\t' || k == KEY_LEFT || k == KEY_RIGHT) { D_sel = D_sel == 1 ? 2 : 1; vga_wm_repaint_popup(F_x, A_by, F_x + F_w, A_by + A_bh); }
        if (get_ticks() - t0 > 100u && (k == '\n' || k == '\r' || k == 27)) r = k != 27 && D_sel == 1;
        if (k == -1) kpoll_sleep_ms(20);
    }
    vga_wm_set_popup(0, 0, 0, 0, 0);
    wm_busy(0);
    return r;
}
int alarm_panel_run(const char *when, const char *name, int timer)
{
    extern int alarms_ringing(void);
    int r = -1; uint32_t t0 = get_ticks();
    wm_busy(1);
    A_when = when; A_name = name[0] ? name : "Alarm"; A_timer = timer; A_hov = 0;
    fp = vga_wm_font_px(); pad = fp;
    int isz = px_icon_size(fp * 5 / 2);
    fly_place(fp * 22, pad + isz + pad / 2 + px_text_h(fp * 3, 1) + fp / 4 + px_text_h(fp, 0) + pad + fp * 5 / 2 + pad);
    { int a, b; vga_wm_reach(&a, &b); F_x = (a + b - F_w) / 2; F_y = pad * 2; }
    A_bh = fp * 5 / 2; A_by = F_y + F_h - pad - A_bh;
    A_bw = timer ? F_w - 2 * pad : (F_w - 3 * pad) / 2;
    A_b1x = F_x + pad; A_b2x = timer ? A_b1x : A_b1x + A_bw + pad;
    mouse_take_wm_clicks(0, 0);
    vga_wm_set_popup(F_x, F_y, F_w, F_h, alarm_paint);
    while (r < 0 && alarms_ringing()) {
        int k = keyboard_getchar(), cx, cy, mx, my, hov;
        wm_pointer_update();
        mouse_get_px(&mx, &my);
        hov = my < A_by || my >= A_by + A_bh ? 0 : mx >= A_b2x && mx < A_b2x + A_bw ? 2 : !timer && mx >= A_b1x && mx < A_b1x + A_bw ? 1 : 0;
        if (hov != A_hov) { A_hov = hov; vga_wm_repaint_popup(F_x, A_by, F_x + F_w, A_by + A_bh); }
        if ((mouse_take_wm_clicks(&cx, &cy) & 1) && cy >= A_by && cy < A_by + A_bh) {
            if (cx >= A_b2x && cx < A_b2x + A_bw) r = 0;
            else if (!timer && cx >= A_b1x && cx < A_b1x + A_bw) r = 1;
        }
        if (get_ticks() - t0 > 100u) {
            if (k == '\n' || k == '\r' || k == 27) r = 0;
            if ((k == 's' || k == 'S') && !timer) r = 1;
        }
        if (k == -1) kpoll_sleep_ms(20);
    }
    vga_wm_set_popup(0, 0, 0, 0, 0);
    wm_busy(0);
    return r > 0;
}

/* ── the calendar ──────────────────────────────────────────────────── */
static int C_mo, C_yr, C_cell, C_gx, C_gy, C_prev_x, C_next_x, C_nav_y, C_nav_s;
static const char *const MON[12] = { "January","February","March","April","May","June",
    "July","August","September","October","November","December" };
static const char *const DOW[7] = { "Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday" };

static int dow_mon0(int d, int m, int y)        /* 0 = Monday (Sakamoto) */
{
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y -= 1;
    int w = (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;   /* 0 = Sunday */
    return (w + 6) % 7;
}
static int mdays(int m, int y)
{
    static const int n[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0)) return 29;
    return n[m - 1];
}

static void cal_paint(int x0, int y0, int x1, int y1)
{
    uint32_t bg, fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF), acc = wm_rgb(WMC_ACCENT);
    (void)x0; (void)y0; (void)x1; (void)y1;
    fly_frame(&bg);
    nf_section(bg);
    uint8_t h, m, s, d, mo; uint16_t yr;
    rtc_get_time(&h, &m, &s); rtc_get_date(&d, &mo, &yr);
    char t[12], b[4];
    two2(t, h); t[2] = ':'; two2(b, m); t[3] = b[0]; t[4] = b[1]; t[5] = ':'; two2(b, s); t[6] = b[0]; t[7] = b[1]; t[8] = 0;
    int big = fp * 2, y = F_y + N_h + pad;
    px_text(F_x + pad, y, t, big, 1, fg, bg, 0);
    y += px_text_h(big, 1) + fp / 3;
    char line[64]; line[0] = 0;
    strcat(line, DOW[dow_mon0(d, mo, yr)]); strcat(line, " ");
    num(b, d); strcat(line, b); strcat(line, " ");
    strcat(line, (mo >= 1 && mo <= 12) ? MON[mo - 1] : "?"); strcat(line, " ");
    { char yy[8]; num(yy, yr); strcat(line, yy); }
    px_text(F_x + pad, y, line, fp, 0, acc, bg, F_w - 2 * pad);
    y += px_text_h(fp, 0) + pad;
    px_fill(F_x + pad / 2, y, F_w - pad, 1, mixc(0xffffffu, bg, 40));
    y += pad * 3 / 4;
    /* the month shown, with < > */
    char mh[32]; mh[0] = 0; strcat(mh, MON[C_mo - 1]); strcat(mh, " "); { char yy[8]; num(yy, (uint32_t)C_yr); strcat(mh, yy); }
    px_text(F_x + pad, y, mh, fp, 1, fg, bg, F_w / 2);
    C_nav_s = fp * 3 / 2; C_nav_y = y - fp / 6;
    C_next_x = F_x + F_w - pad - C_nav_s; C_prev_x = C_next_x - C_nav_s - fp / 2;
    px_text(C_prev_x + (C_nav_s - px_text_w("<", fp, 1)) / 2, y, "<", fp, 1, dim, bg, 0);
    px_text(C_next_x + (C_nav_s - px_text_w(">", fp, 1)) / 2, y, ">", fp, 1, dim, bg, 0);
    y += px_text_h(fp, 1) + fp * 2 / 3;
    C_cell = (F_w - 2 * pad) / 7; C_gx = F_x + pad;
    static const char *const W2[7] = { "Mo","Tu","We","Th","Fr","Sa","Su" };
    int sm = fp * 4 / 5;
    for (int i = 0; i < 7; i++)
        px_text(C_gx + i * C_cell + (C_cell - px_text_w(W2[i], sm, 0)) / 2, y, W2[i], sm, 0, dim, bg, 0);
    y += px_text_h(sm, 0) + fp / 2;
    C_gy = y;
    int first = dow_mon0(1, C_mo, C_yr), n = mdays(C_mo, C_yr), ch = fp * 2;
    for (int dd = 1; dd <= n; dd++) {
        int k = first + dd - 1, cx = C_gx + (k % 7) * C_cell, cy = C_gy + (k / 7) * ch;
        char ds[4]; num(ds, (uint32_t)dd);
        int today = dd == d && C_mo == mo && C_yr == yr;
        uint32_t under = bg;
        if (today) { int r = ch / 2 - 1; px_round(cx + C_cell / 2 - r, cy, 2 * r, 2 * r, r, acc, bg); under = acc; }
        px_text(cx + (C_cell - px_text_w(ds, fp, today)) / 2, cy + (ch - 2 - px_text_h(fp, 0)) / 2, ds, fp, today,
                today ? 0xffffffu : fg, under, 0);
    }
}

void clock_flyout_run(void)
{
    uint8_t d, mo; uint16_t yr;
    int done = 0, last_s = -1;
    if (!vga_wm_on()) return;
    wm_busy(1);
    rtc_get_date(&d, &mo, &yr);
    C_mo = mo >= 1 && mo <= 12 ? mo : 1; C_yr = yr;
    fp = vga_wm_font_px();
    pad = fp;
    notif_seed();
    nf_measure(); g_nhov = 0;
    fly_place(fp * 22, N_h + fp * 24);
    mouse_take_wm_clicks(0, 0);
    vga_wm_set_popup(F_x, F_y, F_w, F_h, cal_paint);
    notif_read_all();
    vga_wm_repaint_bar();                           /* the count beside the clock goes */
    while (!done) {
        int k = keyboard_getchar(), cx, cy, c;
        wm_pointer_update();
        uint8_t h, m, s; rtc_get_time(&h, &m, &s);
        if (s != last_s) { last_s = s; vga_wm_repaint_popup(F_x, F_y + N_h, F_x + F_w, F_y + N_h + fp * 4); }
        {
            int mx, my; mouse_get_px(&mx, &my);
            int hv = notif_get_count() && mx >= N_clr_x && mx < N_clr_x + N_clr_w && my >= F_y && my < F_y + N_hd;
            if (hv != g_nhov) { g_nhov = hv; vga_wm_repaint_popup(N_clr_x, F_y, N_clr_x + N_clr_w, F_y + N_hd); }
        }
        c = mouse_take_wm_clicks(&cx, &cy);
        if (c) {
            int in = cx >= F_x && cx < F_x + F_w && cy >= F_y && cy < F_y + F_h;
            if (!in) { g_out_x = cx; g_out_y = cy; done = 1; }
            else if ((c & 1) && notif_get_count() && cx >= N_clr_x && cx < N_clr_x + N_clr_w && cy < F_y + N_hd) {
                notif_clear_all();
                vga_wm_set_popup(0, 0, 0, 0, 0);
                nf_measure();
                fly_place(fp * 22, N_h + fp * 24);
                vga_wm_set_popup(F_x, F_y, F_w, F_h, cal_paint);
            }
            else if (cy >= C_nav_y && cy < C_nav_y + C_nav_s) {
                int step = 0;
                if (cx >= C_prev_x && cx < C_prev_x + C_nav_s) step = -1;
                if (cx >= C_next_x && cx < C_next_x + C_nav_s) step = 1;
                if (step) {
                    C_mo += step;
                    if (C_mo < 1) { C_mo = 12; C_yr--; }
                    if (C_mo > 12) { C_mo = 1; C_yr++; }
                    vga_wm_repaint_popup(F_x, F_y, F_x + F_w, F_y + F_h);
                }
            }
        }
        if (k == KEY_LEFT || k == KEY_RIGHT) {
            C_mo += k == KEY_LEFT ? -1 : 1;
            if (C_mo < 1) { C_mo = 12; C_yr--; }
            if (C_mo > 12) { C_mo = 1; C_yr++; }
            vga_wm_repaint_popup(F_x, F_y, F_x + F_w, F_y + F_h);
        }
        if (k == 27 || k == KEY_SUPER || k == '\n') done = 1;
        if (k == -1 && !c) kpoll_sleep_ms(20);
    }
    vga_wm_set_popup(0, 0, 0, 0, 0);
    wm_busy(0);
    vga_wm_repaint_bar();
}

static void q_meter(int x, int y, int w, int h, int pct, uint32_t bg)
{
    uint32_t track = mixc(0xffffffu, bg, 30);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    px_round(x, y, w, h, h / 2, track, bg);
    if (pct) px_round(x, y, w * pct / 100 < h ? h : w * pct / 100, h, h / 2, wm_rgb(WMC_ACCENT), bg);
}

#include "traypanels.inc"
