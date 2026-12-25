/* shell/updates.c -- v0.9.11: the Updates app.

   v0.9.20: Settings > Updates (Kyan: "we moving it to settings"). The page
   is drawn by shell/settings.c from updpage_get(); the Classic look, whose
   Settings is the old grid, keeps the window below.

   The `update` command's steps (fs/update.c), in a pixel window: what is
   installed, whether an update is waiting on a USB stick, the EFI System
   Partition or a CD, whether it is signed, and Update now / Roll back /
   Restart with a progress bar. The updater is the same one -- upd_run_ui()
   hands its words, questions and progress here instead of to the console
   -- so the app cannot install anything `update` would refuse. */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/vga.h"
#include "../include/keys.h"
#include "../include/string.h"
#include "../include/version.h"
#include "../include/verinfo.h"
#include "../include/upd_ui.h"
#include "../include/upd_sig.h"

extern void machine_reset(void);
/* v0.9.20.2: checking and installing are a background job (Kyan, 23 Dec:
   "when updating ... i cant do smth else at the same time"). The job
   writes the log and the status below; whoever shows them -- Settings,
   the Classic window, the Terminal -- draws when bg_seq() has moved. */
#include "../include/bgjob.h"
extern void notif_push(const char *msg);

/* ── the log: the updater's lines, with their colours ──────────────── */
#define LOG_N   200
#define LOG_W   96
static char     g_log[LOG_N][LOG_W];
static uint8_t  g_logc[LOG_N];
static int      g_nlog;
static uint8_t  g_col = VGA_WHITE;
static int      g_pct = -1;              /* -1: no progress bar */
static int      g_busy;
static upd_check_t g_chk;
static int      g_checked, g_done_ok;
static char     g_status[96], g_detail[128];

static void log_newline(void) {
    if (g_nlog == LOG_N) {
        memmove(g_log[0], g_log[1], sizeof g_log - sizeof g_log[0]);
        memmove(g_logc, g_logc + 1, LOG_N - 1);
        g_nlog--;
    }
    g_log[g_nlog][0] = 0; g_logc[g_nlog] = g_col; g_nlog++;
}

static void ui_text(const char *s) {
    if (!g_nlog) log_newline();
    for (; *s; s++) {
        if (*s == '\n') { bg_say(g_log[g_nlog - 1]); log_newline(); continue; }
        if (*s == '\r') { g_log[g_nlog - 1][0] = 0; continue; }
        char *l = g_log[g_nlog - 1];
        int n = (int)strlen(l);
        if (n == 0) g_logc[g_nlog - 1] = g_col;   /* a line takes the colour it starts in */
        if (n < LOG_W - 1) { l[n] = *s; l[n + 1] = 0; }
    }
}
static void ui_color(uint8_t c) { g_col = c; }
static int g_yes;                       /* the button already asked the usual one */
static int ui_confirm(const char *q) {
    static char msg[120];
    while (*q == ' ') q++;
    /* "Install this update": that is what Install was pressed for */
    if (g_yes && (!strncmp(q, "Install this", 12) || !strncmp(q, "Restore prev", 12) || !strncmp(q, "Switch kern", 11))) return 1;
    strncpy(msg, q, sizeof msg - 2); msg[sizeof msg - 2] = 0; strcat(msg, "?");
    if (!bg_in_job()) {                   /* no room for a task: it runs in this window */
        static const char *const b[] = { "Yes", "No" };
        return g_yes && pxui_dialog("Updates", msg, b, 2) == 0;
    }
    if (g_yes) notif_push("The update has a question: Settings > Updates");
    return bg_ask(msg);
}
static void ui_progress(uint32_t done, uint32_t total) {
    int p = total ? (int)((uint64_t)done * 100u / total) : 0;
    if (p == g_pct) return;
    g_pct = p;
    bg_progress(p);
}
static const upd_ui_t g_ui = { ui_text, ui_color, ui_confirm, ui_progress };

