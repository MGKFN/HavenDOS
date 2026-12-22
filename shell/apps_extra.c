/* ================================================================
   shell/apps_extra.c  --  desktop wrappers for shell-only features
   ================================================================

   Why this file exists
   --------------------
   A lot of HavenDOS was only ever reachable by typing a command: the
   bpkg package apps (paint, music, calendar, quiz, hacker, sysinfo+,
   fortune, ascii-art), the hardware probes (lspci, usb), the kernel
   boot log, the self test, neofetch, BOOT Chat, the guide, the manual
   and the legal documents.  None of them had a desktop entry, so on a
   machine driven from the desktop they did not exist.

   Each wrapper here does the one thing those commands cannot do for
   themselves: survive being called from desktop_run_app(), which
   clears the screen immediately after the app returns.  A command that
   prints a page and returns would have its output erased before it was
   read, so the wrappers that drive a one-shot printer end with
   appx_pause().  The ones that already own the screen until a key is
   pressed (paint, quiz, chat, the guide) do not pause -- a second
   "press any key" after their own exit prompt reads as a bug.

   House rule: new shell commands go in their own file.  These are not
   new commands -- they are new *entry points* to existing ones -- but
   the same reasoning applies, and keeping them out of desktop.c keeps
   that file's diff to the registry and the menu.
   ================================================================ */

#include "types.h"
#include "vga.h"
#include "theme.h"

extern int  keyboard_waitchar(void);
extern void toast_clear(void);

/* The things being wrapped, all already public except where noted. */
extern void run_package_app(const char *id, const char *args);
extern void cmd_lspci(const char *arg1);
extern void cmd_usb(const char *arg1);
extern void cmd_selftest_v6(const char *arg1);
extern void cmd_neofetch_v2(void);
extern void cmd_bootchat(const char *arg1);
extern void cmd_man(const char *cmd);
extern void cmd_guide(void);              /* un-static'd in shell.c */
extern void cmd_dmesg_pager(void);
extern int  legal_show_tos(void);
extern int  legal_show_privacy(void);
extern void screensaver_run_stars(void);
extern int  ui_theme_count(void);
extern const char *ui_theme_name(int n);
extern void ui_set_theme(int n);
extern int  ui_current_theme(void);

/* ---------------------------------------------------------------
   appx_pause -- hold a finished page on screen until a key.
   Drawn on the bottom row of the ACTIVE mode, not a hardcoded 24,
   so it does not land mid-screen at 80x50 or 90x60.
   --------------------------------------------------------------- */
static void appx_pause(void)
{
    ui_kit_footer("Any key returns to the desktop");
    vga_flush();
    keyboard_waitchar();
}

/* ---------------------------------------------------------------
   appx_ask -- one-line text prompt, for the two apps that need an
   argument the command line used to supply.  Returns 0 if the user
   pressed ESC or entered nothing.
   --------------------------------------------------------------- */
static int appx_ask(const char *title, const char *hint, char *out, int outsz)
{
    theme_t *th = ui_theme();
    int w = 54, h = 7;
    int x = (vga_cols() - w) / 2;
    int y = (vga_rows() - h) / 2;

    ui_draw_window(x, y, w, h, title);
    vga_puts_at(hint, x + 2, y + 2, th->win_fg, th->win_bg);
    vga_puts_at("ESC cancels", x + 2, y + h - 2, VGA_DARK_GREY, th->win_bg);

    int n = 0;
    out[0] = 0;
    while (1) {
        /* input field */
        vga_color_t sf, sb; ui_sel_colors(&sf, &sb);
        for (int i = 0; i < w - 4; i++)
            vga_putchar_at(' ', x + 2 + i, y + 4, sf, sb);
        vga_puts_at(out, x + 2, y + 4, sf, sb);
        vga_putchar_at('_', x + 2 + n, y + 4, sf, sb);
        vga_flush();

        int c = keyboard_waitchar();
        if (c == 27) { out[0] = 0; return 0; }
        if (c == '\n' || c == '\r') return n > 0;
        if (c == '\b') { if (n > 0) out[--n] = 0; continue; }
        if (c >= 32 && c < 127 && n < outsz - 1) { out[n++] = (char)c; out[n] = 0; }
    }
}

/* ================================================================
   bpkg package apps
   ================================================================
   run_package_app() is how the shell reaches these, and it is the
   only entry point, so the desktop uses exactly the same one -- a
   package that gains behaviour gains it in both places at once. */

void appx_paint(void)    { extern int app_paint_px(void); if (app_paint_px()) return; vga_clear(); run_package_app("paint", ""); }
void appx_quiz(void)     { extern int app_quiz_px(void); if (app_quiz_px()) return; vga_clear(); run_package_app("quiz", ""); }
void appx_hacker(void)   { extern int hacker_px(void); if (hacker_px()) return; vga_clear(); run_package_app("hacker", ""); toast_clear(); }
void appx_music(void)    { vga_clear(); run_package_app("music", ""); }

void appx_calendar(void)
{
    extern int app_calendar_px(void);
    if(app_calendar_px()) return;   /* v0.9.19.2: in pixels when it has a window */
    vga_clear();
    run_package_app("calendar", "");
    appx_pause();
}


/* v0.9.19.3: the info apps in the 0.9.19 look -- the same command, its
   output shown by px_report (shell/pxreport.c) when there is a window. */
