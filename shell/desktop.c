#include "../include/klog.h"
#include "../include/uimouse.h"
#include "../include/chrome.h"
#include "../include/keys.h"
#include "../include/io.h"
#include "../include/instdisk.h"
#include "version.h"
#include "../include/vga.h"
#include "../include/wm.h"
#include "../include/appguard.h"
#include "../include/task.h"
#include "../include/machine.h"
extern void screensaver_run_pipes(void);  /* v0.7.5: was used before declaration */
#include "../include/virtio.h"   /* v0.7.5: was implicit — virtio_blk_sectors() returns uint64_t */
#include "../include/net.h"      /* v0.7.5: net_get_ip/gw/mask/dns/mac, ip_to_str */
#include "../include/string.h"
#include "../include/types.h"
#include "../include/theme.h"
#include "../include/rtc.h"
#include "../include/toast.h"

extern int         keyboard_getchar(void);
extern void        mouse_clamp_to_grid(void);
extern int         keyboard_waitchar(void);
extern int         keyboard_haschar(void);
extern void        mouse_get(int*,int*,int*);
extern int         mouse_is_ready(void);
extern int         mouse_get_clicks(void);
extern void        ui_draw_taskbar(const char*);
extern int         toast_tick_expired(void);   /* v0.7.6 */
extern void        ui_draw_desktop(void);
extern void        ui_draw_window(int,int,int,int,const char*);
extern void        ui_draw_cursor(void);
extern void        ui_erase_cursor(void);
extern void        ui_force_cursor_redraw(void);
extern void        shell_run(void);
extern void        sleep_ms(uint32_t);
extern void        ui_idle(uint32_t);
extern uint32_t    get_ticks(void);
extern uint32_t    pmm_free_blocks(void);
extern uint32_t    pmm_total_blocks(void);
extern int         vfs_write(const char*,const char*,uint32_t);
extern int         vfs_read(const char*,char*,uint32_t);
extern void        vfs_list(void(*)(const char*,int,uint32_t));
extern int         vfs_delete(const char*);
extern int         vfs_exists(const char*);
extern int         vfs_rename(const char*,const char*);
extern int         vfs_mkdir(const char*);
extern int         vfs_using_disk(void);
extern int         vfs_using_fat16(void);
extern const char *current_username(void);
extern void       *kmalloc(size_t);   /* v0.9.6: app launch records */
extern void        kfree(void*);
extern void        notif_push(const char*);
extern int         current_user_admin(void);
extern int         get_user_count(void);
extern const char *get_username(int);
extern int         get_user_admin(int);
extern int         add_user(const char*, const char*, int);
extern void        login_screen(void);
extern void        busy_wait(volatile uint32_t);
extern void        app_tetris(void);
extern void        screensaver_run_matrix(void);
extern void        screensaver_run_stars(void);
extern void        screensaver_reset(void);
extern void        screensaver_check(void);
extern void        music_startup(void);
extern void        speaker_beep(uint32_t, uint32_t);
/* Reminder system */
void               reminders_save(void);
void               reminders_load(void);
void               reminders_check(void);
/* Notification center */
void               notif_push(const char*);

/* ---- App declarations ---- */
static void app_shell(void);
static void app_calculator(void);
static void app_texteditor(void);
static void app_filemanager(void);
static void app_trash(void);
static void app_clock(void);
static void app_todo(void);
extern void app_settings_v2(void);   /* shell/settings.c, v0.9.5 */
extern void app_discord(void);       /* shell/discord.c, v0.9.15.1 */
static void app_snake(void);
extern int app_clock_px(int);
extern int app_snake_px(void), app_pong_px(void), app_tetris_px(void), app_2048_px(void), app_breakout_px(void), app_tictactoe_px(void), app_memory_px(void);
static void app_tetris_wrap(void);
static void app_screensaver(void);
static void app_power(void);
extern void app_ring3demo(void);   /* shell/ring3demo.c, v0.9.20.3 */
extern void app_crashtest(void);   /* shell/crashcmd.c, v0.9.19.3 */
extern void app_events(void), app_diskutil(void);   /* v0.9.20 */
static void notif_center(void);
static void notif_open(void);
static void app_boot_ide(void);
static void app_install(void);

/* ================================================================
   APPS & SUBMENU SYSTEM
   ================================================================ */
/* ================================================================
   THE APP REGISTRY  --  one table, several views
   ================================================================

   Until 0.8.1 there were THREE app tables in this file: four
   menu_item_t submenu arrays, a top_item_t topmenu[] pointing at
   them, and an app_t apps[] for the icon grid.  Nothing tied them
   together, so they drifted: Install and bpkg were on the icon grid
   and in no menu at all, and a dozen things that existed only as
   shell commands (paint, music, calendar, quiz, lspci, usb, dmesg,
   BOOT Chat, the guide) were in neither.

   There is one table now.  Categories, All Apps, Favorites and the
   desktop grid are all *views* over it, computed by reg_fill().
   Adding an app is one line in one place, and it cannot appear in
   one view while being forgotten in another.

   The `id` is the stable key written into .favorites and .desktop.
   Renaming a `name` is cosmetic; changing an `id` orphans a pin, so
   ids are append-only in practice.
   ================================================================ */

/* Apps defined later in this file.  (The old duplicate forward-declaration
   block lived inside the tables this registry replaced.) */
static void app_pong(void);
static void app_hexviewer(void);
#include "../include/fmpath.h"
static char g_zip_open[FM_PATH];    /* v0.9.21: a zip for File Manager to look into */
static char g_hex_next[FM_PATH];    /* v0.9.7.3: a file Files asked it to show */
static void fm_open_file(const char *path);
int desktop_open_app(const char *id);
static void app_logviewer(void);
static void app_diskinfo(void);
static void app_netinfo(void);
static void app_usermanager(void);
static void app_pipes(void);
static void app_matrix(void);

/* Wrappers for things that were shell-only.  See shell/apps_extra.c
   for why each one does or does not pause on exit. */
extern void appx_music(void);
extern void app_music(void);         /* v0.9.17 */
extern void appx_calendar(void);
extern void app_system(void);       /* shell/sysapp.c, v0.9.5 */
extern void app_images(void);       /* shell/images.c, v0.9.10 */
extern void app_updates(void);      /* shell/updates.c, v0.9.11 */
extern void app_hcode(void);        /* shell/hcode.c, v0.9.13 */
extern void app_camera(void);       /* shell/camera.c, v0.9.21 */
#include "../include/trash.h"        /* v0.9.13: trash_move and the rest */
extern void hcode_set_open(const char *path);
extern void app_wallpapers(void);    /* shell/wallpapers.c, v0.9.15 */
extern void images_set_open(const char *path);
static void app_python(void){ extern int python_main(const char *); extern int python_px(void); if(python_px()) return; vga_clear(); python_main(0); }  /* v0.9.10 */
/* v0.9.5.1: new games (shell/games2.c) and apps (shell/apps2.c) */
extern void app_2048(void);
extern void app_breakout(void);
extern void app_tictactoe(void);
extern void app_memory(void);
extern void app_stopwatch(void);
extern void app_convert(void);
extern void app_notes(void);
extern void appx_pci(void);
extern void appx_usb(void);
extern void appx_bootlog(void);
extern void appx_selftest(void);
extern void appx_neofetch(void);
extern void appx_chat(void);
extern void appx_guide(void);
extern void appx_manual(void);
extern void appx_legal(void);
extern void appx_stars(void);
extern void appx_themes(void);
extern void app_mines(void);
extern void app_retro(void);         /* shell/retro.c, v0.9.7 */

/* Real categories.  The start menu adds Favorites above these and
   All Apps below them; neither is a category an app can belong to. */
typedef enum {
    CAT_APPS=0, CAT_SYSTEM, CAT_HARDWARE, CAT_GAMES, CAT_MEDIA,
    CAT_SETTINGS, NREALCAT
} appcat_t;

typedef struct {
    const char *id;        /* stable key for .favorites / .desktop   */
    const char *name;      /* menu label                             */
    const char *icon;      /* exactly 2 chars, safe VGA set only     */
    void      (*fn)(void);
    uint8_t     cat;
    /* ── DOES THIS APP LAY OUT FOR THE REAL GRID? ────────────────────
       0 for all of them unless stated, because all of them place text
       at absolute columns and rows for an 80x25 console -- v0.7.18's
       header says so and there are forty-three.

       An app with fits=0 is given an 80x25 VIEWPORT (see
       include/vga.h): it is told it has 80x25, its coordinates are
       translated into a centred box, and it lands in the middle of a
       big panel instead of the corner. It is not modified at all.

       fits=1 means the app derives its layout from vga_rows() and
       vga_cols() and should be handed the whole screen. Setting it on
       an app that does NOT is the one way to make this worse than it
       was: the app would draw an 80x25 layout into the top-left of
       the panel, which is the old behaviour, with no viewport to
       centre it. So it is set per app, deliberately, and only after
       looking. */
    uint8_t     fits;
    /* ── v0.9.6: WHAT IT DOES BEHIND THE FRONT ───────────────────────
       TK_PAUSE (0, the default): it stops at its next keyboard read
       and carries on exactly where it was when it comes back. Games
       pause; editors wait. Right for nearly everything.
       TK_RUN: it MAY keep running behind the front, drawing into its
       own console -- the app sets TP_RUN while it has something to do
       there (a song playing, a timer counting) and TP_PAUSE otherwise.
       Only for apps whose idle wait yields (kpoll_sleep_ms) --
       an app that waits in sleep_ms() would hold the app in front up
       for a whole frame each time it ran. The Stopwatch (so a timer
       still rings) and the Music Player (so the song plays on).
       TK_SOLO: nothing else runs and Alt+Tab is refused while it is
       open. The installer: it repartitions disks. */
    uint8_t     tasking;
} appreg_t;
#define TK_PAUSE 0
#define TK_RUN   1
#define TK_SOLO  2

/* v0.9.19: the App Library (shell/applib.c) and the apps it installs */
extern void app_applib(void);
extern void applib_boot(void);
extern int  applib_count(void);
extern const char *applib_regid(int i);
extern const char *applib_name(int i);
extern const char *applib_category(int i);
extern void (*applib_fn(int i))(void);
extern int  applib_is_fn(void (*fn)(void));
#define APPLIB_SLOTS 32
#define APPLIB_SLOT_ROWS {0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0}, \
                         {0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0},{0}

/* v0.9.19: not const -- the last APPLIB_SLOTS rows are the installed
   App Library apps, filled by desktop_apps_changed(); NREG counts only
   the rows in use. */
static appreg_t appreg[]={
    /* ---- Apps ------------------------------------------------- */
    /* fits=1: shell/shell_v076.c derives its row count from
       vga_rows() -- "The shell's preferred row count" -- so it uses
       the whole panel and must not be boxed. It is the only one in
       this table that does. */
    /* v0.9.9: the Shell is the Terminal -- a resizable window, any size,
       a character grid inside like every terminal. Its id stays "shell"
       (DESKTOP.CFG, pins, `open shell`); "terminal" finds it too. */
    {"shell",     "Terminal",         ">_", app_shell,          CAT_APPS, 1},
    {"edit",      "Text Editor",      "Ed", app_texteditor,     CAT_APPS},
    {"calc",      "Calculator",       "c=", app_calculator,     CAT_APPS},
    {"files",     "File Manager",     "FM", app_filemanager,    CAT_APPS},
    {"todo",      "Reminders",        "Rm", app_todo,           CAT_APPS},
    /* v0.9.13: the BOOT language IDE was called HavenCode; Haven Code is
       now the code editor (shell/hcode.c), so this one says what it is.
       Its id stays, so pins keep working. */
    {"havencode", "BOOT IDE",         "Bi", app_boot_ide,       CAT_APPS},
    {"hex",       "Hex Viewer",       "Hx", app_hexviewer,      CAT_APPS},
    {"calendar",  "Calendar",         "Ca", appx_calendar,      CAT_APPS},
    /* v0.9.6.1: BOOT Chat is out of the menus -- its server is shut down
       until further notice. `chat` in the shell says so. */
    {"notes",     "Notes",            "No", app_notes,          CAT_APPS},
    {"stopwatch", "Stopwatch",        "Sw", app_stopwatch,      CAT_APPS, 0, TK_RUN},
    {"convert",   "Converter",        "Cv", app_convert,        CAT_APPS},
    /* v0.9.7: the old builds on an emulated PC. 80x25, so boxed. */
    {"retro",     "Retro PC",         "Rp", app_retro,          CAT_APPS},
    /* v0.9.10: the first app drawn only in pixels (shell/pxui.c) */
    {"images",    "Images",           "Im", app_images,         CAT_APPS, 1},
    {"code",      "Haven Code",       "Hc", app_hcode,          CAT_APPS, 1},
    /* v0.9.10: MicroPython's prompt in a window (the `python` command) */
    {"python",    "Python",           "Py", app_python,         CAT_APPS, 1},
    {"discord",   "Discord",          "Dc", app_discord,        CAT_APPS, 1, TK_RUN},   /* v0.9.15.1; TK_RUN since 0.9.20.4: its messages arrive while something else is in front */

    /* ---- System ----------------------------------------------- */
    /* v0.9.5: one app where there were four (System Info, Info+,
       Dashboard, System Monitor). Old ids in DESKTOP.CFG and
       FAVORITE.CFG are mapped to this one by pin_load(). */
    {"system",    "System",           "Sy", app_system,         CAT_SYSTEM, 1},
    /* v0.9.11: the updater in a window (the `update` command's steps) */
    {"updates",   "Updates",          "Up", app_updates,        CAT_SYSTEM, 1},
    /* v0.9.19: community apps over the internet (shell/applib.c). In
       System beside Updates: Apps holds 18, the most a category shows
       without scrolling (tests/test_menugeom.c). */
    {"applib",    "App Library",      "Lb", app_applib,         CAT_SYSTEM, 1},
    /* v0.9.13: deleted files wait here (shell/trash.c). v0.9.21.1: not an app:
       a folder in File Manager. The row is what its shortcuts and the search
       find it by; opening it opens the folder (desktop_run_app), and the
       Start menu's lists leave it out. */
    {"trash",     "Trash",            "Tr", app_trash,          CAT_SYSTEM, 1},
    /* v0.9.15: the built-in wallpapers (shell/wallpapers.c) */
    {"wallpapers","Wallpapers",       "Wp", app_wallpapers,     CAT_SYSTEM, 1},
    {"clock",     "Clock",            "Cl", app_clock,          CAT_SYSTEM},
    {"neofetch",  "Neofetch",         "Nf", appx_neofetch,      CAT_SYSTEM},
    {"notif",     "Notifications",    "Nt", notif_center,       CAT_SYSTEM},
    {"users",     "User Manager",     "Um", app_usermanager,    CAT_SYSTEM},
    {"audit",     "Login Audit Log",  "Al", app_logviewer,      CAT_SYSTEM},
    /* v0.9.20: Boot Log and Login Audit Log in one (shell/events.c) */
    {"events",    "Event Log",        "El", app_events,         CAT_SYSTEM, 1},
    {"install",   "Install HavenDOS", "In", app_install,        CAT_SYSTEM, 0, TK_SOLO},
    {"selftest",  "Self Test",        "Se", appx_selftest,      CAT_SYSTEM},
    {"crashtest", "Crash Tester",     "Ct", app_crashtest,      CAT_SYSTEM, 1},   /* v0.9.19.3 */
    {"ring3",     "Ring 3 Demo",      "R3", app_ring3demo,      CAT_SYSTEM, 1},   /* v0.9.20.3 */

    /* ---- Hardware --------------------------------------------- */
    {"disk",      "Disk Info",        "Dk", app_diskinfo,       CAT_HARDWARE},
    {"net",       "Network Info",     "Nw", app_netinfo,        CAT_HARDWARE},
    {"pci",       "PCI Devices",      "Pc", appx_pci,           CAT_HARDWARE},
    /* bus-label-ok: the name of the USB Devices app in the start menu,
       not a disk's bus. Labelling a disk anywhere in this file still goes
       through blk_bus_name() -- see tools/check_bus_label.py, and see
       v0.8.5.3 for what this file got wrong when it did its own. */
    {"usb",       "USB Devices",      "Ub", appx_usb,           CAT_HARDWARE},
    {"bootlog",   "Boot Log",         "Bl", appx_bootlog,       CAT_HARDWARE},

    /* ---- Games ------------------------------------------------ */
    {"snake",     "Snake",            "Sn", app_snake,          CAT_GAMES},
    {"tetris",    "Tetris",           "Te", app_tetris_wrap,    CAT_GAMES},
    {"pong",      "Pong",             "||", app_pong,           CAT_GAMES},
    /* fits=1: shell/mines.c sizes its board from vga_cols()/vga_rows(),
       so a bigger console is a bigger minefield and it must NOT be
       boxed into 80x25. The only app besides the shell that does. */
    {"mines",     "Minefield",        "Mf", app_mines,          CAT_GAMES, 1},
    {"2048",      "2048",             "2k", app_2048,           CAT_GAMES},
    {"breakout",  "Breakout",         "Bo", app_breakout,       CAT_GAMES},
    {"tictactoe", "Tic-Tac-Toe",      "XO", app_tictactoe,      CAT_GAMES},
    {"memory",    "Memory",           "Me", app_memory,         CAT_GAMES},

    /* ---- Media ------------------------------------------------ */
    /* v0.9.17: Music -- MP3 and WAV through the sound card (shell/music.c);
       it plays on with the window closed, so it need not run behind */
    {"music",     "Music",            "Mu", app_music,          CAT_MEDIA, 1},
    {"camera",    "Camera",           "Cm", app_camera,         CAT_MEDIA, 1, TK_RUN},   /* v0.9.21; TK_RUN: its packets have to be fetched */
    {"matrix",    "Matrix",           "Mx", app_matrix,         CAT_MEDIA},
    {"stars",     "Starfield",        "**", appx_stars,         CAT_MEDIA},
    {"pipes",     "Pipes",            "Pi", app_pipes,          CAT_MEDIA},
    {"screensvr", "Screensaver",      "~~", app_screensaver,    CAT_MEDIA},

    /* ---- Settings --------------------------------------------- */
    {"settings",  "Settings",         "St", app_settings_v2,    CAT_SETTINGS, 1},
    {"themes",    "Themes",           "Th", appx_themes,        CAT_SETTINGS},
    {"guide",     "User Guide",       "Gu", appx_guide,         CAT_SETTINGS},
    {"manual",    "Manual",           "Ma", appx_manual,        CAT_SETTINGS},
    {"legal",     "Terms and Privacy","Lg", appx_legal,         CAT_SETTINGS},
    {"power",     "Power and Reboot", "Pw", app_power,          CAT_SETTINGS},

    /* ---- v0.9.19: App Library apps, filled at run time ------------ */
    APPLIB_SLOT_ROWS
};
#define NREG_BUILTIN ((int)(sizeof(appreg)/sizeof(appreg[0])) - APPLIB_SLOTS)
static int g_nbuiltin = NREG_BUILTIN;
static int g_nreg = NREG_BUILTIN;
#define NREG g_nreg
extern int  boot_is_classic(void);
extern void app_classic_dashboard(void), app_classic_monitor(void);   /* shell/classicapps.c */

/* v0.9.19.7: the Classic look has v0.9.4.1's apps by their names of then.
   Haven Code and Wallpapers belong to the other desktop; their rows
   become the Dashboard and the System Monitor. */
static void reg_classic(void)
{
    for (int i = 0; i < g_nbuiltin; i++) {
        appreg_t *a = &appreg[i];
        if (a->fn == app_shell) a->name = "Shell";
        else if (a->fn == app_boot_ide) { a->name = "HavenCode"; a->icon = "Hc"; }
        else if (a->fn == app_music) a->name = "Music Player";
        else if (a->fn == app_system) { a->name = "System Info"; a->icon = "Si"; }
        else if (a->fn == app_hcode)
            *a = (appreg_t){ "dashboard", "Dashboard", "Db", app_classic_dashboard, CAT_SYSTEM, 0, TK_PAUSE };
        else if (a->fn == app_wallpapers)
            *a = (appreg_t){ "sysmon", "System Monitor", "Mn", app_classic_monitor, CAT_SYSTEM, 0, TK_PAUSE };
    }
}

/* v0.9.20: where an app went: another app (and what it opens there), or a
   page in Settings. `open <old name>`, old pins and the search still work. */
typedef struct { const char *id, *app, *sect; } reg_moved_t;
static void calc_next(void);
static const reg_moved_t moved[] = {
    { "havencode", "code",   0 },            /* v0.9.19.5 */
    { "convert",   "calc",   "convert" },
    { "hex",       "code",   0 },
    { "neofetch",  "system", "overview" },
    { "net",       "system", "network" },
    { "pci",       "system", "devices" },
    { "usb",       "system", "devices" },
    { "audit",     "events", 0 },
    { "bootlog",   "events", 0 },
    { "updates",   0, "updates" },
    { "themes",    0, "appearance" },
    { "wallpapers",0, "appearance" },
    { "screensvr", 0, "saver" },
    { "matrix",    0, "saver" },
    { "stars",     0, "saver" },
    { "pipes",     0, "saver" },
    { "notif",     0, 0 },                   /* the clock on the taskbar */
    { "power",     0, 0 },                   /* the power button in Start */
};
static const reg_moved_t *reg_moved(const char *id)
{
    for (unsigned i = 0; id && i < sizeof moved / sizeof moved[0]; i++) if (!strcmp(moved[i].id, id)) return &moved[i];
    return 0;
}

/* v0.9.19.5: Haven Code runs H programs now, so BOOT IDE is only there
   with the Classic look. Its row leaves the registry, once. */
static void reg_drop(const char *id)
{
    for (int i = 0; i < g_nbuiltin; i++) if (!strcmp(appreg[i].id, id)) {
        memmove(&appreg[i], &appreg[i + 1], (size_t)(NREG_BUILTIN + APPLIB_SLOTS - i - 1) * sizeof appreg[0]);
        memset(&appreg[NREG_BUILTIN + APPLIB_SLOTS - 1], 0, sizeof appreg[0]);
        g_nbuiltin--; g_nreg--;
        return;
    }
}
static void reg_trim(void)
{
    static int done;
    if (done) return;
    done = 1;
    if (boot_is_classic()) { reg_drop("events"); reg_classic(); return; }
    /* v0.9.20: and the ones that became part of another app or a page in
       Settings (reg_moved below). Kyan, 22 Dec: "power and reboot still an
       app", "all the screensaver types are also apps why??", "network info
       is in settings, task manager". The Classic look keeps them all. */
    for (unsigned i = 0; i < sizeof moved / sizeof moved[0]; i++) reg_drop(moved[i].id);
    for (int i = 0; i < g_nbuiltin; i++) if (!strcmp(appreg[i].id, "disk"))
        appreg[i] = (appreg_t){ "disk", "Disk Utility", "Dk", app_diskutil, CAT_SYSTEM, 1, TK_PAUSE };
}
/* ids that became another app's, in pins and `open` */
static const char *reg_alias(const char *id)
{
    if (boot_is_classic()) return id;
    const reg_moved_t *m = reg_moved(id);
    return m && m->app ? m->app : id;
}

/* v0.9.21.2: Settings or System on one of its pages, in its own window, for
   the Terminal's commands. They ran it right there: the Terminal's window
   became Settings, and kept its picture when that closed. 0: there are no
   windows (the Classic look, Shell Mode), so the caller runs it itself. */
int desktop_open_page(const char *app, const char *page)
{
    extern void settings_next(const char *), system_next(const char *);
    if (!vga_wm_on() || boot_is_classic()) return 0;
    if (!strcmp(app, "system")) system_next(page); else settings_next(page);
    return desktop_open_app(app);
}

/* v0.9.19: shell/applib.c calls this after installing or removing an app
   (and once at boot): its apps become the registry's last rows, so Start,
   search, pins and the taskbar find them like any other. */
void desktop_apps_changed(void)
{
    reg_trim();
    int n = applib_count();
    if (n > APPLIB_SLOTS) n = APPLIB_SLOTS;
    for (int i = 0; i < n; i++) {
        appreg_t *r = &appreg[g_nbuiltin + i];
        const char *c = applib_category(i);
        r->id = applib_regid(i); r->name = applib_name(i); r->icon = "Ap";
        r->fn = applib_fn(i);
        r->cat = !strcmp(c, "Games") ? CAT_GAMES : !strcmp(c, "Media") ? CAT_MEDIA
               : !strcmp(c, "System") ? CAT_SYSTEM : CAT_APPS;
        r->fits = 1; r->tasking = TK_PAUSE;
    }
    for (int i = n; i < APPLIB_SLOTS; i++) memset(&appreg[g_nbuiltin + i], 0, sizeof appreg[0]);
    g_nreg = g_nbuiltin + n;
}

/* ---- Top-level start menu rows ------------------------------- */
#define TOP_FAV 0
#define TOP_CAT 1
#define TOP_ALL 2

typedef struct { const char *name; uint8_t kind; uint8_t cat; } top_item_t;

static const top_item_t topmenu[]={
    {" Favorites", TOP_FAV, 0},
    {" Apps",      TOP_CAT, CAT_APPS},
    {" System",    TOP_CAT, CAT_SYSTEM},
    {" Hardware",  TOP_CAT, CAT_HARDWARE},
    {" Games",     TOP_CAT, CAT_GAMES},
    {" Media",     TOP_CAT, CAT_MEDIA},
    {" Settings",  TOP_CAT, CAT_SETTINGS},
    {" All Apps",  TOP_ALL, 0},
};
#define NTOP ((int)(sizeof(topmenu)/sizeof(topmenu[0])))

/* ================================================================
   PINS  --  .favorites and .desktop
   ================================================================
   Kyan's call for 0.8.1: the desktop ships with Shell and nothing
   else, and the user decides what joins it.  That needs the choice
   to survive a reboot, so both lists are plain newline-separated id
   files in the VFS.

   An id that is no longer in the registry is dropped on load rather
   than rejected, so removing an app cannot leave a pin that points
   nowhere and crashes on Enter.
   ================================================================ */
#define PIN_MAX    24
#define PIN_IDLEN  16

static char fav_ids[PIN_MAX][PIN_IDLEN];   static int fav_n=0;
static char desk_ids[PIN_MAX][PIN_IDLEN];  static int desk_n=0;
/* v0.9.7 (E-4): apps pinned to the TASKBAR, beside Start -- eight at
   most, because each takes four cells of a bar that also carries a
   chip for every open app. */
#define TB_PIN_MAX 8
static char tb_ids[PIN_MAX][PIN_IDLEN];    static int tb_n=0;
static int  tb_loaded;

static int reg_find(const char *id){
    for(int i=0;i<NREG;i++) if(strcmp(appreg[i].id,id)==0) return i;
    return -1;
}

static int pin_index(char ids[][PIN_IDLEN], int n, const char *id);
static void pin_load(const char *path, char ids[][PIN_IDLEN], int *n,
                     const char *dflt){
    static char buf[512];
    *n=0;
    int r=vfs_read(path,buf,sizeof buf-1);
    if(r<=0){
        /* First boot, or the file was deleted: seed the default.
           v0.9.13: a comma-separated list. */
        const char *d=dflt;
        while(d&&*d&&*n<PIN_MAX){
            char one[PIN_IDLEN]; int k=0;
            while(*d&&*d!=','){ if(k<PIN_IDLEN-1) one[k++]=*d; d++; }
            one[k]=0; if(*d==',') d++;
            if(one[0]&&reg_find(one)>=0&&pin_index(ids,*n,one)<0){
                strcpy(ids[*n],one); (*n)++;
            }
        }
        return;
    }
    buf[r]=0;
    char *p=buf;
    while(*p&&*n<PIN_MAX){
        char *e=p; while(*e&&*e!='\n'&&*e!='\r') e++;
        char saved=*e; *e=0;
        /* v0.9.5: the four system apps became one. */
        if(!strcmp(p,"sysinfo")||!strcmp(p,"sysinfop")||
           (!boot_is_classic()&&(!strcmp(p,"dashboard")||!strcmp(p,"sysmon")))||reg_alias(p)!=p){
            const char *nid=reg_alias(p)!=p?reg_alias(p):"system";
            if(pin_index(ids,*n,nid)<0 && *n<PIN_MAX){
                strncpy(ids[*n],nid,PIN_IDLEN-1); ids[*n][PIN_IDLEN-1]=0; (*n)++;
            }
        } else
        if(*p&&reg_find(p)>=0){            /* drop ids we no longer have */
            strncpy(ids[*n],p,PIN_IDLEN-1); ids[*n][PIN_IDLEN-1]=0; (*n)++;
        }
        *e=saved;
        p=e; while(*p=='\n'||*p=='\r') p++;
    }
}

static void pin_save(const char *path, char ids[][PIN_IDLEN], int n){
    static char buf[512];
    int o=0;
    for(int i=0;i<n;i++){
        int l=(int)strlen(ids[i]);
        if(o+l+1>=(int)sizeof buf) break;
        for(int j=0;j<l;j++) buf[o++]=ids[i][j];
        buf[o++]='\n';
    }
    buf[o]=0;
    vfs_write(path,buf,(uint32_t)o);
}

static int pin_index(char ids[][PIN_IDLEN], int n, const char *id){
    for(int i=0;i<n;i++) if(strcmp(ids[i],id)==0) return i;
    return -1;
}

/* Returns 1 if the app is now pinned, 0 if it was just unpinned,
   -1 if the list is full. */
static int pin_toggle(const char *path, char ids[][PIN_IDLEN], int *n,
                      const char *id){
    int at=pin_index(ids,*n,id);
    if(at>=0){
        for(int i=at;i<*n-1;i++)
            strncpy(ids[i],ids[i+1],PIN_IDLEN);
        (*n)--;
        pin_save(path,ids,*n);
        return 0;
    }
    if(*n>=PIN_MAX) return -1;
    strncpy(ids[*n],id,PIN_IDLEN-1); ids[*n][PIN_IDLEN-1]=0; (*n)++;
    pin_save(path,ids,*n);
    return 1;
}

/* The filenames are deliberately 8.3-legal, NOT dotfiles.
   fat16.c's name_to_83() converts ".desktop" to a BLANK basename with
   extension "DES": its first loop stops on the leading dot having
   written nothing, and the extension loop then consumes the rest.  A
   directory entry with an empty name is not findable, so the write
   appeared to succeed and every read came back empty -- the pins
   reverted to the seeded default on the next load.  (".loginlog", used
   by the audit log, has the same latent problem on a FAT16 install;
   left alone here because changing it would orphan existing logs, but
   it is worth a separate look.) */
/* v0.9.19.7: the Classic look keeps lists of its own */
#define PIN_FILE_FAV   (boot_is_classic() ? "FAVCLASS.CFG" : "FAVORITE.CFG")
#define PIN_FILE_DESK  (boot_is_classic() ? "DSKCLASS.CFG" : "DESKTOP.CFG")
/* the twelve on Kyan's photo of v0.9.4.1 */
#define DESK_CLASSIC   "shell,files,edit,calc,havencode,dashboard,sysmon,settings,snake,tetris,mines,music"
#define PIN_FILE_TB    "TASKBAR.CFG"     /* v0.9.7 (E-4) */

/* v0.9.13: the desktop a new install starts with -- the apps most people
   reach for, and the Trash (Kyan: "we need some built-in apps, a selection
   that's necessary, on the Home Screen"). An install that already has a
   DESKTOP.CFG gets the ones it lacks ONCE (DESK0913.CFG marks that it
   happened), so anything removed afterwards stays removed. */
#define DESK_STARTER "files,shell,code,images,settings,trash"
#define DESK_SEEDED  "DESK0913.CFG"
static void desk_seed_once(void){
    if(vfs_exists(DESK_SEEDED)) return;
    const char *d=DESK_STARTER; int changed=0;
    while(*d&&desk_n<PIN_MAX){
        char one[PIN_IDLEN]; int k=0;
        while(*d&&*d!=','){ if(k<PIN_IDLEN-1) one[k++]=*d; d++; }
        one[k]=0; if(*d==',') d++;
        if(one[0]&&reg_find(one)>=0&&pin_index(desk_ids,desk_n,one)<0){
            strcpy(desk_ids[desk_n++],one); changed=1;
        }
    }
    if(changed) pin_save("DESKTOP.CFG",desk_ids,desk_n);
    vfs_write(DESK_SEEDED,"1\n",2);
}
static void deskf_load(void);
static void pins_load(void){
    /* v0.9.19: installed apps first, or their pins read as unknown ids */
    { static int scanned; if(!scanned){ scanned=1; applib_boot(); } }
    pin_load(PIN_FILE_FAV, fav_ids, &fav_n, "shell");
    pin_load(PIN_FILE_DESK,desk_ids,&desk_n,boot_is_classic()?DESK_CLASSIC:DESK_STARTER);
    if(!boot_is_classic()) desk_seed_once();
    deskf_load();
    pin_load(PIN_FILE_TB,  tb_ids,  &tb_n,  "files");
    if(tb_n>TB_PIN_MAX) tb_n=TB_PIN_MAX;
    tb_loaded=1;
}

/* ── v0.9.7 (E-4): the taskbar's pins, for both bars ───────────────
   shell/chrome.c's bar (under an app) and ui.c's (the desktop's) draw
   and hit-test them through these, so the two cannot disagree. */
int         desktop_tbpin_count(void){
    /* loaded on first use too: an app opened from the boot console
       draws the bar before the desktop has ever run */
    if(!tb_loaded){ tb_loaded=1; pin_load(PIN_FILE_TB,tb_ids,&tb_n,"files"); if(tb_n>TB_PIN_MAX) tb_n=TB_PIN_MAX; }
    return tb_n;
}
const char *desktop_tbpin_icon(int i){
    int r = (i>=0&&i<tb_n) ? reg_find(tb_ids[i]) : -1;
    return r>=0 ? appreg[r].icon : "??";
}
const char *desktop_tbpin_name(int i){
    int r = (i>=0&&i<tb_n) ? reg_find(tb_ids[i]) : -1;
    return r>=0 ? appreg[r].name : "";
}
/* v0.9.15: the open window a taskbar pin stands for, or -1 -- so the pin
   itself shows it is open instead of a second button beside it (Kyan) */
static int app_open_slot(void (*fn)(void));
int desktop_tbpin_slot(int i){
    int r = (i>=0&&i<tb_n) ? reg_find(tb_ids[i]) : -1;
    return r>=0 ? app_open_slot(appreg[r].fn) : -1;
}
void desktop_tbpin_open(int i){
    extern int desktop_open_app(const char *id);
    if(i>=0&&i<tb_n) desktop_open_app(tb_ids[i]);
}

static void desktop_run_app(void (*fn)(void), const char *name, int fits);
int desktop_switch_to(int slot);
/* v0.9.5.1: `open <app>` -- by id, or by the start of its name. */
static char lcase(char c){ return (c>='A'&&c<='Z')?(char)(c+32):c; }
int desktop_open_by_name(const char *w){
    if(!w||!w[0]) return -1;
    if(!boot_is_classic() && reg_moved(w)) return desktop_open_app(w) ? 0 : -1;     /* v0.9.21.2: on its page, in its own window */
    for(int i=0;i<NREG;i++) if(!strcmp(appreg[i].id,w)){ desktop_run_app(appreg[i].fn,appreg[i].name,appreg[i].fits); return i; }
    int n=(int)strlen(w);
    for(int i=0;i<NREG;i++){
        const char *nm=appreg[i].name; int k=0;
        while(k<n && nm[k] && lcase(nm[k])==lcase(w[k])) k++;
        if(k==n){ desktop_run_app(appreg[i].fn,appreg[i].name,appreg[i].fits); return i; }
    }
    return -1;
}

/* v0.9.5: Settings > Desktop edits the same two lists. */
int         desktop_app_count(void){ return NREG; }
const char *desktop_app_id(int i)  { return (i>=0&&i<NREG)?appreg[i].id:""; }
const char *desktop_app_name(int i){ return (i>=0&&i<NREG)?appreg[i].name:""; }
void        desktop_pins_reload(void){ pins_load(); }
int desktop_app_pinned(const char *id, int fav){
    return fav ? pin_index(fav_ids,fav_n,id)>=0 : pin_index(desk_ids,desk_n,id)>=0;
}
static void icons_refresh(void);
extern void mouse_get_px(int *x, int *y);
static int g_icons_changed;                 /* v0.9.10: the desktop draws its icons again */
int desktop_app_pin_toggle(const char *id, int fav){
    /* v0.9.10: "pinnin to desktop broken" (Kyan, 25 Nov) -- a pin from the
       Start menu saved DESKTOP.CFG but the desktop's own list of icons was
       only rebuilt by its right-click menu, so the new icon appeared after
       the next reboot. Now every toggle rebuilds it, and the desktop is
       told to draw it. */
    int r = fav ? pin_toggle(PIN_FILE_FAV, fav_ids,&fav_n, id)
                : pin_toggle(PIN_FILE_DESK,desk_ids,&desk_n,id);
    if(!fav){ icons_refresh(); g_icons_changed=1; }
    return r;
}
/* v0.9.10: the taskbar's pins, from anywhere (the Start menu's right-click) */
int desktop_tb_pinned(const char *id){ desktop_tbpin_count(); return pin_index(tb_ids,tb_n,id)>=0; }
int desktop_tb_pin_toggle(const char *id){
    desktop_tbpin_count();
    if(pin_index(tb_ids,tb_n,id)<0 && tb_n>=TB_PIN_MAX) return -1;
    int r=pin_toggle(PIN_FILE_TB,tb_ids,&tb_n,id);
    { extern void vga_wm_repaint_bar(void); extern int vga_wm_on(void); if(vga_wm_on()) vga_wm_repaint_bar(); }
    return r;
}

/* ── v0.9.8: for the pixel taskbar, Start menu and windows ─────────── */
int         desktop_app_cat(int i)   { return (i>=0&&i<NREG)?appreg[i].cat:-1; }
int         desktop_fav_count(void)  { if(!tb_loaded) pins_load(); return fav_n; }
int         desktop_fav_app(int k)   { return (k>=0&&k<fav_n)?reg_find(fav_ids[k]):-1; }
const char *desktop_tbpin_id(int i)  { return (i>=0&&i<tb_n)?tb_ids[i]:""; }
/* A window's icon: its app's id, found by the name chrome_begin() got */
const char *desktop_app_icon_id(const char *name){
    if(!name) return "_app";
    for(int i=0;i<NREG;i++) if(!strcmp(appreg[i].name,name)) return appreg[i].id;
    return "_app";
}
void desktop_lock_screen(void){
    /* v0.9.19.7: the Classic look's lock screen is text, over whatever is
       in front: its cells are kept and put back, the desktop draws again */
    if(boot_is_classic()){
        static uint16_t keep[VGA_CELLS_MAX]; static int locked;
        if(locked) return;
        locked = 1;
        int W = vga_phys_cols(), H = vga_phys_rows(), vx, vy, vw, vh, vp = vga_viewport_active();
        vga_viewport_get(&vx, &vy, &vw, &vh);
        vga_stage_hide(1);
        int was = chrome_pause();
        for(int y = 0; y < H; y++) for(int x = 0; x < W; x++) keep[y * W + x] = vga_phys_read(x, y);
        login_screen();
        vga_viewport_clear();
        for(int y = 0; y < H; y++) for(int x = 0; x < W; x++) vga_phys_write(x, y, keep[y * W + x]);
        if(vp) vga_viewport_set(vx, vy, vw, vh);
        chrome_resume(was);
        vga_flush();
        vga_stage_hide(0);
        g_icons_changed = 1;
        locked = 0;
        return;
    }
    /* v0.9.19.5: the stage from the start, so the cells never flash */
    int st = vga_stage_begin();
    if(!st) vga_wm_solo(1);
    login_screen();
    if(st) vga_stage_end(); else vga_wm_solo(0);
}

/* ---- Views ---------------------------------------------------
   reg_fill() writes registry indices for one start-menu row into
   `out` and returns the count.  This is the only place a view is
   computed, so a category and All Apps cannot disagree about what
   exists. */
static int reg_fill(int top, int *out){
    int n=0;
    if(topmenu[top].kind==TOP_FAV){
        for(int i=0;i<fav_n;i++){
            int r=reg_find(fav_ids[i]);
            if(r>=0) out[n++]=r;
        }
    } else if(topmenu[top].kind==TOP_ALL){
        for(int i=0;i<NREG;i++) out[n++]=i;
    } else {
        for(int i=0;i<NREG;i++)
            if(appreg[i].cat==topmenu[top].cat) out[n++]=i;
    }
    return n;
}

/* ── v0.9.13: FILES ON THE DESKTOP ──────────────────────────────────
   Kyan: "the file pinning and dragging to desktop I still miss". A file
   or folder pinned from Files (right-click > Pin to desktop) or from
   Haven Code is a SHORTCUT: DESKFILE.CFG holds its path, one a line, and
   the file stays where it is. Its tile shows the icon for its type and
   opens it in the app for its type. In the grid it is DESKF_BASE + k,
   after the apps; drag it onto the Trash and the FILE goes to the Trash,
   unpin it and only the shortcut goes. */
#define DESKF_FILE "DESKFILE.CFG"
#define DESKF_MAX  24
#define DESKF_BASE 1000
extern int vfs_is_dir(const char *name);
static char deskf[DESKF_MAX][FM_PATH];
static int  deskf_n;
static void deskf_load(void){
    static char buf[DESKF_MAX*(FM_PATH+2)];
    deskf_n=0;
    int r=vfs_read(DESKF_FILE,buf,sizeof buf-1);
    if(r<=0) return;
    buf[r]=0;
    char *p=buf;
    while(*p&&deskf_n<DESKF_MAX){
        char *e=p; while(*e&&*e!='\n'&&*e!='\r') e++;
        int l=(int)(e-p);
        if(l>0&&l<FM_PATH){ memcpy(deskf[deskf_n],p,(size_t)l); deskf[deskf_n][l]=0; deskf_n++; }
        p=e; while(*p=='\n'||*p=='\r') p++;
    }
}
static void deskf_save(void){
    static char buf[DESKF_MAX*(FM_PATH+2)];
    int o=0;
    for(int i=0;i<deskf_n;i++){
        int l=(int)strlen(deskf[i]);
        memcpy(buf+o,deskf[i],(size_t)l); o+=l; buf[o++]='\n';
    }
    vfs_write(DESKF_FILE,buf,(uint32_t)o);
}
/* 1 pinned, 0 already there, -1 the desktop is full */
int desktop_pin_file(const char *path){
    if(!path||!path[0]) return -1;
    if(path[0]=='/'&&strncmp(path,"/usb",4)) path++;
    for(int i=0;i<deskf_n;i++) if(!strcmp(deskf[i],path)) return 0;
    if(deskf_n>=DESKF_MAX) return -1;
    strncpy(deskf[deskf_n],path,FM_PATH-1); deskf[deskf_n][FM_PATH-1]=0; deskf_n++;
    deskf_save();
    g_icons_changed=1;
    return 1;
}
int desktop_file_pinned(const char *path){
    if(path&&path[0]=='/'&&strncmp(path,"/usb",4)) path++;
    for(int i=0;i<deskf_n;i++) if(!strcmp(deskf[i],path)) return 1;
    return 0;
}
static void deskf_remove(int k);
void desktop_unpin_file(const char *path){
    if(path&&path[0]=='/'&&strncmp(path,"/usb",4)) path++;
    for(int i=0;i<deskf_n;i++) if(!strcmp(deskf[i],path)){ deskf_remove(i); g_icons_changed=1; return; }
}
static void deskf_remove(int k){
    if(k<0||k>=deskf_n) return;
    memmove(deskf[k],deskf[k+1],(size_t)(deskf_n-k-1)*sizeof deskf[0]);
    deskf_n--;
    deskf_save();
}
static const char *deskf_base_of(const char *path){
    const char *b=path;
    for(const char *p=path;*p;p++) if(*p=='/'&&p[1]) b=p+1;
    return b;
}
static const char *deskf_base(int k){ return deskf_base_of(deskf[k]); }
static int ext_is(const char *name, const char *list){   /* list: "c,h,py" */
    const char *dot=0;
    for(const char *p=name;*p;p++) if(*p=='.') dot=p;
    if(!dot) return 0;
    dot++;
    while(*list){
        const char *a=dot; const char *b=list;
        while(*a&&*b&&*b!=','&&((*a>='A'&&*a<='Z')?*a+32:*a)==*b){ a++; b++; }
        if(!*a&&(!*b||*b==',')) return 1;
        while(*list&&*list!=',') list++;
        if(*list==',') list++;
    }
    return 0;
}
#define EXT_CODE  "boot,c,h,py,asm,s,json,md,mk,js,css,html,htm,xml,yml,yaml,sh,bsh,inc,nasm"
#define EXT_IMAGE "png,bmp,jpg,jpeg,gif"
static const char *deskf_icon(int k){
    const char *b=deskf_base(k);
    if(vfs_is_dir(deskf[k])) return "_folder";
    if(ext_is(b,EXT_IMAGE)) return "images";
    if(ext_is(b,EXT_CODE)||!strcmp(b,"Makefile")) return "code";
    return "_file";
}
static char g_fm_start[FM_PATH];
static int  g_fm_empty;                     /* v0.9.21.1: "Empty Trash..." on the shortcut: ask at once */
static void deskf_open(int k){
    if(k<0||k>=deskf_n) return;
    if(!vfs_exists(deskf[k])){
        toast_warning("That file is gone -- its shortcut was removed");
        deskf_remove(k); g_icons_changed=1; return;
    }
    if(vfs_is_dir(deskf[k])){
        strncpy(g_fm_start,deskf[k],FM_PATH-1); g_fm_start[FM_PATH-1]=0;
        desktop_open_app("files"); return;
    }
    fm_open_file(deskf[k]);
}

/* Desktop icon grid: whatever the user pinned, nothing more -- the apps,
   then (v0.9.13) the files. */
static int desk_fill(int *out){
    int n=0;
    for(int i=0;i<desk_n;i++){
        int r=reg_find(desk_ids[i]);
        if(r>=0) out[n++]=r;
    }
    for(int i=0;i<deskf_n;i++) out[n++]=DESKF_BASE+i;
    return n;
}
/* one grid item as an app entry: a file gets a stand-in */
static const appreg_t *desk_item(int it){
    static appreg_t tmp;
    if(it<DESKF_BASE) return &appreg[it];
    memset(&tmp,0,sizeof tmp);
    int k=it-DESKF_BASE;
    tmp.id=deskf_icon(k); tmp.name=deskf_base(k); tmp.icon="  "; tmp.cat=CAT_APPS;
    return &tmp;
}
static void desk_item_open(int it){
    if(it>=DESKF_BASE){ deskf_open(it-DESKF_BASE); return; }
    desktop_run_app(appreg[it].fn, appreg[it].name, appreg[it].fits);
}
/* v0.9.13: an icon dropped on another (the desktop's drag, desktop_run).
   On the Trash: a file goes to the Trash, an app's shortcut comes off.
   On another tile of the same kind: it moves to that place. */
static void desk_trash_file(int k);
static int  icon_items[PIN_MAX+DESKF_MAX];    /* (the grid; defined with icon_count below) */
static void desk_drop(int src, int dst){
    int a=icon_items[src], b=icon_items[dst];
    if(b<DESKF_BASE && !strcmp(appreg[b].id,"trash")){
        if(a>=DESKF_BASE){
            int k=a-DESKF_BASE;
            if(vfs_is_dir(deskf[k])){ deskf_remove(k); toast_info("Folders are not trashed -- its shortcut was removed"); }
            else desk_trash_file(k);
        } else if(strcmp(appreg[a].id,"trash")){
            pin_toggle(PIN_FILE_DESK,desk_ids,&desk_n,appreg[a].id);
            toast_info("Removed from desktop -- it is still in the Start menu");
        }
        return;
    }
    if(a>=DESKF_BASE && b>=DESKF_BASE){
        int i=a-DESKF_BASE, j=b-DESKF_BASE; char t[FM_PATH];
        strcpy(t,deskf[i]);
        if(i<j) memmove(deskf[i],deskf[i+1],(size_t)(j-i)*sizeof deskf[0]);
        else    memmove(deskf[j+1],deskf[j],(size_t)(i-j)*sizeof deskf[0]);
        strcpy(deskf[j],t);
        deskf_save();
        return;
    }
    if(a<DESKF_BASE && b<DESKF_BASE){
        int i=pin_index(desk_ids,desk_n,appreg[a].id), j=pin_index(desk_ids,desk_n,appreg[b].id);
        if(i<0||j<0) return;
        char t[PIN_IDLEN]; strcpy(t,desk_ids[i]);
        if(i<j) memmove(desk_ids[i],desk_ids[i+1],(size_t)(j-i)*PIN_IDLEN);
        else    memmove(desk_ids[j+1],desk_ids[j],(size_t)(i-j)*PIN_IDLEN);
        strcpy(desk_ids[j],t);
        pin_save(PIN_FILE_DESK,desk_ids,desk_n);
        return;
    }
    toast_info("Apps come first on the desktop, then files");
}
/* the FILE behind a shortcut goes to the Trash, and the shortcut with it */
static void desk_trash_file(int k){
    const char *why="";
    char path[FM_PATH];
    if(k<0||k>=deskf_n) return;
    strcpy(path,deskf[k]);
    if(trash_move(path,&why)){
        deskf_remove(k);
        char m[160]; strcpy(m,"Moved to the Trash: "); strncat(m,deskf_base_of(path),100); toast_info(m);
    } else {
        char m[160]; strcpy(m,"Not moved to the Trash: "); strncat(m,why,120); toast_warning(m);
    }
    g_icons_changed=1;
}

/* ================================================================
   DESKTOP DRAW
   ================================================================ */

/* Icons: 2-column grid with scroll support.
 * scroll_row = first app-row to display (0-based).
 * Each app row is TILE_STEP=4 screen rows tall.
 * Visible content: rows 2..20 = 19 screen rows → 4 app-rows visible. */
/* v0.9.7 (E-4): small icons are ONE row each -- the mark and the name
   side by side -- so four times as many fit. Settings > Appearance, or
   right-click the desktop. */
extern int cfg_desk_small(void);
/* v0.9.8.2: with the window manager on, a tile is the icon with its name
   UNDER it, as on Windows, macOS and Linux (Kyan, 25 Nov) -- about 104x92
   pixels, whatever the cell. Its size in cells comes from the cell. */
static int desk_small(void){ return cfg_desk_small() && !boot_is_classic(); }
static int desk_tall(void){ return vga_wm_on() && !desk_small(); }
static int icon_tile_w(void){
    if(!desk_tall()) return 15;
    int cw = vga_cell_w(), w = (104 + cw - 1) / cw; return w < 6 ? 6 : w;
}
static int icon_tile_h(void){
    if(!desk_tall()) return desk_small() ? 1 : 2;
    int ch = vga_cell_h(), h = (92 + ch - 1) / ch; return h < 3 ? 3 : h;
}
#define ICON_TILE_STEP  (desk_tall() ? icon_tile_h() : desk_small() ? 1 : 4)   /* screen rows per app row */
#define ICON_PITCH      (desk_tall() ? icon_tile_w() : 17)   /* screen columns per app column */


/* v0.7.18 — the desktop chrome used to be nailed to rows 21-24 and 80
   columns, so desktop_run() force-switched the display to 80x25 and the
   shell put the user's mode back afterwards.  The chrome now derives its
   geometry from the active mode.  At 80x25 every expression below evaluates
   to the number it replaced, so the familiar layout is unchanged; at 80x50
   or 90x60 the bars sit on the real bottom rows and the icon grid grows.

   Apps launched FROM the desktop still lay themselves out for 80x25 and
   render in the top-left of a larger screen -- converting those is a
   separate pass and is not claimed here. */
#define D_ROWS        vga_rows()
#define D_COLS        vga_cols()
/* v0.9.8: with the window manager on, the pixel taskbar takes the last
   one or two rows (two on an 8x16 cell); the desktop's own rows end
   above it, so nothing it draws is hidden under the bar. */
#define TB_ROWS       (vga_wm_on() ? vga_wm_bar_rows() : 1)   /* v0.9.15: the taller bar */
#define TASKBAR_Y     (D_ROWS-TB_ROWS)   /* 24 at 25 rows */
#define INFO_SEP_Y    (TASKBAR_Y-3)      /* 21            */
#define INFO_Y        (TASKBAR_Y-2)      /* 22            */
#define ICON_TOP      2
#define ICON_BOT      (INFO_SEP_Y-1)
#define ICON_ROWS_VIS ((ICON_BOT-ICON_TOP+1)/ICON_TILE_STEP)

/* ── HOW MANY ICON COLUMNS FIT, v0.8.8.2 ─────────────────────────────
   This was the literal 2, in five places: `i/2` and `i%2` in
   draw_icons(), in icon_hit(), in the context-menu anchor, and in
   the arrow-key moves. Two columns of a 17-cell pitch is 34 cells,
   so on an 80-column console the right 45 columns of the desktop
   were empty and on a 120-column one it was 85 -- which is most of
   what "some parts unoptimized for the screen sizes" means.

   The chrome around it already scaled: TASKBAR_Y, INFO_Y and
   ICON_ROWS_VIS all come from vga_rows() and vga_cols(). The icon
   FIELD did not.

   One function, because icon_hit() and draw_icons() disagreeing
   about where an icon is means clicking one and launching another --
   the same reason reg_fill() is the only place a menu view is
   computed. */
static int icon_cols(void){
    int c = (D_COLS - 1) / ICON_PITCH;
    if(c < 1) c = 1;                 /* a console too narrow for one
                                        still gets one, clipped      */
    return c;
}


static int icon_scroll_row = 0; /* file-scope so hit-test can read it */

/* The icon grid is the user's own shortlist now, not a fixed table.
   0.8.1: HavenDOS used to ship seventeen icons chosen here, which is
   a decision that belongs to whoever is using the machine.  The grid
   is .desktop -- Shell on a fresh install, and whatever the user
   pins from the start menu after that.  An empty grid says so and
   says where the apps are, because a blank left half of the screen
   otherwise looks like a failed draw. */
static int  icon_count=0;

static void icons_refresh(void){ icon_count=desk_fill(icon_items); }

/* Which grid slot is at (mx,my), or -1.  Lifted out of the click handler
   so the left-click and right-click paths cannot disagree about where an
   icon is -- the same reason reg_fill() is the only place a menu view is
   computed. */
static int icon_hit(int mx,int my){
    for(int i=0;i<icon_count;i++){
        int nc=icon_cols();
        int approw=i/nc, icol=i%nc;
        int vis_row=approw-icon_scroll_row;
        if(vis_row<0||vis_row>=ICON_ROWS_VIS) continue;
        int ix=1+icol*ICON_PITCH, iy=2+vis_row*ICON_TILE_STEP;
        if(mx>=ix&&mx<ix+icon_tile_w()&&my>=iy&&my<iy+icon_tile_h()) return i;
    }
    return -1;
}

/* v0.9.19.5: a live session's warning, as a pill in the corner of the
   pixel desktop; the text strip below keeps it for the Classic look */
static int desk_note_px(void){
    extern int boot_is_live(void);
    extern int boot_is_classic(void);
    return vga_wm_on() && boot_is_live() && !boot_is_classic();
}
static void desk_note(void){
    if(desk_note_px()) vga_wm_desk_note(D_COLS/2, INFO_SEP_Y, D_COLS, INFO_Y+1, "Live: nothing saved");
}
static void draw_icons(int sel, int menu_open){
    theme_t *th=ui_theme();

    int rows_vis=ICON_ROWS_VIS;
    int ncols=icon_cols();
    int field_w=ncols*ICON_PITCH;      /* the icon area, in cells */

    /* Keep the selection in view */
    int sel_approw = sel / ncols;
    if(sel_approw < icon_scroll_row) icon_scroll_row = sel_approw;
    if(sel_approw >= icon_scroll_row + rows_vis)
        icon_scroll_row = sel_approw - rows_vis + 1;
    if(icon_scroll_row<0) icon_scroll_row=0;

    /* Clear the icon field to the theme's desktop -- wallpaper and all.
       (It used to be blanked to plain colour, so the wallpaper stopped
       wherever the icons began.) */
    for(int sy=ICON_TOP; sy<=ICON_BOT; sy++)
        for(int sx=0; sx<=field_w && sx<D_COLS; sx++){
            char c=' '; vga_color_t fg=th->desk_bg;
            ui_pattern_at(sx,sy,&c,&fg);
            vga_putchar_at(c, sx, sy, fg, th->desk_bg);
        }

    if(vga_wm_on()) vga_wm_desk_icons_begin();
    if(!icon_count){
        if(vga_wm_on()){ desk_note(); vga_wm_desk_icons_end(); }
        vga_puts_at("No desktop shortcuts.",2,3,th->desk_fg,th->desk_bg);
        vga_puts_at("Windows key or ESC opens",2,5,th->desk_fg,th->desk_bg);
        vga_puts_at("the start menu;",2,6,th->desk_fg,th->desk_bg);
        vga_puts_at("press D on an app there",2,7,th->desk_fg,th->desk_bg);
        vga_puts_at("to put it here.",2,8,th->desk_fg,th->desk_bg);
        return;
    }

    for(int i=0; i<icon_count; i++){
        int approw = i / ncols;
        int col    = i % ncols;

        if(approw < icon_scroll_row) continue;
        int vis_row = approw - icon_scroll_row;
        if(vis_row >= rows_vis) break;

        const appreg_t *a=desk_item(icon_items[i]);
        int x = 1 + col * ICON_PITCH;
        int y = 2 + vis_row * ICON_TILE_STEP;

        /* 0.9.5.1: a tile, not a dashed rule. A solid block in the app's
           category colour with its two-letter mark, the name under it,
           and the whole tile in the selection colour when chosen. */
        int s=(i==sel&&!menu_open);
        vga_color_t sf, sb; ui_sel_colors(&sf,&sb);
        static const vga_color_t catcol[] = {
            VGA_BLUE, VGA_CYAN, VGA_GREEN, VGA_MAGENTA, VGA_RED, VGA_BROWN
        };
        vga_color_t blk = (a->cat < 6) ? catcol[a->cat] : VGA_BLUE;
        if(blk==th->desk_bg) blk=VGA_BLACK;
        vga_color_t bfg = (blk==VGA_CYAN||blk==VGA_GREEN) ? VGA_BLACK : VGA_WHITE;
        if(s){ blk=sb; bfg=sf; }
        if(vga_wm_on()){
            /* v0.9.8: the tile in pixels (drivers/wm_core.inc); its cells
               stay the wallpaper, and a click still lands on them */
            vga_wm_desk_icon(x, y, x + icon_tile_w(), y + icon_tile_h(), a->id, a->name, s);
            continue;
        }
        vga_putchar_at(' ',x,y,bfg,blk);
        vga_putchar_at(a->icon[0],x+1,y,bfg,blk);
        vga_putchar_at(a->icon[1],x+2,y,bfg,blk);
        vga_putchar_at(' ',x+3,y,bfg,blk);

        char nm[15]; int nl=(int)strlen(a->name);
        for(int j=0;j<14;j++) nm[j]=(j<nl)?a->name[j]:' ';
        nm[14]=0;
        if(desk_small()){
            /* v0.9.7: the name beside the mark, eleven cells of it */
            for(int j=0;j<11;j++){
                char ch = j<nl ? a->name[j] : ' ';
                if(s) vga_putchar_at(ch,x+5+j,y,sf,sb);
                else if(j<nl) vga_putchar_at(ch,x+5+j,y,th->desk_fg,th->desk_bg);
            }
            continue;
        }
        if(s){
            vga_putchar_at(' ',x-1>=0?x-1:x,y+1,sf,sb);
            vga_puts_at(nm,x,y+1,sf,sb);
        } else {
            /* the name over the wallpaper, without wiping it past the text */
            for(int j=0;j<nl && j<14;j++)
                vga_putchar_at(a->name[j],x+j,y+1,th->desk_fg,th->desk_bg);
        }
    }

    if(vga_wm_on()){ desk_note(); vga_wm_desk_icons_end(); }
    int total_rows = (icon_count + ncols - 1)/ncols;
    if(total_rows > rows_vis){
        int bar_x = field_w < D_COLS ? field_w : D_COLS-1;
        vga_putchar_at(icon_scroll_row>0?'^':' ', bar_x, 2,
                       th->desk_fg, th->desk_bg);
        vga_putchar_at((icon_scroll_row+rows_vis)<total_rows?'v':' ',
                       bar_x, 2+rows_vis*ICON_TILE_STEP-1,
                       th->desk_fg, th->desk_bg);
    }
}

/* Info strip along the bottom of the content area */
static void draw_infopanel(void){
    theme_t *th=ui_theme();
    extern int cfg_desk_info(void);
    extern int boot_is_live(void);
    /* v0.9.5: Settings > Appearance can turn the strip off -- except in a
       live session, where it is the warning that nothing is kept. */
    /* v0.9.15: on the pixel desktop memory and uptime are in the taskbar's
       quick panel, so the strip shows only a live session's warning */
    if(((!cfg_desk_info() || vga_wm_on()) && !boot_is_live()) || desk_note_px()){
        for(int y=INFO_SEP_Y;y<=INFO_Y;y++)
            for(int x=0;x<D_COLS;x++){
                char c=' '; vga_color_t fg=th->desk_bg;
                ui_pattern_at(x,y,&c,&fg);
                vga_putchar_at(c,x,y,fg,th->desk_bg);
            }
        return;
    }
    uint32_t f=pmm_free_blocks(),t=pmm_total_blocks();
    (void)t;
    char rb[8]; utoa((f*4)/1024,rb,10); strcat(rb,"M");
    uint32_t up=get_ticks()/100;
    char us[12];
    us[0]='0'+(up/3600/10)%10; us[1]='0'+(up/3600)%10; us[2]=':';
    us[3]='0'+((up%3600)/60/10)%10; us[4]='0'+((up%3600)/60)%10; us[5]=':';
    us[6]='0'+((up%60)/10)%10; us[7]='0'+(up%60)%10; us[8]=0;
    /* 0.9.5.1: a quiet strip, no dashed rule above it. */
    for(int x=0;x<D_COLS;x++){
        char c=' '; vga_color_t fg=th->desk_bg;
        ui_pattern_at(x,INFO_SEP_Y,&c,&fg);
        vga_putchar_at(c,x,INFO_SEP_Y,fg,th->desk_bg);
    }
    for(int x=0;x<D_COLS;x++) vga_putchar_at(' ',x,INFO_Y,th->desk_bg,th->desk_bg);
    /* v0.9.15.10: the pixel desktop has memory and uptime in the taskbar's
       quick panel (above); a live session there showed them here as well */
    if(!vga_wm_on()){
        vga_puts_at("RAM free",1,INFO_Y,th->desk_fg,th->desk_bg);
        vga_puts_at(rb,10,INFO_Y,th->accent==th->desk_bg?th->desk_fg:th->accent,th->desk_bg);
        vga_puts_at("up",17,INFO_Y,th->desk_fg,th->desk_bg);
        vga_puts_at(us,20,INFO_Y,th->accent==th->desk_bg?th->desk_fg:th->accent,th->desk_bg);
    }
    /* Right side hint, right-anchored so it lands correctly in any width.
       A live session says so here instead: someone who pins an app to the
       desktop and finds it gone after a reboot should have been told why
       before they did it, not after. */
    {
        const char *hint = boot_is_live()
            ? "LIVE - no disk is touched, nothing is saved"
            : "Tap icon to open  Right-tap for menu";
        int hx=D_COLS-(int)strlen(hint)-1; if(hx<20) hx=20;
        vga_puts_at(hint,hx,INFO_Y,
                    th->desk_fg, th->desk_bg);
    }
}

/* ================================================================
   SUBMENU SYSTEM
   menu_state: 0=closed, 1=top level open, 2=submenu open
   top_sel: which top item highlighted
   sub_sel: which submenu item highlighted
   ================================================================ */
static int menu_state=0; /* 0=closed 1=top 2=sub 3=context(right-click) */
static int top_sel=0, sub_sel=0;
static int ctx_x=0, ctx_y=0, ctx_sel=0;

/* ================================================================
   START MENU  --  rises from bottom-left above the taskbar
   ================================================================

   Geometry, 0.8.1
   ---------------
   The panel used to be nailed to a fixed eleven rows -- MENU_BOT-10
   -- with the category rows at 17..20 and the Lock row at 22.  Two
   consequences, both now gone:

     * A fifth category landed on the separator at row 21.  The panel
       height derives from NTOP now, so the menu grew from four rows
       to eight without a single magic number changing.  At the old
       NTOP=4 the expression still evaluates to MENU_BOT-10, so the
       familiar layout is byte-identical.

     * The username, the two separators and the Lock row were drawn
       at literal rows 14, 15, 16 and 21 while the panel itself was
       computed from vga_rows().  At 80x25 those agree.  At 80x50 or
       90x60 the panel sits at the bottom of a taller screen and the
       header rendered in the MIDDLE OF THE DESKTOP, a third of the
       way up, with nothing around it.  Every row is MENU_TOP- or
       MENU_BOT-relative now, so the panel is one object at any mode.

   The submenu gets its own top at SUB_TOP, independent of the left
   panel, because the left panel is only as tall as it needs to be
   for NTOP while the submenu may hold all 45 apps.  That is about
   eighteen visible rows at 80x25, which is every category except
   All Apps with no scrolling at all.
   ================================================================ */
#define MENU_W      22                   /* left panel width            */
#define MENU_BOT    (TASKBAR_Y-1)        /* bottom border, above the bar */
#define MENU_TOP    (MENU_BOT-(NTOP+6))  /* border+user+logged+sep
                                            +NTOP+sep+lock+border       */
#define MENU_ITEM_Y (MENU_TOP+4)         /* first category row          */
#define MENU_LOCK_Y (MENU_BOT-1)         /* lock row                    */
#define MENU_SEP_Y  (MENU_LOCK_Y-1)      /* separator above lock        */

#define SUB_W       32                   /* flyout width incl. markers  */
#define SUB_X       MENU_W
#define SUB_TOP     2                    /* flyout grows up to row 2    */
#define SUB_ITEM_Y  (SUB_TOP+3)          /* border+label+sep            */
#define SUB_VIS     (MENU_BOT-SUB_ITEM_Y)/* visible item rows           */

static void draw_topmenu(void){
    theme_t *th=ui_theme();
    const char *uname=current_username();
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);

    /* 0.9.5.1: a panel -- a header band with who you are, the rows,
       no dashed borders. Same rows as before, so clicks still land. */
    for(int y=MENU_TOP;y<=MENU_BOT;y++)
        for(int x=0;x<MENU_W;x++)
            vga_putchar_at(' ',x,y,th->win_fg,th->win_bg);

    for(int x=0;x<MENU_W;x++) vga_putchar_at(' ',x,MENU_TOP,sf,sb);
    vga_puts_at("Start",1,MENU_TOP,sf,sb);
    vga_puts_at(uname,1,MENU_TOP+1,VGA_WHITE,th->win_bg);
    vga_puts_at(current_user_admin()?"administrator":"standard user",1,MENU_TOP+2,VGA_DARK_GREY,th->win_bg);

    for(int i=0;i<NTOP;i++){
        int iy=MENU_ITEM_Y+i;
        int s=(i==top_sel);
        vga_color_t bg=s?sb:th->win_bg;
        vga_color_t fg=s?sf:th->win_fg;
        char row[MENU_W+1]; int j=0;
        const char *n=topmenu[i].name;
        row[j++]=' ';
        while(*n&&j<MENU_W-2) row[j++]=*n++;
        while(j<MENU_W) row[j++]=' ';
        row[j]=0;
        vga_puts_at(row,0,iy,fg,bg);
        vga_putchar_at('>',MENU_W-2,iy,s?sf:VGA_DARK_GREY,bg);
    }

    int ls=(menu_state==4);
    vga_color_t lbg=ls?sb:th->win_bg;
    vga_color_t lfg=ls?sf:th->win_fg;
    { char row[MENU_W+1]; int j=0;
      const char *n=" Lock the screen";
      while(*n&&j<MENU_W) row[j++]=*n++;
      while(j<MENU_W) row[j++]=' ';
      row[j]=0;
      vga_puts_at(row,0,MENU_LOCK_Y,lfg,lbg); }

    vga_puts_at(" ESC closes",0,MENU_BOT,VGA_DARK_GREY,th->win_bg);
}

static int sub_scroll=0;        /* first visible item index */
static int sub_items[64];       /* registry indices for the open category */
static int sub_count=0;

/* Recompute the open category's item list.  Called whenever top_sel
   changes or a pin is toggled, never from inside the draw -- a view
   that rebuilds itself while being painted is how a selection index
   ends up pointing past the end of its own list. */
static void sub_refresh(void){
    sub_count=reg_fill(top_sel,sub_items);
    if(sub_sel>=sub_count) sub_sel=sub_count?sub_count-1:0;
    if(sub_sel<0) sub_sel=0;
    if(sub_scroll>sub_count-1) sub_scroll=0;
}

static void draw_submenu(void){
    theme_t *th=ui_theme();

    /* Keep the selection in view */
    if(sub_sel<sub_scroll) sub_scroll=sub_sel;
    if(sub_sel>=sub_scroll+SUB_VIS) sub_scroll=sub_sel-SUB_VIS+1;
    if(sub_scroll<0) sub_scroll=0;

    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);
    for(int y=SUB_TOP;y<=MENU_BOT;y++)
        for(int x=SUB_X;x<SUB_X+SUB_W;x++)
            vga_putchar_at(' ',x,y,th->win_fg,th->win_bg);

    /* 0.9.5.1: the category as a header band, its count on the right. */
    for(int x=SUB_X;x<SUB_X+SUB_W;x++) vga_putchar_at(' ',x,SUB_TOP,sf,sb);
    { const char *nm=topmenu[top_sel].name; while(*nm==' ') nm++;
      vga_puts_at(nm,SUB_X+1,SUB_TOP,sf,sb); }
    { char cnt[8]; int v=sub_count,j=0;
      if(!v) cnt[j++]='0';
      else { char t[8]; int k=0; while(v){t[k++]=(char)('0'+v%10);v/=10;}
             while(k) cnt[j++]=t[--k]; }
      cnt[j]=0;
      vga_puts_at(cnt,SUB_X+SUB_W-2-(int)strlen(cnt),SUB_TOP,sf,sb); }
    vga_puts_at("D desktop  F favourite",SUB_X+2,SUB_TOP+1,VGA_DARK_GREY,th->win_bg);

    if(!sub_count){
        vga_puts_at("Nothing pinned yet.",SUB_X+2,SUB_ITEM_Y+1,
                    th->bar_fg,th->win_bg);
        vga_puts_at("Press F on any app to",SUB_X+2,SUB_ITEM_Y+3,
                    th->bar_fg,th->win_bg);
        vga_puts_at("add it here.",SUB_X+2,SUB_ITEM_Y+4,
                    th->bar_fg,th->win_bg);
    }

    /* Items.  Two marker columns on the right: D = on the desktop,
       F = a favorite.  Favorites itself does not show F, which would
       be true of every row there and carry no information. */
    for(int i=0;i<SUB_VIS;i++){
        int idx=i+sub_scroll;
        if(idx>=sub_count) break;
        int r=sub_items[idx];
        int iy=SUB_ITEM_Y+i;
        int s=(idx==sub_sel);
        vga_color_t bg=s?sb:th->win_bg;
        vga_color_t fg=s?sf:th->win_fg;
        vga_putchar_at(' ',SUB_X,iy,fg,bg);
        /* A leading space: the '>' cursor sits at SUB_X and the name began
           at SUB_X+1, so a selected row read ">Paint".  The left panel gets
           away without this only because its own labels are written with a
           leading space in topmenu[]. */
        char row[SUB_W]; int j=0;
        const char *n=appreg[r].name;
        row[j++]=' ';
        while(*n&&j<SUB_W-5) row[j++]=*n++;
        while(j<SUB_W-5) row[j++]=' ';
        row[j]=0;
        vga_puts_at(row,SUB_X+1,iy,fg,bg);

        int on_desk=pin_index(desk_ids,desk_n,appreg[r].id)>=0;
        int is_fav =pin_index(fav_ids,fav_n,appreg[r].id)>=0;
        vga_putchar_at(on_desk?'D':' ',SUB_X+SUB_W-4,iy,
                       s?sf:th->accent,bg);
        vga_putchar_at((is_fav&&topmenu[top_sel].kind!=TOP_FAV)?'F':' ',
                       SUB_X+SUB_W-3,iy,s?sf:th->accent,bg);
        vga_putchar_at(' ',SUB_X+SUB_W-2,iy,fg,bg);
        vga_putchar_at(' ',SUB_X+SUB_W-1,iy,fg,bg);
    }

    /* Scroll indicators */
    if(sub_scroll>0)
        vga_putchar_at('^',SUB_X+SUB_W-2,SUB_ITEM_Y,th->accent,th->win_bg);
    if(sub_scroll+SUB_VIS<sub_count)
        vga_putchar_at('v',SUB_X+SUB_W-2,SUB_ITEM_Y+SUB_VIS-1,
                       th->accent,th->win_bg);

    /* The keys, on the bottom row -- the only place the user finds out
       D, F and M do anything. */
    vga_puts_at(" Enter open  D  F  M menu",SUB_X,MENU_BOT,VGA_DARK_GREY,th->win_bg);
}

/* ================================================================
   RIGHT-CLICK QUICK-ACCESS MENU  (v0.7.4)
   Tiny 2-item flyout (Settings / Display) anchored at the click
   point, clamped to stay on-screen. Reuses the exact border
   glyphs already proven on UTM SE in draw_submenu() above rather
   than introducing any new extended character.
   ================================================================ */
/* 0.8.1: the menu is built for whatever was right-clicked.
   It used to be a fixed Settings/Display pair wherever you clicked, so
   the only way to unpin a desktop shortcut was the `-` key, which is not
   something anyone finds without being told.  Right-clicking an icon or
   a start-menu entry now offers the pin actions on the thing under the
   cursor; right-clicking bare desktop still gives the original two. */
#define CTXM_W      20
#define CTXM_MAX     8
#define CTXM_H      (ctx_nitems+2)

/* What a row does.  Numbered rather than a function pointer because two
   of them need the app the menu was opened on. */
#define CTXA_SETTINGS  0
#define CTXA_DISPLAY   1
#define CTXA_OPEN      2
#define CTXA_DESKTOP   3
#define CTXA_FAVORITE  4
#define CTXA_TASKBAR   5    /* v0.9.7 (E-4) */
#define CTXA_ICONSIZE  6    /* v0.9.7 (E-4) */
#define CTXA_F_UNPIN   7    /* v0.9.13: a file on the desktop */
#define CTXA_F_TRASH   8
#define CTXA_F_CODE    9
#define CTXA_TRASHAPP 10    /* v0.9.13: the Trash icon */

static void desktop_run_app(void (*fn)(void), const char *name, int fits);  /* with the main loop */

static int         ctx_app = -1;        /* registry index, or -1 for bare desktop */
static const char *ctx_labels[CTXM_MAX];
static int         ctx_action[CTXM_MAX];
static int         ctx_nitems = 0;

/* Build the menu for a registry index (or -1).  Called at open time, and
   again after a pin toggle so the label flips with the state it reports. */
static void ctx_build(int app){
    ctx_app   = app;
    ctx_nitems = 0;
    if(app >= DESKF_BASE){                       /* v0.9.13: a file's shortcut */
        int k=app-DESKF_BASE;
        ctx_labels[ctx_nitems]="Open";
        ctx_action[ctx_nitems++]=CTXA_OPEN;
        if(k<deskf_n && !vfs_is_dir(deskf[k]) && !ext_is(deskf_base(k),EXT_IMAGE) && !boot_is_classic()){
            ctx_labels[ctx_nitems]="Open in Haven Code";
            ctx_action[ctx_nitems++]=CTXA_F_CODE;
        }
        ctx_labels[ctx_nitems]="Remove from desktop";
        ctx_action[ctx_nitems++]=CTXA_F_UNPIN;
        if(k<deskf_n && !vfs_is_dir(deskf[k])){
            ctx_labels[ctx_nitems]="Move to Trash";
            ctx_action[ctx_nitems++]=CTXA_F_TRASH;
        }
        return;
    }
    if(app >= 0 && app < NREG && !strcmp(appreg[app].id,"trash")){
        ctx_labels[ctx_nitems]="Open";
        ctx_action[ctx_nitems++]=CTXA_OPEN;
        ctx_labels[ctx_nitems]="Empty Trash...";
        ctx_action[ctx_nitems++]=CTXA_TRASHAPP;
        ctx_labels[ctx_nitems]= pin_index(desk_ids,desk_n,"trash") >= 0 ? "Remove shortcut" : "Add to desktop";
        ctx_action[ctx_nitems++]=CTXA_DESKTOP;
        return;
    }
    if(app >= 0 && app < NREG){
        int on_desk = pin_index(desk_ids,desk_n,appreg[app].id) >= 0;
        int is_fav  = pin_index(fav_ids, fav_n, appreg[app].id) >= 0;
        ctx_labels[ctx_nitems]="Open";
        ctx_action[ctx_nitems++]=CTXA_OPEN;
        ctx_labels[ctx_nitems]= on_desk ? "Remove shortcut" : "Add to desktop";
        ctx_action[ctx_nitems++]=CTXA_DESKTOP;
        ctx_labels[ctx_nitems]= is_fav  ? "Unfavorite"      : "Add to favorites";
        ctx_action[ctx_nitems++]=CTXA_FAVORITE;
    }
    /* the Classic look's bar has no pins, and its icons one size */
    if(boot_is_classic()) ;
    else if(app >= 0 && app < NREG){
        ctx_labels[ctx_nitems]= pin_index(tb_ids,tb_n,appreg[app].id) >= 0
                                ? "Unpin from taskbar" : "Pin to taskbar";
        ctx_action[ctx_nitems++]=CTXA_TASKBAR;
    } else {
        extern int cfg_desk_small(void);
        ctx_labels[ctx_nitems]= cfg_desk_small() ? "Large icons" : "Small icons";
        ctx_action[ctx_nitems++]=CTXA_ICONSIZE;
    }
    ctx_labels[ctx_nitems]="Settings";
    ctx_action[ctx_nitems++]=CTXA_SETTINGS;
    ctx_labels[ctx_nitems]="Next theme";
    ctx_action[ctx_nitems++]=CTXA_DISPLAY;
}

/* Runs the action for a selected context-menu item. Shared by
   both the mouse-click and Enter-key activation paths so the
   behavior can't drift between the two.
   Returns 1 if the menu should stay open (a pin toggle, so the user can
   see the label flip and keep going), 0 if it should close. */
static int ctx_menu_activate(int sel){
    if(sel < 0 || sel >= ctx_nitems) return 0;
    switch(ctx_action[sel]){
    case CTXA_SETTINGS:
        app_settings_v2();
        return 0;
    case CTXA_DISPLAY: {
        int nt=(ui_current_theme()+1)%ui_theme_count();
        ui_set_theme(nt);
        { extern void settings_wall_follow(void); settings_wall_follow(); }
        char msg[32]="Theme: ";
        strcat(msg,ui_theme_name(nt));
        toast_info(msg);
        return 0;
    }
    case CTXA_OPEN:
        if(ctx_app>=0) desk_item_open(ctx_app);
        return 0;
    case CTXA_F_UNPIN:
        if(ctx_app>=DESKF_BASE){ deskf_remove(ctx_app-DESKF_BASE); icons_refresh(); toast_info("Removed from desktop -- the file is still there"); }
        return 0;
    case CTXA_F_CODE:
        if(ctx_app>=DESKF_BASE){ hcode_set_open(deskf[ctx_app-DESKF_BASE]); desktop_open_app("code"); }
        return 0;
    case CTXA_F_TRASH:
        if(ctx_app>=DESKF_BASE) desk_trash_file(ctx_app-DESKF_BASE);
        return 0;
    case CTXA_TRASHAPP:
        g_fm_empty=1;                       /* File Manager asks, in the folder */
        desktop_open_app("trash");
        return 0;
    case CTXA_DESKTOP: {
        if(ctx_app<0) return 0;
        int r=pin_toggle(PIN_FILE_DESK,desk_ids,&desk_n,appreg[ctx_app].id);
        icons_refresh();
        if(r<0) toast_warning("Desktop is full");
        else    toast_info(r?"Added to desktop":"Removed from desktop");
        ctx_build(ctx_app);          /* the label it just acted on has flipped */
        return 1;
    }
    case CTXA_TASKBAR: {
        if(ctx_app<0) return 0;
        if(pin_index(tb_ids,tb_n,appreg[ctx_app].id)<0 && tb_n>=TB_PIN_MAX){
            toast_warning("The taskbar holds 8 pins -- unpin one first"); return 1;
        }
        int r=pin_toggle(PIN_FILE_TB,tb_ids,&tb_n,appreg[ctx_app].id);
        if(r<0) toast_warning("Could not save the taskbar's pins");
        else    toast_info(r?"Pinned to the taskbar":"Unpinned from the taskbar");
        ctx_build(ctx_app);
        return 1;
    }
    case CTXA_ICONSIZE: {
        extern int cfg_desk_small(void); extern void cfg_set_desk_small(int); extern void cfg_save(void);
        cfg_set_desk_small(!cfg_desk_small()); cfg_save();
        icon_scroll_row=0;
        return 0;
    }
    case CTXA_FAVORITE: {
        if(ctx_app<0) return 0;
        int r=pin_toggle(PIN_FILE_FAV,fav_ids,&fav_n,appreg[ctx_app].id);
        if(r<0) toast_warning("Favorites is full");
        else    toast_info(r?"Added to favorites":"Removed from favorites");
        sub_refresh();               /* Favorites is a view of this list */
        ctx_build(ctx_app);
        return 1;
    }
    }
    return 0;
}

/* v0.9.10: "click menu is old" (Kyan, 25 Nov). With the window manager
   on, the same menu -- the same rows, the same actions -- in pixels
   (shell/pxmenu.c), at the pointer. A pin toggle leaves it open with its
   label flipped, as the old one did. Returns when it closes. */
static void ctx_run_pixel(int px, int py){
    extern int pxmenu_run(int x, int y, const char *title, const char *const *items, int n);
    for(;;){
        const char *title = ctx_app>=DESKF_BASE ? deskf_base(ctx_app-DESKF_BASE)
                          : ctx_app>=0 ? appreg[ctx_app].name : "Desktop";
        int sel = pxmenu_run(px, py, title, ctx_labels, ctx_nitems);
        if(sel<0) break;
        if(!ctx_menu_activate(sel)) break;
    }
}

static void draw_contextmenu(void){
    theme_t *th=ui_theme();
    int x=ctx_x, y=ctx_y;
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);

    /* 0.9.5.1: a header band naming what was clicked, then the rows. */
    for(int i=0;i<CTXM_W;i++) vga_putchar_at(' ',x+i,y,sf,sb);
    {
        const char *t = ctx_app>=DESKF_BASE ? deskf_base(ctx_app-DESKF_BASE)
                      : (ctx_app>=0 && ctx_app<NREG) ? appreg[ctx_app].name : "Desktop";
        int j=0; while(t[j] && j<CTXM_W-2){ vga_putchar_at(t[j],x+1+j,y,sf,sb); j++; }
    }
    for(int i=0;i<ctx_nitems;i++){
        int s=(i==ctx_sel);
        vga_color_t bg=s?sb:th->win_bg;
        vga_color_t fg=s?sf:th->win_fg;
        char row[CTXM_W+1]; int j=0;
        const char *n=ctx_labels[i];
        row[j++]=' ';
        while(*n&&j<CTXM_W) row[j++]=*n++;
        while(j<CTXM_W) row[j++]=' ';
        row[j]=0;
        vga_puts_at(row,x,y+1+i,fg,bg);
    }
    for(int i=0;i<CTXM_W;i++) vga_putchar_at(' ',x+i,y+1+ctx_nitems,th->win_fg,th->win_bg);
}

/* ── v0.9.6: OPEN APPS ON THE BAR ────────────────────────────────────
   One chip per open task, between the user's name and the alerts --
   grey for paused, green for one still running behind. Clicking a chip
   brings that app forward, like Alt+Tab. The chips are recorded as
   they are drawn so the click tests the same cells that were painted:
   the notification cluster's hit box drifted from its paint once
   (v0.8.8.7), and this does not get a chance to. */
#define CHIP_MAX TASK_MAX
static int chip_x0[CHIP_MAX], chip_x1[CHIP_MAX], chip_slot[CHIP_MAX], nchips;

static void draw_task_chips(void)
{
    theme_t *th = ui_theme();
    const int W = vga_cols(), Y = vga_rows() - 1;
    int x = 16 + (int)strlen(current_username()) + (current_user_admin() ? 8 : 0) + 1;
    const int end = W - 25 - 2;          /* ui.c's BELL_X, less a gap */
    nchips = 0;
    if(!task_ready()) return;
    int open = task_count() - 1, shown = 0;
    for(int sl = 1; sl < TASK_MAX && nchips < CHIP_MAX; sl++){
        int st = task_state(sl);
        if(st != TS_READY && st != TS_WAIT) continue;
        const char *nm = task_name(sl);
        char c[16]; int n = 0;
        c[n++] = ' ';
        if(!strncmp(nm, "job: ", 5)){
            /* A job's name is its command line; the chip says which job. */
            uint32_t id = task_id(sl);
            const char *j = "Job ";
            while(*j) c[n++] = *j++;
            if(id >= 10) c[n++] = (char)('0' + (id / 10) % 10);
            c[n++] = (char)('0' + id % 10);
        } else
            while(nm[n-1] && n < 12) { c[n] = nm[n-1]; n++; }
        c[n++] = ' '; c[n] = 0;
        int rest = open - shown - 1;     /* chips still to come after this */
        if(x + n + (rest > 0 ? 5 : 0) > end){
            if(open - shown > 0 && x + 4 <= end){
                char m[8]; int k = 0; int v = open - shown;
                m[k++] = ' '; m[k++] = '+';
                if(v >= 10) m[k++] = (char)('0' + v / 10);
                m[k++] = (char)('0' + v % 10); m[k++] = ' '; m[k] = 0;
                vga_puts_at(m, x, Y, VGA_WHITE, VGA_DARK_GREY);
            }
            break;
        }
        int run = task_running_behind(sl);
        vga_puts_at(c, x, Y, VGA_BLACK, run ? VGA_GREEN : VGA_LIGHT_GREY);
        chip_x0[nchips] = x; chip_x1[nchips] = x + n - 1; chip_slot[nchips] = sl;
        nchips++; shown++;
        x += n + 1;
    }
    (void)th;
}

static int task_chip_hit(int mx, int my)
{
    if(my != vga_rows() - 1) return -1;
    for(int i = 0; i < nchips; i++)
        if(mx >= chip_x0[i] && mx <= chip_x1[i]) return chip_slot[i];
    return -1;
}

#include "classic_desk.inc"

static void full_draw(int icon_sel, int m_state, int t_sel, int s_sel){
    (void)t_sel; (void)s_sel;
    vga_begin_frame();          /* v0.7.6: compose the whole frame off-screen */
    ui_erase_cursor();
    ui_draw_desktop();
    ui_draw_desktop_bars();
    draw_task_chips();
    int old = boot_is_classic();        /* v0.9.19.7 */
    (old ? classic_icons : draw_icons)(icon_sel, m_state!=0);
    (old ? classic_infopanel : draw_infopanel)();
    if(m_state==1||m_state==2) (old ? classic_topmenu : draw_topmenu)();
    if(m_state==2) (old ? classic_submenu : draw_submenu)();
    if(m_state==3) (old ? classic_contextmenu : draw_contextmenu)();
    if(mouse_is_ready()) ui_draw_cursor();
    vga_end_frame();            /* commit in a single pass */
}

static void app_texteditor_load(const char *filename);

/* ================================================================
   APPS
   ================================================================ */
static void app_shell(void){ vga_clear(); shell_run(); }

/* ── Calculator ─────────────────────────────────────────────────── */
#define CALC_HIST 12
#define CALC_HIST_FILE ".calc_history"

static char calc_hist[CALC_HIST][80];
static int  calc_hist_count = 0;
static int  calc_hist_loaded = 0;

static void calc_load_history(void){
    if(calc_hist_loaded) return;
    calc_hist_loaded=1;
    char buf[CALC_HIST*82+4];
    int n=vfs_read(CALC_HIST_FILE,buf,sizeof(buf)-1);
    if(n<=0) return;
    buf[n]=0; calc_hist_count=0;
    char *line=buf;
    while(*line && calc_hist_count<CALC_HIST){
        char *end=line; while(*end&&*end!='\n')end++;
        char sv=*end; *end=0;
        if(line[0]){
            strncpy(calc_hist[calc_hist_count],line,79);
            calc_hist[calc_hist_count][79]=0;
            calc_hist_count++;
        }
        *end=sv; line=end; if(*line=='\n')line++;
    }
}

static void calc_save_history(void){
    char buf[CALC_HIST*82+4]; int bp=0;
    for(int i=0;i<calc_hist_count;i++){
        for(int j=0;calc_hist[i][j];j++) buf[bp++]=calc_hist[i][j];
        buf[bp++]='\n';
    }
    buf[bp]=0;
    vfs_write(CALC_HIST_FILE,buf,(uint32_t)bp);
}

static void calc_push_history(const char *expr, int result){
    /* Build "expr = result" */
    char entry[80]; char rs[20];
    strncpy(entry,expr,60); entry[60]=0;
    strcat(entry," = ");
    itoa(result,rs,10); strcat(entry,rs);
    /* Shift if full */
    if(calc_hist_count>=CALC_HIST){
        for(int i=0;i<CALC_HIST-1;i++) strcpy(calc_hist[i],calc_hist[i+1]);
        calc_hist_count=CALC_HIST-1;
    }
    strncpy(calc_hist[calc_hist_count++],entry,79);
    calc_save_history();
}

/* Recursive descent evaluator: handles +,-,*,/,% and () */
static const char *g_ep;
static int calc_parse_expr(void);
static int calc_parse_term(void);
static int calc_parse_factor(void);

static void calc_skip_ws(void){ while(*g_ep==' ')g_ep++; }

static int calc_parse_factor(void){
    calc_skip_ws();
    int neg=0;
    if(*g_ep=='-'){ neg=1; g_ep++; }
    else if(*g_ep=='+') g_ep++;
    calc_skip_ws();
    int v=0;
    if(*g_ep=='('){
        g_ep++;
        v=calc_parse_expr();
        calc_skip_ws();
        if(*g_ep==')') g_ep++;
    } else {
        while(*g_ep>='0'&&*g_ep<='9'){ v=v*10+(*g_ep-'0'); g_ep++; }
    }
    return neg?-v:v;
}

static int calc_parse_term(void){
    int v=calc_parse_factor();
    while(1){
        calc_skip_ws();
        if(*g_ep=='*'){ g_ep++; int r=calc_parse_factor(); v*=r; }
        else if(*g_ep=='/'){ g_ep++; int r=calc_parse_factor(); v=r?v/r:0; }
        else if(*g_ep=='%'){ g_ep++; int r=calc_parse_factor(); v=r?v%r:0; }
        else break;
    }
    return v;
}

static int calc_parse_expr(void){
    int v=calc_parse_term();
    while(1){
        calc_skip_ws();
        if(*g_ep=='+'){ g_ep++; v+=calc_parse_term(); }
        else if(*g_ep=='-'){ g_ep++; v-=calc_parse_term(); }
        else break;
    }
    return v;
}

static int calc_eval(const char *expr, int *ok){
    g_ep=expr; *ok=1;
    int v=calc_parse_expr();
    calc_skip_ws();
    if(*g_ep&&*g_ep!='='){ *ok=0; return 0; }
    return v;
}

static int app_calc_px(void);
static void app_calculator(void){
    if(app_calc_px()) return;                  /* v0.9.19: in pixels when it has a window */
    calc_load_history();
    int hist_sel=-1; /* -1=typing, >=0=browsing history */
    char buf[64]=""; int pos=0;
    char result_str[32]=""; int has_result=0;

    while(1){
        vga_clear(); ui_draw_taskbar("Calculator");
        ui_draw_window(16,2,48,21,"Calculator  " HAVENDOS_VER);

        /* History panel */
        vga_puts_at("History",17,4,VGA_LIGHT_CYAN,VGA_BLACK);
        int show=calc_hist_count>10?10:calc_hist_count;
        for(int i=0;i<show;i++){
            int idx=calc_hist_count-show+i;
            int s=(hist_sel==idx);
            vga_color_t fg=s?VGA_BLACK:VGA_LIGHT_GREY;
            vga_color_t bg=s?VGA_LIGHT_GREY:VGA_BLACK;
            char row[47]; strncpy(row,calc_hist[idx],46); row[46]=0;
            /* Pad */
            int rl=(int)strlen(row);
            while(rl<46) row[rl++]=' ';
            row[46]=0;
            vga_puts_at(row,17,6+i,fg,bg);
        }
        if(!calc_hist_count)
            vga_puts_at("(no history yet)",17,8,VGA_DARK_GREY,VGA_BLACK);

        /* Input line */
        vga_puts_at("Expression:",17,18,VGA_WHITE,VGA_BLACK);
        char disp[48]; strncpy(disp,buf,46); disp[46]=0;
        int dl=(int)strlen(disp);
        while(dl<46) disp[dl++]=' ';
        disp[46]=0;
        vga_puts_at(disp,17,19,VGA_LIGHT_CYAN,VGA_BLACK);
        vga_set_cursor(17+pos,19);

        /* Result */
        if(has_result){
            vga_puts_at("= ",17,20,VGA_WHITE,VGA_BLACK);
            vga_puts_at(result_str,19,20,VGA_LIGHT_GREEN,VGA_BLACK);
        }

        vga_puts_at(" Up-Dn=history  Enter=calc  Ctrl+C=clear ",19,22,VGA_DARK_GREY,VGA_BLACK);

        int c=keyboard_waitchar();
        if(c==27){ return; }
        if(c==3){ /* Ctrl+C — clear */
            buf[0]=0; pos=0; has_result=0; result_str[0]=0; hist_sel=-1; continue;
        }
        if(c==0x148){ /* Up — browse history */
            if(calc_hist_count>0){
                if(hist_sel<0) hist_sel=calc_hist_count-1;
                else if(hist_sel>0) hist_sel--;
                /* Copy expression part (before " = ") to input */
                strncpy(buf,calc_hist[hist_sel],62);
                /* Truncate at " = " */
                char *eq=buf; while(*eq&&!(eq[0]==' '&&eq[1]=='=')){eq++;}
                if(*eq) *eq=0;
                pos=(int)strlen(buf);
                has_result=0;
            }
            continue;
        }
        if(c==0x150){ /* Down — browse history */
            if(hist_sel>=0){
                hist_sel++;
                if(hist_sel>=calc_hist_count){ hist_sel=-1; buf[0]=0; pos=0; }
                else {
                    strncpy(buf,calc_hist[hist_sel],62);
                    char *eq=buf; while(*eq&&!(eq[0]==' '&&eq[1]=='=')){eq++;}
                    if(*eq) *eq=0;
                    pos=(int)strlen(buf);
                }
                has_result=0;
            }
            continue;
        }
        if(c=='\n'||c=='\r'){
            if(!buf[0]) continue;
            int ok=0; int r=calc_eval(buf,&ok);
            if(ok){
                itoa(r,result_str,10);
                has_result=1;
                calc_push_history(buf,r);
            } else {
                strcpy(result_str,"Syntax error");
                has_result=1;
            }
            continue;
        }
        if((c=='\b'||c==127)&&pos>0){
            pos--; buf[pos]=0; has_result=0; hist_sel=-1; continue;
        }
        if(c>=32&&c<127&&pos<62){
            buf[pos++]=c; buf[pos]=0; has_result=0; hist_sel=-1;
        }
    }
}

/* ═══════════════════════════════════════════════════════════
   NOTEPAD — Full screen text editor (v0.7.4)
   Layout: row 0 = taskbar, row 1 = title bar,
           rows 2-22 = content (21 lines visible),
           row 23 = status bar, row 24 = hint bar
   New in v0.7.4:
     - Selection with Shift+arrows (highlighted in reverse)
     - Ctrl+C copy selection, Ctrl+X cut selection, Ctrl+V paste
     - Right-click context menu: Copy / Cut / Paste / Select All
     - Multi-line clipboard (up to ED_CLIP_LINES lines)
   ═══════════════════════════════════════════════════════════ */
/* v0.9.7.8: 4000 lines of up to 126 characters (Kyan, 24 Nov: "200 lines
   is small"). Was 200 lines of 78. About 1 MB together with the one file
   buffer below, which load and save now share. */
#define ED_ROWS        4000  /* max lines in buffer            */
#define ED_COLS        128   /* max chars per line, + the NUL  */
/* v0.7.19 — these were compile-time 21 and 74, pinned to 80x25.  In 80x50,
   90x30 or 90x60 the editor therefore drew a 21x74 box in the top-left of the
   screen and left the rest of it holding whatever was there before, which is
   the "desktop apps render top-left instead of centred" report.
   ed_vrows()/ed_vcols() reproduce 21 and 74 EXACTLY at 80x25, so the familiar
   layout does not shift; tests/test_edgeom.c checks that. */
#define ED_VROWS       (ed_vrows())
#define ED_VCOLS       (ed_vcols())
#define ED_LNPAD       5     /* line number gutter width       */
#define ED_CLIP_LINES  64    /* max lines in clipboard         */

static char  ed_buf[ED_ROWS][ED_COLS];
/* The file as bytes, for load and save -- one buffer, not one each. */
static char  ed_io[ED_ROWS*(ED_COLS+2)];
static char  ed_filename[48];
static int   ed_dirty;
static int   ed_insert;

/* ── Selection state ─────────────────────────────────────── */
static int ed_sel_active;    /* 1 if selection exists          */
static int ed_sel_sr;        /* selection start row            */
static int ed_sel_sc;        /* selection start col            */
static int ed_sel_er;        /* selection end   row            */
static int ed_sel_ec;        /* selection end   col            */

/* ── Multi-line clipboard ─────────────────────────────────── */
static char ed_clip[ED_CLIP_LINES][ED_COLS];

/* Rows 0 and 1 are the desktop status bar and the editor title bar; the last
   two rows are the status and hint bars.  Everything between is text. */
int ed_vrows(void)
{
    int r = vga_rows() - 4;
    if(r < 4)       r = 4;              /* a 8-row mode would be unusable */
    if(r > ED_ROWS) r = ED_ROWS;
    return r;
}

/* The line-number gutter takes ED_LNPAD, and the last cell is left alone. */
int ed_vcols(void)
{
    int c = vga_cols() - ED_LNPAD - 1;
    if(c < 16)      c = 16;
    if(c > ED_COLS) c = ED_COLS;        /* the buffer is only this wide */
    return c;
}
static int  ed_clip_lines;   /* number of lines in clipboard   */

/* ── Helpers ──────────────────────────────────────────────── */
static int ed_last_row(void){
    int r=0;
    for(int i=0;i<ED_ROWS;i++) if(ed_buf[i][0]) r=i;
    return r;
}

/* Normalise selection so sr/sc <= er/ec */
static void ed_sel_norm(int *sr,int *sc,int *er,int *ec){
    if(*sr>*er||((*sr)==(*er)&&*sc>*ec)){
        int tr=*sr; *sr=*er; *er=tr;
        int tc=*sc; *sc=*ec; *ec=tc;
    }
}

/* Is position (row,col) inside the current selection? */
static int ed_in_sel(int row,int col){
    if(!ed_sel_active) return 0;
    int sr=ed_sel_sr,sc=ed_sel_sc,er=ed_sel_er,ec=ed_sel_ec;
    ed_sel_norm(&sr,&sc,&er,&ec);
    if(row<sr||row>er) return 0;
    if(row==sr&&col<sc) return 0;
    if(row==er&&col>=ec) return 0;
    return 1;
}

/* ── Draw the full editor screen ────────────────────────────
   Highlights selected region in reverse (cyan bg / black fg) */
static void ed_redraw(int cur_row, int cur_col, int scroll_row, int scroll_col)
{
    /* Title bar.  W and the two bar rows come from the active mode; at 80x25
       they evaluate to the columns this code used to hard-code. */
    const int W  = vga_cols();
    const int SB = vga_rows() - 2;      /* status bar */
    const int HB = vga_rows() - 1;      /* hint bar   */
    /* 0.9.5.1: the file line is quiet text under the app bar, not a
       second coloured bar. */
    for(int x=0;x<W;x++) vga_putchar_at(' ',x,1,VGA_WHITE,VGA_BLACK);
    vga_puts_at("File",1,1,VGA_DARK_GREY,VGA_BLACK);
    if(ed_filename[0]) vga_puts_at(ed_filename,7,1,VGA_WHITE,VGA_BLACK);
    else               vga_puts_at("untitled",7,1,VGA_LIGHT_GREY,VGA_BLACK);
    if(ed_dirty)       vga_puts_at("modified",W-26,1,VGA_YELLOW,VGA_BLACK);
    vga_puts_at(ed_insert?"insert":"overwrite",W-11,1,VGA_DARK_GREY,VGA_BLACK);
    if(ed_sel_active)  vga_puts_at("selection",W-37,1,VGA_LIGHT_CYAN,VGA_BLACK);

    /* Content area */
    for(int vr=0;vr<ED_VROWS;vr++){
        int br = vr + scroll_row;
        /* Line number gutter */
        char ln[6]="     ";
        if(br<ED_ROWS){
            char tmp[6]; utoa((uint32_t)(br+1),tmp,10);
            int tl=(int)strlen(tmp);
            for(int i=0;i<tl&&i<4;i++) ln[3-tl+1+i]=tmp[i];
        }
        vga_color_t lgc = (br==cur_row)?VGA_LIGHT_CYAN:VGA_DARK_GREY;
        vga_puts_at(ln, 0, 2+vr, lgc, VGA_BLACK);
        vga_putchar_at('|', ED_LNPAD-1, 2+vr, VGA_DARK_GREY, VGA_BLACK);

        /* Line content — char by char so we can highlight selection.
           v0.9.7.8: only up to the line's end. Deleting and joining lines
           copies with strcpy(), which leaves the old bytes after the new
           NUL, and this loop drew every cell of the row -- so a cut of
           several lines left their text on screen, first letter blanked,
           over a buffer that was empty. Found by harness/notepad_0978.py. */
        int blen = (br<ED_ROWS) ? (int)strlen(ed_buf[br]) : 0;
        for(int dc=0;dc<ED_VCOLS;dc++){
            int bc = dc + scroll_col;
            char ch = (bc<blen) ? ed_buf[br][bc] : 0;
            if(!ch) ch=' ';
            int in_s = ed_in_sel(br,bc);
            vga_color_t fg = in_s ? VGA_BLACK   : (br==cur_row?VGA_WHITE:VGA_LIGHT_GREY);
            vga_color_t bg = in_s ? VGA_CYAN     : VGA_BLACK;
            vga_putchar_at(ch, ED_LNPAD+dc, 2+vr, fg, bg);
        }
    }

    /* Status bar */
    for(int x=0;x<W;x++) vga_putchar_at(' ',x,SB,VGA_BLACK,VGA_CYAN);
    char pos[32]; char rn[8]; char cn[8];
    utoa((uint32_t)(cur_row+1),rn,10); utoa((uint32_t)(cur_col+1),cn,10);
    strcpy(pos,"Ln:"); strcat(pos,rn); strcat(pos," Col:"); strcat(pos,cn);
    vga_puts_at(pos,1,SB,VGA_BLACK,VGA_CYAN);
    if(ed_filename[0]) vga_puts_at(ed_filename,20,SB,VGA_BLACK,VGA_CYAN);
    else               vga_puts_at("Untitled",20,SB,VGA_BLACK,VGA_CYAN);
    vga_puts_at(ed_dirty?"*Modified*":"          ",40,SB,VGA_BLACK,VGA_CYAN);
    if(ed_sel_active)  vga_puts_at("SELECTION",52,SB,VGA_BLUE,VGA_YELLOW);

    /* Hint bar */
    for(int x=0;x<W;x++) vga_putchar_at(' ',x,HB,VGA_DARK_GREY,VGA_BLACK);
    vga_puts_at("^S=Save ^W=SaveAs ^Q=Quit ^C=Copy ^X=Cut ^V=Paste ^A=All",1,HB,VGA_DARK_GREY,VGA_BLACK);

    /* Cursor */
    int scr_c = cur_col - scroll_col;
    int scr_r = cur_row - scroll_row;
    if(scr_c>=0&&scr_c<ED_VCOLS&&scr_r>=0&&scr_r<ED_VROWS)
        vga_set_cursor(ED_LNPAD+scr_c, 2+scr_r);
}

/* ── Basic edit operations ───────────────────────────────── */
static void ed_insert_char(int row, int col, char c){
    int len=(int)strlen(ed_buf[row]);
    if(len>=ED_COLS-2) return;
    for(int i=len;i>=col;i--) ed_buf[row][i+1]=ed_buf[row][i];
    ed_buf[row][col]=c;
    ed_dirty=1;
}
static void ed_delete_char(int row, int col){
    int len=(int)strlen(ed_buf[row]);
    if(col>=len) return;
    for(int i=col;i<len;i++) ed_buf[row][i]=ed_buf[row][i+1];
    ed_dirty=1;
}
static void ed_join_lines(int row){
    if(row>=ED_ROWS-1) return;
    int la=(int)strlen(ed_buf[row]);
    int lb=(int)strlen(ed_buf[row+1]);
    if(la+lb<ED_COLS-1){
        strcat(ed_buf[row],ed_buf[row+1]);
        for(int i=row+1;i<ED_ROWS-1;i++) strcpy(ed_buf[i],ed_buf[i+1]);
        ed_buf[ED_ROWS-1][0]=0;
        ed_dirty=1;
    }
}
static void ed_split_line(int row, int col){
    if(row>=ED_ROWS-2) return;
    for(int i=ED_ROWS-1;i>row+1;i--) strcpy(ed_buf[i],ed_buf[i-1]);
    strcpy(ed_buf[row+1], ed_buf[row]+col);
    ed_buf[row][col]=0;
    ed_dirty=1;
}

/* ── v0.9.7.8: WRAPPING AT THE EDGE OF THE SCREEN ─────────────────
   Kyan, 24 Nov: a new line when the text reaches the edge. After each
   typed character, a line longer than the visible width is split at its
   last space before the edge -- the word that crossed it moves down
   whole -- or at the edge itself when there is no space. The cursor
   follows its character. The break is a real line break in the file,
   as on a typewriter. */
static int ed_wrap_width(void){
    /* One less than the view: the cursor sits AFTER the last character,
       and at ED_VCOLS it would be off the edge -- the view scrolled one
       column sideways a keystroke before the wrap, and stayed there. */
    int w = ED_VCOLS - 1;
    if(w > ED_COLS-3) w = ED_COLS-3;   /* so ed_insert_char never refuses */
    if(w < 8) w = 8;
    return w;
}
static void ed_wrap(int *crow, int *ccol){
    int row=*crow, W=ed_wrap_width();
    int len=(int)strlen(ed_buf[row]);
    if(len<=W || row>=ED_ROWS-2) return;
    int br=W;
    while(br>0 && ed_buf[row][br]!=' ') br--;
    if(br<=0) br=W;                    /* one long word: break at the edge */
    else br++;                         /* keep the space on this line     */
    ed_split_line(row, br);
    /* a trailing space at the break serves no one */
    { int l=(int)strlen(ed_buf[row]); if(l>0&&ed_buf[row][l-1]==' ') ed_buf[row][l-1]=0; }
    if(*ccol>=br){ *crow=row+1; *ccol-=br; }
}

/* ── Clipboard operations ────────────────────────────────── */

/* ── v0.9.7 (E-2): the editor's lines and the shared clipboard ──────
   ed_clip[] stays the editor's working copy; shell/clipboard.c is the
   one every app reads. Each copy or cut publishes to it, and a paste
   first takes it back if another app (or another editor) set it since. */
#include "../include/clipboard.h"
static uint32_t ed_clip_serial;
static void ed_clip_publish(void){
    static char t[CLIP_MAX];
    int n=0;
    for(int l=0;l<ed_clip_lines;l++){
        for(int i=0;ed_clip[l][i]&&n<CLIP_MAX-1;i++) t[n++]=ed_clip[l][i];
        if(l<ed_clip_lines-1&&n<CLIP_MAX-1) t[n++]='\n';
    }
    clip_set(t,n);
    ed_clip_serial=clip_serial();
}
static void ed_clip_pull(void){
    static char t[CLIP_MAX+1];
    if(clip_serial()==ed_clip_serial) return;
    ed_clip_serial=clip_serial();
    int n=clip_get(t,sizeof t), l=0, c=0;
    for(int i=0;i<ED_CLIP_LINES;i++) ed_clip[i][0]=0;
    ed_clip_lines=n?1:0;
    for(int i=0;i<n&&l<ED_CLIP_LINES;i++){
        if(t[i]=='\r') continue;
        if(t[i]=='\n'){ ed_clip[l][c]=0; l++; c=0; if(l<ED_CLIP_LINES) ed_clip_lines=l+1; continue; }
        if(c<ED_COLS-1) ed_clip[l][c++]=t[i];
        ed_clip[l][c]=0;
    }
}

/* Copy selection into clipboard. Returns 1 if something was copied. */
static int ed_copy_sel(void){
    if(!ed_sel_active) return 0;
    int sr=ed_sel_sr,sc=ed_sel_sc,er=ed_sel_er,ec=ed_sel_ec;
    ed_sel_norm(&sr,&sc,&er,&ec);
    for(int i=0;i<ED_CLIP_LINES;i++) ed_clip[i][0]=0;
    ed_clip_lines=0;
    for(int r=sr;r<=er&&ed_clip_lines<ED_CLIP_LINES;r++){
        int from=(r==sr)?sc:0;
        int to  =(r==er)?ec:(int)strlen(ed_buf[r]);
        int n=to-from; if(n<0)n=0;
        if(n>=ED_COLS) n=ED_COLS-1;
        for(int i=0;i<n;i++) ed_clip[ed_clip_lines][i]=ed_buf[r][from+i];
        ed_clip[ed_clip_lines][n]=0;
        ed_clip_lines++;
    }
    ed_clip_publish();                   /* v0.9.7: every app can paste it */
    return 1;
}

/* Delete selected text, return new cursor position */
static void ed_delete_sel(int *crow,int *ccol){
    if(!ed_sel_active) return;
    int sr=ed_sel_sr,sc=ed_sel_sc,er=ed_sel_er,ec=ed_sel_ec;
    ed_sel_norm(&sr,&sc,&er,&ec);
    if(sr==er){
        /* Single line — remove chars sc..ec.
           v0.9.7.8: a loop stood here first, before the one below:
               ed_buf[sr][i]=ed_buf[sr][i+(ec-sc)<len-i?ec-sc:0];
           `<` binds tighter than `?:`, so its index was 0 or ec-sc -- it
           filled the line from sc on with copies of one character, and the
           shift below then moved that rubble. Every Ctrl+X (and menu Cut)
           of a selection within one line scrambled the line. Removed. */
        int len=(int)strlen(ed_buf[sr]);
        int rmv=ec-sc; if(rmv<0)rmv=0;
        for(int i=sc;i<len-rmv;i++) ed_buf[sr][i]=ed_buf[sr][i+rmv];
        for(int i=len-rmv;i<len;i++) ed_buf[sr][i]=0;
    } else {
        /* Multi-line: keep head of sr up to sc, keep tail of er from ec */
        /* Merge sr tail with er tail */
        ed_buf[sr][sc]=0;
        strncat(ed_buf[sr], ed_buf[er]+ec, ED_COLS-sc-1);
        /* Delete lines sr+1 .. er */
        int del=er-sr;
        for(int i=sr+1;i<ED_ROWS-del;i++) strcpy(ed_buf[i],ed_buf[i+del]);
        for(int i=ED_ROWS-del;i<ED_ROWS;i++) ed_buf[i][0]=0;
    }
    *crow=sr; *ccol=sc;
    ed_sel_active=0;
    ed_dirty=1;
}

/* Paste clipboard at cursor position */
static void ed_paste(int *crow,int *ccol){
    ed_clip_pull();                      /* v0.9.7: what another app copied */
    if(ed_clip_lines==0) return;
    if(ed_sel_active) ed_delete_sel(crow,ccol);
    int r=*crow, c=*ccol;
    if(ed_clip_lines==1){
        /* Single-line paste: insert inline */
        int n=(int)strlen(ed_clip[0]);
        for(int i=0;i<n;i++){ ed_insert_char(r,c+i,ed_clip[0][i]); }
        *ccol=c+n;
    } else {
        /* Multi-line: split current line, insert clip lines */
        ed_split_line(r,c);
        /* First clip line appends to r */
        int n0=(int)strlen(ed_clip[0]);
        for(int i=0;i<n0;i++) ed_insert_char(r,(int)strlen(ed_buf[r]),ed_clip[0][i]);
        /* Middle lines: insert new rows */
        for(int cl=1;cl<ed_clip_lines-1;cl++){
            /* shift rows down */
            for(int i=ED_ROWS-1;i>r+cl+1;i--) strcpy(ed_buf[i],ed_buf[i-1]);
            strncpy(ed_buf[r+cl],ed_clip[cl],ED_COLS-1);
        }
        /* Last clip line prepends to what was r+1 */
        int last=ed_clip_lines-1;
        int nr=r+last;
        if(nr<ED_ROWS){
            char tmp[ED_COLS]; strncpy(tmp,ed_buf[nr],ED_COLS-1); tmp[ED_COLS-1]=0;
            strncpy(ed_buf[nr],ed_clip[last],ED_COLS-1);
            strncat(ed_buf[nr],tmp,ED_COLS-1-(int)strlen(ed_buf[nr]));
            *crow=nr; *ccol=(int)strlen(ed_clip[last]);
        }
    }
    ed_dirty=1;
}

/* ── Right-click context menu ────────────────────────────── */
/* Shows a small popup at a fixed position, returns chosen action:
   0=nothing, 1=copy, 2=cut, 3=paste, 4=select all             */
/* ── v0.9.7: A POPUP MENU THE MOUSE CAN USE ─────────────────────────
   For Files' right-click menu (exception E-3) and the editor's. Drawn
   at (x, y), moved in to fit the screen. The mouse highlights what it
   is over and a click picks it; a click anywhere else, a right-click,
   or ESC cancels; Up, Down and Enter work as they always did. Returns
   the item, 1-based, or 0. The caller redraws what was under it. */
static int popup_menu(int x, int y, const char *const *items, int n)
{
    extern int  mouse_get_clicks(void);
    extern void kpoll_sleep_ms(uint32_t);
    const theme_t *th=ui_theme();
    int w=0, sel=0, W=vga_cols(), H=vga_rows();
    for(int i=0;i<n;i++){ int l=(int)strlen(items[i]); if(l>w) w=l; }
    w+=4;
    if(x+w>W) x=W-w;
    if(x<0) x=0;
    if(y+n+2>H) y=H-n-2;
    if(y<0) y=0;
    int lmx=-1, lmy=-1;
    /* v0.9.18.8: a press the window manager takes -- the taskbar, a title
       bar, another window -- closes the menu too; it used to act and leave
       the menu standing in this window (Kyan, 20 Dec) */
    extern unsigned mouse_wm_click_seq(void);
    extern void mouse_repost_clicks(int edges);
    unsigned wseq = mouse_is_ready() ? mouse_wm_click_seq() : 0;
    if(mouse_is_ready()){ mouse_get_clicks(); mouse_get(&lmx,&lmy,&sel); sel=0; }   /* the click that opened it */
    for(;;){
        for(int xx=x;xx<x+w;xx++){
            vga_putchar_at(' ',xx,y,VGA_WHITE,th->accent);
            vga_putchar_at(' ',xx,y+n+1,VGA_WHITE,th->accent);
        }
        for(int i=0;i<n;i++){
            vga_color_t bg=(i==sel)?VGA_BLUE:VGA_DARK_GREY;
            vga_color_t fg=(i==sel)?VGA_WHITE:VGA_LIGHT_GREY;
            for(int xx=x;xx<x+w;xx++) vga_putchar_at(' ',xx,y+1+i,fg,bg);
            vga_puts_at(items[i],x+2,y+1+i,fg,bg);
        }
        if(mouse_is_ready()) ui_draw_cursor();
        vga_flush();
        for(;;){
            int k=keyboard_getchar();
            if(k!=-1){
                ui_erase_cursor();
                if(k==0x148){ if(sel>0) sel--; break; }
                if(k==0x150){ if(sel<n-1) sel++; break; }
                if(k=='\n'||k=='\r') return sel+1;
                if(k==27) return 0;
                continue;
            }
            if(mouse_is_ready()){
                int mx,my,mb,cl, in;
                mouse_get(&mx,&my,&mb);
                in = mx>=x && mx<x+w && my>=y+1 && my<y+1+n;
                cl = mouse_get_clicks();
                if(cl&1){ ui_erase_cursor(); return in ? my-y : 0; }
                /* v0.9.18.8: a right-click elsewhere is handed back, so
                   the app opens its menu THERE, as on Windows */
                if(cl&2){ ui_erase_cursor(); if(!in) mouse_repost_clicks(2); return 0; }
                if(mouse_wm_click_seq()!=wseq){ ui_erase_cursor(); return 0; }
                /* hover follows the mouse only when it MOVES: a pointer
                   resting over the menu must not undo the arrow keys */
                if(mx!=lmx || my!=lmy){
                    lmx=mx; lmy=my;
                    if(in && my-y-1!=sel){ ui_erase_cursor(); sel=my-y-1; break; }
                }
                ui_draw_cursor();
            }
            kpoll_sleep_ms(10);
        }
    }
}

static int ed_ctx_menu(int x, int y){
    /* v0.9.7: the shared popup -- the mouse picks from it now.
       v0.9.18.8: at the pointer, not always at column 20, row 8 */
    static const char *const items[]={"Copy","Cut","Paste","Select All"};
    return popup_menu(x,y,items,4);
}

/* ── Save prompt ─────────────────────────────────────────── */
static void ed_save_prompt(void){
    if(!ed_filename[0]){
        int pr = vga_rows() - 2;
        for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,pr,VGA_BLACK,VGA_CYAN);
        vga_puts_at("Save as: ",0,pr,VGA_BLACK,VGA_CYAN);
        vga_set_cursor(9,pr);
        int sp=0; char name[48]; name[0]=0;
        while(1){
            int k=keyboard_waitchar();
            if(k=='\n'||k=='\r') break;
            if(k==27){return;}
            /* v0.9.7.8: row pr, not 23 -- on a screen taller than 25 rows
               the name was typed into the middle of the text */
            if(k=='\b'&&sp>0){sp--;name[sp]=0;vga_putchar_at(' ',9+sp,pr,VGA_BLACK,VGA_CYAN);vga_set_cursor(9+sp,pr);}
            else if(k>=32&&k<127&&sp<46){name[sp++]=k;name[sp]=0;vga_putchar_at(k,9+sp-1,pr,VGA_BLACK,VGA_CYAN);vga_set_cursor(9+sp,pr);}
        }
        if(name[0]) strncpy(ed_filename,name,47);
        else return;
    }
    char *fbuf=ed_io;
    int p=0;
    for(int r=0;r<ED_ROWS;r++){
        int l=(int)strlen(ed_buf[r]);
        for(int i=0;i<l;i++) fbuf[p++]=ed_buf[r][i];
        fbuf[p++]='\n';
        if(r==ed_last_row()) break;
    }
    int wr_result = vfs_write(ed_filename,fbuf,p);
    if(wr_result >= 0){
        ed_dirty=0;
        int pr = vga_rows() - 2;
        for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,pr,VGA_BLACK,VGA_CYAN);
        vga_puts_at("Saved.",0,pr,VGA_BLACK,VGA_CYAN);
        if(!vfs_using_disk())   /* v0.9.3: was !fat16, wrong on FAT32 */
            vga_puts_at("(RAMFS - lost on reboot, no persistent disk)",10,pr,VGA_YELLOW,VGA_CYAN);
        sleep_ms(1400);
    } else {
        /* Save genuinely failed — do NOT clear the dirty flag, and
           make this loud rather than silently pretending it worked.
           Held on screen deliberately longer than a success message
           since this is the case the person actually needs to see. */
        int pr = vga_rows() - 2;
        for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,pr,VGA_BLACK,VGA_RED);
        vga_puts_at(" SAVE FAILED - changes NOT written to disk! Try again. ",0,pr,VGA_WHITE,VGA_RED);
        sleep_ms(2200);
    }
}

/* ── Main editor loop ────────────────────────────────────── */
static void app_texteditor_run(void){
    um_set_mode(0);   /* v0.9.6.3: Notepad reads the mouse itself */
    vga_clear();
    ui_draw_taskbar("Text Editor");
    int crow=0,ccol=0,srow=0,scol=0;
    ed_sel_active=0;
    ed_redraw(crow,ccol,srow,scol);

    while(1){
        /* Poll mouse for right-click context menu */
        extern void mouse_get(int*,int*,int*);
        extern int  mouse_is_ready(void);
        if(mouse_is_ready()){
            int mx,my,mb; mouse_get(&mx,&my,&mb);
            if(mb&2){   /* right button */
                /* ── WAIT FOR RELEASE, BUT NOT FOREVER ───────────────
                   This was `do { mouse_get(&mx,&my,&mb); } while(mb&2);`
                   and it was an unbounded wait on a hardware event with
                   no way out of it. With a USB mouse it never ended at
                   all, because nothing in the loop polled USB -- fixed
                   in drivers/mouse.c, where mouse_get() now drains it.

                   The bound stays anyway. A mouse unplugged with its
                   button down, or a packet lost mid-report, leaves a
                   button stuck down, and a loop that waits for a thing
                   that is not coming is a frozen machine either way.
                   Two seconds at 100 Hz, and a keypress gets out. */
                int guard = 200;
                do {
                    mouse_get(&mx,&my,&mb);
                    if(keyboard_getchar() == 27) break;   /* ESC */
                    sleep_ms(10);
                } while((mb&2) && --guard > 0);
                int act=ed_ctx_menu(mx,my);
                if(act==1){                        /* Copy */
                    ed_copy_sel();
                } else if(act==2){                 /* Cut  */
                    ed_copy_sel();
                    ed_delete_sel(&crow,&ccol);
                } else if(act==3){                 /* Paste */
                    ed_paste(&crow,&ccol);
                } else if(act==4){                 /* Select All */
                    ed_sel_active=1;
                    ed_sel_sr=0; ed_sel_sc=0;
                    int lr=ed_last_row();
                    ed_sel_er=lr; ed_sel_ec=(int)strlen(ed_buf[lr]);
                }
                ed_redraw(crow,ccol,srow,scol);
                continue;
            }
        }

        /* ── v0.9.7 (E-2): KEYS AND THE MOUSE, EVERY PASS ─────────────
           This was keyboard_waitchar(): the mouse was looked at only
           after a key, so on the HP the pointer never showed here and a
           click did nothing until something was typed. Now the pointer
           is drawn while waiting; a click puts the cursor where it
           points, a drag selects, Shift+click extends, the wheel
           scrolls three lines a notch. A right-click goes to the menu
           at the top of the loop, as before. */
        int c=-1;
        {
            static int drag, dr, dc;
            extern int  mouse_get_wheel(void);
            extern int  kbd_shift(void);
            extern void kpoll_sleep_ms(uint32_t);
            vga_flush();
            for(;;){
                c=keyboard_getchar();
                if(c!=-1) break;
                if(mouse_is_ready()){
                    int mx,my,mb,w;
                    mouse_get(&mx,&my,&mb);
                    ui_draw_cursor();
                    w=mouse_get_wheel();
                    if(w){
                        int n=3*(w>0?w:-w);
                        while(n--){
                            if(w>0&&crow>0) crow--;
                            else if(w<0&&crow<ed_last_row()) crow++;
                        }
                        { int l=(int)strlen(ed_buf[crow]); if(ccol>l) ccol=l; }
                        c=-2; break;
                    }
                    if(mb&2){ c=-3; break; }
                    if(mb&1){
                        int tr=srow+(my-2), tc=scol+(mx-ED_LNPAD);
                        if(my>=2 && my<2+ED_VROWS && mx>=ED_LNPAD){
                            int l;
                            if(tr>ed_last_row()) tr=ed_last_row();
                            if(tr<0) tr=0;
                            l=(int)strlen(ed_buf[tr]);
                            if(tc>l) tc=l;
                            if(tc<0) tc=0;
                            if(!drag){
                                drag=1;
                                if(kbd_shift()){
                                    if(!ed_sel_active){ ed_sel_active=1; ed_sel_sr=crow; ed_sel_sc=ccol; }
                                    dr=ed_sel_sr; dc=ed_sel_sc;
                                    ed_sel_er=tr; ed_sel_ec=tc;
                                } else { ed_sel_active=0; dr=tr; dc=tc; }
                                crow=tr; ccol=tc; c=-2; break;
                            }
                            if(tr!=crow||tc!=ccol){
                                ed_sel_active=1; ed_sel_sr=dr; ed_sel_sc=dc;
                                ed_sel_er=tr; ed_sel_ec=tc;
                                crow=tr; ccol=tc; c=-2; break;
                            }
                        }
                    } else drag=0;
                }
                kpoll_sleep_ms(10);
            }
        }
        if(c==-3) continue;                  /* the right-click menu, above */
        if(c==-2){
            if(ed_sel_active&&ed_sel_sr==ed_sel_er&&ed_sel_sc==ed_sel_ec) ed_sel_active=0;
            if(crow<srow) srow=crow;
            if(crow>=srow+ED_VROWS) srow=crow-ED_VROWS+1;
            if(ccol<scol) scol=ccol;
            if(ccol>=scol+ED_VCOLS) scol=ccol-ED_VCOLS+1;
            ui_erase_cursor();
            ed_redraw(crow,ccol,srow,scol);
            continue;
        }
        ui_erase_cursor();
        extern int kbd_shift(void);
        int shift=kbd_shift();

        /* ── Ctrl combos (handled before nav so they always fire) ── */
        if(c==('a'&0x1F)){                   /* Ctrl+A select all */
            ed_sel_active=1;
            ed_sel_sr=0; ed_sel_sc=0;
            int lr=ed_last_row();
            ed_sel_er=lr; ed_sel_ec=(int)strlen(ed_buf[lr]);
        } else if(c==('c'&0x1F)){            /* Ctrl+C copy */
            ed_copy_sel();
        } else if(c==('s'&0x1F)){            /* Ctrl+S save */
            ed_save_prompt();
        } else if(c==('w'&0x1F)){            /* Ctrl+W save as (new name) */
            /* Clear filename so ed_save_prompt always asks for a new name */
            char old_fname[48];
            strncpy(old_fname, ed_filename, 47); old_fname[47]=0;
            ed_filename[0] = 0;
            ed_save_prompt();
            /* If the user cancelled (ESC in the prompt), restore old name */
            if(!ed_filename[0]) strncpy(ed_filename, old_fname, 47);
        } else if(c==('q'&0x1F)||c==27){     /* Ctrl+Q / ESC quit */
            if(ed_dirty){
                int pr = vga_rows() - 2;
                for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,pr,VGA_BLACK,VGA_RED);
                vga_puts_at(" Unsaved! Q=Discard  S=Save  ESC=Cancel",0,pr,VGA_WHITE,VGA_RED);
                int k=keyboard_waitchar();
                if(k==('q'&0x1F)||k=='q'||k=='Q') break;
                else if(k==('s'&0x1F)||k=='s'||k=='S'){ ed_save_prompt(); break; }
            } else break;
        } else if(c==('x'&0x1F)){            /* Ctrl+X cut */
            if(ed_sel_active){
                ed_copy_sel();
                ed_delete_sel(&crow,&ccol);
            } else {
                for(int i=0;i<ED_CLIP_LINES;i++) ed_clip[i][0]=0;
                ed_clip_lines=1;
                strncpy(ed_clip[0],ed_buf[crow],ED_COLS-1);
                ed_clip_publish();       /* v0.9.7 */
                for(int i=crow;i<ED_ROWS-1;i++) strcpy(ed_buf[i],ed_buf[i+1]);
                ed_buf[ED_ROWS-1][0]=0;
                if(crow>ed_last_row()&&crow>0) crow--;
                ccol=0; ed_dirty=1;
            }
        } else if(c==('v'&0x1F)){            /* Ctrl+V paste */
            ed_paste(&crow,&ccol);
        } else if(c==('n'&0x1F)){            /* Ctrl+N new */
            for(int i=0;i<ED_ROWS;i++) memset(ed_buf[i],0,ED_COLS);
            ed_filename[0]=0; ed_dirty=0; ed_sel_active=0;
            crow=0; ccol=0; srow=0; scol=0;
        }
        /* ── Navigation ─────────────────────────────────────────── */
        else if(c==0x148){                   /* Up */
            if(crow>0){ crow--;
              int l=(int)strlen(ed_buf[crow]); if(ccol>l) ccol=l; }
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=crow+1;ed_sel_sc=ccol;}
                        ed_sel_er=crow; ed_sel_ec=ccol; }
            else ed_sel_active=0;
        } else if(c==0x150){                 /* Down */
            if(crow<ed_last_row()&&crow<ED_ROWS-1){ crow++;
              int l=(int)strlen(ed_buf[crow]); if(ccol>l) ccol=l; }
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=crow-1;ed_sel_sc=ccol;}
                        ed_sel_er=crow; ed_sel_ec=ccol; }
            else ed_sel_active=0;
        } else if(c==0x14B){                 /* Left */
            int pr=crow, pc=ccol;
            if(ccol>0) ccol--;
            else if(crow>0){ crow--; ccol=(int)strlen(ed_buf[crow]); }
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=pr;ed_sel_sc=pc;}
                        ed_sel_er=crow; ed_sel_ec=ccol; }
            else ed_sel_active=0;
        } else if(c==0x14D){                 /* Right */
            int pr=crow, pc=ccol;
            int l=(int)strlen(ed_buf[crow]);
            if(ccol<l) ccol++;
            else if(crow<ED_ROWS-1){ crow++; ccol=0; }
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=pr;ed_sel_sc=pc;}
                        ed_sel_er=crow; ed_sel_ec=ccol; }
            else ed_sel_active=0;
        } else if(c==0x147){                 /* Home — start of line */
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=crow;ed_sel_sc=ccol;}
                        ccol=0; ed_sel_er=crow; ed_sel_ec=0; }
            else { ccol=0; ed_sel_active=0; }
        } else if(c==0x14F){                 /* End — end of line */
            int l=(int)strlen(ed_buf[crow]);
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=crow;ed_sel_sc=ccol;}
                        ccol=l; ed_sel_er=crow; ed_sel_ec=l; }
            else { ccol=l; ed_sel_active=0; }
        } else if(c==0x149){                 /* PgUp */
            int pr=crow;
            crow-=ED_VROWS; if(crow<0) crow=0;
            int l=(int)strlen(ed_buf[crow]); if(ccol>l) ccol=l;
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=pr;ed_sel_sc=ccol;}
                        ed_sel_er=crow; ed_sel_ec=ccol; }
            else ed_sel_active=0;
        } else if(c==0x151){                 /* PgDn */
            int pr=crow; int lr=ed_last_row();
            crow+=ED_VROWS; if(crow>lr) crow=lr;
            int l=(int)strlen(ed_buf[crow]); if(ccol>l) ccol=l;
            if(shift){ if(!ed_sel_active){ed_sel_active=1;ed_sel_sr=pr;ed_sel_sc=ccol;}
                        ed_sel_er=crow; ed_sel_ec=ccol; }
            else ed_sel_active=0;
        } else if(c==0x152){                 /* Ins toggle */
            ed_insert^=1;
        }
        /* ── Editing keys ────────────────────────────────────────── */
        else if(c=='\n'||c=='\r'){
            if(ed_sel_active) ed_delete_sel(&crow,&ccol);
            ed_split_line(crow,ccol); crow++; ccol=0;
        } else if(c=='\b'){
            if(ed_sel_active){ ed_delete_sel(&crow,&ccol); }
            else if(ccol>0){ ccol--; ed_delete_char(crow,ccol); }
            else if(crow>0){ crow--; ccol=(int)strlen(ed_buf[crow]); ed_join_lines(crow); }
        } else if(c==0x153){                 /* Del key */
            if(ed_sel_active){ ed_delete_sel(&crow,&ccol); }
            else {
                int l=(int)strlen(ed_buf[crow]);
                if(ccol<l) ed_delete_char(crow,ccol);
                else ed_join_lines(crow);
            }
        } else if(c>=32&&c<127){
            if(ed_sel_active) ed_delete_sel(&crow,&ccol);
            if(ed_insert) ed_insert_char(crow,ccol,c);
            else { if(ccol<ED_COLS-2){
                       if(!ed_buf[crow][ccol]) ed_buf[crow][ccol+1]=0;
                       ed_buf[crow][ccol]=(char)c; ed_dirty=1; } }
            ccol++;
            ed_wrap(&crow,&ccol);          /* v0.9.7.8 */
        }

        /* Collapse selection if start==end */
        if(ed_sel_active&&ed_sel_sr==ed_sel_er&&ed_sel_sc==ed_sel_ec)
            ed_sel_active=0;

        /* Scroll to keep cursor visible */
        if(crow<srow) srow=crow;
        if(crow>=srow+ED_VROWS) srow=crow-ED_VROWS+1;
        if(ccol<scol) scol=ccol;
        if(ccol<ED_VCOLS) scol=0;        /* v0.9.7.8: back to the left edge when it fits */
        if(ccol>=scol+ED_VCOLS) scol=ccol-ED_VCOLS+1;

        ed_redraw(crow,ccol,srow,scol);
    }
    vga_clear();
}

/* ---- Notepad launch picker: New vs Open existing ---- */
#define ED_PICK_MAX 24
static char ed_pick_names[ED_PICK_MAX][32];
static uint32_t ed_pick_sizes[ED_PICK_MAX];
static int  ed_pick_count;

static void ed_pick_collect_cb(const char *name, int is_dir, uint32_t size){
    if(is_dir) return;                 /* files only */
    if(ed_pick_count>=ED_PICK_MAX) return;
    strncpy(ed_pick_names[ed_pick_count], name, 31);
    ed_pick_sizes[ed_pick_count]=size;
    ed_pick_count++;
}

/* Draws the New/Open picker and returns a filename to load,
   or NULL (via *want_new=1) if the person chose New/blank,
   or NULL with *want_new=0 if they cancelled entirely (ESC). */
static const char *ed_launch_picker(int *want_new){
    extern void vfs_list(void(*)(const char*,int,uint32_t));
    static char chosen[32];
    ed_pick_count=0;
    vfs_list(ed_pick_collect_cb);

    /* No saved files at all — nothing to open, so just go straight
       to a blank document instead of showing an empty picker. */
    if(ed_pick_count==0){ *want_new=1; return NULL; }

    vga_clear();
    ui_draw_taskbar("Text Editor");

    int sel=0; /* 0 = "New blank document", 1..N = files */
    int total = ed_pick_count+1;

    while(1){
        for(int y=3;y<3+total && y<24;y++) vga_puts_at("                                                        ",2,y,VGA_WHITE,VGA_BLACK);

        vga_puts_at("What would you like to open?", 2, 3, VGA_LIGHT_CYAN, VGA_BLACK);

        vga_color_t fg0 = (sel==0)?VGA_BLACK:VGA_WHITE;
        vga_color_t bg0 = (sel==0)?VGA_CYAN :VGA_BLACK;
        for(int x=2;x<60;x++) vga_putchar_at(' ',x,5,fg0,bg0);
        vga_puts_at("[New]  Blank document", 3, 5, fg0, bg0);

        for(int i=0;i<ed_pick_count;i++){
            int y=7+i;
            if(y>23) break;
            vga_color_t fg=(sel==i+1)?VGA_BLACK:VGA_LIGHT_GREY;
            vga_color_t bg=(sel==i+1)?VGA_CYAN :VGA_BLACK;
            for(int x=2;x<60;x++) vga_putchar_at(' ',x,y,fg,bg);
            vga_puts_at(ed_pick_names[i], 3, y, fg, bg);
            char sz[16]; utoa(ed_pick_sizes[i],sz,10);
            vga_puts_at(sz, 40, y, fg, bg);
            vga_puts_at("bytes", 48, y, fg, bg);
        }

        vga_puts_at("Up/Down=select  Enter=open  Del=delete  Esc=cancel", 2, 24, VGA_DARK_GREY, VGA_BLACK);

        int k=keyboard_waitchar();
        if(k==0x148){ if(sel>0) sel--; }
        else if(k==0x150){ if(sel<total-1) sel++; }
        else if((k==127||k==0x153) && sel>0){
            /* Delete the highlighted file (not the New entry) */
            extern int vfs_delete(const char*);
            vga_puts_at("  Delete this file? Y/N  ", 2, 22, VGA_BLACK, VGA_LIGHT_RED);
            int confirm=keyboard_waitchar();
            if(confirm=='y'||confirm=='Y'){
                int rc=vfs_delete(ed_pick_names[sel-1]);
                if(rc<0){
                    vga_puts_at("  DELETE FAILED - file still present  ", 2, 22, VGA_WHITE, VGA_RED);
                    sleep_ms(1400);
                } else {
                    /* Refresh the list in place */
                    ed_pick_count=0;
                    vfs_list(ed_pick_collect_cb);
                    total=ed_pick_count+1;
                    if(sel>=total) sel=total-1;
                }
            }
            for(int x=2;x<60;x++) vga_putchar_at(' ',x,22,VGA_WHITE,VGA_BLACK);
        }
        else if(k=='\n'||k=='\r'){
            if(sel==0){ *want_new=1; return NULL; }
            strncpy(chosen, ed_pick_names[sel-1], 31);
            *want_new=0;
            return chosen;
        } else if(k==27){
            *want_new=-1; /* signal: cancelled, don't open editor at all */
            return NULL;
        }
    }
}

static void app_texteditor(void){
    /* v0.9.19: in a pixel window, the Text Editor is Haven Code made plain */
    { extern void app_textedit_px(void); extern int pxui_begin(void); extern void pxui_end(void);
      if(pxui_begin()){ pxui_end(); app_textedit_px(); return; } }
    int want_new=1;
    const char *pick = ed_launch_picker(&want_new);

    if(want_new==-1) return; /* person cancelled — back to desktop */

    for(int i=0;i<ED_ROWS;i++) memset(ed_buf[i],0,ED_COLS);
    ed_filename[0]=0; ed_dirty=0; ed_insert=1;
    ed_sel_active=0; ed_clip_lines=0;

    if(!want_new && pick){
        strncpy(ed_filename,pick,47);
        static char fbuf[ED_ROWS*(ED_COLS+2)];
        int r=vfs_read(ed_filename,fbuf,sizeof(fbuf)-1);
        if(r>0){
            fbuf[r]=0; int row=0,col=0;
            for(int i=0;i<r&&row<ED_ROWS;i++){
                if(fbuf[i]=='\n'){row++;col=0;}
                else if(fbuf[i]>=32&&col<ED_COLS-1){ed_buf[row][col++]=fbuf[i];ed_buf[row][col]=0;}
            }
        }
    }

    app_texteditor_run();
    /* Reinit keyboard so desktop loop gets clean state */
    extern void keyboard_init(void);
    extern void irq_enable_basic(void);
    extern void irq_enable_mouse(void);
    extern int  mouse_get_clicks(void);
    keyboard_init();
    irq_enable_basic();
    irq_enable_mouse();
    mouse_get_clicks(); /* flush stale click edge */
}

static void app_texteditor_load(const char *filename){
    for(int i=0;i<ED_ROWS;i++) memset(ed_buf[i],0,ED_COLS);
    strncpy(ed_filename,filename,47); ed_dirty=0; ed_insert=1;
    ed_sel_active=0; ed_clip_lines=0;
    char *fbuf=ed_io;
    int r=vfs_read(filename,fbuf,(uint32_t)sizeof(ed_io)-1);
    if(r>0){
        fbuf[r]=0; int row=0,col=0;
        for(int i=0;i<r&&row<ED_ROWS;i++){
            if(fbuf[i]=='\n'){row++;col=0;}
            else if(fbuf[i]>=32){
                /* v0.9.7.8: a line longer than the buffer is WRAPPED onto
                   the next one, at its last space if it has one. It was
                   cut off at 78 characters, and saving wrote the cut
                   version back over the file. */
                if(col>=ED_COLS-2){
                    int br=col; while(br>0&&ed_buf[row][br-1]!=' ') br--;
                    if(row+1>=ED_ROWS) break;
                    if(br<=0) br=col;
                    strcpy(ed_buf[row+1],ed_buf[row]+br);
                    ed_buf[row][br]=0;
                    row++; col=(int)strlen(ed_buf[row]);
                }
                ed_buf[row][col++]=fbuf[i]; ed_buf[row][col]=0;
            }
        }
    }
    app_texteditor_run();
    extern void keyboard_init(void);
    extern void irq_enable_basic(void);
    extern void irq_enable_mouse(void);
    extern int  mouse_get_clicks(void);
    keyboard_init();
    irq_enable_basic();
    irq_enable_mouse();
    mouse_get_clicks(); /* flush stale click edge */
}

/* Called from shell — open editor with optional filename */
void shell_launch_editor(const char *fname){
    if(fname && fname[0]) app_texteditor_load(fname);
    else app_texteditor();
}

/* ---- File manager state ---- */
#define FM_MAX 256          /* v0.9.19: was 32 -- a USB stick's folder held more */
static char fm_names[FM_MAX][FM_NAME];
static int  fm_dirs[FM_MAX];
static uint32_t fm_sizes[FM_MAX];
static int  fm_count;
static char fm_cwd[FM_PATH] = "";  /* current path in file manager */

extern void vfs_list_dir(const char*, void(*)(const char*,int,uint32_t));
extern int  vfs_is_dir(const char*);

static void fm_collect_cb(const char *name, int is_dir, uint32_t size){
    if(fm_count>=FM_MAX) return;
    strncpy(fm_names[fm_count], name, FM_NAME - 1);
    fm_dirs[fm_count]  = is_dir;
    fm_sizes[fm_count] = size;
    fm_count++;
}

/* ── v0.9.7.3: WHAT A FILE IS, BY ITS EXTENSION ─────────────────────
   Kyan, 22 Nov: file name extensions "just like windows or Mac OS Linux
   .txt .md etc .zip etc". Files said "file" for every one of them and
   opened every one of them in the text editor -- a 5 MB ISO included.
   Now the Type column names it, and Enter (or Open) sends it to the app
   that reads it. */
typedef struct { const char *ext; const char *kind; char how; } fm_type_t;
/* how: 'e' editor, 'r' Retro PC, 'h' Hex Viewer, 'm' Music, 'n' nothing yet */
static const fm_type_t FM_TYPES[] = {
    {"TXT","Text",'e'},     {"MD","Markdown",'e'},  {"LOG","Log",'e'},
    {"CFG","Settings",'e'}, {"INI","Settings",'e'}, {"INF","Settings",'e'},
    {"CSV","Table",'e'},    {"JSON","JSON",'e'},    {"XML","XML",'e'},
    {"HTM","Web page",'e'}, {"HTML","Web page",'e'},{"CSS","Style sheet",'e'},
    {"C","C source",'e'},   {"H","C header",'e'},   {"PY","Python",'e'},
    {"JS","JavaScript",'e'},{"SH","Script",'e'},    {"BSH","Script",'e'},
    {"BAT","Script",'e'},   {"ASM","Assembly",'e'}, {"S","Assembly",'e'},
    {"YML","Settings",'e'}, {"YAML","Settings",'e'},{"LST","List",'e'},
    {"IMG","Disk image",'r'},{"ISO","CD image",'r'},
    {"MP3","Audio",'m'},    {"WAV","Audio",'m'},
    {"ELF","Program",'h'},  {"BIN","Binary",'h'},   {"EXE","Program",'h'},
    {"COM","Program",'h'},  {"SYS","System file",'h'},{"HDD","Hard disk",'h'},
    {"DAT","Data",'h'},
    {"ZIP","ZIP archive",'n'},{"Z","Archive",'n'},  {"GZ","Archive",'n'},
    {"TAR","Archive",'n'},  {"7Z","Archive",'n'},   {"RAR","Archive",'n'},
    {"BMP","Picture",'n'},  {"PNG","Picture",'n'},  {"JPG","Picture",'n'},
    {"JPEG","Picture",'n'}, {"GIF","Picture",'n'},  {"PDF","PDF",'n'},
    {"DOC","Document",'n'}, {"DOCX","Document",'n'},
    {"XLS","Spreadsheet",'n'}, {"XLSX","Spreadsheet",'n'}, {"RTF","Document",'n'},
   {"MP4","Video",'n'},
};
static const fm_type_t *fm_type(const char *name){
    const char *dot = 0;
    for(const char *p = name; *p; p++) if(*p == '.') dot = p;
    if(!dot || !dot[1]) return 0;
    for(unsigned i = 0; i < sizeof FM_TYPES / sizeof FM_TYPES[0]; i++){
        const char *a = dot + 1, *b = FM_TYPES[i].ext;
        while(*a && *b && ((*a >= 'a' && *a <= 'z') ? *a - 32 : *a) == *b){ a++; b++; }
        if(!*a && !*b) return &FM_TYPES[i];
    }
    return 0;
}
static const char *fm_kind(const char *name, int is_dir){
    const fm_type_t *t;
    if(is_dir) return "Folder";
    t = fm_type(name);
    return t ? t->kind : "File";
}
static void fm_size_str(uint32_t v, char *out){
    char n[12];
    if(v < 1024){ utoa(v, out, 10); strcat(out, " B"); return; }
    if(v < 1024u * 1024u){ utoa((v + 512) / 1024, out, 10); strcat(out, " KB"); return; }
    utoa(v / (1024u * 1024u), out, 10);
    strcat(out, ".");
    utoa((v % (1024u * 1024u)) * 10u / (1024u * 1024u), n, 10);
    strcat(out, n); strcat(out, " MB");
}

static void fm_draw(int sel, int scroll){
    theme_t *th=ui_theme();
    vga_clear(); ui_draw_taskbar("File Manager");
    ui_draw_window(2,2,76,20,"File Manager");

    /* Path breadcrumb */
    vga_puts_at(fm_cwd[0]?fm_cwd:"/", 5, 3, VGA_LIGHT_CYAN, VGA_BLACK);

    /* Back button — visible and tappable when inside a subdir */
    if(fm_cwd[0]){
        vga_puts_at(" Back ", 69, 3, th->bar_bg, th->accent);
    } else {
        vga_puts_at("      ", 69, 3, VGA_BLACK, VGA_BLACK);
    }

    /* Column headers */
    vga_puts_at("Name",                        5, 4, VGA_LIGHT_CYAN, VGA_BLACK);
    vga_puts_at("Type",                        34,4, VGA_LIGHT_CYAN, VGA_BLACK);
    vga_puts_at("Size",                        50,4, VGA_LIGHT_CYAN, VGA_BLACK);

    /* Show ".." entry if not at root */
    int row_offset = 0;
    if(fm_cwd[0]){
        int is_sel = (sel == -1);
        vga_color_t bg  = is_sel ? th->accent   : VGA_BLACK;
        vga_color_t fg  = is_sel ? th->win_bg   : VGA_LIGHT_CYAN;
        vga_puts_at("..                         ", 5, 6, fg, bg);
        vga_puts_at("UP  ", 34, 6, is_sel?th->win_bg:VGA_CYAN, bg);
        row_offset = 1;
    }

    /* List — rows 6+offset to 19 */
    const int VISIBLE = fm_cwd[0] ? 13 : 14;
    for(int i=0;i<VISIBLE;i++){
        int idx=scroll+i;
        int vy=6+row_offset+i;
        for(int x=4;x<77;x++) vga_putchar_at(' ',x,vy,VGA_BLACK,VGA_BLACK);
        if(idx>=fm_count) continue;
        int s=(idx==sel);
        vga_color_t bg=s?th->accent:VGA_BLACK;
        vga_color_t nfg=s?th->win_bg:(fm_dirs[idx]?VGA_LIGHT_CYAN:VGA_LIGHT_GREEN);
        vga_color_t tfg=s?th->win_bg:VGA_CYAN;
        vga_color_t sfg=s?th->win_bg:VGA_YELLOW;
        char nm[28]; int nl=strlen(fm_names[idx]);
        for(int j=0;j<27;j++) nm[j]=j<nl?fm_names[idx][j]:' ';
        nm[27]=0;
        vga_puts_at(nm,5,vy,nfg,bg);
        {   /* v0.9.7.3: what it is, and the USB stick named as one */
            extern int usbv_path(const char *, const char **);
            const char *kd = fm_kind(fm_names[idx], fm_dirs[idx]);
            const char *rr;
            /* bus-label-ok: names the /USB folder, which is a USB stick by definition (fs/usbvol.c) */
            if(fm_dirs[idx] && !fm_cwd[0] && usbv_path(fm_names[idx], &rr)) kd = "Memory stick";
            vga_puts_at(kd,34,vy,tfg,bg);
        }
        if(!fm_dirs[idx]){
            char sb[16]; fm_size_str(fm_sizes[idx],sb);
            vga_puts_at(sb,50,vy,sfg,bg);
        }
    }

    if(fm_count>VISIBLE){
        char sb[8]; utoa(sel+1,sb,10); strcat(sb,"/");
        char sc2[8]; utoa(fm_count,sc2,10); strcat(sb,sc2);
        vga_puts_at(sb,66,21,VGA_DARK_GREY,VGA_BLACK);
    }
    if(fm_count==0 && !fm_cwd[0])
        vga_puts_at("(empty)",30,12,VGA_DARK_GREY,VGA_BLACK);
    else if(fm_count==0)
        vga_puts_at("(empty directory)",28,12,VGA_DARK_GREY,VGA_BLACK);

    vga_puts_at("Click=Open  Right-click/F2=Menu  Del=Delete  Bksp=Up  ESC=Close",5,21,VGA_DARK_GREY,VGA_BLACK);
}

/* ── v0.9.7: FILES' RIGHT-CLICK MENU (exception E-3, THS-RM-1005) ────
   Open, Rename, Copy, Move, Delete (asked first), New folder. Every
   failure says what failed and leaves the file as it was: a copy that
   did not write is deleted again, and a move only deletes the original
   after the copy reads back the same size. */
#define FM_KEY_MENU      0x2001
#define FM_KEY_MENU_DIR  0x2002
static int g_fm_menu_x = 30, g_fm_menu_y = 8;

static void fm_path(char *out, int max, const char *dir, const char *name)
{
    out[0]=0;
    if(dir && dir[0]){ strncpy(out,dir,(size_t)max-1); out[max-1]=0;
                       if((int)strlen(out)<max-1) strcat(out,"/"); }
    strncat(out,name,(size_t)(max-1-(int)strlen(out)));
}

/* A one-line prompt on row 21. 1 if Enter with something typed. */
static int fm_prompt(const char *label, char *buf, int max)
{
    int n=(int)strlen(buf), lx=(int)strlen(label)+3;
    for(;;){
        for(int x=2;x<78;x++) vga_putchar_at(' ',x,21,VGA_BLACK,VGA_CYAN);
        vga_puts_at(label,3,21,VGA_BLACK,VGA_CYAN);
        vga_puts_at(buf,lx,21,VGA_WHITE,VGA_CYAN);
        vga_set_cursor(lx+n,21); vga_flush();
        int k=keyboard_waitchar();
        if(k=='\n'||k=='\r') return n>0;
        if(k==27) return 0;
        if((k==8||k==127) && n>0){ buf[--n]=0; continue; }
        if(k>=32 && k<127 && n<max-1 && lx+n<77){ buf[n++]=(char)k; buf[n]=0; }
    }
}

static void fm_say(const char *msg, int bad)
{
    for(int x=2;x<78;x++) vga_putchar_at(' ',x,21,VGA_WHITE,bad?VGA_RED:VGA_GREEN);
    vga_puts_at(msg,3,21,VGA_WHITE,bad?VGA_RED:VGA_GREEN);
    vga_flush(); sleep_ms(bad?1800:900);
}

/* copy one file; 1 on success, a reason on failure */
static int fm_copy_file(const char *from, const char *to, uint32_t size, const char **why)
{
    char *b; int n, w;
    if(size > 8u*1024u*1024u){ *why="Copy failed: files over 8 MB are copied from the Shell"; return 0; }
    if(vfs_exists(to)){ *why="Copy failed: something with that name is already there"; return 0; }
    b=(char*)kmalloc(size?size:1);
    if(!b){ *why="Copy failed: not enough memory for it"; return 0; }
    n=vfs_read(from,b,size?size:1);
    if(n<0 || (uint32_t)n!=size){ kfree(b); *why="Copy failed: the file would not read"; return 0; }
    w=vfs_write(to,b,(uint32_t)n);
    kfree(b);
    if(w!=n){ vfs_delete(to); *why="Copy failed: the copy would not write (disk full or read-only?)"; return 0; }
    return 1;
}

/* idx: the file or folder right-clicked, or -1 for the folder itself.
   Returns 1 if something changed. */
static int fm_menu(int idx)
{
    /* v0.9.13: Delete -> Move to Trash; Pin to desktop; Open in Haven Code */
    static const char *const FILE_ITEMS[]={"Open","Rename","Copy","Move","Move to Trash","New folder","Pin to desktop","Open in Haven Code"};
    static const char *const DIR_ONLY[]={"New folder"};
    char full[FM_PATH], dest[FM_PATH], name[FM_NAME];
    const char *why="";
    int pick, isdir = idx>=0 && fm_dirs[idx];
    if(idx>=0) fm_path(full,sizeof full,fm_cwd,fm_names[idx]);
    pick = idx>=0 ? popup_menu(g_fm_menu_x,g_fm_menu_y,FILE_ITEMS,isdir?7:8)
                  : (popup_menu(g_fm_menu_x,g_fm_menu_y,DIR_ONLY,1) ? 6 : 0);
    switch(pick){
    case 1:                                             /* Open */
        if(isdir){ strncpy(fm_cwd,full,FM_PATH-1); fm_cwd[FM_PATH-1]=0; return 1; }
        fm_open_file(full); return 1;
    case 2:                                             /* Rename */
        strncpy(name,fm_names[idx],sizeof name-1); name[sizeof name-1]=0;
        if(!fm_prompt("New name:",name,sizeof name)) return 0;
        if(strchr(name,'/')){ fm_say("Rename: a name, not a path -- use Move for that",1); return 0; }
        fm_path(dest,sizeof dest,fm_cwd,name);
        if(vfs_exists(dest)){ fm_say("Rename failed: that name is taken",1); return 0; }
        vfs_rename(full,dest);           /* judged by what it did: the FATs disagree on return codes */
        if(!vfs_exists(dest) || vfs_exists(full)){ fm_say("Rename failed: the file system refused it",1); return 0; }
        fm_say("Renamed",0); return 1;
    case 3:                                             /* Copy */
        if(isdir){ fm_say("Copy: folders are copied from the Shell (cp -r is not here yet)",1); return 0; }
        strcpy(name,"copy_"); strncat(name,fm_names[idx],sizeof name-6);
        if(!fm_prompt("Copy as:",name,sizeof name)) return 0;
        if(name[0]=='/') { strncpy(dest,name+1,sizeof dest-1); dest[sizeof dest-1]=0; }
        else fm_path(dest,sizeof dest,fm_cwd,name);
        if(!fm_copy_file(full,dest,fm_sizes[idx],&why)){ fm_say(why,1); return 0; }
        fm_say("Copied",0); return 1;
    case 4:                                             /* Move */
        dest[0]=0;
        if(!fm_prompt("Move to folder (/ for the top):",dest,sizeof dest)) return 0;
        {
            char to[FM_PATH], folder[FM_PATH];
            const char *f = dest[0]=='/' ? dest+1 : dest;
            strncpy(folder,f,sizeof folder-1); folder[sizeof folder-1]=0;
            { int l=(int)strlen(folder); while(l>0 && folder[l-1]=='/') folder[--l]=0; }
            fm_path(to,sizeof to,folder,fm_names[idx]);
            if(!strcmp(to,full)){ fm_say("Move: it is already there",1); return 0; }
            if(vfs_exists(to)){ fm_say("Move failed: something with that name is already there",1); return 0; }
            vfs_rename(full,to);
            if(vfs_exists(to) && !vfs_exists(full)){ fm_say("Moved",0); return 1; }
            if(isdir){ fm_say("Move failed: folders move only within one disk's FAT32 tree",1); return 0; }
            /* the file system cannot move it in place (FAT16 renames only
               within a folder): copy, check, then delete the original */
            if(!fm_copy_file(full,to,fm_sizes[idx],&why)){ fm_say(why,1); return 0; }
            vfs_delete(full);
            if(vfs_exists(full)){ fm_say("Moved a copy -- the original would not delete",1); return 1; }
            fm_say("Moved",0); return 1;
        }
    case 5:                                             /* Move to Trash (a folder: delete) */
        if(!isdir){
            if(!trash_move(full,&why)){ char m[80]; strcpy(m,"Not moved to the Trash: "); strncat(m,why,50); fm_say(m,1); return 0; }
            if(desktop_file_pinned(full)) desktop_unpin_file(full);
            fm_say("Moved to the Trash -- open the Trash to get it back",0); return 1;
        }
        for(int x=2;x<78;x++) vga_putchar_at(' ',x,21,VGA_BLACK,VGA_LIGHT_RED);
        vga_puts_at("  Delete this folder (it must be empty)? Y/N",2,21,VGA_BLACK,VGA_LIGHT_RED);
        vga_flush();
        { int k=keyboard_waitchar(); if(k!='y'&&k!='Y') return 0; }
        vfs_delete(full);
        if(vfs_exists(full)){ fm_say(isdir?"Delete failed: is the folder empty?":"Delete failed: file still present",1); return 0; }
        fm_say("Deleted",0); return 1;
    case 6:                                             /* New folder */
        name[0]=0;
        if(!fm_prompt("New folder name:",name,sizeof name)) return 0;
        if(strchr(name,'/')){ fm_say("New folder: a name, not a path",1); return 0; }
        fm_path(dest,sizeof dest,fm_cwd,name);
        if(vfs_exists(dest)){ fm_say("New folder failed: that name is taken",1); return 0; }
        vfs_mkdir(dest);
        if(!vfs_exists(dest)){ fm_say("New folder failed: the file system refused it",1); return 0; }
        fm_say("Folder made",0); return 1;
    case 7: {                                           /* Pin to desktop */
        int r=desktop_pin_file(full);
        fm_say(r>0?"On the desktop now":r==0?"It is already on the desktop":"The desktop holds 24 files -- remove one first",r<0);
        return 0; }
    case 8:                                             /* Open in Haven Code */
        hcode_set_open(full); desktop_open_app("code"); return 1;
    }
    return 0;
}

/* v0.9.7.3: Enter on a file opens it in the app for its type */
static int g_open_as_app;   /* v0.9.19: from Start's search -- never inside the caller's window */
/* v0.9.20: an app from the App Library that opens this kind of file */
static int fm_open_lib(const char *path){
    extern int applib_opener(const char *ext), applib_open_with(int slot, const char *p);
    const char *e = 0;
    for(const char *p = path; *p; p++){ if(*p == '/') e = 0; else if(*p == '.') e = p + 1; }
    int k = e && *e ? applib_opener(e) : -1;
    return k >= 0 && applib_open_with(k, path) >= 0;
}
static void fm_open_file(const char *path){
    /* v0.9.21: a zip opens in File Manager, in the folder it is in */
    if(ext_is(path, "zip") && vga_wm_on()){
        int c = 0; for(int i = 0; path[i]; i++) if(path[i] == '/') c = i;
        strncpy(g_zip_open, path, FM_PATH - 1);
        memcpy(g_fm_start, path, (size_t)c); g_fm_start[c] = 0;
        desktop_open_app("files"); return;
    }
    const fm_type_t *t = fm_type(path);
    char how = t ? t->how : 0;
    if((!how || ext_is(path, "csv")) && fm_open_lib(path)) return;     /* a table: Sheets, when it is installed */
    if(!how){
        /* no known extension: text if the start of it reads as text */
        char b[256]; int n = vfs_read(path, b, sizeof b), bin = 0;
        for(int i = 0; i < n; i++) if(b[i] == 0){ bin = 1; break; }
        how = bin ? 'h' : 'e';
    }
    /* v0.9.13: code opens in Haven Code, pictures in Images */
    { const char *b=path; for(const char *p=path;*p;p++) if(*p=='/') b=p+1;
      if((ext_is(b,EXT_CODE) || !strcmp(b,"Makefile")) && !boot_is_classic()){ hcode_set_open(path); desktop_open_app("code"); return; }
      if(ext_is(b,EXT_IMAGE)){ images_set_open(path); desktop_open_app("images"); return; } }
    switch(how){
    case 'e':
        /* v0.9.19: from a pixel window, the Text Editor app opens it */
        { extern int pxui_begin(void); extern void pxui_end(void);
          if(!boot_is_classic() && (g_open_as_app || pxui_begin())){ if(!g_open_as_app) pxui_end(); hcode_set_open(path); desktop_open_app("edit"); return; } }
        app_texteditor_load(path); return;
    case 'r': { extern void retro_set_next(const char *); retro_set_next(path); desktop_open_app("retro"); return; }
    case 'h':
        /* v0.9.20: Haven Code shows bytes too; the Hex Viewer is the Classic look's */
        if(!boot_is_classic()){ extern void hcode_open_hex(void); hcode_open_hex(); hcode_set_open(path); desktop_open_app("code"); return; }
        strncpy(g_hex_next, path, FM_PATH - 1); g_hex_next[FM_PATH - 1] = 0; desktop_open_app("hex"); return;
    case 'm': { extern void music_set_open(const char *); music_set_open(path); desktop_open_app("music"); return; }   /* v0.9.17 */
    default: {
        if(fm_open_lib(path)) return;
        char m[72]; strcpy(m, "HavenDOS cannot open "); strcat(m, t->kind); strcat(m, " files yet");
        toast_info(m); return; }
    }
}

/* v0.9.19: Start's search opens what it found -- a folder in Files,
   anything else the way Files would open it */
int desktop_open_path(const char *path){
    if(!path || !path[0]) return 0;
    if(vfs_is_dir(path)){ strncpy(g_fm_start, path, FM_PATH - 1); g_fm_start[FM_PATH - 1] = 0; return desktop_open_app("files"); }
    g_open_as_app = 1; fm_open_file(path); g_open_as_app = 0;
    return 1;
}
/* v0.9.19: files whose name holds q (any case), in your home folder and
   the folders in it, and at the top of the stick */
static char (*g_ff_out)[FM_PATH]; static int g_ff_n, g_ff_max; static const char *g_ff_q; static char g_ff_dir[FM_PATH];
static char g_ff_sub[8][FM_NAME]; static int g_ff_nsub;
static int ff_has(const char *s, const char *q){
    for(; *s; s++){ int k = 0;
        while(q[k] && s[k] && (s[k] | 32) == (q[k] | 32)) k++;
        if(!q[k]) return 1; }
    return 0;
}
static void ff_cb(const char *name, int is_dir, uint32_t size){
    (void)size;
    if(name[0] == '.' || g_ff_n >= g_ff_max) return;
    if(is_dir && g_ff_nsub < 8 && g_ff_dir[0] && strlen(g_ff_dir) < 30){ strncpy(g_ff_sub[g_ff_nsub], name, FM_NAME - 1); g_ff_sub[g_ff_nsub][FM_NAME - 1] = 0; g_ff_nsub++; }
    if(!ff_has(name, g_ff_q)) return;
    char *o = g_ff_out[g_ff_n];
    fm_path(o, FM_PATH, g_ff_dir, name);
    g_ff_n++;
}
int desktop_find_files(const char *q, char (*out)[FM_PATH], int max){
    g_ff_out = out; g_ff_n = 0; g_ff_max = max; g_ff_q = q;
    const char *u = current_username();
    char home[64]; strcpy(home, "HOME/"); strncat(home, u, 40);
    if(vfs_is_dir(home)){
        strcpy(g_ff_dir, home); g_ff_nsub = 0;
        vfs_list_dir(home, ff_cb);
        char subs[8][FM_NAME]; int ns = g_ff_nsub; memcpy(subs, g_ff_sub, sizeof subs);
        for(int i = 0; i < ns && g_ff_n < max; i++){
            strcpy(g_ff_dir, home); strcat(g_ff_dir, "/"); strncat(g_ff_dir, subs[i], FM_PATH - 1 - strlen(g_ff_dir));
            g_ff_nsub = 8;   /* no deeper */
            vfs_list_dir(g_ff_dir, ff_cb);
        }
    }
    if(g_ff_n < max && vfs_is_dir("/usb")){ strcpy(g_ff_dir, "/usb"); g_ff_nsub = 8; vfs_list_dir("/usb", ff_cb); }
    return g_ff_n;
}

/* ════════════════════════════════════════════════════════════════════
   v0.9.19: FILES IN PIXELS
   Kyan, 21 Dec: "some apps still use the old style". The File Manager was
   a box of characters with a 32-file limit. This is the same file manager
   drawn like a Finder window: places on the left (Home, this computer,
   the USB stick, the CD, the Trash), a toolbar with Back and the path,
   the folder's contents with their icons, kind and size, and a status
   line. Click picks, double click opens, right-click is the menu (open,
   rename, copy, move, Trash, new folder, pin, Haven Code). Ctrl+C /
   Ctrl+X and Ctrl+V copy and move files between folders -- and Ctrl+C
   also puts the file's path on the clipboard for any other app.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/pxui.h"
static char g_fx_clip[FM_PATH];       /* a file copied (or cut) in Files */
static int  g_fx_cut;
static char g_fx_msg[96];
static uint32_t g_fx_msg_t;
#include "../include/ziparc.h"
#include "../include/bgjob.h"

static const char *fx_icon(int i){
    if(fm_dirs[i]) return "_folder";
    const char *n = fm_names[i];
    if(ext_is(n, EXT_IMAGE)) return "images";
    if(ext_is(n, "mp3,wav")) return "music";
    if(ext_is(n, "py")) return "python";
    if(ext_is(n, EXT_CODE)) return "code";
    if(ext_is(n, "txt,md,log")) return "edit";
    if(ext_is(n, "iso,img")) return "_hdd";
    if(ext_is(n, "zip")) return "_zip";
    /* v0.9.20.2: a kind an app from the App Library opens has its icon */
    { extern int applib_opener(const char *ext); extern const char *applib_regid(int i);
      const char *e = 0; for(const char *p = n; *p; p++) if(*p == '.') e = p + 1;
      int k = e && *e ? applib_opener(e) : -1;
      if(k >= 0 && wm_icon_find(applib_regid(k)) >= 0 && wm_icon_find(applib_regid(k)) != wm_icon_find("_app")) return applib_regid(k); }
    if(ext_is(n, "csv")) return "edit";
    return "_file";
}
static void fx_say(const char *m){ strncpy(g_fx_msg, m, sizeof g_fx_msg - 1); g_fx_msg[sizeof g_fx_msg - 1] = 0; g_fx_msg_t = get_ticks(); }
/* folders first, then by name */
static void fx_sort(void){
    for(int i = 1; i < fm_count; i++){
        char n[FM_NAME]; int d = fm_dirs[i]; uint32_t z = fm_sizes[i];
        memcpy(n, fm_names[i], FM_NAME);
        int j = i - 1;
        while(j >= 0){
            int c = fm_dirs[j] != d ? (d ? 1 : -1) : 0;
            if(!c){ const char *a = fm_names[j], *b = n;
                    while(*a && *b){ char x = *a >= 'a' && *a <= 'z' ? *a - 32 : *a, y = *b >= 'a' && *b <= 'z' ? *b - 32 : *b;
                                     if(x != y){ c = x > y ? 1 : -1; break; } a++; b++; }
                    if(!c) c = *a ? 1 : *b ? -1 : 0;
                    c = c > 0 ? 1 : 0; }
            else c = c > 0 ? 1 : 0;
            if(!c) break;
            memcpy(fm_names[j + 1], fm_names[j], FM_NAME); fm_dirs[j + 1] = fm_dirs[j]; fm_sizes[j + 1] = fm_sizes[j];
            j--;
        }
        memcpy(fm_names[j + 1], n, FM_NAME); fm_dirs[j + 1] = d; fm_sizes[j + 1] = z;
    }
}
static void fx_up(void){
    int l = (int)strlen(fm_cwd);
    while(l > 0 && fm_cwd[l - 1] != '/') l--;
    if(l > 0) l--;
    fm_cwd[l] = 0;
}
/* v0.9.21.1: THE TRASH, a folder like the others except for what can be done
   with a file in it: put it back, or delete it for good. (It was an app.)
   Row k is file fm_count - 1 - k of shell/trash.c: the last one thrown away
   is on top. 1 if the folder changed. */
enum { TRA_ASK, TRA_BACK, TRA_DEL, TRA_EMPTY };
static void trash_rows(void){
    int n = trash_load();
    fm_count = n < FM_MAX ? n : FM_MAX;
    for(int k = 0; k < fm_count; k++){
        int i = fm_count - 1 - k;
        strncpy(fm_names[k], trash_name(i), FM_NAME - 1); fm_names[k][FM_NAME - 1] = 0;
        fm_dirs[k] = 0; fm_sizes[k] = trash_size(i);
    }
}
/* the folder a file in the Trash came from */
static void trash_where(int k, char *out){
    const char *f = trash_from(fm_count - 1 - k); int c = -1;
    strcpy(out, f[0] ? f : "?");
    for(int i = 0; out[i]; i++) if(out[i] == '/') c = i;
    if(c >= 0) out[c] = 0; else if(f[0]) strcpy(out, "This computer");
}
static int trash_action(int act, int k){
    static const char *const b_ask[] = { "Put back", "Delete for good", "Cancel" }, *const b_del[] = { "Delete for good", "Cancel" },
                      *const b_emp[] = { "Empty Trash", "Cancel" };
    const char *why = "";
    char q[FM_NAME + FM_PATH + 64], n[12];
    int was = fm_count, i = fm_count - 1 - k, asked = act == TRA_ASK;
    /* the Terminal may have been in the folder since it was drawn */
    if(trash_load() != was || (act != TRA_EMPTY && (k < 0 || k >= was || strcmp(trash_name(i), fm_names[k])))){ fx_say("The Trash has changed: this is what is in it now"); return 1; }
    if(!was) return 0;
    if(act == TRA_ASK){
        char w[FM_PATH]; trash_where(k, w);
        strcpy(q, fm_names[k]); strcat(q, " is in the Trash. It was in "); strcat(q, w[0] == '?' ? "a folder that is not known: it goes to your home folder" : w); strcat(q, ".");
        act = pxui_dialog("Trash", q, b_ask, 3) + 1;           /* TRA_BACK, TRA_DEL */
        if(act != TRA_BACK && act != TRA_DEL) return 0;
    }
    if(act == TRA_BACK){
        if(!trash_restore(i, &why)){ strcpy(q, "Not put back: "); strcat(q, why); fx_say(q); return 1; }
        fx_say("Put back where it was"); return 1;
    }
    if(act == TRA_DEL){
        strcpy(q, "Delete "); strcat(q, fm_names[k]); strcat(q, " for good? This cannot be undone.");
        if(!asked && pxui_dialog("Trash", q, b_del, 2) != 0) return 0;
        fx_say(trash_delete(i) ? "Deleted" : "It would not delete"); return 1;
    }
    utoa((uint32_t)was, n, 10);
    strcpy(q, was == 1 ? "Delete the file in the Trash for good?" : "Delete all "); if(was != 1){ strcat(q, n); strcat(q, " files in the Trash for good?"); }
    strcat(q, " This cannot be undone.");
    if(pxui_dialog("Empty Trash", q, b_emp, 2) != 0) return 0;
    fx_say(trash_empty() ? "Some files would not delete" : "The Trash is empty"); return 1;
}
/* a menu action on item idx (-1: the folder); 1 if the folder changed */
static int fx_action(int act, int idx){
    char full[FM_PATH], dest[FM_PATH], name[FM_NAME];
    const char *why = "";
    int isdir = idx >= 0 && fm_dirs[idx];
    if(idx >= 0) fm_path(full, sizeof full, fm_cwd, fm_names[idx]);
    if(isdir && act && trash_is(full)){ fx_say("The Trash stays where it is"); return 0; }
    switch(act){
    case 0:                                             /* Open */
        if(idx < 0) return 0;
        if(isdir){ strncpy(fm_cwd, full, FM_PATH - 1); fm_cwd[FM_PATH - 1] = 0; return 1; }
        if(ext_is(full, "zip")){ zip_view(full); return 1; }
        fm_open_file(full); return 0;
    case 10: {                                          /* v0.9.21: make a .zip of it */
        if(idx < 0) return 0;
        strncpy(name, fm_names[idx], sizeof name - 1); name[sizeof name - 1] = 0;
        if(!isdir) for(int i = (int)strlen(name) - 1; i > 0; i--) if(name[i] == '.'){ name[i] = 0; break; }
        zip_free_name(dest, sizeof dest, fm_cwd, name, ".zip");
        if(!zip_start_make(full, dest)) fx_say("Wait until the zip that is being made or extracted is done");
        return 0; }
    case 11: {                                          /* everything out of a zip, into a folder of its name */
        if(idx < 0) return 0;
        strncpy(name, fm_names[idx], sizeof name - 1); name[sizeof name - 1] = 0;
        for(int i = (int)strlen(name) - 1; i > 0; i--) if(name[i] == '.'){ name[i] = 0; break; }
        zip_free_name(dest, sizeof dest, fm_cwd, name, "");
        if(!zip_start_extract(full, dest, -1)) fx_say("Wait until the zip that is being made or extracted is done");
        return 0; }
    case 1:                                             /* Rename */
        if(idx < 0) return 0;
        strncpy(name, fm_names[idx], sizeof name - 1); name[sizeof name - 1] = 0;
        if(!pxui_prompt("Rename", fm_names[idx], name, sizeof name, 0)) return 0;
        if(strchr(name, '/')){ fx_say("A name, not a path -- Move puts it in another folder"); return 0; }
        fm_path(dest, sizeof dest, fm_cwd, name);
        if(vfs_exists(dest)){ fx_say("That name is taken"); return 0; }
        vfs_rename(full, dest);
        if(!vfs_exists(dest) || vfs_exists(full)){ fx_say("Rename failed: the file system refused it"); return 0; }
        fx_say("Renamed"); return 1;
    case 2:                                             /* Copy (to the clipboard) */
    case 3:                                             /* Cut */
        if(idx < 0) return 0;
        if(isdir){ fx_say("Folders are copied from the Terminal (cp)"); return 0; }
        strncpy(g_fx_clip, full, sizeof g_fx_clip - 1); g_fx_clip[sizeof g_fx_clip - 1] = 0;
        g_fx_cut = act == 3;
        clip_set(full, (int)strlen(full));
        fx_say(act == 3 ? "Cut -- Ctrl+V in another folder moves it there" : "Copied -- Ctrl+V in a folder puts a copy there");
        return 0;
    case 4: {                                           /* Paste */
        if(!g_fx_clip[0] || !vfs_exists(g_fx_clip)){ fx_say("Nothing to paste: Ctrl+C a file first"); return 0; }
        const char *b = g_fx_clip; for(const char *p = g_fx_clip; *p; p++) if(*p == '/') b = p + 1;
        fm_path(dest, sizeof dest, fm_cwd, b);
        if(!strcmp(dest, g_fx_clip)){
            if(g_fx_cut){ fx_say("It is already in this folder"); return 0; }
            strcpy(name, "copy_"); strncat(name, b, sizeof name - 6);
            fm_path(dest, sizeof dest, fm_cwd, name);
        }
        if(vfs_exists(dest)){ fx_say("Something with that name is already here"); return 0; }
        if(g_fx_cut){ vfs_rename(g_fx_clip, dest);
                      if(vfs_exists(dest) && !vfs_exists(g_fx_clip)){ g_fx_clip[0] = 0; fx_say("Moved here"); return 1; } }
        /* the size, from the folder listing */
        uint32_t size = 0xFFFFFFFFu;
        { extern int vfs_file_size(const char *path) __attribute__((weak));
          if(vfs_file_size){ int z = vfs_file_size(g_fx_clip); if(z >= 0) size = (uint32_t)z; } }
        if(size == 0xFFFFFFFFu){
            /* read up to 8 MB to learn it */
            char *t = (char *)kmalloc(8u * 1024u * 1024u);
            if(!t){ fx_say("Not enough memory to copy it"); return 0; }
            int n = vfs_read(g_fx_clip, t, 8u * 1024u * 1024u);
            if(n < 0){ kfree(t); fx_say("It would not read"); return 0; }
            int w = vfs_write(dest, t, (uint32_t)n); kfree(t);
            if(w != n){ vfs_delete(dest); fx_say("The copy would not write (disk full?)"); return 0; }
        } else if(!fm_copy_file(g_fx_clip, dest, size, &why)){ fx_say(why); return 0; }
        if(g_fx_cut){ vfs_delete(g_fx_clip); g_fx_clip[0] = 0; fx_say("Moved here"); }
        else fx_say("Pasted");
        return 1; }
    case 5:                                             /* Move to Trash */
        if(idx < 0) return 0;
        if(!isdir){
            if(!trash_move(full, &why)){ char m[80]; strcpy(m, "Not moved to the Trash: "); strncat(m, why, 50); fx_say(m); return 0; }
            if(desktop_file_pinned(full)) desktop_unpin_file(full);
            fx_say("Moved to the Trash"); return 1;
        }
        { static const char *const b[] = { "Delete", "Cancel" };
          if(pxui_dialog("Delete folder", "Delete this folder? It must be empty.", b, 2) != 0) return 0; }
        vfs_delete(full);
        if(vfs_exists(full)){ fx_say("Delete failed: is the folder empty?"); return 0; }
        fx_say("Folder deleted"); return 1;
    case 6:                                             /* New folder */
        name[0] = 0;
        if(!pxui_prompt("New folder", "Name for the new folder", name, sizeof name, 0)) return 0;
        if(strchr(name, '/')){ fx_say("A name, not a path"); return 0; }
        fm_path(dest, sizeof dest, fm_cwd, name);
        if(vfs_exists(dest)){ fx_say("That name is taken"); return 0; }
        vfs_mkdir(dest);
        if(!vfs_exists(dest)){ fx_say("The file system refused it"); return 0; }
        fx_say("Folder made"); return 1;
    case 7: {                                           /* Pin to desktop */
        if(idx < 0) return 0;
        int r = desktop_pin_file(full);
        fx_say(r > 0 ? "On the desktop now" : r == 0 ? "It is already on the desktop" : "The desktop holds 24 files -- remove one first");
        return 0; }
    case 8:                                             /* Open in Haven Code */
        if(idx < 0 || isdir) return 0;
        hcode_set_open(full); desktop_open_app("code"); return 0;
    case 9: {                                           /* Move to a folder */
        if(idx < 0) return 0;
        dest[0] = 0;
        if(!pxui_prompt("Move", "Folder to move it to (/usb for the stick, empty for the top)", dest, sizeof dest - 1, 0) && dest[0]) return 0;
        char to[FM_PATH], folder[FM_PATH];
        strncpy(folder, dest, sizeof folder - 1); folder[sizeof folder - 1] = 0;
        { int l = (int)strlen(folder); while(l > 1 && folder[l - 1] == '/') folder[--l] = 0; }
        fm_path(to, sizeof to, folder, fm_names[idx]);
        if(!strcmp(to, full)){ fx_say("It is already there"); return 0; }
        if(vfs_exists(to)){ fx_say("Something with that name is already there"); return 0; }
        vfs_rename(full, to);
        if(vfs_exists(to) && !vfs_exists(full)){ fx_say("Moved"); return 1; }
        if(isdir){ fx_say("Folders move only within one disk"); return 0; }
        if(!fm_copy_file(full, to, fm_sizes[idx], &why)){ fx_say(why); return 0; }
        vfs_delete(full);
        fx_say("Moved"); return 1; }
    }
    return 0;
}

/* ── Calculator in pixels (v0.9.19) ────────────────────────────────
   Keys like a pocket calculator, decimals kept as fixed point with six
   places (64-bit), the history down the side when there is room. */
#define CX_S 1000000LL
static const char *g_cx; static int g_cx_err;
static long long cx_expr(void);
static void cx_ws(void){ while(*g_cx == ' ') g_cx++; }
static long long cx_mul(long long a, long long b){
    int neg = 0; if(a < 0){ a = -a; neg ^= 1; } if(b < 0){ b = -b; neg ^= 1; }
    long long r = (a / CX_S) * b + ((a % CX_S) * (b / CX_S)) + ((a % CX_S) * (b % CX_S)) / CX_S;
    return neg ? -r : r;
}
static long long cx_div(long long a, long long b){
    if(!b){ g_cx_err = 1; return 0; }
    int neg = 0; if(a < 0){ a = -a; neg ^= 1; } if(b < 0){ b = -b; neg ^= 1; }
    long long q = a / b, r = a % b;
    for(int i = 0; i < 6; i++){ r *= 10; q = q * 10 + r / b; r %= b; }
    return neg ? -q : q;
}
static long long cx_factor(void){
    cx_ws();
    if(*g_cx == '-'){ g_cx++; return -cx_factor(); }
    if(*g_cx == '+'){ g_cx++; return cx_factor(); }
    long long v = 0;
    if(*g_cx == '('){ g_cx++; v = cx_expr(); cx_ws(); if(*g_cx == ')') g_cx++; }
    else {
        int any = 0;
        while(*g_cx >= '0' && *g_cx <= '9'){ if(v < 922337203685LL) v = v * 10 + (*g_cx - '0'); g_cx++; any = 1; }
        v *= CX_S;
        if(*g_cx == '.' || *g_cx == ','){
            g_cx++; long long f = CX_S / 10;
            while(*g_cx >= '0' && *g_cx <= '9'){ v += (*g_cx - '0') * f; f /= 10; g_cx++; any = 1; }
        }
        if(!any) g_cx_err = 1;
    }
    cx_ws();
    /* a % with no number after it is "per cent" */
    if(*g_cx == '%'){ const char *p = g_cx + 1; while(*p == ' ') p++;
                      if(!((*p >= '0' && *p <= '9') || *p == '(' || *p == '.')){ g_cx = p; v /= 100; } }
    return v;
}
static long long cx_term(void){
    long long v = cx_factor();
    for(;;){
        cx_ws();
        char c = *g_cx;
        if(c == '*' || c == 'x' || c == (char)0xD7){ g_cx++; v = cx_mul(v, cx_factor()); }
        else if(c == '/' || c == (char)0xF7){ g_cx++; v = cx_div(v, cx_factor()); }
        else if(c == '%'){ g_cx++; long long r = cx_factor(); if(!r) g_cx_err = 1; else v %= r; }
        else break;
    }
    return v;
}
static long long cx_expr(void){
    long long v = cx_term();
    for(;;){
        cx_ws();
        if(*g_cx == '+'){ g_cx++; v += cx_term(); }
        else if(*g_cx == '-'){ g_cx++; v -= cx_term(); }
        else break;
    }
    return v;
}
static int cx_eval(const char *s, long long *out){
    g_cx = s; g_cx_err = 0;
    long long v = cx_expr(); cx_ws();
    if(*g_cx && *g_cx != '=') g_cx_err = 1;
    *out = v; return !g_cx_err;
}
/* v as text: "-1,234.5" (sep 1) or "-1234.5" */
static void cx_fmt(long long v, char *out, int sep){
    char ip[32], o[48]; int n = 0, k = 0;
    int neg = v < 0; if(neg) v = -v;
    v = (v + 5) / 10 * 10;   /* hide the last place's rounding noise */
    long long i = v / CX_S, f = v % CX_S;
    do { ip[n++] = (char)('0' + i % 10); i /= 10; } while(i);
    if(neg) o[k++] = '-';
    for(int j = n - 1; j >= 0; j--){ o[k++] = ip[j]; if(sep && j && j % 3 == 0) o[k++] = ','; }
    if(f){ o[k++] = '.'; char fd[7]; for(int j = 5; j >= 0; j--){ fd[j] = (char)('0' + f % 10); f /= 10; }
           int e = 6; while(e > 0 && fd[e - 1] == '0') e--; for(int j = 0; j < e; j++) o[k++] = fd[j]; }
    o[k] = 0; strcpy(out, o);
}

/* a key a little lighter (or darker on a light key) */
static uint32_t cx_shade(uint32_t c, int a){
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    int up = (r * 3 + g * 6 + b) / 10 < 160;
    r += up ? a : -a; g += up ? a : -a; b += up ? a : -a;
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint32_t)(r << 16 | g << 8 | b);
}
/* v0.9.20: the Calculator has two halves, Calculate and Convert
   (shell/convert.c), which was an app of its own */
static int g_calc_conv;
static void calc_next(void){ g_calc_conv = 1; }
extern void convert_frame(int x, int y, int w, int h, pxui_in_t *in, uint32_t bg, uint32_t card, uint32_t tx, uint32_t mu, uint32_t acc);
static int calc_tabs(int x, int y, int fp, uint32_t bg, uint32_t track, uint32_t on, uint32_t tx, uint32_t mu, const pxui_in_t *in){
    static const char *const nm[2] = { "Calculate", "Convert" };
    int h = px_text_h(fp, 0) + 10, w = px_text_w(nm[0], fp, 1) + 24;
    px_round(x, y, w * 2 + 6, h + 6, (h + 6) / 2, track, bg);
    for(int i = 0; i < 2; i++){
        prect_t r = { x + 3 + i * w, y + 3, w, h };
        int cur = i == g_calc_conv;
        if(cur) px_round(r.x, r.y, r.w, r.h, h / 2, on, track);
        px_text(r.x + (w - px_text_w(nm[i], fp, cur)) / 2, r.y + 5, nm[i], fp, cur, cur ? tx : mu, cur ? on : track, w);
        if(in->released && pxui_hit(r, in)) g_calc_conv = i;
    }
    return h + 6;
}
static int app_calc_px(void){
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    pxui_take_wheel(1);
    if(!pxui_begin()){ pxui_take_wheel(0); return 0; }
    pxui_end();
    calc_load_history();
    char expr[64] = "";       /* what is typed */
    char shown[48] = "0";     /* the big number */
    int fresh = 1;            /* the next digit starts a new sum */
    static const char *const keys[20] = { "AC", "+/-", "%", "\xF7", "7", "8", "9", "\xD7", "4", "5", "6", "-",
                                          "1", "2", "3", "+", "0", "", ".", "=" };
    int pressed_k = -1; uint32_t pressed_t = 0;
    for(;;){
        if(!pxui_begin()) break;
        pxui_hover_hits();
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px;
        int dark = ((t->bg >> 16 & 255) * 3 + (t->bg >> 8 & 255) * 6 + (t->bg & 255)) / 10 < 128;
        uint32_t bg = dark ? 0x1c1c1e : 0xf2f2f7;
        uint32_t k_num = dark ? 0x3a3a3c : 0xffffff, k_fn = dark ? 0x636366 : 0xd1d1d6, k_op = 0xff9f0a;
        uint32_t tx = dark ? 0xffffff : 0x1c1c1e, mu = dark ? 0x98989f : 0x6e6e73;
        px_fill(0, 0, W, H, bg);
        if(g_calc_conv){
            int was = g_calc_conv;
            int th = calc_tabs(12, 10, fp, bg, k_num, dark ? 0x636366 : 0xffffff, tx, mu, &in);
            if(was == g_calc_conv && in.key != 0x1B && in.key != KEY_RESIZE)
                convert_frame(12, 10 + th + 12, W - 24, H - th - 32, &in, bg, dark ? 0x2c2c2e : 0xffffff, tx, mu, k_op);
            pxui_present();
            pxui_end();
            if(in.key == 0x1B){ chrome_take_close(); break; }
            if(in.key == KEY_RESIZE || was != g_calc_conv){ memset(&in, 0, sizeof in); in.key = -1; continue; }
            pxui_wait(&in);
            continue;
        }
        /* history on the right when the window is wide */
        int hw = W > fp * 40 ? W / 3 : 0;
        int cw = W - hw;
        if(hw){
            uint32_t hb = dark ? 0x232325 : 0xe8e8ed;
            px_fill(cw, 0, hw, H, hb);
            px_text(cw + 14, 12, "History", fp, 1, tx, hb, hw - 28);
            int y = 12 + fp * 2 + 8, lh = fp * 2 + 10;
            if(!calc_hist_count) px_text(cw + 14, y, "Sums show up here", fp - 1, 0, mu, hb, hw - 28);
            for(int i = calc_hist_count - 1; i >= 0 && y + lh < H; i--, y += lh){
                prect_t r = { cw + 6, y - 4, hw - 12, lh - 2 };
                int ov = pxui_hit(r, &in);
                uint32_t b = ov ? (dark ? 0x2c2c2e : 0xffffff) : hb;
                if(ov) px_round(r.x, r.y, r.w, r.h, 8, b, hb);
                char e[80]; strncpy(e, calc_hist[i], 79); e[79] = 0;
                char *eq = strstr(e, " = "); const char *res = "";
                if(eq){ *eq = 0; res = eq + 3; }
                px_text(cw + 14, y, e, fp - 1, 0, mu, b, hw - 28);
                px_text(cw + 14, y + fp + 2, res, fp, 1, tx, b, hw - 28);
                if(in.released && ov){ strncpy(expr, res, 63); expr[63] = 0; strncpy(shown, res, 47); shown[47] = 0; fresh = 0; }
            }
        }
        /* the display */
        int pad = 12, gap = cw / 40 + 6; if(gap > 14) gap = 14;
        int dh = H * 30 / 100; if(dh < fp * 5) dh = fp * 5;
        { int need = 10 + px_text_h(fp, 0) + 16 + 32 + fp + 14; if(dh < need) dh = need; }
        calc_tabs(12, 10, fp, bg, k_num, dark ? 0x636366 : 0xffffff, tx, mu, &in);
        if(g_calc_conv){ pxui_present(); pxui_end(); memset(&in, 0, sizeof in); in.key = -1; continue; }
        int big = 48; while(big > 20 && (px_text_w(shown, big, 1) > cw - pad * 3 || px_text_h(big, 1) > dh - fp * 2 - 10)) big = big == 48 ? 32 : big - 4;
        {
            char ex[64]; strcpy(ex, fresh ? "" : expr);
            int ew = px_text_w(ex, fp, 0);
            px_text(cw - pad * 2 - (ew < cw - pad * 4 ? ew : cw - pad * 4), dh - px_text_h(big, 1) - fp - 10, ex, fp, 0, mu, bg, cw - pad * 4);
            int sw = px_text_w(shown, big, 1);
            px_text(cw - pad * 2 - sw, dh - px_text_h(big, 1) - 4, shown, big, 1, tx, bg, cw - pad * 3);
        }
        /* the keys */
        int gx = pad, gy = dh + pad, gw = cw - pad * 2, gh = H - gy - pad;
        int bw = (gw - gap * 3) / 4, bh = (gh - gap * 4) / 5;
        int hit = -1;
        for(int i = 0; i < 20; i++){
            if(i == 17) continue;
            int r = i / 4, c = i % 4;
            int x = gx + c * (bw + gap), y = gy + r * (bh + gap), w = bw;
            if(i == 16) w = bw * 2 + gap;
            prect_t pr = { x, y, w, bh };
            int ov = pxui_hit(pr, &in);
            uint32_t col = c == 3 ? k_op : (r == 0 ? k_fn : k_num);
            uint32_t fg = c == 3 ? 0xffffff : (r == 0 && !dark ? 0x1c1c1e : tx);
            int lit = (ov && in.down) || (i == pressed_k && get_ticks() - pressed_t < 12u);
            if(ov && !lit) col = cx_shade(col, 18);
            if(lit) col = cx_shade(col, 60);
            int rad = (bh < w ? bh : w) / 2; if(rad > 26) rad = (bh < w ? bh : w) / 4 + 6;
            px_round(x, y, w, bh, rad, col, bg);
            const char *lab = (i == 0 && expr[0] && !fresh) ? "C" : keys[i];
            int lp = bh / 2 > 24 ? 24 : (bh / 2 < 13 ? 13 : bh / 2);
            if(c == 3 || i == 19) lp = lp + 4 > 32 ? 32 : lp + 4;
            int lw = px_text_w(lab, lp, c == 3), lh = px_text_h(lp, c == 3);
            px_text(i == 16 ? x + rad - lw / 2 : x + (w - lw) / 2, y + (bh - lh) / 2, lab, lp, c == 3, fg, col, w);
            if(in.released && ov) hit = i;
        }
        pxui_present();
        pxui_end();

        int key = in.key, mods = keyboard_mods();
        if(key == 0x1B){ if(chrome_take_close()) break; if(!expr[0] || fresh) break; hit = 0; }
        if(key == KEY_RESIZE){ memset(&in, 0, sizeof in); continue; }
        /* keys of the keyboard to buttons */
        if(hit < 0 && key > 0){
            static const char map[] = "\0\0%/789*456-123+0\0.=";
            if((mods & KMOD_CTRL) && key == 3){ char c2[48]; strcpy(c2, shown); clip_set(c2, (int)strlen(c2)); }
            else if((mods & KMOD_CTRL) && key == 0x16){
                char p[64]; int n = clip_get(p, sizeof p); int k = 0;
                for(int i = 0; i < n && k < 62; i++){ char c = p[i]; if((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' || c == '(' || c == ')') expr[k++] = c; }
                expr[k] = 0; if(k){ strncpy(shown, expr, 47); shown[47] = 0; fresh = 0; }
            }
            else if(key == '\n' || key == '\r') hit = 19;
            else if(key == 'x' || key == 'X') hit = 7;
            else if(key == ',') hit = 18;
            else if(key == 'c' || key == 'C' || key == KEY_DEL) hit = 0;
            else if(key == '(' || key == ')'){ if(fresh){ expr[0] = 0; fresh = 0; } int l = (int)strlen(expr); if(l < 62){ expr[l] = (char)key; expr[l + 1] = 0; } }
            else if(key == '\b' || key == 127){
                if(fresh){ expr[0] = 0; strcpy(shown, "0"); }
                else { int l = (int)strlen(expr); if(l) expr[--l] = 0;
                       const char *s = expr + l; while(s > expr && ((s[-1] >= '0' && s[-1] <= '9') || s[-1] == '.')) s--;
                       strcpy(shown, *s ? s : "0"); }
            }
            else for(int i = 0; i < 20; i++) if(map[i] && map[i] == key){ hit = i; break; }
        }
        if(hit >= 0){
            pressed_k = hit; pressed_t = get_ticks();
            int l = (int)strlen(expr);
            if(hit == 0){
                if(expr[0] && !fresh){ /* C: the number being typed */
                    while(l && ((expr[l - 1] >= '0' && expr[l - 1] <= '9') || expr[l - 1] == '.')) l--;
                    expr[l] = 0; strcpy(shown, "0");
                    if(!l) fresh = 1;
                } else { expr[0] = 0; strcpy(shown, "0"); fresh = 1; }
            } else if(hit == 19){
                long long v;
                if(expr[0] && !fresh){
                    if(cx_eval(expr, &v)){
                        char r1[48], r2[48]; cx_fmt(v, r1, 1); cx_fmt(v, r2, 0);
                        char e2[64]; strncpy(e2, expr, 50); e2[50] = 0;
                        if(calc_hist_count >= CALC_HIST){ for(int i = 0; i < CALC_HIST - 1; i++) strcpy(calc_hist[i], calc_hist[i + 1]); calc_hist_count = CALC_HIST - 1; }
                        strcpy(calc_hist[calc_hist_count], e2); strcat(calc_hist[calc_hist_count], " = "); strcat(calc_hist[calc_hist_count], r2);
                        calc_hist_count++; calc_save_history();
                        strcpy(shown, r1); strcpy(expr, r2); fresh = 1;
                    } else { strcpy(shown, "Error"); expr[0] = 0; fresh = 1; }
                }
            } else if(hit == 1 || hit == 2){
                /* +/- and %: work on the number being typed */
                if(fresh){ if(!strcmp(shown, "Error")) strcpy(expr, "0"); fresh = 0; if(!expr[0]) strcpy(expr, "0"); }
                l = (int)strlen(expr);
                int s = l; while(s && ((expr[s - 1] >= '0' && expr[s - 1] <= '9') || expr[s - 1] == '.')) s--;
                if(s == l){ /* no number at the end */ }
                else {
                    long long v; char num[32]; strncpy(num, expr + s, 31); num[31] = 0;
                    cx_eval(num, &v);
                    int neg_before = s > 0 && expr[s - 1] == '-' && (s == 1 || strchr("+-*/(", expr[s - 2]));
                    if(hit == 2){ v /= 100; if(neg_before) v = -v; }
                    else v = neg_before ? v : -v;
                    if(neg_before) s--;
                    char r[32]; cx_fmt(v, r, 0);
                    expr[s] = 0; strncat(expr, r, 62 - s);
                    cx_fmt(v, shown, 1);
                }
            } else {
                char c = hit == 3 ? '/' : hit == 7 ? '*' : hit == 11 ? '-' : hit == 15 ? '+' : keys[hit][0];
                int op = c == '/' || c == '*' || c == '-' || c == '+';
                if(fresh){
                    if(op && strcmp(shown, "Error")){ fresh = 0; if(!expr[0]) strcpy(expr, "0"); }
                    else { expr[0] = 0; fresh = 0; }
                    l = (int)strlen(expr);
                }
                if(op && l && strchr("+-*/", expr[l - 1]) && !(c == '-' && expr[l - 1] != '-')) expr[--l] = 0;   /* change the operator */
                if(c == '.' ){ int s = l; while(s && expr[s - 1] >= '0' && expr[s - 1] <= '9') s--;
                               if(s && expr[s - 1] == '.') c = 0; else if(s == l && l < 62){ expr[l++] = '0'; expr[l] = 0; } }
                if(c && l < 62){ expr[l] = c; expr[l + 1] = 0; }
                if(!op){ int s = (int)strlen(expr); while(s && ((expr[s - 1] >= '0' && expr[s - 1] <= '9') || expr[s - 1] == '.')) s--;
                         long long v; char num[32]; strncpy(num, expr + s, 31); num[31] = 0;
                         if(strchr(num, '.')) strncpy(shown, num, 47);
                         else if(cx_eval(num, &v)) cx_fmt(v, shown, 1); }
            }
            memset(&in, 0, sizeof in);
            continue;
        }
        /* v0.9.21.1: a key pressed goes dark again by itself; that used to
           wait for the pointer to move */
        if(pressed_k >= 0 && get_ticks() - pressed_t < 12u) pxui_wait_max(&in, 130);
        else pxui_wait(&in);
    }
    pxui_take_wheel(0);
    return 1;
}

static int app_files_px(void){
    pxui_in_t in; memset(&in, 0, sizeof in);
    if(!pxui_begin()) return 0;
    pxui_end();
    pxui_take_wheel(1);
    um_set_mode(0);
    fm_cwd[0] = 0;
    if(g_fm_start[0]){ strcpy(fm_cwd, g_fm_start); g_fm_start[0] = 0; }
    else { const char *u = current_username(); char h[64]; strcpy(h, "HOME/"); strncat(h, u, 40);
           if(vfs_is_dir(h)){ strncpy(fm_cwd, h, 63); fm_cwd[63] = 0; } }
    char back[8][FM_PATH]; int nback = 0;
    int sel = 0, top = 0, reload = 1;
    int has_usb = 0, has_cd = 0, reload_pl = 1; uint32_t pl_t = 0;
    extern uint32_t usb_hotplug_settled(void);
    uint32_t usb_seen = usb_hotplug_settled();
    char keep[FM_NAME] = "";                        /* the selected name, across a reload */
    pxui_watch_jobs(1);
    uint32_t zruns = bg_runs(BG_FILES), tseq = trash_seq();
    for(;;){
        /* v0.9.21.1: opened once more, for a folder: a shortcut on the desktop,
           Start's search, the Trash. This window was already open and stayed
           in the folder it was in. */
        if(g_fm_start[0] && !g_zip_open[0]){ strcpy(fm_cwd, g_fm_start); g_fm_start[0] = 0; keep[0] = 0; sel = 0; top = 0; reload = 1; }
        if(g_zip_open[0]){ char z[FM_PATH]; strcpy(z, g_zip_open); g_zip_open[0] = 0; g_fm_start[0] = 0; zip_view(z); memset(&in, 0, sizeof in); reload = 1; }
        if(zruns != bg_runs(BG_FILES)){              /* a zip made or extracted */
            zruns = bg_runs(BG_FILES); fx_say(bg_status(BG_FILES));
            if(sel < fm_count) strcpy(keep, fm_names[sel]);
            reload = 1;
        }
        if(reload){
            reload_pl = 1;
            fm_count = 0;
            tseq = trash_seq();
            if(trash_is(fm_cwd)) trash_rows();
            else { vfs_list_dir(fm_cwd, fm_collect_cb); fx_sort(); }
            if(keep[0]){ for(int i = 0; i < fm_count; i++) if(!strcmp(fm_names[i], keep)){ sel = i; break; } keep[0] = 0; }
            if(sel >= fm_count) sel = fm_count ? fm_count - 1 : 0;
            reload = 0;
        }
        int tr = trash_is(fm_cwd), tract = -1;
        if(g_fm_empty){ g_fm_empty = 0; if(tr){ memset(&in, 0, sizeof in); if(trash_action(TRA_EMPTY, 0)) reload = 1; if(reload) continue; } }
        if(!pxui_begin()) break;
        pxui_hover_hits();
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, rh = fp * 2 + 4;
        int dark = ((t->bg >> 16 & 255) * 3 + (t->bg >> 8 & 255) * 6 + (t->bg & 255)) / 10 < 128;
        uint32_t side = dark ? (t->bg & 0xfefefe) / 2 + 0x0a0a0a : t->panel;
        int sb = fp * 11; if(sb > W / 3) sb = W / 3;
        int tbh = fp * 2 + 16, sth = fp + 14;
        px_fill(0, 0, W, H, t->bg);
        /* places */
        px_fill(0, 0, sb, H, side);
        px_fill(sb - 1, 0, 1, H, t->border);
        struct { const char *label, *icon; char path[64]; } pl[6]; int npl = 0;
        { const char *u = current_username(); pl[npl].label = "Home"; pl[npl].icon = "_user";
          strcpy(pl[npl].path, "HOME/"); strncat(pl[npl].path, u, 40); npl++; }
        pl[npl].label = "This computer"; pl[npl].icon = "_hdd"; pl[npl].path[0] = 0; npl++;
        /* v0.9.19.6: looked for every two seconds, not on every frame: each
           look reads the partition tables of every disk, so moving the
           pointer over this window was slow and clicks came late */
        if(reload_pl || get_ticks() - pl_t > 200u){
            has_usb = vfs_is_dir("/usb"); has_cd = vfs_is_dir("/cd");
            pl_t = get_ticks(); reload_pl = 0;
        }
        if(has_usb){ pl[npl].label = "Memory stick"; pl[npl].icon = "_usbdrive"; strcpy(pl[npl].path, "/usb"); npl++; }
        if(has_cd){ pl[npl].label = "CD"; pl[npl].icon = "_hdd"; strcpy(pl[npl].path, "/cd"); npl++; }
        pl[npl].label = "Trash"; pl[npl].icon = "trash"; strcpy(pl[npl].path, "TRASH"); npl++;
        int py = 14, isz = px_icon_size(fp + 8);
        px_text(14, py, "Places", fp - 1, 1, t->muted, side, sb - 20); py += fp + 12;
        int click_place = -1;
        for(int i = 0; i < npl; i++, py += rh){
            prect_t r = { 6, py, sb - 12, rh - 2 };
            int on = !strcmp(fm_cwd, pl[i].path) || (tr && trash_is(pl[i].path));
            uint32_t b = on ? t->raised : side;
            if(on || pxui_hit(r, &in)) px_round(r.x, r.y, r.w, r.h, fp / 2, on ? t->raised : (dark ? side + 0x0c0c0c : t->raised), side);
            if(!on && pxui_hit(r, &in)) b = dark ? side + 0x0c0c0c : t->raised;
            px_icon(r.x + 8, r.y + (r.h - isz) / 2, wm_icon_find(pl[i].icon), isz, b);
            px_text(r.x + 16 + isz, r.y + (r.h - px_text_h(fp, 0)) / 2, pl[i].label, fp, on, t->text, b, r.w - isz - 24);
            if(in.released && pxui_hit(r, &in)) click_place = i;
        }
        /* the toolbar */
        int tx = sb + 12;
        prect_t bb = { tx, 8, tbh - 16 + 8, tbh - 16 };
        int can_up = fm_cwd[0] != 0;
        uint32_t bbg = pxui_hit(bb, &in) && can_up ? t->raised : t->bg;
        px_round(bb.x, bb.y, bb.w, bb.h, bb.h / 2, bbg, t->bg);
        { int cx = bb.x + bb.w / 2, cy = bb.y + bb.h / 2; uint32_t c = can_up ? t->text : t->border;
          px_line(cx + 3, cy - 7, cx - 4, cy, 2, c, bbg); px_line(cx - 4, cy, cx + 3, cy + 7, 2, c, bbg); }
        int go_up = in.released && pxui_hit(bb, &in) && can_up;
        {   /* the path, as places */
            char shown[FM_PATH + 16];
            if(!fm_cwd[0]) strcpy(shown, "This computer");
            else if(!strncmp(fm_cwd, "/usb", 4)){ strcpy(shown, "Memory stick"); strcat(shown, fm_cwd + 4); }
            else if(tr) strcpy(shown, "Trash");
            else { strcpy(shown, fm_cwd); }
            for(char *c = shown; *c; c++) if(*c == '/') *c = 0x10;   /* drawn as a separator below */
            int x = bb.x + bb.w + 14, y = 8 + (tbh - 16 - px_text_h(fp + 2, 1)) / 2;
            char seg[FM_NAME]; int k = 0;
            for(const char *c = shown;; c++){
                if(*c == 0x10 || !*c){
                    seg[k] = 0;
                    if(k){ x += px_text(x, y, seg, fp + 2, !*c, *c ? t->muted : t->text, t->bg, W - x - 200); }
                    if(!*c) break;
                    x += px_text(x, y, "  >  ", fp, 0, t->muted, t->bg, 0);
                    k = 0; continue;
                }
                if(k < FM_NAME - 1) seg[k++] = *c;
            }
        }
        const char *nbl = tr ? "Empty Trash" : "New folder";
        prect_t nb = { W - 12 - (px_text_w(nbl, fp, 0) + 28), 8, px_text_w(nbl, fp, 0) + 28, tbh - 16 };
        int newf = pxui_button(nb, nbl, 0, !tr || fm_count, &in);
        if(tr){
            if(newf) tract = TRA_EMPTY;
            newf = 0;
            int bw = px_text_w("Put back", fp, 0) + 28;
            prect_t rb = { nb.x - 8 - bw, 8, bw, tbh - 16 };
            if(pxui_button(rb, "Put back", 1, fm_count > 0, &in)) tract = TRA_BACK;
        }
        px_fill(sb, tbh, W - sb, 1, t->border);
        /* the list */
        int lx = sb + 8, ly = tbh + 6, lw = W - sb - 16, lhh = H - ly - sth - 4;
        int ksz = px_text_w("Kind of file x", fp, 0), zsz = px_text_w("1023.9 MB", fp, 0) + 12;
        if(tr) ksz = (lw - zsz) * 45 / 100;                     /* where it was: longer than a kind */
        int cn = lx + 10, ck = lx + lw - zsz - ksz - 16, cz = lx + lw - zsz;
        px_text(cn + rh, ly, "Name", fp - 1, 1, t->muted, t->bg, ck - cn - rh);
        px_text(ck, ly, tr ? "Where it was" : "Kind", fp - 1, 1, t->muted, t->bg, ksz);
        px_text(cz + zsz - px_text_w("Size", fp - 1, 1) - 12, ly, "Size", fp - 1, 1, t->muted, t->bg, zsz);
        ly += fp + 10; lhh -= fp + 10;
        int rows = lhh / rh; if(rows < 1) rows = 1;
        if(in.wheel){ top -= in.wheel * 3; }
        if(sel < top) top = sel;
        if(sel >= top + rows) top = sel - rows + 1;
        if(in.wheel){ top = top < 0 ? 0 : top; }
        if(top > fm_count - rows) top = fm_count - rows;
        if(top < 0) top = 0;
        int open_it = 0, menu_at = -2;
        /* v0.9.19.2: the click is taken BEFORE the rows are drawn, so the
           row it selects is drawn selected in this same frame -- it was
           taken while drawing, after the row, and showed one frame late
           (when the pointer next moved). */
        if((in.pressed || in.right) && in.mx >= lx && in.mx < lx + lw && in.my >= ly && in.my < ly + rows * rh){
            int k = top + (in.my - ly) / rh;
            if(k < fm_count){
                if(in.pressed && in.dbl && k == sel) open_it = 1;
                if(in.right) menu_at = k;
                sel = k;
            }
        }
        for(int i = 0; i < rows && top + i < fm_count; i++){
            int k = top + i, y = ly + i * rh;
            prect_t r = { lx, y, lw, rh - 2 };
            uint32_t b = t->bg, fg = t->text, mu = t->muted;
            if(k == sel){ b = t->accent; fg = t->on_accent; mu = t->on_accent; }
            else if(pxui_hit(r, &in)) b = dark ? t->bg + 0x0a0a0a : t->panel;
            else if(i & 1) b = dark ? t->bg + 0x050505 : t->panel;
            if(b != t->bg) px_round(r.x, r.y, r.w, r.h, fp / 2, b, t->bg);
            int is2 = px_icon_size(rh - 8);
            /* the Trash's folder at the top of the disk is the Trash */
            int trd = !fm_cwd[0] && fm_dirs[k] && trash_is(fm_names[k]);
            char wh[FM_PATH]; if(tr) trash_where(k, wh);
            px_icon(cn, y + (rh - 2 - is2) / 2, wm_icon_find(trd ? "trash" : fx_icon(k)), is2, b);
            px_text(cn + rh, y + (rh - 2 - px_text_h(fp, 0)) / 2, trd ? "Trash" : fm_names[k], fp, 0, fg, b, ck - cn - rh - 8);
            px_text(ck, y + (rh - 2 - px_text_h(fp, 0)) / 2, tr ? wh : fm_kind(fm_names[k], fm_dirs[k]), fp, 0, mu, b, ksz);
            if(!fm_dirs[k]){ char z[24]; fm_size_str(fm_sizes[k], z);
                             px_text(cz + zsz - px_text_w(z, fp, 0) - 12, y + (rh - 2 - px_text_h(fp, 0)) / 2, z, fp, 0, mu, b, zsz); }
        }
        if(!fm_count) px_text(lx + 10, ly + 10, tr ? "The Trash is empty. Files you delete come here." : "This folder is empty.", fp, 0, t->muted, t->bg, lw - 20);
        { prect_t la = { lx, ly, lw, lhh }; if(in.right && pxui_hit(la, &in) && menu_at == -2) menu_at = -1; }
        if(fm_count > rows){ prect_t sbr = { lx + lw - 6, ly, 6, rows * rh }; pxui_scrollbar(sbr, fm_count, rows, &top, &in); }
        /* the status line */
        px_fill(sb, H - sth, W - sb, sth, side);
        {
            char st[128];
            if(bg_busy(BG_FILES)){ strncpy(st, bg_status(BG_FILES), 100); st[100] = 0; int pc = bg_pct(BG_FILES);
                                   if(pc >= 0){ char b[8]; utoa((uint32_t)pc, b, 10); strcat(st, "   "); strcat(st, b); strcat(st, " %"); } }
            else if(g_fx_msg[0] && get_ticks() - g_fx_msg_t < 600u) strcpy(st, g_fx_msg);
            else { utoa((uint32_t)fm_count, st, 10); strcat(st, fm_count == 1 ? " item" : " items");
                   if(tr){ if(fm_count) strcat(st, "     They stay here until you empty the Trash"); }
                   else if(g_fx_clip[0]){ strcat(st, g_fx_cut ? "     Ctrl+V moves " : "     Ctrl+V pastes ");
                                     const char *b = g_fx_clip; for(const char *p = g_fx_clip; *p; p++) if(*p == '/') b = p + 1; strncat(st, b, 40); } }
            px_text(sb + 14, H - sth + (sth - px_text_h(fp - 1, 0)) / 2, st, fp - 1, 0, t->muted, side, W - sb - 28);
        }
        pxui_present();
        pxui_end();

        /* what happened */
        int key = in.key, mods = keyboard_mods();
        if(click_place >= 0){
            if(nback < 8){ strcpy(back[nback++], fm_cwd); }
            strncpy(fm_cwd, pl[click_place].path, 63); fm_cwd[63] = 0; sel = 0; top = 0; reload = 1;
            memset(&in, 0, sizeof in); continue;
        }
        if(go_up || ((key == '\b' || (key == KEY_LEFT && (mods & KMOD_ALT))) && fm_cwd[0])){
            fx_up(); sel = 0; top = 0; reload = 1; memset(&in, 0, sizeof in); continue;
        }
        if(tr){                                    /* v0.9.21.1 */
            if(menu_at >= 0){
                static const char *const it[] = { "Put back", "Delete for good", "Empty Trash" };
                memset(&in, 0, sizeof in);
                int mx, my; mouse_get_px(&mx, &my);
                int wx, wy, ww, wh; vga_wm_rect(task_current(), &wx, &wy, &ww, &wh);
                int r = pxui_menu(mx - wx, my - wy, it, 3);
                if(r < 0) continue;
                tract = r + TRA_BACK;
            }
            else if(fm_count && (key == KEY_DEL || key == 127)) tract = TRA_DEL;
            else if(fm_count && (key == '\n' || key == '\r' || open_it)) tract = TRA_ASK;
            else if(key == 0x16){                  /* Ctrl+V: a file that was cut goes in */
                const char *why = "Cut a file first (Ctrl+X)";
                memset(&in, 0, sizeof in);
                if(g_fx_clip[0] && g_fx_cut && trash_move(g_fx_clip, &why)){ if(desktop_file_pinned(g_fx_clip)) desktop_unpin_file(g_fx_clip); g_fx_clip[0] = 0; fx_say("Moved to the Trash"); reload = 1; }
                else fx_say(why);
                continue;
            }
            if(tract >= 0){ memset(&in, 0, sizeof in); if(trash_action(tract, sel)) reload = 1; continue; }
            menu_at = -2; open_it = 0;
            if(key == '\n' || key == '\r' || key == 14 || key == 3 || key == 24 || key == 0x13C) key = -1;   /* what a file here can't do */
        }
        if(newf || key == 14){ memset(&in, 0, sizeof in); if(fx_action(6, -1)) reload = 1; continue; }
        if(menu_at != -2){
            memset(&in, 0, sizeof in);
            int r;
            if(menu_at >= 0){
                static const char *const nm[] = { "Open", "Rename", "Copy", "Cut", "Paste here", "Move to Trash",
                                                  "New folder", "Pin to desktop", "Open in Haven Code", "Move to...", "Make a .zip of it", "Extract here" };
                static const uint8_t for_file[] = { 0, 1, 2, 3, 4, 5, 10, 6, 7, 8, 9 }, for_dir[] = { 0, 1, 4, 5, 10, 6, 7 },
                                     for_zip[] = { 0, 11, 1, 2, 3, 4, 5, 6, 7, 9 };
                int zip = !fm_dirs[menu_at] && ext_is(fm_names[menu_at], "zip");
                const uint8_t *act = fm_dirs[menu_at] ? for_dir : zip ? for_zip : for_file;
                int nit = fm_dirs[menu_at] ? (int)sizeof for_dir : zip ? (int)sizeof for_zip : (int)sizeof for_file;
                const char *it[12]; for(int i = 0; i < nit; i++) it[i] = nm[act[i]];
                int mx, my; mouse_get_px(&mx, &my);
                int wx, wy, ww, wh; vga_wm_rect(task_current(), &wx, &wy, &ww, &wh);
                r = pxui_menu(mx - wx, my - wy, it, nit);
                if(r >= 0 && fx_action(act[r], menu_at)) reload = 1;
            } else {
                static const char *const it[] = { "New folder", "Paste here" };
                int mx, my; mouse_get_px(&mx, &my);
                int wx, wy, ww, wh; vga_wm_rect(task_current(), &wx, &wy, &ww, &wh);
                r = pxui_menu(mx - wx, my - wy, it, 2);
                if(r == 0 && fx_action(6, -1)) reload = 1;
                if(r == 1 && fx_action(4, -1)) reload = 1;
            }
            continue;
        }
        if(key == KEY_UP && sel > 0) sel--;
        else if(key == KEY_DOWN && sel < fm_count - 1) sel++;
        else if(key == KEY_PGUP){ sel -= rows; if(sel < 0) sel = 0; }
        else if(key == KEY_PGDN){ sel += rows; if(sel >= fm_count) sel = fm_count ? fm_count - 1 : 0; }
        else if(key == KEY_HOME) sel = 0;
        else if(key == KEY_END) sel = fm_count ? fm_count - 1 : 0;
        if((key == '\n' || key == '\r' || open_it) && fm_count){
            memset(&in, 0, sizeof in);
            if(fm_dirs[sel]){ if(nback < 8) strcpy(back[nback++], fm_cwd); }
            if(fx_action(0, sel)){ sel = 0; top = 0; reload = 1; }
            continue;
        }
        if(fm_count && (key == KEY_DEL || key == 127)){ memset(&in, 0, sizeof in); if(fx_action(5, sel)) reload = 1; continue; }
        if(fm_count && key == 0x13C){ memset(&in, 0, sizeof in); if(fx_action(1, sel)) reload = 1; continue; }   /* F2 */
        if(key == 3 && fm_count){ fx_action(2, sel); }
        if(key == 24 && fm_count){ fx_action(3, sel); }
        if(key == 0x16){ memset(&in, 0, sizeof in); if(fx_action(4, -1)) reload = 1; continue; }
        if(key == 0x1B){ if(chrome_take_close()) break; if(fm_cwd[0] && 0) {} break; }
        if(key == KEY_RESIZE){ memset(&in, 0, sizeof in); continue; }
        /* v0.9.20.2: a memory stick plugged in or taken out shows at once,
           in the places and in the folder that is open. The list was read
           only when a folder was opened, so This computer showed the stick
           after going to Home and back (Kyan, 23 Dec). */
        while(!pxui_wait_max(&in, 400) && usb_hotplug_settled() == usb_seen && (!tr || trash_seq() == tseq)){ }
        if(tr && trash_seq() != tseq) reload = 1;  /* a file dropped on the desktop's Trash */
        if(usb_hotplug_settled() != usb_seen){
            usb_seen = usb_hotplug_settled();
            if(sel < fm_count) strcpy(keep, fm_names[sel]);
            const char *rest; extern int usbv_path(const char *p, const char **rest);
            if(usbv_path(fm_cwd, &rest) && !vfs_is_dir(fm_cwd)){
                int gone = !vfs_is_dir("/usb");
                if(gone){ fm_cwd[0] = 0; nback = 0; fx_say("The memory stick was taken out"); }
                else strcpy(fm_cwd, "/usb");
                keep[0] = 0; sel = 0; top = 0;
            }
            reload = 1;
        }
    }
    pxui_take_wheel(0); pxui_watch_jobs(0);
    fm_cwd[0] = 0;
    return 1;
}

static void app_trash(void){
    strcpy(g_fm_start, "TRASH");
    if(app_files_px()) return;
    vga_clear(); vga_puts("The Trash draws in pixels: open it from the desktop. Press a key.");
    keyboard_waitchar();
}
static void app_filemanager(void){
    if(app_files_px()) return;                 /* v0.9.19: in pixels when it has a window */
    um_set_mode(0);   /* v0.9.6.3: Files reads the mouse itself */
    int sel=0, scroll=0;
    fm_cwd[0]=0;   /* always start at root */
    if(g_fm_start[0]){ strcpy(fm_cwd,g_fm_start); g_fm_start[0]=0; }   /* v0.9.13: a folder on the desktop */
    const int VISIBLE=14;

reload:
    fm_count=0;
    vfs_list_dir(fm_cwd, fm_collect_cb);
    if(sel>=fm_count) sel=fm_count>0?fm_count-1:0;
    if(sel<0) sel=0;

    while(1){
        int effective_visible = fm_cwd[0] ? VISIBLE-1 : VISIBLE;
        int row_offset        = fm_cwd[0] ? 1 : 0;
        if(sel<scroll) scroll=sel;
        if(sel>=scroll+effective_visible) scroll=sel-effective_visible+1;

        fm_draw(sel, scroll);
        if(mouse_is_ready()) ui_draw_cursor();
        vga_flush();

        /* ── Input poll loop — keyboard OR mouse ──────────────── */
        int c=-1;
        while(c==-1){
            /* Mouse: cursor tracking + click */
            if(mouse_is_ready()){
                int mx,my,mb; mouse_get(&mx,&my,&mb);
                static int flm_lx=-1,flm_ly=-1;
                if(mx!=flm_lx||my!=flm_ly){ ui_draw_cursor(); flm_lx=mx;flm_ly=my; }

                int mc=mouse_get_clicks();
                /* v0.9.6.6: the wheel moves through the list */
                { extern int mouse_get_wheel(void);
                  int w=mouse_get_wheel();
                  if(w>0) c=0x148; else if(w<0) c=0x150; }
                /* v0.9.7 (E-3): a right-click on a file or folder picks it
                   and opens its menu; anywhere else in the list, the menu
                   for this folder (New folder) */
                if(c==-1 && (mc&2) && my>=6 && my<6+row_offset+effective_visible && mx>=3 && mx<77){
                    int list_y0=6+row_offset;
                    int idx=(my-list_y0)+scroll;
                    g_fm_menu_x=mx; g_fm_menu_y=my;
                    if(my>=list_y0 && idx>=0 && idx<fm_count){ sel=idx; c=FM_KEY_MENU; }
                    else c=FM_KEY_MENU_DIR;
                }
                if(c==-1 && (mc&1)){
                    /* Back button: cols 69-74, row 3, only when in a subdir */
                    if(fm_cwd[0] && my==3 && mx>=69 && mx<=74){
                        c=8; /* go up */
                    }
                    /* ".." row (row 6 when inside a subdir) */
                    else if(fm_cwd[0] && my==6 && mx>=3 && mx<77){
                        c=8; /* treat as Backspace → go up */
                    } else {
                        /* File list: rows 6+row_offset .. 6+row_offset+effective_visible-1 */
                        int list_y0=6+row_offset;
                        int idx=(my-list_y0)+scroll;
                        if(my>=list_y0 && my<list_y0+effective_visible &&
                           mx>=3 && mx<77 &&
                           idx>=0 && idx<fm_count){
                            sel=idx;
                            c='\n'; /* single-tap → open/navigate */
                        }
                    }
                }
            }
            /* Non-blocking keyboard */
            if(c==-1){ int k=keyboard_getchar(); if(k!=-1) c=k; }
            __asm__ volatile("pause");
        }
        /* ─────────────────────────────────────────────────────── */

        if(c==27) { fm_cwd[0]=0; return; }

        /* v0.9.7 (E-3): the right-click menu, and F2 / the menu key */
        if(c==FM_KEY_MENU || c==FM_KEY_MENU_DIR || c==0x13C /* F2 */){
            ui_erase_cursor();
            if(c==0x13C){ g_fm_menu_x=30; g_fm_menu_y=8; if(fm_count>0) c=FM_KEY_MENU; else c=FM_KEY_MENU_DIR; }
            if(fm_menu(c==FM_KEY_MENU ? sel : -1)) { if(sel>=fm_count && sel>0) sel=fm_count-1; }
            goto reload;
        }

        /* Backspace or left arrow = go up */
        if((c==8||c==0x14b) && fm_cwd[0]){
            int l=(int)strlen(fm_cwd);
            while(l>0&&fm_cwd[l-1]!='/') l--;
            if(l>0) l--;
            fm_cwd[l]=0;
            sel=0; scroll=0;
            goto reload;
        }

        if(c==0x148){ if(sel>0) sel--; else if(fm_cwd[0]){ } continue; }
        if(c==0x150 && sel<fm_count-1) { sel++; continue; }
        if(c==0x149) { sel-=effective_visible; if(sel<0)sel=0; continue; }
        if(c==0x151) { sel+=effective_visible; if(sel>=fm_count)sel=fm_count-1; continue; }

        /* Enter — also triggered by mouse single-tap via c='\n' */
        if(c=='\n'||c=='\r'){
            if(fm_dirs[sel]){
                char newpath[FM_PATH];
                if(fm_cwd[0]){
                    strncpy(newpath,fm_cwd,FM_PATH-2); newpath[FM_PATH-2]=0; strcat(newpath,"/");
                    int dl=strlen(newpath);
                    strncpy(newpath+dl,fm_names[sel],FM_PATH-1-dl); newpath[FM_PATH-1]=0;
                } else {
                    strcpy(newpath,fm_names[sel]);
                }
                strcpy(fm_cwd,newpath);
                sel=0; scroll=0;
                goto reload;
            } else if(fm_count>0){
                char fullpath[FM_PATH];
                if(fm_cwd[0]){
                    strncpy(fullpath,fm_cwd,FM_PATH-2); fullpath[FM_PATH-2]=0; strcat(fullpath,"/");
                    int dl=strlen(fullpath);
                    strncpy(fullpath+dl,fm_names[sel],FM_PATH-1-dl); fullpath[FM_PATH-1]=0;
                } else {
                    strcpy(fullpath,fm_names[sel]);
                }
                fm_open_file(fullpath);      /* v0.9.7.3: by its type */
                goto reload;
            }
            continue;
        }

        /* Delete — files only, not dirs. v0.9.13: into the Trash, which
           gives it back (the Trash window deletes for good). */
        if((c==127||c=='d'||c=='D') && fm_count>0 && !fm_dirs[sel]){
            vga_puts_at("  Move this file to the Trash? Y/N  ",20,21,VGA_BLACK,VGA_LIGHT_RED);
            int k=keyboard_waitchar();
            if(k=='y'||k=='Y'){
                char fullpath[FM_PATH];
                if(fm_cwd[0]){
                    strncpy(fullpath,fm_cwd,FM_PATH-2); fullpath[FM_PATH-2]=0; strcat(fullpath,"/");
                    int dl=strlen(fullpath);
                    strncpy(fullpath+dl,fm_names[sel],FM_PATH-1-dl); fullpath[FM_PATH-1]=0;
                } else {
                    strcpy(fullpath,fm_names[sel]);
                }
                const char *why="";
                if(!trash_move(fullpath,&why)){
                    char m[80]; strcpy(m,"Not moved to the Trash: "); strncat(m,why,50);
                    fm_say(m,1);
                } else {
                    if(desktop_file_pinned(fullpath)){ extern void desktop_unpin_file(const char*); desktop_unpin_file(fullpath); }
                    if(sel>=fm_count-1 && sel>0) sel--;
                }
            }
            goto reload;
        }
    }
}

/* System Monitor - live updating */
static void app_clock(void){
    if(app_clock_px(0)) return;   /* v0.9.19.2: in pixels when it has a window */
    vga_clear(); ui_draw_taskbar("Clock");
    ui_draw_window(22,5,36,14,"Clock");
    vga_puts_at("ESC to close",33,19,VGA_DARK_GREY,VGA_BLACK);
    while(1){
        uint8_t h,m,s; rtc_get_time(&h,&m,&s);
        /* HH:MM:SS */
        char buf[9];
        buf[0]='0'+h/10;buf[1]='0'+h%10;buf[2]=':';
        buf[3]='0'+m/10;buf[4]='0'+m%10;buf[5]=':';
        buf[6]='0'+s/10;buf[7]='0'+s%10;buf[8]=0;
        vga_puts_at(buf,31,9,VGA_LIGHT_CYAN,VGA_BLACK);
        /* Blinking separator (safe char: dot) */
        vga_putchar_at(s%2?'.':' ',31+8,9,VGA_YELLOW,VGA_BLACK);
        /* Uptime from ticks */
        uint32_t up=get_ticks()/100;
        char us[12];
        us[0]='0'+(up/3600/10)%10;us[1]='0'+(up/3600)%10;us[2]=':';
        us[3]='0'+((up%3600)/60/10)%10;us[4]='0'+((up%3600)/60)%10;us[5]=':';
        us[6]='0'+((up%60)/10)%10;us[7]='0'+(up%60)%10;us[8]=0;
        vga_puts_at("Uptime:",26,12,VGA_DARK_GREY,VGA_BLACK);
        vga_puts_at(us,34,12,VGA_DARK_GREY,VGA_BLACK);
        vga_puts_at("Time from CMOS RTC",26,14,VGA_DARK_GREY,VGA_BLACK);
        if(keyboard_haschar()&&keyboard_getchar()==27)return;
        sleep_ms(500);
    }
}

/* Reminder storage now in reminders_save/load — see below */
/* ═══════════════════════════════════════════════════════════════
   REMINDERS — persistent, due-date aware, past-due alerts
   File format (.reminders): one line per reminder:
     STATUS|DUE_YYYY-MM-DD HH:MM|TEXT
   STATUS: 0=pending 1=done
   DUE: "0000-00-00 00:00" = no due date
   ═══════════════════════════════════════════════════════════════ */
#define REM_MAX  24
#define REM_TEXT 56

typedef struct {
    char text[REM_TEXT];
    int  done;
    /* due date (0 = not set) */
    int  due_y, due_mo, due_d;
    int  due_h, due_min;
} reminder_t;

static reminder_t reminders[REM_MAX];
static int        rem_count = 0;
static int        rem_alerted[REM_MAX]; /* 1 = alert already fired this session */

#define REM_FILE ".reminders"

void reminders_save(void){
    /* Format each reminder as one text line */
    char buf[REM_MAX * 80 + 4];
    int  bp = 0;
    for(int i = 0; i < rem_count; i++){
        reminder_t *r = &reminders[i];
        /* STATUS */
        buf[bp++] = r->done ? '1' : '0';
        buf[bp++] = '|';
        /* DUE: YYYY-MM-DD HH:MM */
        char tmp[6];
        /* year */
        utoa((uint32_t)(r->due_y), tmp, 10);
        if(r->due_y < 1000){ buf[bp++]='0'; }
        if(r->due_y < 100 ) { buf[bp++]='0'; }
        if(r->due_y < 10  ) { buf[bp++]='0'; }
        for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]='-';
        if(r->due_mo<10) buf[bp++]='0';
        utoa((uint32_t)r->due_mo,tmp,10); for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]='-';
        if(r->due_d<10) buf[bp++]='0';
        utoa((uint32_t)r->due_d,tmp,10);  for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]=' ';
        if(r->due_h<10) buf[bp++]='0';
        utoa((uint32_t)r->due_h,tmp,10);  for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]=':';
        if(r->due_min<10) buf[bp++]='0';
        utoa((uint32_t)r->due_min,tmp,10);for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]='|';
        /* TEXT */
        for(int j=0;r->text[j]&&j<REM_TEXT-1;j++) buf[bp++]=r->text[j];
        buf[bp++]='\n';
    }
    buf[bp]=0;
    vfs_write(REM_FILE, buf, (uint32_t)bp);
}

void reminders_load(void){
    char buf[REM_MAX * 80 + 4];
    int n = vfs_read(REM_FILE, buf, sizeof(buf)-1);
    if(n <= 0) return;
    buf[n] = 0;
    rem_count = 0;
    char *line = buf;
    while(*line && rem_count < REM_MAX){
        /* Find end of line */
        char *end = line;
        while(*end && *end != '\n') end++;
        char saved = *end; *end = 0;

        reminder_t *r = &reminders[rem_count];
        memset(r, 0, sizeof(*r));
        rem_alerted[rem_count] = 0;

        /* Parse: STATUS|DUE|TEXT */
        char *p = line;
        r->done = (*p == '1') ? 1 : 0;
        p++;
        if(*p == '|') p++;
        /* DUE: YYYY-MM-DD HH-MM */
        r->due_y   = atoi(p); p+=5;
        r->due_mo  = atoi(p); p+=3;
        r->due_d   = atoi(p); p+=3;
        r->due_h   = atoi(p); p+=3;
        r->due_min = atoi(p); p+=3;
        if(*p == '|') p++;
        /* TEXT */
        int j=0;
        while(*p && j < REM_TEXT-1) r->text[j++] = *p++;
        r->text[j] = 0;

        if(r->text[0]) rem_count++;

        *end = saved;
        line = end;
        if(*line == '\n') line++;
    }
}

/* Check for past-due reminders — called every real second from desktop loop */
void reminders_check(void){
    if(rem_count == 0) return;
    uint8_t d,mo,h,m,s; uint16_t yr16;
    rtc_get_date(&d,&mo,&yr16);
    rtc_get_time(&h,&m,&s);
    int yr = (int)yr16;

    for(int i=0;i<rem_count;i++){
        reminder_t *r = &reminders[i];
        if(r->done || rem_alerted[i]) continue;
        if(r->due_y == 0) continue; /* no due date set */
        /* Past-due? */
        int past = 0;
        if(yr > r->due_y) past=1;
        else if(yr == r->due_y){
            if((int)mo > r->due_mo) past=1;
            else if((int)mo == r->due_mo){
                if((int)d > r->due_d) past=1;
                else if((int)d == r->due_d){
                    if((int)h > r->due_h) past=1;
                    else if((int)h == r->due_h && (int)m >= r->due_min) past=1;
                }
            }
        }
        if(past){
            rem_alerted[i] = 1;
            char alert[72]; strcpy(alert,"DUE: "); strcat(alert,r->text);
            toast_warning(alert);
            notif_push(alert);
        }
    }
}

/* Parse "YYYY-MM-DD HH:MM" from input string */
static int parse_due(const char *s, int *y, int *mo, int *d, int *h, int *mi){
    /* Accept: YYYY-MM-DD or YYYY-MM-DD HH:MM */
    if(strlen(s) < 10) return 0;
    *y  = atoi(s);
    *mo = atoi(s+5);
    *d  = atoi(s+8);
    *h  = 0; *mi = 0;
    if(strlen(s) >= 16){
        *h  = atoi(s+11);
        *mi = atoi(s+14);
    }
    if(*y < 2024 || *mo < 1 || *mo > 12 || *d < 1 || *d > 31) return 0;
    return 1;
}

/* v0.9.19.3: Reminders in the 0.9.19 look -- a field to add one, a
   round check to tick it off, the due date on the right (red once it has
   passed), the same .reminders file as before. */
#include "../include/pxgx.h"
static void rem_due_str(const reminder_t *r, char *due){
    char tmp[8]; due[0]=0;
    if(r->due_y<=0) return;
    utoa((uint32_t)r->due_y,tmp,10); strcpy(due,tmp); strcat(due,"-");
    if(r->due_mo<10) strcat(due,"0");
    utoa((uint32_t)r->due_mo,tmp,10); strcat(due,tmp); strcat(due,"-");
    if(r->due_d<10) strcat(due,"0");
    utoa((uint32_t)r->due_d,tmp,10); strcat(due,tmp);
    if(r->due_h||r->due_min){
        strcat(due,"  "); if(r->due_h<10) strcat(due,"0");
        utoa((uint32_t)r->due_h,tmp,10); strcat(due,tmp); strcat(due,":");
        if(r->due_min<10) strcat(due,"0");
        utoa((uint32_t)r->due_min,tmp,10); strcat(due,tmp);
    }
}
static int app_todo_px(void){
    gx_t g; pxui_in_t in; memset(&in,0,sizeof in); in.key=-1;
    if(!pxui_begin()) return 0;
    pxui_end();
    char nb[REM_TEXT]=""; int focus=1, sel=-1, top=0;
    for(;;){
        if(!gx_begin(&g,"Reminders","Type and press Enter to add   Click the circle to tick it off   Delete removes   Esc closes")) break;
        pxui_hover_hits();
        int open=0; for(int i=0;i<rem_count;i++) if(!reminders[i].done) open++;
        gx_chipn(&g,"To do",(uint32_t)open);
        int fh=px_text_h(g.fp,0)+16;
        prect_t f={18,g.top,g.W-36,fh};
        int add=pxui_textfield(f,nb,REM_TEXT-1,&focus,"New reminder...",&in);
        int y0=g.top+fh+14, rh=px_text_h(g.fp,0)+22;
        int rows=(g.bot-y0)/(rh+8); if(rows<1) rows=1;
        if(sel>=0){ if(sel<top) top=sel; if(sel>=top+rows) top=sel-rows+1; }
        if(top>rem_count-rows) top=rem_count-rows;
        if(top<0) top=0;
        int tick=-1;
        if(!rem_count) px_text(18,y0+10,"Nothing to remember yet. Type one above.",g.fp,0,g.mu,g.bg,g.W-36);
        for(int r=0;r<rows&&top+r<rem_count;r++){
            int i=top+r; reminder_t *m=&reminders[i];
            int yy=y0+r*(rh+8);
            prect_t row={18,yy,g.W-36,rh};
            int ov=pxui_hit(row,&in);
            uint32_t b=i==sel?gx_mix(g.card,g.acc,45):ov?gx_mix(g.card,g.tx,10):g.card;
            px_round(18,yy,g.W-36,rh,10,b,g.bg);
            int cx=34, cy=yy+rh/2, cr=rh/2-6; if(cr<7) cr=7;
            prect_t cb={cx-4,yy,cr*2+12,rh};
            px_round(cx,cy-cr,cr*2,cr*2,cr,m->done?0x30d158:g.mu,b);
            if(!m->done) px_round(cx+2,cy-cr+2,cr*2-4,cr*2-4,cr-2,b,g.mu);
            else px_text(cx+cr-px_text_w("v",g.fp,1)/2,cy-px_text_h(g.fp,1)/2,"v",g.fp,1,0xffffff,0x30d158,cr*2);
            int tx=cx+cr*2+14;
            char due[24]; rem_due_str(m,due);
            int dw=due[0]?px_text_w(due,g.fp-2>10?g.fp-2:10,0)+16:0;
            px_text(tx,yy+11,m->text,g.fp,0,m->done?g.mu:g.tx,b,g.W-36-(tx-18)-dw-12);
            if(due[0]){
                uint32_t dc=m->done?g.mu:(rem_alerted[i]?0xff453a:0xff9f0a);
                px_text(g.W-18-dw,yy+13,due,g.fp-2>10?g.fp-2:10,0,dc,b,dw);
            }
            if(in.pressed&&pxui_hit(cb,&in)) tick=i;
            else if(ov&&in.pressed){ sel=i; focus=0; }
        }
        if(rem_count>rows){ prect_t sb={g.W-14,y0,4,g.bot-y0}; pxui_scrollbar(sb,rem_count,rows,&top,&in); }
        gx_end();
        if(tick>=0){
            reminders[tick].done=!reminders[tick].done;
            if(reminders[tick].done) rem_alerted[tick]=1;
            reminders_save(); memset(&in,0,sizeof in); in.key=-1; continue;
        }
        if(add&&nb[0]){
            if(rem_count>=REM_MAX){ static const char *const ok[]={"OK"}; pxui_dialog("Reminders","That is the most it holds. Delete one first.",ok,1); }
            else {
                char d[20]="";
                pxui_prompt("When is it due?","Date and time, like 2027-01-15 09:30 -- or leave it empty:",d,19,0);
                reminder_t *r=&reminders[rem_count];
                memset(r,0,sizeof(*r));
                strncpy(r->text,nb,REM_TEXT-1);
                parse_due(d,&r->due_y,&r->due_mo,&r->due_d,&r->due_h,&r->due_min);
                rem_alerted[rem_count]=0; rem_count++;
                reminders_save(); nb[0]=0;
            }
            memset(&in,0,sizeof in); in.key=-1; continue;
        }
        pxui_wait(&in);
        int k=in.key;
        if(k==KEY_RESIZE) continue;
        if(k==0x1B){ chrome_take_close(); reminders_save(); break; }
        if(!focus&&sel>=0&&(k==KEY_DEL||k==127||k=='\b')){
            for(int i=sel;i<rem_count-1;i++){ reminders[i]=reminders[i+1]; rem_alerted[i]=rem_alerted[i+1]; }
            rem_count--; if(sel>=rem_count) sel=rem_count-1;
            reminders_save(); in.key=-1;
        }
        if(!focus&&k==' '&&sel>=0){ reminders[sel].done=!reminders[sel].done; if(reminders[sel].done) rem_alerted[sel]=1; reminders_save(); }
        if(!focus&&k==KEY_UP&&sel>0) sel--;
        if(!focus&&k==KEY_DOWN&&sel<rem_count-1) sel++;
        if(k>32&&k<127&&!focus){ focus=1; sel=-1; int l=(int)strlen(nb); if(l<REM_TEXT-2){ nb[l]=(char)k; nb[l+1]=0; } in.key=-1; }
    }
    return 1;
}

static void app_todo(void){
    if(app_todo_px()) return;
    int sel=0;
    while(1){
        vga_clear(); ui_draw_taskbar("Reminders");
        ui_draw_window(10,2,60,20,"Reminders  -  A=Add  D=Delete  Space=Done  ESC=Close");

        /* Column headers */
        vga_puts_at("  Done  Task                              Due          ",11,4,VGA_LIGHT_CYAN,VGA_BLACK);

        for(int i=0;i<rem_count&&i<13;i++){
            reminder_t *r=&reminders[i];
            int s=(i==sel);
            vga_color_t fg=s?VGA_BLACK:(r->done?VGA_DARK_GREY:VGA_WHITE);
            vga_color_t bg=s?VGA_LIGHT_GREY:VGA_BLACK;

            /* Selection indicator */
            vga_putchar_at(s?'>':' ',11,6+i,fg,bg);
            /* Done marker */
            vga_putchar_at(r->done?'X':' ',13,6+i,r->done?VGA_DARK_GREY:VGA_LIGHT_GREEN,bg);
            vga_putchar_at(' ',14,6+i,fg,bg);
            /* Text (36 chars) */
            char row[37]; int j=0;
            const char *t=r->text;
            while(*t&&j<36)row[j++]=*t++;
            while(j<36)row[j++]=' ';
            row[36]=0;
            vga_puts_at(row,15,6+i,fg,bg);
            /* Due date */
            if(r->due_y>0){
                char due[18];
                char tmp[8];
                /* YYYY-MM-DD */
                utoa((uint32_t)r->due_y,tmp,10); strcpy(due,tmp); strcat(due,"-");
                if(r->due_mo<10) strcat(due,"0");
                utoa((uint32_t)r->due_mo,tmp,10); strcat(due,tmp); strcat(due,"-");
                if(r->due_d<10) strcat(due,"0");
                utoa((uint32_t)r->due_d,tmp,10); strcat(due,tmp);
                /* Check past-due for colour */
                vga_color_t dc=rem_alerted[i]?VGA_LIGHT_RED:VGA_YELLOW;
                vga_puts_at(due,52,6+i,r->done?VGA_DARK_GREY:dc,bg);
            } else {
                vga_puts_at("          ",52,6+i,VGA_DARK_GREY,bg);
            }
        }
        if(!rem_count)vga_puts_at("(empty - press A to add a reminder)",18,10,VGA_DARK_GREY,VGA_BLACK);

        /* Hint bar */
        vga_puts_at("A=Add  D=Delete  Space=Toggle done  Up-Down=Select  S=Save",11,20,VGA_DARK_GREY,VGA_BLACK);

        int c=keyboard_waitchar();
        if(c==27){ reminders_save(); return; }
        if(c==0x148&&sel>0) sel--;
        if(c==0x150&&sel<rem_count-1) sel++;
        if(c==' '&&rem_count>0){
            reminders[sel].done=!reminders[sel].done;
            if(reminders[sel].done) rem_alerted[sel]=1;
            reminders_save();
        }
        if((c=='s'||c=='S')) reminders_save();

        if((c=='a'||c=='A')&&rem_count<REM_MAX){
            /* Add new reminder */
            vga_puts_at("Task: ",11,21,VGA_WHITE,VGA_BLACK);
            char tbuf[REM_TEXT]=""; int tp=0; vga_set_cursor(17,21);
            for(int x=17;x<68;x++) vga_putchar_at('_',x,21,VGA_DARK_GREY,VGA_BLACK);
            vga_set_cursor(17,21);
            while(1){int k=keyboard_waitchar();
                if(k=='\n'||k==27)break;
                if(k=='\b'&&tp>0){tp--;tbuf[tp]=0;
                    vga_putchar_at('_',16+tp,21,VGA_DARK_GREY,VGA_BLACK);
                    vga_set_cursor(17+tp,21);}
                else if(k>=32&&k<127&&tp<REM_TEXT-2){
                    tbuf[tp++]=k;tbuf[tp]=0;
                    vga_putchar_at(k,16+tp,21,VGA_WHITE,VGA_BLACK);
                    vga_set_cursor(17+tp,21);}
            }
            if(!tbuf[0]) continue;

            /* Ask for due date */
            vga_puts_at("Due (YYYY-MM-DD HH:MM or blank): ",11,22,VGA_WHITE,VGA_BLACK);
            char dbuf[20]=""; int dp=0; vga_set_cursor(44,22);
            for(int x=44;x<65;x++) vga_putchar_at('_',x,22,VGA_DARK_GREY,VGA_BLACK);
            vga_set_cursor(44,22);
            while(1){int k=keyboard_waitchar();
                if(k=='\n'||k==27)break;
                if(k=='\b'&&dp>0){dp--;dbuf[dp]=0;
                    vga_putchar_at('_',43+dp,22,VGA_DARK_GREY,VGA_BLACK);
                    vga_set_cursor(44+dp,22);}
                else if(k>=32&&k<127&&dp<18){
                    dbuf[dp++]=k;dbuf[dp]=0;
                    vga_putchar_at(k,43+dp,22,VGA_WHITE,VGA_BLACK);
                    vga_set_cursor(44+dp,22);}
            }

            reminder_t *r=&reminders[rem_count];
            memset(r,0,sizeof(*r));
            strncpy(r->text,tbuf,REM_TEXT-1);
            r->done=0;
            parse_due(dbuf,&r->due_y,&r->due_mo,&r->due_d,&r->due_h,&r->due_min);
            rem_alerted[rem_count]=0;
            rem_count++;
            reminders_save();
        }

        if((c=='d'||c=='D')&&rem_count>0){
            for(int i=sel;i<rem_count-1;i++){
                reminders[i]=reminders[i+1];
                rem_alerted[i]=rem_alerted[i+1];
            }
            rem_count--;
            if(sel>=rem_count&&sel>0) sel--;
            reminders_save();
        }
    }
}

#define GW 36
#define GH 17
static void app_snake(void){
    if(app_snake_px()) return;   /* v0.9.19.2: in pixels when it has a window (shell/pxgames.c) */
    um_set_mode(UM_HINTS | UM_RIGHT);   /* v0.9.6.3: no wheel in a game */
    static int sx[400],sy[400];
    int sl=3,dx=1,dy=0,dead=0,sc=0,fx,fy;
    for(int i=0;i<sl;i++){sx[i]=12-i;sy[i]=8;}
    fx=(int)((get_ticks()*13+5)%GW); fy=(int)((get_ticks()*7+3)%GH);
    vga_clear(); ui_draw_taskbar("Snake");
    /* Quick tick sanity check */
    {
        /* v0.9.4.1: waits FOR a tick, up to a bound, instead of for a
           fixed 500 thousand pauses. A pause is ten cycles on some CPUs and
           a hundred on others, so the old loop could finish inside one
           10 ms tick on a fast machine and call a working timer broken --
           it did, in every 1.0 promo run, under QEMU. 200 million pauses
           is seconds on anything; a timer that has not ticked by then is
           really stopped. */
        uint32_t t0=get_ticks();
        volatile uint32_t w=200000000u;
        while(w && get_ticks()==t0){ w--; __asm__ volatile("pause"); }
        if(get_ticks()==t0){
            /* Ticks not advancing - PIT issue, show warning */
            vga_set_color(VGA_YELLOW,VGA_BLACK);
            vga_puts_at("WARNING: Timer ticks not advancing.",5,5,VGA_YELLOW,VGA_BLACK);
            vga_puts_at("Game may run at wrong speed. Press any key.",5,6,VGA_WHITE,VGA_BLACK);
            keyboard_waitchar();
        }
    }
    /* 0.9.5.1: a solid frame and solid cells, not '.', '-', 'o' and '@'. */
    {
        vga_color_t sf, sb; ui_sel_colors(&sf,&sb); (void)sf;
        for(int x=0;x<=GW+1;x++){ vga_putchar_at(' ',21+x,2,sb,sb); vga_putchar_at(' ',21+x,GH+3,sb,sb); }
        for(int y=3;y<=GH+2;y++){ vga_putchar_at(' ',21,y,sb,sb); vga_putchar_at(' ',21+GW+1,y,sb,sb); }
    }
    ui_kit_footer("Arrows steer   Q quit");
    vga_puts_at("Score",44,1,VGA_DARK_GREY,VGA_BLACK);
    vga_puts_at("0   ",50,1,VGA_WHITE,VGA_BLACK);
    /* High score display */
    vga_puts_at("Best: 0    ",2,4,VGA_YELLOW,VGA_BLACK);
    static int best_score=0;
    /* v0.9.20: it waits for the first arrow, like the new Snake. It set off by
       itself and was in the right wall four seconds later. */
    int first=0;
    for(int i=0;i<sl;i++) vga_putchar_at(i?' ':':',22+sx[i],3+sy[i],VGA_BLACK,i?VGA_GREEN:VGA_CYAN);
    vga_puts_at("Press an arrow to start",22+(GW-23)/2,3+GH/2+3,VGA_WHITE,VGA_BLACK);
    while(first!=0x148&&first!=0x150&&first!=0x14B&&first!=0x14D&&first!='q'&&first!='Q'&&first!=27) first=keyboard_waitchar();
    for(int i=0;i<23;i++) vga_putchar_at(' ',22+(GW-23)/2+i,3+GH/2+3,VGA_BLACK,VGA_BLACK);
    while(!dead){
        /* Each iteration = one frame = 120ms. Read keys then move. */
        sleep_ms(120);
        int c=first?first:keyboard_getchar();
        first=0;
        if(c=='q'||c=='Q'||c==27)break;
        if(c==0x148&&dy==0){dx=0;dy=-1;}
        if(c==0x150&&dy==0){dx=0;dy=1;}
        if(c==0x14B&&dx==0){dx=-1;dy=0;}
        if(c==0x14D&&dx==0){dx=1;dy=0;}
        {
        int nx=sx[0]+dx,ny=sy[0]+dy;
        if(nx<0||nx>=GW||ny<0||ny>=GH){dead=1;break;}
        for(int i=0;i<sl;i++)if(sx[i]==nx&&sy[i]==ny){dead=1;break;}
        if(dead)break;
        vga_putchar_at(' ',22+sx[sl-1],3+sy[sl-1],VGA_BLACK,VGA_BLACK);
        for(int i=sl-1;i>0;i--){sx[i]=sx[i-1];sy[i]=sy[i-1];}
        sx[0]=nx;sy[0]=ny;
        if(nx==fx&&ny==fy){
            sc+=10;sl++;
            if(sc>best_score)best_score=sc;
            fx=(int)((get_ticks()*17)%GW);fy=(int)((get_ticks()*11)%GH);
        }
        for(int i=0;i<sl;i++)
            vga_putchar_at(i?' ':':',22+sx[i],3+sy[i],VGA_BLACK,i?VGA_GREEN:VGA_CYAN);
        vga_putchar_at(' ',22+fx,3+fy,VGA_RED,VGA_RED);
        char sb[12]; utoa(sc,sb,10);
        vga_puts_at(sb,50,1,VGA_YELLOW,VGA_BLACK);
        char bs[12]; utoa(best_score,bs,10);
        vga_puts_at(bs,8,4,VGA_YELLOW,VGA_BLACK);
        } /* end frame */
    }
    if(dead){
        ui_kit_panel(26,9,28,4,"Game over");
        vga_puts_at("Any key to close",32,11,VGA_LIGHT_GREY,VGA_BLACK);
    }
    else vga_puts_at(" Press any key... ",24,10,VGA_DARK_GREY,VGA_BLACK);
    keyboard_waitchar();
}

static void app_tetris_wrap(void){
    if(app_tetris_px()) return;   /* v0.9.19.2: in pixels when it has a window (shell/pxgames.c) */
    um_set_mode(UM_HINTS | UM_RIGHT);
    vga_clear();
    app_tetris();
}

static void app_screensaver(void){
    { extern int saver_app(void); if(saver_app()) return; }  /* v0.9.19.5 */
    vga_clear();
    vga_set_color(VGA_WHITE, VGA_BLACK);
    vga_puts_at("Screensaver",34,10,VGA_LIGHT_CYAN,VGA_BLACK);
    vga_puts_at("1. Matrix Rain",32,12,VGA_WHITE,VGA_BLACK);
    vga_puts_at("2. Starfield",32,13,VGA_WHITE,VGA_BLACK);
    vga_puts_at("3. Pipes",32,14,VGA_WHITE,VGA_BLACK);
    vga_puts_at("ESC. Cancel",32,15,VGA_DARK_GREY,VGA_BLACK);
    extern int keyboard_waitchar(void);
    int c=keyboard_waitchar();
    if(c=='1') screensaver_run_matrix();
    if(c=='2') screensaver_run_stars();
    if(c=='3') screensaver_run_pipes();
}


static void app_matrix(void){
    { extern int saver_window(int); if(saver_window(0)) return; }
    vga_clear();
    screensaver_run_matrix();
    vga_clear(); toast_clear();
}

static void app_pipes(void){
    { extern int saver_window(int); if(saver_window(2)) return; }
    vga_clear();
    screensaver_run_pipes();
    vga_clear(); toast_clear();
}

/* ── Install App ─────────────────────────────────────────────── */
/* v0.9.4: the progress bar that lived here went with the app's own
   whole-disk installer; app_install() hands over to the ISO's wizard,
   which draws its own. */

/* ── Notification Center ──────────────────────────────────────────────────
   v0.8.8.7: THE GEOMETRY IS DERIVED NOW.

   NC_X was 55 and NC_BOT was 23. Both are correct for the 80x25
   console they were written against and wrong on every console that
   is not 80x25. On the HP's framebuffer grid -- 128x48 -- the drawer
   opened at column 55 of 128 and stopped at row 23 of 48: floating in
   the middle of the desktop, 48 columns clear of the right edge, with
   the taskbar bell that opens it nowhere near it.

   Reported as "notification center goes in middle", which is exactly
   what it did, and is the same family as the 64x24 app bug: a number
   that was once a measurement of the screen and became a constant.

   At 80x25 these expressions evaluate to 55 and 23, so the console
   every app was designed against is byte-for-byte unchanged. */
#define NC_W    34
#define NC_X    ((D_COLS > NC_W) ? (D_COLS - NC_W) : 0)
#define NC_TOP   1
#define NC_BOT  (TASKBAR_Y - 1)
#define NOTIF_MAX 8
static char notif_msgs[NOTIF_MAX][48];
static int  notif_count  = 0;
static int  notif_unread = 0;

int notif_get_count(void)  { return notif_count; }
int notif_get_unread(void) { return notif_unread; }

void notif_push(const char *msg){
    { extern int snd_system(int which); snd_system(1); }   /* v0.9.17: SND_SYS_NOTIFY */
    if(notif_count < NOTIF_MAX){
        int j=0;
        while(msg[j]&&j<47){notif_msgs[notif_count][j]=msg[j];j++;}
        notif_msgs[notif_count][j]=0;
        notif_count++;
    } else {
        for(int i=0;i<NOTIF_MAX-1;i++)
            for(int j=0;j<48;j++) notif_msgs[i][j]=notif_msgs[i+1][j];
        int j=0;
        while(msg[j]&&j<47){notif_msgs[NOTIF_MAX-1][j]=msg[j];j++;}
        notif_msgs[NOTIF_MAX-1][j]=0;
    }
    notif_unread++;
}

/* v0.9.8.2: for the bell's flyout (shell/startmenu.c) */
const char *notif_msg(int i){ return (i >= 0 && i < notif_count) ? notif_msgs[i] : ""; }
void notif_read_all(void){ notif_unread = 0; }
void notif_clear_all(void){ notif_count = 0; notif_unread = 0; }
static int notif_seeded;
void notif_seed(void){
    if(notif_seeded) return;
    notif_seeded = 1;
    if(notif_count == 0){
        notif_push("HavenDOS " HAVENDOS_VER " running");
        notif_push("System boot OK");
        /* v0.8.5.4: this said "VirtIO disk mounted" for whatever disk
           had been mounted, which on a laptop is an NVMe one. There is
           no disk index to hand here -- vfs_using_disk() is a boolean --
           so it says the true thing it knows rather than guessing a bus. */
        if(vfs_using_disk())  notif_push("Disk mounted");
        if(vfs_using_fat16()) notif_push("FAT16 filesystem OK");
        else { extern int vfs_using_fat32(void);
               if(vfs_using_fat32()) notif_push("FAT32 filesystem OK"); }
    }
}

/* v0.9.19.3: the apps the 0.9.19 makeover draws in pixels. With the
   Classic look (boot menu, style=classic) none of them gets a pixel
   window, and each runs the text version it always had. */
extern int  classic_stage_begin(const char *name, int esc);   /* shell/classicapps.c */
extern void classic_stage_end(void);
/* no text version at all: v0.9.10, v0.9.11, and v0.9.19.1's App Library */
static int app_only_px(void (*fn)(void)){
    return fn == app_images || fn == app_camera || fn == app_updates || fn == app_hcode || fn == app_trash || fn == app_wallpapers || fn == app_discord ||
           fn == app_applib || fn == app_ring3demo || fn == app_events || fn == app_diskutil || applib_is_fn(fn);
}
static int app_made_over(void (*fn)(void)){
    return fn == app_settings_v2 || fn == app_filemanager || fn == app_texteditor || fn == app_calculator || fn == app_system ||
           fn == app_snake || fn == app_pong || fn == app_tetris_wrap || fn == app_2048 || fn == app_breakout || fn == app_tictactoe || fn == app_memory ||
           fn == app_clock || fn == app_stopwatch || fn == app_convert || fn == app_notes || fn == appx_calendar ||
           /* v0.9.19.3: the rest */
           fn == appx_pci || fn == appx_usb || fn == appx_bootlog || fn == appx_selftest || fn == appx_neofetch ||
           fn == app_logviewer || fn == app_diskinfo || fn == app_netinfo || fn == app_usermanager || fn == appx_themes ||
           fn == app_todo || fn == app_mines || fn == app_hexviewer ||
           /* v0.9.19.5: and the last ones */
           fn == appx_guide || fn == appx_manual || fn == appx_legal || fn == app_install ||
           fn == app_screensaver || fn == app_matrix || fn == app_pipes || fn == appx_stars || fn == app_retro || fn == app_python ||
           fn == app_music || fn == app_crashtest;       /* text versions for the Classic look, since v0.9.19.5 */
}

/* v0.9.8.2: with the window manager on, the bell's flyout */
static void notif_open(void){
    extern void clock_flyout_run(void);
    if(vga_wm_on()) clock_flyout_run(); else notif_center();
}

static void notif_center(void){
    theme_t *th=ui_theme();
    notif_seed();

    /* Mark all as read when center is opened */
    notif_unread = 0;

    /* 0.9.5.1: a panel with a header band, no dashed rules. */
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);
    for(int y=NC_TOP;y<=NC_BOT;y++)
        for(int x=NC_X;x<NC_X+NC_W;x++)
            vga_putchar_at(' ',x,y,th->win_fg,th->win_bg);
    for(int x=NC_X;x<NC_X+NC_W;x++) vga_putchar_at(' ',x,NC_TOP,sf,sb);
    vga_puts_at("Notifications",NC_X+1,NC_TOP,sf,sb);
    if(boot_is_classic()) ui_draw_window(NC_X,NC_TOP,NC_W,NC_BOT-NC_TOP+1,"Notifications");   /* v0.9.19.7 */

    int row=NC_TOP+2;
    if(notif_count==0){
        vga_puts_at(" Nothing new",NC_X,row,VGA_DARK_GREY,th->win_bg);
    } else {
        for(int i=notif_count-1; i>=0&&row<NC_BOT-1; i--,row++){
            vga_putchar_at(boot_is_classic()?'.':' ',NC_X+1,row,boot_is_classic()?th->accent:sf,boot_is_classic()?th->win_bg:sb);
            char line[NC_W]; int j=0;
            while(notif_msgs[i][j]&&j<NC_W-4){line[j]=notif_msgs[i][j];j++;}
            while(j<NC_W-4) line[j++]=' ';
            line[j]=0;
            vga_puts_at(line,NC_X+3,row,th->win_fg,th->win_bg);
        }
    }
    vga_puts_at(" any key closes ",NC_X+(boot_is_classic()?4:0),NC_BOT,VGA_DARK_GREY,th->win_bg);

    notif_unread=0;

    while(1){
        int k=keyboard_getchar();
        if(k==-1){sleep_ms(16);continue;}
        break;
    }
}

/* ── BOOT IDE App ─────────────────────────────────────────────── */
static void app_boot_ide(void){
    extern void boot_repl(void);
    extern int  boot_run_file(const char*);

    vga_clear();
    ui_draw_taskbar("HavenCode");

    theme_t *th = ui_theme();
    /* v0.7.19: was a fixed 80x23 window at (0,1), which in a 90x60 mode was a
       small box in the corner. */
    /* v0.2.0 is the H language's own version, NOT the OS version.
       version-literal-ok */
    ui_draw_window(0,1,vga_cols(),vga_rows()-2,
                   "HavenCode  v0.2.0  -  TechHaven Studios");

    vga_puts_at("Welcome to HavenCode",28,5,th->accent,VGA_BLACK);
    vga_puts_at("H is TechHaven's scripting language (H, H++, H#)",14,7,VGA_LIGHT_GREY,VGA_BLACK);

    vga_puts_at("1  Interactive REPL  (H interactive mode)",13,11,VGA_WHITE,VGA_BLACK);
    vga_puts_at("2  Run a .h / .boot file  (enter filename)",13,13,VGA_WHITE,VGA_BLACK);
    vga_puts_at("3  Language reference and examples",13,15,VGA_WHITE,VGA_BLACK);
    vga_puts_at("ESC  Close",13,17,VGA_DARK_GREY,VGA_BLACK);

    int c=keyboard_waitchar();
    if(c==27) return;

    if(c=='1'){
        vga_clear();
        vga_set_color(VGA_WHITE,VGA_BLACK);
        boot_repl();
        vga_puts("\n(Press any key to return to desktop)\n");
        keyboard_waitchar();
        return;
    }

    if(c=='2'){
        vga_clear();
        ui_draw_taskbar("HavenCode - Run File");
        vga_puts_at("Enter filename (.boot):",2,3,VGA_WHITE,VGA_BLACK);
        char fname[48]=""; int fp=0;
        vga_puts_at("                                        ",26,3,VGA_DARK_GREY,VGA_BLACK);
        vga_set_cursor(26,3);
        while(1){
            int k=keyboard_waitchar();
            if(k==27||k=='\n'||k=='\r') break;
            if((k=='\b'||k==127)&&fp>0){ fp--; fname[fp]=0; vga_putchar_at('_',25+fp,3,VGA_DARK_GREY,VGA_BLACK); vga_set_cursor(26+fp,3); }
            else if(k>=32&&k<127&&fp<46){ fname[fp++]=k; fname[fp]=0; vga_putchar_at(k,25+fp-1,3,VGA_WHITE,VGA_BLACK); vga_set_cursor(26+fp,3); }
        }
        if(fname[0]){
            vga_puts_at("Running: ",2,5,VGA_LIGHT_CYAN,VGA_BLACK);
            vga_puts_at(fname,11,5,VGA_WHITE,VGA_BLACK);
            vga_set_cursor(0,7);
            vga_set_color(VGA_WHITE,VGA_BLACK);
            boot_run_file(fname);
            vga_puts("\n\n(Press any key to return to desktop)\n");
            keyboard_waitchar();
        }
        return;
    }

    if(c=='3'){
        vga_clear();
        ui_draw_taskbar("HavenCode - Language Reference");
        vga_set_color(VGA_LIGHT_CYAN,VGA_BLACK);
        vga_puts("\n  -- H Language Reference  (H / H++ / H#) --\n\n");
        vga_set_color(VGA_DARK_GREY,VGA_BLACK);
        vga_puts("  H is TechHaven's scripting language for HavenDOS.\n");
        vga_puts("  H++ adds OOP syntax.  H# is the IDE-integrated dialect.\n\n");
        vga_set_color(VGA_WHITE,VGA_BLACK);

        /* Example 1: Hello World */
        vga_set_color(VGA_YELLOW,VGA_BLACK);
        vga_puts("  Example 1: Hello World\n");
        vga_set_color(VGA_LIGHT_GREY,VGA_BLACK);
        vga_puts("    println \"Hello, HavenDOS!\"\n\n");

        /* Example 2: Count */
        vga_set_color(VGA_YELLOW,VGA_BLACK);
        vga_puts("  Example 2: Countdown\n");
        vga_set_color(VGA_LIGHT_GREY,VGA_BLACK);
        vga_puts("    var i = 5\n");
        vga_puts("    while i > 0 do\n");
        vga_puts("      println i\n");
        vga_puts("      i = i - 1\n");
        vga_puts("    end\n");
        vga_puts("    println \"Blast off!\"\n\n");

        /* Example 3: File I/O */
        vga_set_color(VGA_YELLOW,VGA_BLACK);
        vga_puts("  Example 3: File I/O\n");
        vga_set_color(VGA_LIGHT_GREY,VGA_BLACK);
        vga_puts("    writefile \"~/hello.txt\" \"Hello!\"\n");
        vga_puts("    readfile  \"~/hello.txt\" content\n");
        vga_puts("    println content\n\n");

        /* Example 4: Input */
        vga_set_color(VGA_YELLOW,VGA_BLACK);
        vga_puts("  Example 4: Greet user\n");
        vga_set_color(VGA_LIGHT_GREY,VGA_BLACK);
        vga_puts("    print \"Your name: \"\n");
        vga_puts("    input name\n");
        vga_puts("    println \"Hello, \" + name + \"!\"\n\n");

        vga_set_color(VGA_DARK_GREY,VGA_BLACK);
        vga_puts("  Save as .h or .boot files, run with option 2.\n");
        vga_puts("  Use the Text Editor to write H programs.\n\n");
        vga_set_color(VGA_WHITE,VGA_BLACK);
        vga_puts("  (Press any key to return)");
        keyboard_waitchar();
        return;
    }
}

/* The same installer backs the desktop icon and the shell's `install`
   command.  There used to be three of these - this one, the shell's, and the
   ISO's - and only the ISO's had learned about disks that are not VirtIO. */
void installer_run(void){ app_install(); }

static void app_install(void){
    /* v0.9.19.5: in pixels -- why it cannot, or the installer over the
       whole screen */
    {
        extern int  px_notice(const char *icon, const char *title, const char *text, const char *button);
        extern int  boot_is_live(void);
        extern int  havendos_install_image_available(void);
        if(boot_is_live()){
            if(px_notice("install", "You are trying HavenDOS live",
                         "Nothing on this computer's disks is changed while you try it, so installing is a separate start.\n\n"
                         "- Restart the computer from the same stick or disc\n"
                         "- Choose \"Install to Disk\" in the boot menu\n\n"
                         "No disk has been touched.\n", "Close")) return;
        } else if(!havendos_install_image_available()){
            if(px_notice("install", "This copy cannot install HavenDOS",
                         "It has no system image to copy, and no readable /boot/havendos.elf on its disk.\n\n"
                         "- Start from the HavenDOS ISO to install or reinstall\n\n"
                         "Your disk has not been touched.\n", "Close")) return;
        }
    }
    /* The unified scan lives in iso_installer.c and covers both buses; this
       app used to run its own VirtIO-only one and hand the installer a VirtIO
       index, which is why it announced "No VirtIO drives found" on a machine
       whose IDE disk the ISO installer had no trouble with. */
    /* The disk interface comes from include/instdisk.h now, not from a
       handful of extern declarations written out here. That header is
       what makes one bus-name function reachable from every screen;
       before it existed there was nowhere to put one. (v0.8.5.4) */
    extern int      havendos_install_to_drive(int, void(*)(int,int,const char*));
    extern int      havendos_install_image_available(void);
    extern int      keyboard_waitchar(void);

    theme_t *th=ui_theme();
    const int WX=14, WY=3, WW=52, WH=20;    /* window box */
    const int CX=WX+2;                       /* content left edge */

    #define INST_ROW(r) (WY+2+(r))
    #define INST_WIPE(r0,r1) do{ for(int _y=INST_ROW(r0);_y<=INST_ROW(r1);_y++) \
        for(int _x=WX+1;_x<WX+WW-1;_x++) \
            vga_putchar_at(' ',_x,_y,th->win_fg,th->win_bg); }while(0)

    /* the text box is for the two notices below; the installer proper has
       its own screen. v0.9.20.1: this was drawn first either way, and in a
       window it went 494 cells past the edge, unseen */
    { extern int boot_is_live(void);
      if(boot_is_live() || !havendos_install_image_available()){
        vga_clear();
        ui_draw_taskbar("Install HavenDOS");
        ui_draw_window(WX, WY, WW, WH, "Install HavenDOS " HAVENDOS_VER);
      } }

    /* An installed HavenDOS runs the pass-1 kernel, which carries no image to
       install.  Saying so here costs the user nothing; discovering it at step
       7 of 9 cost them the disk. */
    { extern int boot_is_live(void);
      if(boot_is_live()){
        vga_puts_at("This is a live session.",CX,INST_ROW(1),
                    VGA_YELLOW,th->win_bg);
        vga_puts_at("Nothing is mounted and nothing is written to",CX,INST_ROW(3),th->win_fg,th->win_bg);
        vga_puts_at("any disk, so whatever else is installed on",CX,INST_ROW(4),th->win_fg,th->win_bg);
        vga_puts_at("this machine cannot be affected.",CX,INST_ROW(5),th->win_fg,th->win_bg);
        vga_puts_at("To install, reboot and choose",CX,INST_ROW(7),th->win_fg,th->win_bg);
        vga_puts_at("\"Install to Disk\" from the boot menu.",CX,INST_ROW(8),th->win_fg,th->win_bg);
        vga_puts_at("No disk has been touched.",CX,INST_ROW(10),VGA_LIGHT_GREEN,th->win_bg);
        vga_puts_at("Press any key to return.",CX,INST_ROW(12),VGA_DARK_GREY,th->win_bg);
        keyboard_waitchar(); return;
      } }

    if(!havendos_install_image_available()){
        vga_puts_at("This copy cannot install HavenDOS.",CX,INST_ROW(1),
                    VGA_YELLOW,th->win_bg);
        vga_puts_at("There is no kernel image in this kernel and",CX,INST_ROW(3),th->win_fg,th->win_bg);
        vga_puts_at("no readable /boot/havendos.elf on the",CX,INST_ROW(4),th->win_fg,th->win_bg);
        vga_puts_at("system volume to copy.",CX,INST_ROW(5),th->win_fg,th->win_bg);
        vga_puts_at("Boot the HavenDOS ISO to install or",CX,INST_ROW(7),th->win_fg,th->win_bg);
        vga_puts_at("reinstall; it starts the installer itself.",CX,INST_ROW(8),th->win_fg,th->win_bg);
        vga_puts_at("Your disk has not been touched.",CX,INST_ROW(10),VGA_LIGHT_GREEN,th->win_bg);
        vga_puts_at("Press any key to return.",CX,INST_ROW(12),VGA_DARK_GREY,th->win_bg);
        keyboard_waitchar(); return;
    }

    /* ── v0.9.4 "Prometheus": THE ISO'S INSTALLER, FROM HERE ─────────
       This app used to carry its own whole-disk installer: a disk list,
       a YES prompt, havendos_install_to_drive(). It could not install
       beside Windows (the additive path never reached it), it labelled
       every non-ATA disk "(VirtIO)", and it could only ever run on the
       ISO, because an installed system had nothing to install. Now an
       installed system installs its own /boot/havendos.elf, so the app
       hands over to the one installer -- the same previews, the same
       refusals (including the disk it is running from), both paths. */
    {
        extern void iso_install_wizard(void);
        extern void havendos_install_image_release(void);
        iso_install_wizard();
        havendos_install_image_release();
    }
    #undef INST_ROW
    #undef INST_WIPE
}


static void app_power(void){
    vga_clear(); ui_draw_taskbar("Power");
    ui_draw_window(25,7,30,12,"Power Options");
    vga_puts_at("1. Reboot",          27,10,VGA_WHITE,VGA_BLACK);
    vga_puts_at("2. Shutdown",        27,11,VGA_WHITE,VGA_BLACK);
    vga_puts_at("3. Switch user",     27,12,VGA_WHITE,VGA_BLACK);
    vga_puts_at("ESC. Cancel",        27,14,VGA_DARK_GREY,VGA_BLACK);
    int c=keyboard_waitchar();
    if(c=='1'){
        vga_clear();
        vga_puts_at("  Rebooting HavenDOS...  ", 28, 12, VGA_BLACK, VGA_LIGHT_CYAN);
        vga_puts_at("Please wait.",             34, 14, VGA_DARK_GREY, VGA_BLACK);
        sleep_ms(800);
        machine_reset();
    }
    if(c=='2'){
        vga_clear();
        vga_puts_at("  Shutting down HavenDOS...  ", 26, 12, VGA_BLACK, VGA_YELLOW);
        /* No "It is now safe to power off." before the attempt -- see
           the same removal in shell/shell.c. */
        sleep_ms(600);
        machine_poweroff();
    }
    if(c=='3'){
        desktop_lock_screen();          /* v0.9.8: over every window */
    }
}

/* Apps lay themselves out for 80x25 and draw in the top-left corner.  On
   any larger grid -- 80x50, 90x60, or the framebuffer console -- the desktop
   they were launched from stays visible around and below them, which reads
   as "the app opened but the desktop is still there".
 
   Clearing before and redrawing after costs one screen paint and removes the
   whole class of complaint.  Making each app derive its own geometry from
   vga_rows()/vga_cols(), the way the desktop chrome already does, is the
   real fix and a separate pass -- this stops it looking broken meanwhile. */
/* ── AN APP CRASH DOES NOT TAKE THE DESKTOP WITH IT, v0.8.8.4 ────────
   Every CPU exception used to reach isr_handler(), which painted
   KERNEL PANIC and halted -- so a divide by zero in the calculator
   stopped the machine. appguard_enter() arms a guard; if the app
   faults, control comes back HERE with a 1 and the desktop says which
   app stopped.

   include/appguard.h has the limits in full. The short version: this
   catches the fault, not the damage. An app that corrupts kernel
   memory and then returns normally is never caught, because nothing
   in this kernel stops it writing there in the first place. */
static void desktop_app_crashed(void);

/* ── the box an unconverted app is given ─────────────────────────────
   80x25, because that is what every app in the registry was written
   for. Not a guess: v0.7.18's header states it and the layouts show
   it -- `ui_draw_window(4,2,72,20,...)`, a 60-cell bar from column 8,
   a hint line at row 23. */
#define APP_VIEW_COLS 80
#define APP_VIEW_ROWS 25

/* The surround, painted ONCE before the viewport is set, so the app's
   box reads as a window on a desk rather than as a screen that failed
   to finish drawing. Must run with the viewport off -- it is the only
   thing that ever draws outside the box.

   v0.8.8.7: IT IS A WINDOW NOW, NOT A DOTTED RECTANGLE.

   v0.8.8.6 ringed the box with '.' and called it done. On the HP that
   reads as an 80x25 screen stranded in the middle of a larger one --
   "apps now go top left or center" -- because nothing on screen says
   the small region is deliberate. A dotted rule is a mark; a title
   bar with the app's name in it is a window, and the difference is
   entirely in whether the person can tell which thing they are
   looking at.

   So: a title bar above the box carrying the app's name and how to
   leave, a frame around it, and a shadow down the right and bottom.
   Everything outside is the theme's desktop background, as before. */
static void desktop_app_surround(int vx, int vy, int vw, int vh,
                                 const char *name)
{
    theme_t *th = ui_theme();
    int pw = vga_phys_cols(), ph = vga_phys_rows();
    int x, y;
    int tb = vy - 1;                    /* the title bar row          */
    int fx0 = vx - 1, fx1 = vx + vw;    /* frame columns              */
    int fy1 = vy + vh;                  /* frame bottom row           */

    /* Clear the whole panel to the desktop first; every piece below
       then paints over a known background rather than over whatever
       the last app left, which is what made the old surround flicker
       on a repaint. */
    for(y = 0; y < ph; y++)
        for(x = 0; x < pw; x++){
            if(x >= vx && x < vx + vw && y >= vy && y < vy + vh) continue;
            char c=' '; vga_color_t pf=th->desk_bg;
            ui_pattern_at(x,y,&c,&pf);          /* 0.9.5.1: the wallpaper */
            vga_putchar_at(c, x, y, pf, th->desk_bg);
        }
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);

    /* Shadow, one cell right and one row down, drawn BEFORE the frame
       so the frame's corners sit on top of it. */
    for(y = tb + 1; y <= fy1 + 1; y++)
        if(y >= 0 && y < ph && fx1 + 1 < pw)
            vga_putchar_at(' ', fx1 + 1, y, th->desk_bg, VGA_DARK_GREY);
    for(x = fx0 + 1; x <= fx1 + 1; x++)
        if(x >= 0 && x < pw && fy1 + 1 < ph)
            vga_putchar_at(' ', x, fy1 + 1, th->desk_bg, VGA_DARK_GREY);

    /* Side and bottom frame. */
    /* 0.9.5.1: a solid edge in the selection colour, not '|' and '-'. */
    for(y = (tb >= 0 ? tb : vy); y <= fy1; y++){
        if(y < 0 || y >= ph) continue;
        if(fx0 >= 0)  vga_putchar_at(' ', fx0, y, sf, sb);
        if(fx1 < pw)  vga_putchar_at(' ', fx1, y, sf, sb);
    }
    for(x = fx0; x <= fx1; x++)
        if(x >= 0 && x < pw && fy1 < ph)
            vga_putchar_at(' ', x, fy1, sf, sb);

    /* Title bar. If there is no row above the box -- a panel exactly
       25 rows tall, which vga_viewport_centre can still produce -- it
       is skipped rather than drawn over the app's first line. */
    if(tb >= 0){
        const char *hint = "ESC closes";
        int hl = (int)strlen(hint);
        int hx = fx1 - hl;
        for(x = fx0; x <= fx1; x++)
            if(x >= 0 && x < pw)
                vga_putchar_at(' ', x, tb, sf, sb);
        if(name && name[0] && fx0 + 2 < pw)
            vga_puts_at(name, fx0 + 2, tb, sf, sb);
        /* Only when it cannot collide with the name. */
        if(hx > fx0 + 3 + (name ? (int)strlen(name) : 0) && hx + hl <= fx1)
            vga_puts_at(hint, hx, tb, sf, sb);
    }
}

/* What the registry says this app does behind the front. By function
   pointer, because that is what every caller of desktop_run_app() has
   in hand -- the shell's `open` included. */
static int app_tasking(void (*fn)(void))
{
    for(int i = 0; i < NREG; i++) if(appreg[i].fn == fn) return appreg[i].tasking;
    return TK_PAUSE;
}

/* ── RUNNING ONE APP, BOXED AND GUARDED ──────────────────────────────
   Until 0.9.6 this WAS desktop_run_app(). It is now the body of an app
   task (app_task_entry, below) -- and, called directly, the fallback
   when no task can be started: no free slot, no memory, safe mode, or
   `notasks`. Either way the box, the crash guard and the layout check
   are the same code. */
static void app_run_inline(void (*fn)(void), const char *name, int fits)
{
    int boxed = 0;
    int solo  = (app_tasking(fn) == TK_SOLO);

    if(!fn) return;

    /* ── BOX IT IF IT CANNOT USE THE SCREEN ───────────────────────────
       An app that lays out for 80x25 gets an 80x25 console in the
       middle of the panel. include/vga.h says why the transform is in
       the driver rather than in forty-three rewritten apps.

       Only when the panel is actually bigger: at 80x25 the viewport
       would be the whole screen and setting one would be a no-op with
       extra steps. And vga_viewport_centre() refuses a box that will
       not fit, so a panel smaller than 80x25 -- which the framebuffer
       console can produce, 640x480 at a 16x32 cell is 40x15 -- falls
       back to the app having the whole thing, exactly as before. */
    /* ── v0.9.6.5: A WINDOW ───────────────────────────────────────────
       With tasks, every app is a window: a title bar with minimize,
       full screen and close, and the taskbar below it, always
       (shell/chrome.c). The box above is still how an 80x25 app is
       placed -- chrome_begin() places it below its title bar and above
       the taskbar. Without tasks (safe mode, `notasks`), as before. */
    int win = 0, stage = 0;
    int um_was = um_mode();
    /* v0.9.8.1: run in the desktop's own console, an app has the whole
       screen over the pixel desktop -- not under its icons and taskbar */
    int wsolo = vga_wm_on() && task_current() == 0;
    if(wsolo) vga_wm_solo(1);
    um_set_mode(UM_ALL);          /* v0.9.6.5: whatever ran it, the mouse is the app's */
    {
        int want_box = !fits &&
            (vga_phys_cols() > APP_VIEW_COLS || vga_phys_rows() > APP_VIEW_ROWS);
        /* v0.9.9: how its window's content follows the window's size */
        int cf = 0;
        if(fn == app_mines) cf |= CHF_ZOOM;                       /* the board is sized once */
        if(!boot_is_classic() && app_made_over(fn)) cf |= CHF_PIXEL;   /* v0.9.19+: the makeover, not with the Classic look */
        if(app_only_px(fn)) cf |= CHF_PIXEL;
        if(fn == app_shell) cf |= CHF_TABS;                       /* v0.9.21 */
        /* v0.9.19.7: the Classic look has no windows: the whole screen */
        if(boot_is_classic() && app_only_px(fn)) stage = classic_stage_begin(name, !applib_is_fn(fn));
        if(!stage && chrome_begin_ex(name ? name : "App", want_box, cf)){
            win = 1;
            boxed = vga_viewport_active() && want_box;
        }
    }
    if(!win && !stage && !fits &&
       (vga_phys_cols() > APP_VIEW_COLS || vga_phys_rows() > APP_VIEW_ROWS)){
        int vx, vy, vw, vh;
        if(vga_viewport_centre(APP_VIEW_COLS, APP_VIEW_ROWS)){
            boxed = 1;
            vga_viewport_get(&vx, &vy, &vw, &vh);
            vga_viewport_clear();                 /* paint the surround */
            desktop_app_surround(vx, vy, vw, vh, name);
            vga_viewport_centre(APP_VIEW_COLS, APP_VIEW_ROWS);
            mouse_clamp_to_grid();
        }
    }

    vga_clear();
    vga_set_cursor(0,0);

    /* ── MEASURE WHAT THIS APP DRAWS OUTSIDE ITS BOX ──────────────────
       Reset after the clear, so the clear's own writes are not counted
       -- vga_clear() inside a viewport writes exactly the cells it is
       allowed to and clips nothing, but the full-screen clear on the
       way IN to a boxed app happens before the viewport is set and is
       not this app's doing either way. */
    vga_clip_reset();

    if(solo) task_lock();
    if(appguard_enter(name ? name : "an app")){
        /* A fault brought us back. The app is NOT called again. */
        if(solo) task_unlock();
        /* v0.9.6: a task running BEHIND the front can fault too. Its
           notice would be drawn into a console nobody is looking at,
           and its "press any key" would never get one -- so it stops
           running, waits to be brought forward, and the bell says so. */
        if(!task_is_front()){
            char m[48]; int n = 0;
            const char *a = name ? name : "An app", *b = " stopped behind";
            while(*a && n < 30) m[n++] = *a++;
            while(*b && n < 47) m[n++] = *b++;
            m[n] = 0;
            notif_push(m);
            task_set_policy(TP_PAUSE);
        }
        if(stage) classic_stage_end();
        desktop_app_crashed();
        if(win) chrome_end();
        else if(boxed){ vga_viewport_clear(); mouse_clamp_to_grid(); }
        um_set_mode(um_was);
        vga_clear();
        if(wsolo) vga_wm_solo(0);
        return;
    }
    fn();
    appguard_leave();
    if(solo) task_unlock();
    if(stage) classic_stage_end();

    /* ── AND SAY SO, IN THE LOG ───────────────────────────────────────
       Reported rather than drawn on screen: the app has just closed
       and the desktop is about to repaint, so a toast would be gone
       before it was read -- and the person who needs this is reading
       `dmesg` afterwards, not watching.

       One line per app that overflowed, naming it and the worst
       coordinate. That turns "some apps go off the screen" into a
       list. */
    {
        uint32_t clipped = 0;
        int mx = -1, my = -1;
        vga_clip_stats(&clipped, &mx, &my);
        if(clipped){
            klog(KLOG_WARN, "layout: %s drew %u cell(s) outside its "
                            "%dx%d console, as far as column %d row %d",
                 name ? name : "an app", clipped,
                 vga_cols(), vga_rows(), mx, my);
        }
    }

    /* The screen goes back to the desktop BEFORE it is cleared, or the
       clear would only blank the app's box and leave the surround --
       and then the desktop would draw its taskbar inside the last
       app's window. */
    if(win) chrome_end();
    else if(boxed){ vga_viewport_clear(); mouse_clamp_to_grid(); }
    um_set_mode(um_was);
    vga_clear();
    if(wsolo) vga_wm_solo(0);
}

/* ════════════════════════════════════════════════════════════════════
   OPENING AN APP, v0.9.6: IN A TASK OF ITS OWN.

   The app gets a stack, a console and a crash guard of its own
   (include/task.h), is brought to the front, and the caller waits.
   task_wait_front() returns when the caller is in front again --
   because the app finished, or because the person switched back with
   Alt+Tab and left the app open behind. Either way this "returns when
   the caller has the screen back", which is what every caller was
   written against; the desktop simply finds more on its taskbar.

   If no task can be started, the app runs here, directly, exactly as
   it did before 0.9.6. The spawn has already said why in the log.
   ════════════════════════════════════════════════════════════════════ */
typedef struct { void (*fn)(void); const char *name; int fits; } app_launch_t;

static void app_task_entry(void *arg)
{
    app_launch_t L = *(app_launch_t *)arg;
    kfree(arg);
    app_run_inline(L.fn, L.name, L.fits);
}

/* ── ONE OF EACH ─────────────────────────────────────────────────────
   Opening an app that is already open brings the open one forward
   instead of starting a second. Two Notes would each save over the
   other's NOTES.TXT, and two Settings would each write the config from
   what it read when it opened. The Shell is the exception: several
   shells is a thing people want.

   Which task runs which app is recorded here, by slot AND task id --
   a slot is reused when its task ends, and an id is not. */
static void   (*slot_fn[TASK_MAX])(void);
static uint32_t slot_id[TASK_MAX];

static int app_open_slot(void (*fn)(void))
{
    if(fn == app_shell) return -1;
    for(int s = 1; s < TASK_MAX; s++){
        int st = task_state(s);
        /* v0.9.19.7: Text Editor and Haven Code are one editor with one set
           of open files, so whichever is open takes the other's place. It
           left an empty Text Editor window behind Haven Code. */
        int same = slot_fn[s] == fn || (!boot_is_classic() &&
                   (fn == app_texteditor || fn == app_hcode) &&
                   (slot_fn[s] == app_texteditor || slot_fn[s] == app_hcode));
        if((st == TS_READY || st == TS_WAIT) && same &&
           slot_id[s] == task_id(s))
            return s;
    }
    return -1;
}

static void desktop_run_app(void (*fn)(void), const char *name, int fits)
{
    if(!fn) return;
    /* v0.9.19.3: Kyan -- "why is notifications an app in text mode?",
       "Power is still an app why?". On the desktop they are part of it:
       the bell's flyout, and the power menu, with no window of their own. */
    if(vga_wm_on() && fn == notif_center){ extern void clock_flyout_run(void); clock_flyout_run(); return; }
    /* v0.9.21.1: the Trash is a folder in File Manager. In the Classic look,
       whose File Manager is text, app_trash() draws the same folder. */
    if(fn == app_trash && !boot_is_classic()){ strcpy(g_fm_start, "TRASH"); fn = app_filemanager; name = "File Manager"; fits = 0; }
    if(vga_wm_on() && fn == app_power){ extern void startmenu_power_menu(void); startmenu_power_menu(); return; }
    if(task_ready() && !task_locked()){
        int open = app_open_slot(fn);
        if(open >= 0){
            if(fn == app_hcode && slot_fn[open] == app_texteditor){      /* v0.9.19.7 */
                extern void hcode_become_code(void);
                hcode_become_code(); slot_fn[open] = app_hcode;
            }
            { extern void pxui_wake(int s); pxui_wake(open); }
            /* v0.9.21.1: a minimised window stayed on the taskbar when its
               app was opened from the desktop or the Start menu */
            if(vga_wm_on() && vga_wm_is_min(open)) vga_wm_minimize(open, 0);
            if(open != task_current()){
                task_set_front(open);
                task_wait_front();
            }
            return;
        }
        app_launch_t *L = (app_launch_t *)kmalloc(sizeof *L);
        if(L){
            int tk = app_tasking(fn);
            L->fn = fn; L->name = name; L->fits = fits;
            int s = task_spawn(name ? name : "an app", app_task_entry, L,
                               tk == TK_RUN ? TP_RUN : TP_PAUSE);
            if(s >= 0){
                slot_fn[s] = fn; slot_id[s] = task_id(s);
                task_set_front(s);
                task_wait_front();
                return;
            }
            kfree(L);
        }
    }
    app_run_inline(fn, name, fits);
}

/* v0.9.21: another Terminal, for a new tab (shell/chrome.c). Like the
   above, but a command that is running in this one goes on. Its slot, or
   -1 when no more windows can be open. */
int desktop_new_terminal(void)
{
    if(!task_ready() || task_locked()) return -1;
    app_launch_t *L = (app_launch_t *)kmalloc(sizeof *L);
    if(!L) return -1;
    L->fn = app_shell; L->name = "Terminal"; L->fits = 1;
    int s = task_spawn("Terminal", app_task_entry, L, app_tasking(app_shell) == TK_RUN ? TP_RUN : TP_PAUSE);
    if(s < 0){ kfree(L); return -1; }
    slot_fn[s] = app_shell; slot_id[s] = task_id(s);
    return s;
}

/* Bring an open task forward from the desktop, and wait to be brought
   back -- the taskbar's click and the shell's `fg`. */
int desktop_switch_to(int slot)
{
    if(!task_ready() || slot == task_current()) return 0;
    if(vga_wm_on() && vga_wm_is_min(slot)) vga_wm_minimize(slot, 0);
    if(task_set_front(slot) != 0) return -1;
    task_wait_front();
    return 0;
}

/* v0.9.5: open a registered app by id from outside the desktop -- the
   shell's `settings` and `system`. Same path as a click, so the box,
   the crash guard and the layout check all apply. */
int desktop_open_app(const char *id)
{
    reg_trim();
    const reg_moved_t *mv = boot_is_classic() ? 0 : reg_moved(id);
    if(mv){
        extern void settings_next(const char *), system_next(const char *);
        if(mv->app){
            if(!strcmp(mv->app,"calc")) calc_next();
            else if(mv->sect) system_next(mv->sect);
            id = mv->app;
        }
        else if(mv->sect){ settings_next(mv->sect); id = "settings"; }
        else { if(!strcmp(id,"power")) desktop_run_app(app_power, "Power", 0); else notif_open(); return 1; }
    }
    for(int i=0;i<NREG;i++){
        if(appreg[i].id && !strcmp(appreg[i].id,id)){
            desktop_run_app(appreg[i].fn, appreg[i].name, appreg[i].fits);
            return 1;
        }
    }
    return 0;
}

/* The screen a person sees instead of a panic. Deliberately not red
   and not alarming: the system is fine, one program is not. */
/* v0.9.19.4: in the app's window, in pixels. The text version below was
   drawn into the cells of a window that shows only pixels, so the app
   seemed to hang until a key was pressed. */
static int desktop_app_crashed_px(void)
{
    if(px_canvas_active()) px_canvas_end();      /* the app died with a frame open */
    if(!vga_wm_on() || !pxui_begin()) return 0;
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    while(keyboard_haschar()) (void)keyboard_getchar();   /* the dead app's keys */
    char head[64], why[80];
    strncpy(head, appguard_name(), 40); head[40] = 0; strcat(head, " stopped");
    strcpy(why, "Cause: "); strncat(why, appguard_exception_name(), 70);
    const char *more = appguard_crash_count() >= 3
        ? "That is several crashes since the start: a restart may help."
        : "Nothing else was closed, and your files are untouched.";
    for(;;){
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, lh = px_text_h(fp, 0) + 8, cx = W / 2;
        int y = H / 2 - (lh * 5 + 40) / 2; if(y < 8) y = 8;
        px_fill(0, 0, W, H, t->bg);
        px_round(cx - 22, y, 44, 44, 22, 0xff453a, t->bg);
        px_fill(cx - 2, y + 10, 4, 15, 0xffffff); px_fill(cx - 2, y + 29, 4, 4, 0xffffff);
        y += 58;
        px_text(cx - px_text_w(head, fp + 6, 1) / 2, y, head, fp + 6, 1, t->text, t->bg, W - 20); y += px_text_h(fp + 6, 1) + 8;
        px_text(cx - px_text_w(why, fp, 0) / 2, y, why, fp, 0, t->muted, t->bg, W - 20); y += lh;
        px_text(cx - px_text_w(more, fp, 0) / 2, y, more, fp, 0, t->muted, t->bg, W - 20); y += lh + 10;
        prect_t b = { cx - 60, y, 120, lh + 8 };
        int done = pxui_button(b, "Close", 1, 1, &in);
        pxui_present(); pxui_end();
        if(done) break;
        pxui_wait(&in);
        if(in.key == 27 || in.key == '\n' || in.key == '\r' || in.key == ' ') break;
        if(!pxui_begin()) break;
    }
    return 1;
}
static void desktop_app_crashed(void)
{
    theme_t *th = ui_theme();
    if(desktop_app_crashed_px()) return;
    int w = 54, h = 11;
    int x = (D_COLS - w) / 2, y = (D_ROWS - h) / 2;
    if(x < 0) x = 0;
    if(y < 0) y = 0;

    vga_clear();
    ui_draw_window(x, y, w, h, "Program stopped");
    vga_puts_at(appguard_name(), x + 2, y + 2, th->accent, th->win_bg);
    vga_puts_at("stopped unexpectedly.", x + 3 + (int)strlen(appguard_name()),
                y + 2, th->win_fg, th->win_bg);

    {
        char line[72];
        int n = 0;
        const char *why = appguard_exception_name();
        const char *pre = "Cause: ";
        for(int i = 0; pre[i] && n < (int)sizeof line - 1; i++)
            line[n++] = pre[i];
        for(int i = 0; why[i] && n < (int)sizeof line - 1; i++)
            line[n++] = why[i];
        line[n] = 0;
        vga_puts_at(line, x + 2, y + 4, th->bar_fg, th->win_bg);
    }

    vga_puts_at("The desktop is still running. Nothing else was",
                x + 2, y + 6, th->win_fg, th->win_bg);
    vga_puts_at("closed, and your files are untouched.",
                x + 2, y + 7, th->win_fg, th->win_bg);

    /* AFTER THE THIRD ONE, SAY SOMETHING DIFFERENT. A machine that
       keeps recovering is a machine with a real problem, and a
       reassuring message repeated five times stops being honest. */
    if(appguard_crash_count() >= 3){
        char c[48];
        int n = 0;
        const char *pre = "This is crash ";
        uint32_t v = appguard_crash_count();
        char d[8]; int dn = 0;
        for(int i = 0; pre[i]; i++) c[n++] = pre[i];
        if(v == 0) d[dn++] = '0';
        while(v){ d[dn++] = (char)('0' + v % 10); v /= 10; }
        while(dn) c[n++] = d[--dn];
        {
            const char *post = " since boot -- consider a reboot.";
            for(int i = 0; post[i] && n < (int)sizeof c - 1; i++)
                c[n++] = post[i];
        }
        c[n] = 0;
        vga_puts_at(c, x + 2, y + 9, VGA_YELLOW, th->win_bg);
    } else {
        vga_puts_at("Press any key.", x + 2, y + 9, th->bar_fg, th->win_bg);
    }

    vga_flush();

    /* ── DRAIN FIRST, THEN WAIT. ──────────────────────────────────────
       FOUND BY BOOTING IT, in harness/appguard_boot.py.

       This used to be a bare keyboard_getchar(), and it returned
       IMMEDIATELY every time. The app that just faulted had unread
       keystrokes sitting in the buffer -- at minimum the ENTER that
       ran the command which crashed it -- and this window consumed one
       of them and vanished. The recovery was working perfectly and the
       notice was on screen for less than a frame, so from the outside
       an app crash looked like the app simply closing with no
       explanation at all.

       The harness read the desktop one second after a crash and
       reported "no recovery window" four times in a row, which is the
       only reason this was found: nothing about it is visible from the
       code, and a person would have reported it as "it just quits".

       So: throw away what the dead app left behind, hold the notice
       for a moment in case a key is already on its way down, and only
       then wait for a key that the person actually meant. */
    while(keyboard_haschar()) (void)keyboard_getchar();

    {
        extern uint32_t get_ticks(void);        /* 10 ms units */
        extern int      kernel_poll(void);
        uint32_t until = get_ticks() + 60u;     /* ~600 ms */
        while((int32_t)(get_ticks() - until) < 0){
            if(keyboard_haschar()) (void)keyboard_getchar();
            kernel_poll();   /* kpoll-site-ok: the notice waits for a
                                person, and the clock, the DHCP retries
                                and hotplug must not stop while it does */
        }
    }

    (void)keyboard_waitchar();
}

/* ════════════════════════════════════════════════════════════════════
   THE LAYOUT AUDIT -- `layout` in the shell.   v0.8.8.5

   Kyan, after running beta 5 on the HP:

       "some apps still go off the screen and aren't show fully maybe
        bc of 16:10???"

   THERE ARE FORTY-SIX APPS and guessing which three is how a release
   fixes the wrong ones. v0.8.8.5 counts every write the console clips
   -- vga_write() is the one function every cell goes through -- so
   the machine can answer the question itself, on the panel it is
   actually running on.

   ── WHY IT IS IN THE KERNEL AND NOT IN A HARNESS ────────────────────

   The first attempt drove the start menu from harness/layout_audit.py.
   It took six minutes, and it was wrong three times over before it was
   right: the desktop repaints 2000 cells on every keypress, so DOWN
   presses sent faster than it draws are DROPPED and a request for app
   14 opened app 7. Then the Windows key closed a context menu instead
   of opening the start menu. Then the cursor column was read as 1
   when draw_menu() puts it at 0.

   Each of those was a harness bug reported as a result. None of them
   is a risk here, because nothing is being navigated: the audit walks
   appreg[] directly.

   It also runs ON THE HP, which a harness never will.

   ── HOW AN APP THAT WAITS FOR A KEY IS MADE TO RETURN ───────────────

   Every app blocks on the keyboard. So the audit FILLS THE KEY BUFFER
   before calling each one: drivers/keyboard.c holds 256 and
   keyboard_inject() is the same entry usb/hid.c uses, so an injected
   key is indistinguishable from a typed one.

   ESC and 'q' only. Not ENTER and not SPACE: those CONFIRM things --
   a dialog's default button, an installer's "proceed" -- and an audit
   that can answer a confirmation prompt is an audit that can do
   something it was not asked to.

   ── AND TWO APPS ARE NOT AUDITED ────────────────────────────────────

   "Install HavenDOS" writes to disks and "Power and Reboot" ends the
   session. Both are skipped by id and both are PRINTED as skipped,
   because a table of forty-four where forty-six were expected is a
   table somebody has to go and count.
   ════════════════════════════════════════════════════════════════════ */
extern void keyboard_inject(int c);

static int audit_skipped(const char *id)
{
    /* ── "shell" IS WHY THE FIRST RUN AUDITED ONE APP ─────────────────
       MEASURED. The first version skipped only install and power, so
       the audit opened app 0 -- the Shell -- which is a NESTED SHELL.
       The injected ESC and 'q' keys became characters typed at its
       prompt, it waited for `exit`, and the audit sat inside it for
       ever. `dmesg` held exactly one line, "layout audit: Shell", and
       the screen showed a shell prompt with sixty q's on it, which is
       indistinguishable from the audit having finished.

       That one log line is the whole reason this was diagnosable, and
       it is why the name is written BEFORE the app runs.

       Nothing is lost by skipping it: the Shell is fits=1, so it is
       handed the whole console and has nothing to draw outside. */
    return strcmp(id, "shell")   == 0 ||
           strcmp(id, "install") == 0 ||
           strcmp(id, "power")   == 0;
}

static void audit_fill_keys(void)
{
    /* Just under the 256 the ring holds, so the last few cannot be
       dropped by a full buffer. ESC first because most apps take it. */
    for(int i = 0; i < 120; i++){
        keyboard_inject(27);
        keyboard_inject('q');
    }
}

static void audit_drain_keys(void)
{
    while(keyboard_haschar()) (void)keyboard_getchar();
}

void desktop_layout_audit(void)
{
    int over = 0, done = 0, skipped = 0;

    vga_clear();
    vga_set_cursor(0,0);
    vga_set_color(VGA_LIGHT_CYAN, VGA_BLACK);
    vga_puts("Layout audit\n");
    vga_set_color(VGA_WHITE, VGA_BLACK);
    vga_puts("Opening every app and counting what it draws outside its\n");
    vga_puts("console. This takes a moment and the screen will flicker.\n\n");
    vga_flush();
    for(volatile int d = 0; d < 20000000; d++){ }

    for(int i = 0; i < NREG; i++){
        uint32_t clipped = 0;
        int mx = -1, my = -1;
        int boxed = 0;

        if(audit_skipped(appreg[i].id)){ skipped++; continue; }
        if(!appreg[i].fn) continue;

        /* Named in the log BEFORE it runs. If an app does not return
           -- because it wants a key this audit will not send -- the
           last line in `dmesg` is the one that says which. */
        klog(KLOG_INFO, "layout audit: %s", appreg[i].name);

        if(!appreg[i].fits &&
           (vga_phys_cols() > APP_VIEW_COLS ||
            vga_phys_rows() > APP_VIEW_ROWS)){
            boxed = vga_viewport_centre(APP_VIEW_COLS, APP_VIEW_ROWS);
        }

        vga_clear();
        vga_clip_reset();
        audit_fill_keys();
        appreg[i].fn();
        audit_drain_keys();
        vga_clip_stats(&clipped, &mx, &my);

        if(boxed) vga_viewport_clear();
        if(clipped){
            over++;
            klog(KLOG_WARN, "layout: %s drew %u cell(s) outside its %dx%d "
                            "console, as far as column %d row %d",
                 appreg[i].name, clipped,
                 boxed ? APP_VIEW_COLS : vga_phys_cols(),
                 boxed ? APP_VIEW_ROWS : vga_phys_rows(), mx, my);
        }
        done++;
    }

    vga_viewport_clear();

    /* ── THE BUFFER MUST BE EMPTY BEFORE THE SUMMARY ──────────────────
       Two hundred and forty keys were injected per app and the apps
       only consumed the ones they needed. Left in the ring they do
       three things, all of them bad: they dismiss this summary before
       it can be read, they are echoed at the shell prompt afterwards,
       and -- measured on the first run -- they corrupt the NEXT
       command typed, so `dmesg | grep layout` came back empty and the
       audit looked like it had found nothing.

       Same shape as the crash notice being closed by the dead app's
       unread ENTER and the loading screen being dropped by GRUB's.
       Third time in one release: a key that was meant for something
       else is not an answer to a question that has not been asked. */
    audit_drain_keys();

    vga_clear();
    vga_set_cursor(0,0);
    vga_set_color(VGA_LIGHT_CYAN, VGA_BLACK);
    vga_puts("Layout audit\n\n");
    vga_set_color(VGA_WHITE, VGA_BLACK);
    vga_printf("  %d app(s) opened, %d skipped (shell, install, power)\n",
               done, skipped);
    if(over == 0){
        vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
        vga_puts("  none of them drew outside its console\n");
        vga_set_color(VGA_WHITE, VGA_BLACK);
    } else {
        vga_set_color(VGA_YELLOW, VGA_BLACK);
        vga_printf("  %d app(s) drew outside their console\n", over);
        vga_set_color(VGA_WHITE, VGA_BLACK);
        vga_puts("  'dmesg | grep layout' names each one and the\n");
        vga_puts("  furthest cell it reached.\n");
    }
    vga_puts("\n  The console is ");
    { char b[8]; itoa(vga_phys_cols(), b, 10); vga_puts(b); }
    vga_puts("x");
    { char b[8]; itoa(vga_phys_rows(), b, 10); vga_puts(b); }
    vga_puts(".\n");
    if(vga_phys_cols() <= APP_VIEW_COLS && vga_phys_rows() <= APP_VIEW_ROWS)
        vga_puts("  No app was boxed: the console is not bigger than\n"
                 "  80x25, so every app had the whole screen.\n"
                 "  'resolution fit' makes the grid match the panel.\n");
    vga_puts("\nPress any key.\n");
    vga_flush();
    audit_drain_keys();          /* nothing injected may answer this */
    (void)keyboard_waitchar();
    audit_drain_keys();          /* and the shell gets a clean prompt */
}

/* ================================================================
   DESKTOP MAIN LOOP
   ================================================================ */
void desktop_run(void){
    um_set_mode(0);   /* v0.9.6.3: the desktop reads the mouse itself */
    chrome_set_surround(desktop_app_surround);   /* v0.9.6.5 */
    task_set_name("Desktop");      /* v0.9.6: slot 0, after Shell Mode */
    task_set_policy(TP_PAUSE);     /* ... whose prompt left it set to run */
    /* v0.7.18: the chrome is derived from vga_rows()/vga_cols() now, so the
       desktop no longer force-switches the display and the user's chosen mode
       survives opening it.  (Apps launched from here still lay out for 80x25
       and draw in the top-left of a larger screen.) */

    int icon_sel=0, needs_draw=1;
    int last_mouse_x=-1, last_mouse_y=-1;
    int drag_src=-1, drag_moved=0, drag_x0=0, drag_y0=0;   /* v0.9.13 */
    menu_state=0; top_sel=0; sub_sel=0; sub_scroll=0;
    /* 0.8.1: the icon grid and Favorites are the user's lists now, read
       from .desktop and .favorites.  Loaded before the first draw, since
       draw_icons() reads icon_count. */
    pins_load();
    icons_refresh();
    sub_refresh();
    screensaver_reset();
    music_startup();
    /* v0.9.8: the desktop is a desktop of windows, in pixels */
    { extern void taskbar_paint(int,int,int,int);
      if(!boot_is_classic() && task_ready() && vga_fb_active()){ vga_wm_enable(1); vga_wm_set_bar(taskbar_paint);
          extern void images_desktop_start(void); images_desktop_start(); } }   /* v0.9.10 */
    uint8_t last_rtc_s=0xFF;  /* track RTC seconds for clock update */
    /* Welcome toast + notification */
    toast_success("Welcome to HavenDOS " HAVENDOS_VER "!");
    notif_push("HavenDOS " HAVENDOS_VER " started");
    /* v0.9.18: reaching here confirms an update (fs/safeboot.c), and a
       rollback that just happened is said out loud. */
    { extern void safeboot_reached(void);
      extern const char *safeboot_notice(void);
      extern void safeboot_notice_shown(void);
      safeboot_reached();
      const char *sn = safeboot_notice();
      if(sn){ notif_push(sn); toast_warning(sn); safeboot_notice_shown(); } }
    { extern const char *sysreset_notice(void);
      const char *rn = sysreset_notice();
      if(rn){ notif_push(rn); toast_success(rn); } }
    while(1){
        if(needs_draw){
            full_draw(icon_sel,menu_state,top_sel,sub_sel);
            needs_draw=0;
        }

        /* Refresh clock + infopanel every real second via RTC */
        {
            uint8_t ch,cm,cs; rtc_get_time(&ch,&cm,&cs);
            if(cs!=last_rtc_s){
                last_rtc_s=cs;
                reminders_check();
                if(menu_state==0){
                    /* v0.7.6: the desktop no longer repaints itself in pieces.
                     *
                     * Every release since v0.7.4 has tried to keep the screen
                     * current by redrawing only the parts that changed each
                     * second - the clock, the infopanel, later the bars.  That
                     * is what produced the reports of individual elements
                     * blinking out: any cell a partial update did not cover,
                     * and that the shadow buffer believed was already correct,
                     * stayed wrong on screen until something unrelated forced
                     * a full redraw.  Each fix moved the symptom to a
                     * different set of cells rather than removing it, because
                     * the incremental path itself is the problem.
                     *
                     * Now the tick simply requests a full frame.  full_draw()
                     * repaints all 2000 cells into the shadow and commits once
                     * via vga_end_frame(), and the flush only writes cells
                     * that genuinely differ - so a full repaint costs about
                     * the same at the VGA end as the partial one did, while
                     * making a stale cell structurally impossible.
                     *
                     * This also fixes the two clocks disagreeing: row 24 was
                     * only ever painted by full_draw(), so the taskbar clock
                     * froze at the last full redraw while row 0 kept ticking.
                     */
                    needs_draw=1;
                }
            }
        }
        /* v0.7.6: toast_blank() clears row 22 and flushes, but nothing ever
           restored what was underneath - toast.c's own header admits it
           ("Desktop redraws naturally cover it on next frame"), except there
           is no next frame unless the user moves the mouse.  An expired toast
           left a blank stripe across the desktop until then. */
        if(toast_tick_expired()) needs_draw=1;
        if(g_icons_changed){ g_icons_changed=0; icons_refresh(); if(icon_sel>=icon_count) icon_sel=icon_count?icon_count-1:0; needs_draw=1; }    /* v0.9.10: a pin from the Start menu */

        screensaver_check();

        /* Mouse click handling — works alongside keyboard */
        if(mouse_is_ready()){
            int mx,my,mb; mouse_get(&mx,&my,&mb);

            int mb_click = mouse_get_clicks();
            /* v0.9.6.6: the wheel (or two fingers) scrolls the start
               menu's list -- All Apps is longer than the screen, and the
               desktop reads the mouse itself, so uimouse's wheel never
               reached it. Three apps a notch; the view follows. Read
               always, so notches turned elsewhere don't pile up. */
            { extern int mouse_get_wheel(void);
              int mw = mouse_get_wheel();
              if(mw && menu_state==2 && sub_count>0){
                  sub_sel -= 3*mw;
                  if(sub_sel < 0) sub_sel = 0;
                  if(sub_sel > sub_count-1) sub_sel = sub_count-1;
                  needs_draw=1;
              } }

            /* Cursor tracking — runs regardless of menu state.
               Must flush after draw so cursor appears in same frame
               as the rest of the shadow content, not one frame late. */
            if(mx!=last_mouse_x||my!=last_mouse_y){
                vga_begin_frame();
                ui_draw_cursor();
                vga_end_frame();
                last_mouse_x=mx; last_mouse_y=my;
            }

            /* ── v0.9.13: DRAGGING AN ICON ───────────────────────────
               Held: once the pointer leaves the cell it was pressed in,
               it is a drag (the tile under the pointer lights up).
               Let go: still in place -> open it, as a click always did;
               on the Trash -> a file goes to the Trash, an app's
               shortcut comes off the desktop; on another tile -> it
               takes that place. Clicks are judged on the release so a
               drag never opens what it carries. */
            if(drag_src>=0 && menu_state==0){
                if(!drag_moved && (mx!=drag_x0 || my!=drag_y0)){ drag_moved=1; needs_draw=1; }
                if(drag_moved){
                    int over=icon_hit(mx,my);
                    if(over>=0 && over!=icon_sel){ icon_sel=over; needs_draw=1; }
                }
                if(!(mb&1) && !(mb_click&1)){
                    int src=drag_src; drag_src=-1; needs_draw=1;
                    if(src<icon_count){
                        int item=icon_items[src];
                        if(!drag_moved){
                            icon_sel=src;
                            desk_item_open(item);
                            icons_refresh();
                        } else {
                            int dst=icon_hit(mx,my);
                            if(dst>=0 && dst!=src) desk_drop(src,dst);
                            else icon_sel=src;
                            icons_refresh();
                            if(icon_sel>=icon_count) icon_sel=icon_count?icon_count-1:0;
                        }
                    }
                }
            }

            /* ── Hover highlighting ────────────────────────────────── */
            if(menu_state==1||menu_state==2){
                /* Left panel categories */
                if(mx<MENU_W&&my>=MENU_ITEM_Y&&my<MENU_ITEM_Y+NTOP){
                    int h=my-MENU_ITEM_Y;
                    if(h!=top_sel||menu_state==1){
                        top_sel=h; sub_sel=0; sub_scroll=0;
                        menu_state=2; sub_refresh(); needs_draw=1;
                    }
                }
                /* Submenu hover.  This used to test my<MENU_ITEM_Y+nsub and
                   take the row as the item index outright, ignoring
                   sub_scroll -- so once a category was scrolled, hovering
                   and clicking selected the wrong app.  System already had
                   nine items in a five-row window, so it was reachable. */
                if(menu_state==2){
                    if(mx>=SUB_X&&mx<SUB_X+SUB_W&&
                       my>=SUB_ITEM_Y&&my<SUB_ITEM_Y+SUB_VIS){
                        int h=sub_scroll+(my-SUB_ITEM_Y);
                        if(h<sub_count&&h!=sub_sel){sub_sel=h;needs_draw=1;}
                    }
                }
            }
            /* Context menu hover */
            if(menu_state==3){
                if(mx>=ctx_x&&mx<ctx_x+CTXM_W&&my>=ctx_y+1&&my<ctx_y+1+ctx_nitems){
                    int h=my-(ctx_y+1);
                    if(h!=ctx_sel){ctx_sel=h;needs_draw=1;}
                }
            }

            if(mb_click&1){
                screensaver_reset(); needs_draw=1;
                if(menu_state==0){
                    /* Icon hit test — one implementation, see icon_hit() */
                    int clicked=icon_hit(mx,my);
                    if(clicked>=0){
                        /* v0.9.13: the press picks it up; the release opens
                           it if the pointer stayed, or drops it if it moved
                           (see "drag" below) */
                        icon_sel=clicked;
                        drag_src=clicked; drag_moved=0; drag_x0=mx; drag_y0=my;
                        needs_draw=1;
                    }
                    /* v0.9.7 (E-4): a pinned app on the bar */
                    { extern int ui_taskbar_pin_hit(int,int);
                      int pi=ui_taskbar_pin_hit(mx,my);
                      if(pi>=0){ desktop_tbpin_open(pi); needs_draw=1; } }
                    /* Start button: row 24, cols 0-13 */
                    if(my==TASKBAR_Y&&mx<=13){
                        menu_state=1; top_sel=0; sub_sel=0; sub_scroll=0;
                        sub_refresh();
                    }
                    /* Notification center: row 24, cols 55-63 */
                    /* v0.8.8.7: was `mx>=55&&mx<=63`, the drawn extent
                       of the cluster at W=80 minus the unread count --
                       and simply the wrong part of the screen at any
                       other width. ui.c owns the arithmetic now, so the
                       hit box and the paint cannot drift apart. */
                    if(ui_taskbar_notif_hit(mx,my)){ notif_open(); needs_draw=1; }
                    /* v0.9.6: an open app's chip brings it forward. */
                    { int sl = task_chip_hit(mx,my);
                      if(sl > 0){ desktop_switch_to(sl); needs_draw=1; } }
                } else if(menu_state==1||menu_state==2){
                    /* Category item click */
                    if(mx<MENU_W&&my>=MENU_ITEM_Y&&my<MENU_ITEM_Y+NTOP){
                        top_sel=my-MENU_ITEM_Y; menu_state=2;
                        sub_sel=0; sub_scroll=0; sub_refresh();
                    }
                    /* Submenu item click -- scroll-aware, see the hover
                       path above for what this used to get wrong */
                    else if(menu_state==2&&mx>=SUB_X&&mx<SUB_X+SUB_W&&
                            my>=SUB_ITEM_Y&&my<SUB_ITEM_Y+SUB_VIS){
                        int h=sub_scroll+(my-SUB_ITEM_Y);
                        if(h<sub_count){
                            sub_sel=h; menu_state=0;
                            desktop_run_app(appreg[sub_items[sub_sel]].fn, appreg[sub_items[sub_sel]].name,
                                        appreg[sub_items[sub_sel]].fits);
                            icons_refresh(); needs_draw=1;
                        }
                    }
                    /* Lock click */
                    else if(mx<MENU_W&&my==MENU_LOCK_Y){
                        menu_state=0; needs_draw=1;
                        desktop_lock_screen();
                    }
                    /* Click outside → close */
                    /* v0.9.19.7: everywhere outside the two panels, not
                       only the taskbar and the rows above the menu */
                    else if(my==TASKBAR_Y||
                            !((mx<MENU_W&&my>=MENU_TOP)||
                              (menu_state==2&&mx>=SUB_X&&mx<SUB_X+SUB_W&&
                               my>=SUB_TOP))){ menu_state=0; }
                } else if(menu_state==3){
                    if(mx>=ctx_x&&mx<ctx_x+CTXM_W&&my>=ctx_y+1&&my<ctx_y+1+ctx_nitems){
                        ctx_sel=my-(ctx_y+1);
                        /* A pin toggle leaves the menu up so the label can be
                           seen to flip and a second pin is one click away;
                           anything that takes over the screen closes it. */
                        if(!ctx_menu_activate(ctx_sel)) menu_state=0;
                    } else {
                        menu_state=0;
                    }
                }
            }
            if(mb_click&2){
                screensaver_reset(); needs_draw=1;
                if(menu_state==0||menu_state==2){
                    /* What is under the cursor decides what the menu offers:
                       a desktop shortcut, a start-menu entry, or neither. */
                    int app=-1;
                    if(menu_state==0){
                        int hit=icon_hit(mx,my);
                        if(hit>=0){ app=icon_items[hit]; icon_sel=hit; }
                        drag_src=-1;
                    } else if(mx>=SUB_X&&mx<SUB_X+SUB_W&&
                              my>=SUB_ITEM_Y&&my<SUB_ITEM_Y+SUB_VIS){
                        int h=sub_scroll+(my-SUB_ITEM_Y);
                        if(h<sub_count){ app=sub_items[h]; sub_sel=h; }
                    }
                    /* A context menu over the flyout would need a second
                       state to keep the flyout painted underneath, so the
                       menu closes behind it -- which is what a context menu
                       does everywhere else anyway. */
                    ctx_build(app);
                    ctx_x=mx; ctx_y=my; ctx_sel=0;
                    if(ctx_x+CTXM_W>D_COLS) ctx_x=D_COLS-CTXM_W;
                    if(ctx_x<0) ctx_x=0;
                    if(ctx_y+CTXM_H>TASKBAR_Y) ctx_y=TASKBAR_Y-CTXM_H;
                    if(ctx_y<1) ctx_y=1;
                    menu_state=3;
                    if(vga_wm_on()){                          /* v0.9.10: in pixels */
                        int px, py; mouse_get_px(&px, &py);
                        menu_state=0; needs_draw=1;
                        ctx_run_pixel(px+2, py+2);
                        icons_refresh();
                    }
                } else {
                    menu_state=0;
                }
            }
        }

        int c=keyboard_getchar();
        if(c==-1){
            /* v0.8.9.6: listening to the pointer while it waits, and
               back early when it moves -- see ui_idle(). */
            ui_idle(20);
            continue;
        }
        needs_draw=1;
        screensaver_reset();

        /* ── THE WINDOWS KEY ──────────────────────────────────────────
           Handled HERE, above the per-state branches, so it means the
           same thing from everywhere: open the start menu, or close it
           if it is already open. That is what it does on the system
           every person reaching for this key has used.

           Above the branches and with a `continue`, not inside them,
           for two reasons. Putting it in the menu_state==0 branch
           would make it work on the desktop and nowhere else, so it
           could not CLOSE the menu it opened. And falling through
           after changing menu_state would hand the same keystroke to
           the branch for the state it had just switched to, which
           would act on it a second time.

           The draw happens at the top of this loop, so `continue`
           repaints rather than skipping a frame. */
        if(c==KEY_SUPER){
            if(menu_state==0){
                menu_state=1; top_sel=0; sub_sel=0; sub_scroll=0;
                sub_refresh();
            } else {
                menu_state=0;
            }
            continue;
        }

        if(menu_state==0){
            /* Desktop: no menu open */
            if(c==27){
                if(vga_wm_on()) keyboard_inject(KEY_SUPER);   /* v0.9.8: the new menu */
                else { menu_state=1; top_sel=0; sub_sel=0; sub_scroll=0; sub_refresh(); }
            }
            else if(c=='\t')    { /* fits=1: the shell derives its layout from vga_rows(),
                           same as its registry entry says. */
                        desktop_run_app(app_shell, "Terminal", 1); needs_draw=1; }
            else if(c=='n'||c=='N') { notif_open(); needs_draw=1; }
            else if(c=='m'||c=='M'){
                /* The context menu had no keyboard route at all -- it was
                   right-click only, on an OS that runs perfectly well with
                   no mouse attached and whose mouse is unreliable under TCG.
                   M opens it on the selected icon, anchored beside it. */
                ctx_build(icon_count ? icon_items[icon_sel] : -1);
                int nc2=icon_cols();
                int approw=icon_sel/nc2, icol=icon_sel%nc2;
                ctx_x = 1 + icol*ICON_PITCH;
                ctx_y = 2 + (approw-icon_scroll_row)*ICON_TILE_STEP + 1;
                if(ctx_x+CTXM_W>D_COLS) ctx_x=D_COLS-CTXM_W;
                if(ctx_x<0) ctx_x=0;
                if(ctx_y+CTXM_H>TASKBAR_Y) ctx_y=TASKBAR_Y-CTXM_H;
                if(ctx_y<1) ctx_y=1;
                ctx_sel=0; menu_state=3;
                if(vga_wm_on()){                              /* v0.9.10: in pixels */
                    int gx, gy; vga_mouse_px(0,0,0,0,&gx,&gy);
                    menu_state=0; needs_draw=1;
                    ctx_run_pixel(gx + ctx_x*vga_cell_w(), gy + ctx_y*vga_cell_h());
                    icons_refresh();
                }
            }
            /* Up and down move a whole ROW, left and right one column
               -- and a row is however many columns fit, not two. */
            else if(c==0x148&&icon_sel>=icon_cols()) icon_sel-=icon_cols();
            else if(c==0x150&&icon_sel+icon_cols()<icon_count)
                icon_sel+=icon_cols();
            else if(c==0x14B&&icon_sel%icon_cols()>0) icon_sel--;
            else if(c==0x14D&&icon_sel%icon_cols()!=icon_cols()-1
                    &&icon_sel+1<icon_count) icon_sel++;
            else if((c=='-'||c==0x153)&&icon_count>0){
                /* Unpin the selected shortcut.  The app itself is never
                   removed -- it is still in the start menu, which is the
                   whole point of the grid being a shortlist. */
                int it=icon_items[icon_sel];
                if(it>=DESKF_BASE) deskf_remove(it-DESKF_BASE);    /* v0.9.13: the shortcut, not the file */
                else pin_toggle(PIN_FILE_DESK,desk_ids,&desk_n,appreg[it].id);
                icons_refresh();
                if(icon_sel>=icon_count) icon_sel=icon_count?icon_count-1:0;
                toast_info("Removed from desktop");
            }
            else if(c=='\n'||c=='\r'){
                if(icon_count>0){
                    desk_item_open(icon_items[icon_sel]);
                    icons_refresh();
                    needs_draw=1;
                }
            }
        }
        else if(menu_state==1){
            /* Main panel: up/down through categories */
            if(c==27)                         { menu_state=0; }
            else if(c==0x148&&top_sel>0)      { top_sel--; sub_sel=0; sub_scroll=0; sub_refresh(); }
            else if(c==0x150&&top_sel<NTOP-1) { top_sel++; sub_sel=0; sub_scroll=0; sub_refresh(); }
            else if(c==0x14D||c=='\n'||c=='\r'){ menu_state=2; sub_sel=0; sub_scroll=0; sub_refresh(); }
        }
        else if(menu_state==2){
            /* Submenu flyout */
            if(c==27)                              { menu_state=0; }
            else if(c==0x14B)                      { menu_state=1; }
            else if(c==0x148&&sub_sel>0)             sub_sel--;
            else if(c==0x150&&sub_sel<sub_count-1)   sub_sel++;
            else if(c==0x149){ sub_sel-=SUB_VIS; if(sub_sel<0) sub_sel=0; }
            else if(c==0x151){ sub_sel+=SUB_VIS;
                               if(sub_sel>sub_count-1) sub_sel=sub_count?sub_count-1:0; }
            else if((c=='m'||c=='M')&&sub_count>0){
                ctx_build(sub_items[sub_sel]);
                ctx_x = SUB_X + 2;
                ctx_y = SUB_ITEM_Y + (sub_sel - sub_scroll) + 1;
                if(ctx_x+CTXM_W>D_COLS) ctx_x=D_COLS-CTXM_W;
                if(ctx_x<0) ctx_x=0;
                if(ctx_y+CTXM_H>TASKBAR_Y) ctx_y=TASKBAR_Y-CTXM_H;
                if(ctx_y<1) ctx_y=1;
                ctx_sel=0; menu_state=3;
            }
            else if((c=='d'||c=='D')&&sub_count>0){
                const char *id=appreg[sub_items[sub_sel]].id;
                int r=pin_toggle(PIN_FILE_DESK,desk_ids,&desk_n,id);
                icons_refresh();
                if(r<0) toast_warning("Desktop is full");
                else    toast_info(r?"Added to desktop":"Removed from desktop");
            }
            else if((c=='f'||c=='F')&&sub_count>0){
                const char *id=appreg[sub_items[sub_sel]].id;
                int r=pin_toggle(PIN_FILE_FAV,fav_ids,&fav_n,id);
                /* Favorites is itself a view, so unpinning from inside it
                   shortens the list being displayed -- refresh before the
                   next draw reads sub_sel against a stale count. */
                sub_refresh();
                if(r<0) toast_warning("Favorites is full");
                else    toast_info(r?"Added to favorites":"Removed from favorites");
            }
            else if(c=='\n'||c=='\r'){
                if(sub_count>0){
                    menu_state=0;
                    desktop_run_app(appreg[sub_items[sub_sel]].fn, appreg[sub_items[sub_sel]].name,
                                        appreg[sub_items[sub_sel]].fits);
                    icons_refresh(); needs_draw=1;
                }
            }
        }
        else if(menu_state==3){
            /* Context menu (right-click quick access) */
            if(c==27)                                  { menu_state=0; }
            else if(c==0x148&&ctx_sel>0)                ctx_sel--;
            else if(c==0x150&&ctx_sel<ctx_nitems-1)     ctx_sel++;
            else if(c=='\n'||c=='\r'){
                if(!ctx_menu_activate(ctx_sel)) menu_state=0;
            }
        }
    }
}
/* ================================================================
   PONG
   ================================================================ */
static void app_pong(void){
    if(app_pong_px()) return;   /* v0.9.19.2: in pixels when it has a window (shell/pxgames.c) */
    um_set_mode(UM_HINTS | UM_RIGHT);
    #define PG_X1 2
    #define PG_X2 77
    #define PG_Y1 2
    #define PG_Y2 22
    #define PG_H  (PG_Y2-PG_Y1+1)
    #define PAD_H 4

    vga_clear(); ui_draw_taskbar("Pong");
    /* Row 1 holds only the score, so nothing else ever repaints it: write
       it out in full, or the shell line it was opened from shows through. */
    for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,1,VGA_BLACK,VGA_BLACK);
    {   /* 0.9.5.1: solid walls, and the keys in a footer -- they used to be
           printed over the title bar. */
        vga_color_t sf, sb; ui_sel_colors(&sf,&sb); (void)sf;
        for(int x=PG_X1;x<=PG_X2;x++){
            vga_putchar_at(' ',x,PG_Y1,sb,sb);
            vga_putchar_at(' ',x,PG_Y2,sb,sb);
        }
    }
    ui_kit_footer("W/S left paddle   Up/Down right paddle   Q quit   first to 7");

    int lpy=PG_Y1+PG_H/2-PAD_H/2;
    int rpy=PG_Y1+PG_H/2-PAD_H/2;
    int lsc=0, rsc=0;
    int bx=(PG_X1+PG_X2)/2*10, by=(PG_Y1+PG_Y2)/2*10;
    int bdx=7, bdy=4;
    int last_bx=-1, last_by=-1;
    int last_lpy=-1, last_rpy=-1;
    uint32_t last=get_ticks();

    while(1){
        int c=keyboard_getchar();
        if(c=='q'||c=='Q'||c==27) break;
        if(c=='w'||c=='W'){ if(lpy>PG_Y1+1) lpy--; }
        if(c=='s'||c=='S'){ if(lpy+PAD_H<PG_Y2) lpy++; }
        if(c==0x148){       if(rpy>PG_Y1+1) rpy--; }
        if(c==0x150){       if(rpy+PAD_H<PG_Y2) rpy++; }

        if(get_ticks()-last < 3){ __asm__ volatile("pause"); continue; }
        last=get_ticks();

        /* Erase */
        if(last_bx>=0) vga_putchar_at(' ',last_bx,last_by,VGA_BLACK,VGA_BLACK);
        if(last_lpy>=0) for(int i=0;i<PAD_H;i++) vga_putchar_at(' ',PG_X1+2,last_lpy+i,VGA_BLACK,VGA_BLACK);
        if(last_rpy>=0) for(int i=0;i<PAD_H;i++) vga_putchar_at(' ',PG_X2-2,last_rpy+i,VGA_BLACK,VGA_BLACK);

        bx+=bdx; by+=bdy;
        int ibx=bx/10, iby=by/10;

        if(iby<=PG_Y1){ by=(PG_Y1+1)*10; bdy=(bdy<0?-bdy:bdy); }
        if(iby>=PG_Y2){ by=(PG_Y2-1)*10; bdy=-(bdy<0?-bdy:bdy); }

        if(ibx<=PG_X1+3 && iby>=lpy && iby<lpy+PAD_H){
            bx=(PG_X1+4)*10; bdx=(bdx<0?-bdx:bdx)+1;
            if(bdx>14) bdx=14;
            bdy=(iby-lpy-PAD_H/2)*2;
            if(bdy==0) bdy=1;
        }
        if(ibx>=PG_X2-3 && iby>=rpy && iby<rpy+PAD_H){
            bx=(PG_X2-4)*10; bdx=-((bdx<0?-bdx:bdx)+1);
            if(bdx<-14) bdx=-14;
            bdy=(iby-rpy-PAD_H/2)*2;
            if(bdy==0) bdy=-1;
        }

        if(ibx<=PG_X1){
            rsc++;
            bx=(PG_X1+PG_X2)/2*10; by=(PG_Y1+PG_Y2)/2*10;
            bdx=7; bdy=4;
            sleep_ms(300);
        }
        if(ibx>=PG_X2){
            lsc++;
            bx=(PG_X1+PG_X2)/2*10; by=(PG_Y1+PG_Y2)/2*10;
            bdx=-7; bdy=4;
            sleep_ms(300);
        }

        /* Draw paddles */
        for(int i=0;i<PAD_H;i++){
            vga_putchar_at(' ',PG_X1+2,lpy+i,VGA_CYAN,VGA_CYAN);
            vga_putchar_at(' ',PG_X2-2,rpy+i,VGA_RED,VGA_RED);
        }
        ibx=bx/10; iby=by/10;
        vga_putchar_at(' ',ibx,iby,VGA_LIGHT_GREY,VGA_LIGHT_GREY);

        /* Centre divider */
        for(int y=PG_Y1+1;y<PG_Y2;y+=2)
            vga_putchar_at(':',( PG_X1+PG_X2)/2,y,VGA_DARK_GREY,VGA_BLACK);

        /* Score */
        char sc[4]; itoa(lsc,sc,10);
        vga_puts_at(sc,36,1,VGA_LIGHT_CYAN,VGA_BLACK);
        vga_putchar_at('-',38,1,VGA_WHITE,VGA_BLACK);
        itoa(rsc,sc,10);
        vga_puts_at(sc,40,1,VGA_LIGHT_RED,VGA_BLACK);

        last_bx=ibx; last_by=iby;
        last_lpy=lpy; last_rpy=rpy;

        if(lsc>=7||rsc>=7) break;
    }
    const char *win = lsc>rsc ? "Left Player Wins!" : rsc>lsc ? "Right Player Wins!" : "Draw!";
    int wx=40-(int)strlen(win)/2;
    vga_puts_at(win,wx,12,VGA_WHITE,VGA_RED);
    vga_puts_at("Press any key...",32,14,VGA_DARK_GREY,VGA_BLACK);
    while(keyboard_getchar()==-1) __asm__ volatile("pause");
    keyboard_waitchar();
    #undef PG_X1
    #undef PG_X2
    #undef PG_Y1
    #undef PG_Y2
    #undef PG_H
    #undef PAD_H
}

/* ================================================================
   NEW SYSTEM APP WRAPPERS
   ================================================================ */
static void app_hexviewer(void){
    vga_clear(); ui_draw_taskbar("Hex Viewer");
    ui_draw_window(2,2,76,20,"Hex Viewer  -  Enter filename, ESC to cancel");
    vga_puts_at("File: ",5,4,VGA_LIGHT_GREY,VGA_BLACK);
    char fname[FM_PATH]=""; int fpos=0;
    if(g_hex_next[0]){                       /* v0.9.7.3: opened from Files */
        strcpy(fname, g_hex_next); g_hex_next[0]=0;
        vga_puts_at(fname,11,4,VGA_WHITE,VGA_BLACK);
    } else {
    vga_set_cursor(11,4);
    while(1){
        int c=keyboard_waitchar();
        if(c=='\n'||c=='\r') break;
        if(c==27) return;
        if((c=='\b'||c==127)&&fpos>0){ fpos--; fname[fpos]=0; vga_putchar('\b'); }
        else if(c>=32&&c<127&&fpos<60){ fname[fpos++]=c; fname[fpos]=0; vga_putchar(c); }
    }
    }
    if(!fname[0]) return;
    static char buf[512];
    int r=vfs_read(fname,buf,511);
    if(r<0){ vga_puts_at("File not found!",5,6,VGA_RED,VGA_BLACK); keyboard_waitchar(); return; }
    for(int row=0;row<r/16+1&&row<14;row++){
        int base=row*16;
        /* Offset */
        char ob[5];
        ob[0]="0123456789ABCDEF"[(base>>12)&0xF];
        ob[1]="0123456789ABCDEF"[(base>>8)&0xF];
        ob[2]="0123456789ABCDEF"[(base>>4)&0xF];
        ob[3]="0123456789ABCDEF"[base&0xF];
        ob[4]=0;
        vga_puts_at(ob,4,6+row,VGA_DARK_GREY,VGA_BLACK);
        vga_putchar_at(':',8,6+row,VGA_DARK_GREY,VGA_BLACK);
        for(int i=0;i<16;i++){
            int idx=base+i;
            if(idx<r){
                unsigned char byte=(unsigned char)buf[idx];
                char hb[3];
                hb[0]="0123456789ABCDEF"[byte>>4];
                hb[1]="0123456789ABCDEF"[byte&0xF];
                hb[2]=0;
                vga_puts_at(hb,10+i*3,6+row,VGA_LIGHT_GREEN,VGA_BLACK);
            }
        }
        vga_putchar_at('|',59,6+row,VGA_DARK_GREY,VGA_BLACK);
        for(int i=0;i<16;i++){
            int idx=base+i;
            char ch=(idx<r&&buf[idx]>=32&&buf[idx]<127)?buf[idx]:'.';
            vga_putchar_at(ch,60+i,6+row,VGA_WHITE,VGA_BLACK);
        }
        vga_putchar_at('|',76,6+row,VGA_DARK_GREY,VGA_BLACK);
    }
    char rb[12]; itoa(r,rb,10); strcat(rb," bytes");
    vga_puts_at(rb,4,21,VGA_DARK_GREY,VGA_BLACK);
    vga_puts_at("Any key...",60,21,VGA_DARK_GREY,VGA_BLACK);
    keyboard_waitchar();
}

static void rg_audit(void){
    static char lb[4096];
    if(!current_user_admin()){ vga_puts("Admin access required: sign in as an administrator.\n"); return; }
    int lr=vfs_read(".loginlog",lb,sizeof lb-1);
    if(lr<=0){ vga_puts("No sign-ins recorded yet.\n"); return; }
    lb[lr]=0; vga_puts(lb);
}
static void app_logviewer(void){
    { extern int px_report(const char*,const char*,void(*)(void));
      if(px_report("Login Audit Log",0,rg_audit)) return; }   /* v0.9.19.3 */
    vga_clear(); ui_draw_taskbar("Log Viewer");
    ui_draw_window(2,2,76,20,"Login Audit Log");
    if(!current_user_admin()){
        vga_puts_at("Admin access required.",5,12,VGA_RED,VGA_BLACK);
        keyboard_waitchar(); return;
    }
    static char lb[1024];
    int lr=vfs_read(".loginlog",lb,1023);
    if(lr<=0){ vga_puts_at("No log entries yet.",5,12,VGA_DARK_GREY,VGA_BLACK); }
    else {
        lb[lr]=0;
        char *p=lb; int row=4;
        while(*p&&row<22){
            char *end=p; while(*end&&*end!='\n') end++;
            char saved=*end; *end=0;
            vga_puts_at(p,4,row,VGA_LIGHT_GREY,VGA_BLACK);
            *end=saved; p=end+(*end?1:0); row++;
        }
    }
    vga_puts_at("Any key...",60,22,VGA_DARK_GREY,VGA_BLACK);
    keyboard_waitchar();
}

static void app_diskinfo(void){
    /* 0.9.5.1: this was its own screen, and a stale one (the disk page
       still said RAMFS and "attach a VirtIO disk in UTM SE"). The
       unified app has the same information, current. */
    { extern void app_system_open(const char*); app_system_open("storage"); }
}

static void app_netinfo(void){
    /* 0.9.5.1: this was its own screen, and a stale one (the disk page
       still said RAMFS and "attach a VirtIO disk in UTM SE"). The
       unified app has the same information, current. */
    { extern void app_system_open(const char*); app_system_open("network"); }
}

static void app_usermanager(void){
    /* 0.9.5.1: this was its own screen, and a stale one (the disk page
       still said RAMFS and "attach a VirtIO disk in UTM SE"). The
       unified app has the same information, current. */
    { extern void settings_open(const char*); settings_open("accounts"); }
}