/* ── what the check found, in words ─────────────────────────────────── */
static void describe(void) {
    const upd_check_t *c = &g_chk;
    g_detail[0] = 0;
    switch (c->state) {
    case UPDC_NOT_INSTALLED:
        strcpy(g_status, "HavenDOS is running live, not from a disk.");
        strcpy(g_detail, "Install it first; an installed HavenDOS updates itself.");
        break;
    case UPDC_NONE:
        strcpy(g_status, "No update found.");
        strcpy(g_detail, "No USB stick, EFI partition or CD update, and no network to ask GitHub.");
        break;
    case UPDC_BAD:
        strcpy(g_status, "An update is there, but it cannot be read.");
        strncpy(g_detail, c->why, sizeof g_detail - 1);
        break;
    default:
        strcpy(g_status, c->state == UPDC_NEWER ? "HavenDOS " : c->state == UPDC_SAME ? "Up to date: " :
                         c->state == UPDC_OLDER ? "Older version offered: " :
                         c->state == UPDC_ARCH ? "64-bit only: " : "Other channel: ");
        strncat(g_status, c->version, 20);
        if (c->codename[0]) { strcat(g_status, " \""); strncat(g_status, c->codename, 20); strcat(g_status, "\""); }
        if (c->arch == 64 && HAVENDOS_ARCH_BITS != 64) strcat(g_status, " (64-bit)");
        if (c->arch != 64 && HAVENDOS_ARCH_BITS == 64) strcat(g_status, " (32-bit)");
        if (c->state == UPDC_NEWER) strcat(g_status, " is ready to install");
        strncpy(g_detail, c->source, 40);
        {
            char kb[16]; int v = (int)(c->size / 1024u), k = 0; char r[12]; int j = 0;
            do { r[j++] = (char)('0' + v % 10); v /= 10; } while (v);
            while (j) kb[k++] = r[--j];
            kb[k] = 0;
            strcat(g_detail, "  -  "); strcat(g_detail, kb); strcat(g_detail, " KB  -  ");
        }
        strcat(g_detail, c->signed_ == 1 ? "signed by Tech Haven Studios" :
                         c->signed_ == 0 ? "not signed" : "damaged signature");
        if (c->state == UPDC_CHANNEL) strcpy(g_detail, "It is on a less stable channel than this system follows (update channel).");
        if (c->state == UPDC_ARCH) strcpy(g_detail, "It is the 64-bit kernel, and this processor cannot run 64-bit code.");
        break;
    }
}

static int g_W, g_H;
static uint32_t vga_rgb(const pxui_theme_t *t, uint8_t c) {
    switch (c) {
    case VGA_LIGHT_GREEN: return 0x0046B864u;
    case VGA_YELLOW:      return 0x00C8901Eu;
    case VGA_LIGHT_RED:   return t->danger;
    case VGA_LIGHT_CYAN:  return t->accent;
    case VGA_DARK_GREY:   return t->muted;
    default:              return t->text;
    }
}

/* the buttons, set by render() and read by the loop */
static prect_t b_check, b_update, b_back, b_restart, b_arch;

/* 0.9.19.8, Kyan (card, 22 Dec): 64-bit is offered, never forced. A
   32-bit install on a processor that can run 64-bit gets a button; it
   saves the choice (/boot/arch.inf) and checks again, and Update now
   then installs the 64-bit kernel of the same release. Files, settings,
   /APPS and /FIRMWARE stay -- only /boot/havendos.elf changes, and the
   32-bit kernel is kept for Roll back. */
static int can_offer_64(void) {
    return HAVENDOS_ARCH_BITS != 64 && ver_cpu_has_lm() && !ver_wants_x64() &&
           !(g_checked && g_chk.state == UPDC_NOT_INSTALLED);
}
static pxui_in_t g_in;              /* the loop's input, for the buttons' hover and clicks */
static int g_act;