extern int px_report(const char *title, const char *hint, void (*gen)(void));
static void rg_pci(void){ cmd_lspci("-v"); }
static void rg_usb(void){ cmd_usb("-v"); }
static void rg_selftest(void){ cmd_selftest_v6(""); }
static void rg_fortune(void){ run_package_app("fortune", ""); vga_puts("\n(R for another one)\n"); }
static void rg_bootlog(void){
    extern int klog_count(void); extern int klog_line_text(int, char *, int);
    static char ln[200];
    int n = klog_count();
    for(int i = 0; i < n; i++){ klog_line_text(i, ln, (int)sizeof ln); vga_puts(ln); vga_putchar('\n'); }
}

void appx_fortune(void)
{
    if (px_report("Fortune", 0, rg_fortune)) return;
    vga_clear();
    ui_draw_taskbar("Fortune");
    vga_set_cursor(0, 2);
    run_package_app("fortune", "");
    appx_pause();
}

void appx_ascii_art(void)
{
    { extern int ascii_art_px(void); if (ascii_art_px()) return; }      /* v0.9.19.5 */
    char text[40];
    vga_clear();
    ui_draw_taskbar("ASCII Art");
    if (!appx_ask("ASCII Art", "Text to render as a big banner:", text, sizeof text))
        return;
    vga_clear();
    vga_set_cursor(0, 1);
    run_package_app("ascii-art", text);
    appx_pause();
}

/* ================================================================
   Hardware and diagnostics
   ================================================================
   These print a page and return, so every one of them pauses.  The
   verbose forms are the useful ones from a desktop -- someone opening
   "PCI Devices" from a menu wants the decoded list, not the terse one
   that exists so `lspci` is short to type. */

void appx_pci(void)
{
    if (px_report("PCI Devices", 0, rg_pci)) return;
    vga_clear();
    ui_draw_taskbar("PCI Devices");      /* 0.9.5.1: the same bar as every app */
    vga_set_cursor(0, 2);
    cmd_lspci("-v");
    appx_pause();
}

void appx_usb(void)
{
    /* bus-label-ok: the title of the USB device list, not a disk label */
    if (px_report("USB Devices", 0, rg_usb)) return;
    vga_clear();
    /* bus-label-ok: the title of the USB device list, not a disk label */
    ui_draw_taskbar("USB Devices");      /* 0.9.5.1: the same bar as every app */
    vga_set_cursor(0, 2);
    cmd_usb("-v");
    appx_pause();
}

void appx_bootlog(void)
{
    if (px_report("Boot Log", 0, rg_bootlog)) return;
    vga_clear();
    ui_draw_taskbar("Boot Log");      /* 0.9.5.1: the same bar as every app */
    vga_set_cursor(0, 2);
    cmd_dmesg_pager();          /* the shell's own pager, not a copy */
    appx_pause();
}

void appx_selftest(void)
{
    if (px_report("Self Test", 0, rg_selftest)) return;
    vga_clear();
    ui_draw_taskbar("Self Test");      /* 0.9.5.1: the same bar as every app */
    vga_set_cursor(0, 2);
    cmd_selftest_v6("");
    appx_pause();
}

void appx_neofetch(void)
{
    { extern int vga_wm_on(void); extern void app_system_open(const char*);
      if (vga_wm_on()) { app_system_open("overview"); return; } }   /* v0.9.19.3 */
    vga_clear();
    ui_draw_taskbar("Neofetch");      /* 0.9.5.1: the same bar as every app */
    vga_set_cursor(0, 2);
    cmd_neofetch_v2();
    appx_pause();
}

/* ================================================================
   Comms, documentation and the rest
   ================================================================ */

void appx_chat(void)
{
    vga_clear();
    cmd_bootchat("");           /* owns the screen until the user quits */
}

void appx_guide(void)
{
    extern int guide_px(void);
    if (guide_px()) return;     /* v0.9.19.5 */
    vga_clear();
    vga_set_cursor(0, 0);
    cmd_guide();                /* paged, waits for a key per page */
}

void appx_manual(void)
{
    /* v0.9.5: the browser, not a one-word prompt. */
    extern void man_browse(void);
    man_browse();
}

void appx_legal(void)
{
    extern int legal_px(void);
    if (legal_px()) return;     /* v0.9.19.5 */
    /* 0.9.5.1: the standard bar, a panel and a footer. */
    ui_kit_begin("Terms and Privacy", "1 terms   2 privacy   ESC back");
    int px=(vga_cols()-40)/2; if(px<0) px=0;
    ui_kit_panel(px, 6, 40, 9, "Legal");
    vga_color_t wb = ui_theme()->win_bg;
    vga_puts_at("1  Terms of Service", px+3, 9,  VGA_WHITE, wb);
    vga_puts_at("2  Privacy Policy",   px+3, 11, VGA_WHITE, wb);
    vga_puts_at("Both are also shown during setup.", px+3, 13, VGA_DARK_GREY, wb);
    vga_flush();
    int c = keyboard_waitchar();
    if (c == '1') legal_show_tos();
    if (c == '2') legal_show_privacy();
}

void appx_stars(void)
{
    { extern int saver_window(int); if (saver_window(1)) return; }
    vga_clear();
    screensaver_run_stars();
    vga_clear();
    toast_clear();
}

/* ---------------------------------------------------------------
   Theme picker.  Settings has one buried a couple of panes deep;
   this is the same list reachable in one click, and it previews as
   you move so the choice is visible before it is committed.
   --------------------------------------------------------------- */
void appx_themes(void)
{
    /* v0.9.5: the third theme picker is gone -- Settings > Appearance is
       the one place a theme is chosen, with a preview of the desktop. */
    extern void settings_open(const char *section);
    settings_open("appearance");
}