static void render(void) {
    if (!pxui_begin()) return;
    pxui_hover_hits();
    const pxui_theme_t *t = pxui_theme();
    int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), pad = 16, bh = lh + 16;
    g_W = W; g_H = H;
    px_fill(0, 0, W, H, t->bg);

    /* the heading */
    pxui_text_px(pad, pad, "Updates", 24, 1, t->text, t->bg, W - 2 * pad);
    {
        char s[120];
        strcpy(s, "HavenDOS " HAVENDOS_VER_NUM " \"" HAVENDOS_CODENAME "\"  -  ");
        strcat(s, ver_channel_name(ver_subscription()));
        strcat(s, " channel  -  release key ");
        strcat(s, upd_sig_key_id());
        pxui_text(pad, pad + 34, s, t->muted, t->bg, W - 2 * pad);
    }

    /* the status card */
    int cy = pad + 34 + lh + 14;
    prect_t card = { pad, cy, W - 2 * pad, 2 * lh + bh + 46 };
    pxui_panel(card, t->panel);
    pxui_text_px(card.x + 16, card.y + 14, g_checked ? g_status : "Not checked yet.", 18, 1, t->text, t->panel, card.w - 32);
    pxui_text(card.x + 16, card.y + 18 + 24, g_checked ? g_detail : "Check looks on a USB stick, the EFI partition, a CD, then GitHub.",
              t->muted, t->panel, card.w - 32);
    {
        int x = card.x + 16, y = card.y + card.h - bh - 14;
        const char *l[4] = { "Check for updates", "Update now", "Roll back", "Restart" };
        prect_t *r[4] = { &b_check, &b_update, &b_back, &b_restart };
        for (int i = 0; i < 4; i++) {
            int w = pxui_text_w(l[i]) + 32;
            r[i]->x = x; r[i]->y = y; r[i]->w = w; r[i]->h = bh;
            x += w + 8;
        }
        const pxui_in_t *in = &g_in;
        if (pxui_button(b_check, l[0], 0, !g_busy, in)) g_act = 1;
        if (pxui_button(b_update, l[1], 1, !g_busy && g_checked && g_chk.state == UPDC_NEWER && g_chk.signed_ >= 0, in)) g_act = 2;
        if (pxui_button(b_back, l[2], 0, !g_busy && upd_have_backup(), in)) g_act = 3;
        if (pxui_button(b_restart, l[3], 0, !g_busy && g_done_ok, in)) g_act = 4;
        if (can_offer_64()) {
            const char *s64 = "Switch to 64-bit";
            b_arch.w = pxui_text_w(s64) + 32; b_arch.h = bh; b_arch.y = y;
            b_arch.x = card.x + card.w - 16 - b_arch.w;
            if (pxui_button(b_arch, s64, 0, !g_busy, in)) g_act = 5;
        }
    }

    /* the progress bar and the log */
    int ly = card.y + card.h + 14;
    if (g_pct >= 0) {
        prect_t pr = { pad, ly, W - 2 * pad, 10 };
        pxui_progress(pr, g_pct);
        ly += 22;
    }
    prect_t logr = { pad, ly, W - 2 * pad, H - ly - pad };
    if (logr.h > lh + 16) {
        px_fill(logr.x, logr.y, logr.w, logr.h, t->field);
        int rows = (logr.h - 16) / lh;
        int first = g_nlog - rows; if (first < 0) first = 0;
        for (int i = first, y = logr.y + 8; i < g_nlog; i++, y += lh)
            pxui_text(logr.x + 10, y, g_log[i], vga_rgb(t, g_logc[i]), t->field, logr.w - 20);
        if (!g_nlog)
            pxui_text(logr.x + 10, logr.y + 8, "What the updater does is written here.", t->muted, t->field, logr.w - 20);
    }
    pxui_present();
    pxui_end();
}

/* ── the two jobs ───────────────────────────────────────────────────── */
static int g_want64;                    /* a check after "Switch to 64-bit" */
static int check_fn(void *arg) {
    static upd_check_t c;
    (void)arg;
    upd_check(&c);
    g_chk = c;
    describe();
    g_checked = 1;
    if (g_want64 && c.state == UPDC_NEWER)
        strcpy(g_detail, "Install the update to switch to 64-bit. Files and apps stay.");
    g_want64 = 0;
    g_busy = 0;
    return c.state;
}
static int run_fn(void *arg) {
    int rollback = arg != 0;
    int ok = upd_run_ui(&g_ui, rollback);
    g_pct = -1;
    if (ok) {
        strcpy(g_status, rollback ? "The previous version is back." : "Update complete.");
        strcpy(g_detail, "Restart to run it. The old kernel is kept for Roll back.");
        g_checked = 1;
        notif_push(rollback ? "The previous version is back: restart to run it" : "HavenDOS is updated: restart to run it");
    } else if (!rollback && g_chk.state == UPDC_NEWER) {
        /* v0.9.14: Kyan, 7 Dec: "I can't press update again without
           rebooting". A failed download re-checked straight away, and on
           a line that had just failed the check failed too -- so the
           update looked gone and Update now went grey. The update found
           before is still there: offer it again. The log says what went
           wrong; Check for updates looks afresh. */
        strcpy(g_status, "The download did not finish.");
        strcpy(g_detail, "Nothing was written. Update now tries again; the log below says what happened.");
        g_checked = 1;
        if (g_yes) notif_push("The update did not finish: see Settings > Updates");
    } else if (g_yes) check_fn(0);
    g_done_ok = ok;
    g_busy = 0;
    return ok;
}
static int start_check(void) {
    if (bg_busy(BG_UPDATE)) return 0;
    g_nlog = 0; g_pct = -1; g_done_ok = 0; g_busy = 1;
    if (bg_start(BG_UPDATE, "Checking for updates", check_fn, 0)) return 1;
    g_busy = 0;
    return 0;
}
static int start_run(int rollback, int from_page) {
    if (bg_busy(BG_UPDATE)) return 0;
    g_nlog = 0; g_pct = -1; g_busy = 1; g_col = VGA_WHITE; g_done_ok = 0; g_yes = from_page;
    if (bg_start(BG_UPDATE, rollback ? "Going back a version" : "Updating HavenDOS", run_fn, rollback ? (void *)1 : 0)) return 1;
    g_busy = 0;
    return 0;
}

/* ── the `update` and `rollback` commands ─────────────────────────────
   The same job, followed from the Terminal: its lines, a bar for the
   download, and its questions. The Terminal waits for it; every other
   window works. Closing the Terminal does not stop it. */
extern int  keyboard_getchar(void);
extern void kpoll_sleep_ms(uint32_t ms);
extern int  task_ready(void);
static void term_line(const char *l) {
    const char *p = l; while (*p == ' ') p++;
    int c = !strncmp(p, "OK ", 3) ? VGA_LIGHT_GREEN : !strncmp(p, "ERR", 3) ? VGA_LIGHT_RED :
            !strncmp(p, "WARN", 4) ? VGA_YELLOW : *p == '+' || *p == '|' ? VGA_LIGHT_CYAN : VGA_WHITE;
    vga_set_color((vga_color_t)c, VGA_BLACK);
    vga_puts(l); vga_putchar('\n');
    vga_set_color(VGA_WHITE, VGA_BLACK);
}
static void term_bar(int pct) {
    vga_puts("\r  [");
    for (int i = 0; i < 38; i++) vga_putchar(i * 100 < pct * 38 ? '=' : '-');
    vga_printf("] %d%%  ", pct);
}
static void term_follow(int rollback) {
    char l[160];
    uint32_t at = bg_lines(BG_UPDATE);
    int shown = -1;
    bg_follow_t f = { 0, { 0 } };
    if (!task_ready()) { upd_run_ui(0, rollback); return; }    /* safe mode: here, as it always was */
    if (!start_run(rollback, 0)) {
        vga_printf("Busy: %s. Settings > Updates shows how far it is.\n", bg_title(BG_UPDATE));
        return;
    }
    for (;;) {
        int busy = bg_busy(BG_UPDATE);
        int pct = bg_pct(BG_UPDATE);
        while (bg_next_line(BG_UPDATE, &at, l, sizeof l)) {
            if (shown >= 0) { vga_putchar('\n'); shown = -1; }
            term_line(l);
        }
        if (!busy) break;
        if (pct >= 0 && pct < 100 && pct != shown) { term_bar(pct); shown = pct; }
        const char *q = bg_question(BG_UPDATE);
        if (q) {
            vga_set_color(VGA_YELLOW, VGA_BLACK);
            vga_puts("  "); vga_puts(q); vga_puts(" [Y/N]: ");
            vga_set_color(VGA_WHITE, VGA_BLACK);
            int yes = -1;
            while (yes < 0 && bg_question(BG_UPDATE)) {
                int c = keyboard_getchar();
                if (c == 'y' || c == 'Y') yes = 1;
                else if (c == 'n' || c == 'N' || c == 27 || c == 'q') yes = 0;
                else kpoll_sleep_ms(10);
            }
            vga_puts(yes == 1 ? "Y\n" : "N\n");
            if (yes >= 0) bg_answer(BG_UPDATE, yes);
        }
        if (bg_follow(&f)) {
            vga_puts("\n  The update goes on in the background: Settings > Updates shows how far it is.\n");
            return;
        }
    }
    bg_follow_end(&f);
    if (shown >= 0) vga_putchar('\n');
}
void cmd_update(void)   { term_follow(0); }
void cmd_rollback(void) { term_follow(1); }

/* ── v0.9.20: for Settings > Updates ─────────────────────────────────
   The page draws from updpage_get(). A question of the job's (an update
   that is not signed) is bg_question(BG_UPDATE); the page asks it. */
void updpage_get(updpage_t *p)
{
    p->checked = g_checked; p->busy = g_busy; p->pct = g_pct; p->done = g_done_ok;
    p->status = g_status; p->detail = g_detail;
    p->can_install = !g_busy && !g_done_ok && g_checked && g_chk.state == UPDC_NEWER && g_chk.signed_ >= 0;
    p->can_back = !g_busy && upd_have_backup();
    p->version = g_chk.version;
    p->nlog = g_nlog;
}
const char *updpage_log(int i, uint8_t *col)
{
    if (i < 0 || i >= g_nlog) { *col = VGA_WHITE; return ""; }
    *col = g_logc[i];
    return g_log[i];
}
/* 0.9.20: the "Switch to 64-bit" row of Settings > Updates */
int updpage_can_offer_64(void) { return can_offer_64(); }
int updpage_switch_64(void)
{
    if (bg_busy(BG_UPDATE)) return -1;
    if (!ver_set_arch_pref(64)) return 0;
    g_want64 = 1;
    start_check();
    return 1;
}
int updpage_check(void) { return start_check(); }
int updpage_run(int rollback) { return start_run(rollback, 1); }

void app_updates(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in); memset(&g_in, 0, sizeof g_in);
    if (!pxui_begin()) {
        vga_clear();
        vga_puts("Updates draws in pixels: open it from the desktop,\nor use the `update` command. Press a key.");
        { extern int keyboard_waitchar(void); keyboard_waitchar(); }
        return;
    }
    pxui_end();
    pxui_watch_jobs(1);
    start_check();
    for (;;) {
        const char *q = bg_question(BG_UPDATE);
        if (q) {
            static const char *const b[] = { "Yes", "No" };
            bg_answer(BG_UPDATE, pxui_dialog("Updates", q, b, 2) == 0);
        }
        g_act = 0;
        render();
        int act = g_act;
        memset(&g_in, 0, sizeof g_in);
        if (!act) {
            int k = pxui_wait(&in);
            if (k == 0x1B) break;
            g_in = in;
            if (k == 'c' || k == 'C') act = 1;
            if ((k == 'u' || k == 'U' || k == '\n') && g_checked && g_chk.state == UPDC_NEWER && g_chk.signed_ >= 0) act = 2;
            if (!act) continue;
        }
        if (act == 1) start_check();
        if (act == 2) start_run(0, 1);
        if (act == 3) start_run(1, 1);
        if (act == 4) machine_reset();
        if (act == 5) {
            if (updpage_switch_64()) {
            } else {
                strcpy(g_status, "Could not save the choice.");
                strcpy(g_detail, "/boot/arch.inf would not write. `update arch 64` in the Terminal says more.");
                g_checked = 1;
            }
        }
        memset(&in, 0, sizeof in);
    }
    pxui_watch_jobs(0);
}
