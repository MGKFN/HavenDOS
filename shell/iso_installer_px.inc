/* ================================================================
   shell/iso_installer_px.inc -- the installer in the 0.9.19 look
   (v0.9.19.5). Part of shell/iso_installer.c, which has the disk scan,
   the plans (g_dmode, g_dplan) and the text screens; those stay for a
   screen without pixels and for the Classic look.

   The rules are the text installer's: nothing is chosen for the person,
   every write is shown before it is made, YES is typed out, and what a
   disk's row says comes from the same dry run the install itself does.
   ================================================================ */
#include "../include/pxui.h"
#include "../include/pxgx.h"
#include "../include/pxstage.h"
#include "../include/pxdoc.h"
#include "../include/wm.h"
#include "../include/keys.h"
#include "../include/klog.h"

#define PI_N 5              /* welcome, disk, plan, confirm, install */
extern uint32_t boot_ms(void);

static void pi_fresh(pxui_in_t *in){ memset(in, 0, sizeof *in); in->key = -1; }
static uint32_t pi_bad(void){ return pxui_theme()->hc ? pxui_theme()->text : 0xff453au; }
static uint32_t pi_good(void){ const pxui_theme_t *t = pxui_theme(); return t->hc ? t->text : pxui_theme()->bg > 0x808080u ? 0x1f8a3bu : 0x32d74bu; }
static uint32_t pi_warn(void){ const pxui_theme_t *t = pxui_theme(); return t->hc ? t->text : pxui_theme()->bg > 0x808080u ? 0xb25000u : 0xffb340u; }

static char pi_up(char c){ return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* a page with text to read, which scrolls: 1 the first button, 2 the second */
static int pi_doc(const char *icon, const char *title, const char *sub, int step,
                  const char *text, const char *first, const char *second)
{
    pxui_in_t in; pi_fresh(&in);
    int scroll = 0, k = 0;
    pxui_take_wheel(1);
    while (!k) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) { k = 2; break; }
        prect_t c = stage_page(&s, icon, title, sub, step, step < 0 ? 0 : PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, tw = b.w - fp * 2 - 14;
        int hh = md_draw(text, 0, 0, tw, fp, t->field, 0) + fp * 2, maxs = hh > b.h ? hh - b.h : 0;
        if (in.wheel) scroll -= in.wheel * fp * 4;
        if (in.key == KEY_DOWN) scroll += fp * 2;
        if (in.key == KEY_UP) scroll -= fp * 2;
        if (in.key == KEY_PGDN || in.key == ' ') scroll += b.h - fp * 3;
        if (in.key == KEY_PGUP) scroll -= b.h - fp * 3;
        if (scroll > maxs) scroll = maxs;
        if (scroll < 0) scroll = 0;
        px_round(b.x, b.y, b.w, b.h, 10, t->field, t->bg);
        px_canvas_clip(b.x, b.y + 4, b.x + b.w, b.y + b.h - 4);
        md_draw(text, b.x + fp, b.y + fp - scroll, tw, fp, t->field, 1);
        px_canvas_clip(0, 0, s.W, s.H);
        if (maxs) {
            int th = b.h * b.h / hh; if (th < 30) th = 30;
            px_round(b.x + b.w - 11, b.y + 4 + (b.h - 8 - th) * scroll / maxs, 6, th, 3, t->border, t->field);
        }
        k = stage_buttons(c, first, second, 1, &in);
        stage_show();
        if (!k) stage_wait(&in, 0);
    }
    pxui_take_wheel(0);
    return k;
}

static void pi_nodisk(void);
static int pi_welcome(int ndisks)
{
    int sys = from_system();
    pxui_in_t in; pi_fresh(&in);
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 2;
        prect_t c = stage_page(&s, "install", "Install HavenDOS", "Version " HAVENDOS_VER ", by TechHaven Studios", 0, PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, y = b.y + fp / 2;
        y += stage_wrap(b.x, y, b.w, sys ? "You are running HavenDOS from this computer's disk. It can install itself onto another disk; the one it runs from is left alone."
                                         : "This puts HavenDOS on a disk of this computer. To try it first without installing, restart and choose the first entry of the boot menu: it touches no disk.",
                        fp + 1, t->text, t->bg, 1) + fp + fp / 2;
        static const char *const ic[3] = { "files", "legal", "power" };
        static const char *const nm[3] = { "You choose the disk", "You see what will be written", "Then it restarts into HavenDOS" };
        static const char *const ds[3] = { "Next to Windows or Linux, in free space, or on an empty disk",
                                           "Before anything is, and it waits for your YES", "Installing takes about a minute" };
        int is = px_icon_size(fp * 3);
        for (int i = 0; i < 3; i++) {
            int ico = wm_icon_find(ic[i]), x = b.x;
            if (ico >= 0) { px_icon(x, y, ico, is, t->bg); x += is + fp; }
            px_text(x, y + is / 2 - px_text_h(fp + 1, 1), i == 2 && sys ? "This system keeps running" : nm[i], fp + 1, 1, t->text, t->bg, 0);
            px_text(x, y + is / 2, i == 2 && sys ? "The new disk starts on its own" : ds[i], fp, 0, t->muted, t->bg, b.x + b.w - x);
            y += is + fp;
        }
        char line[80];
        if (ndisks <= 0) {
            const char *nm;
            if (stor_diag(&nm) == STOR_RAID) klog_snprintf(line, sizeof line, "No disk found: HavenDOS can't read %s. Continue shows more.", nm);
            else strcpy(line, "No disk found that HavenDOS can use. Continue shows why.");
        }
        else if (ndisks == 1) klog_snprintf(line, sizeof line, "Found one disk (%s).", inst_disk_bus_name(0));
        else klog_snprintf(line, sizeof line, "Found %d disks.", ndisks);
        px_text(b.x, b.y + b.h - px_text_h(fp, 1), line, fp, 1, ndisks > 0 ? pi_good() : pi_bad(), t->bg, b.w);
        int k = stage_buttons(c, "Continue", sys ? "Close" : "Restart", 1, &in);
        stage_show();
        if (k == 1 && ndisks <= 0) { pi_nodisk(); pi_fresh(&in); continue; }
        if (k) return k;
        stage_wait(&in, 0);
    }
}

/* v0.9.21.8: no disk to install on: which controller this PC has, and what
   can be done. Continue leads here; it was grey and did nothing. */
static void pi_nodisk(void)
{
    static char txt[1100];
    const char *nm; int k = stor_diag(&nm);
    klog_snprintf(txt, sizeof txt,
        "Installing needs a disk that HavenDOS can read, and it found none in this PC.\n\n"
        "# What is in this PC\n- Disk controller: %s\n- %s\n\n"
        "# What you can do\n- %s\n%s%s",
        k ? nm : "none", stor_diag_what(k), stor_diag_todo(k),
        k == STOR_RAID ? "- Or connect another disk that HavenDOS can use, and restart.\n" : "",
        from_system() ? "" : "- To use HavenDOS without installing it, restart and choose the first entry of the boot menu.\n");
    pi_doc("files", "No disk to install on", "Nothing was changed on this PC.", 0, txt, "Back", 0);
}

/* why the chosen disk can't be used */
static void pi_whynot(int i)
{
    static char txt[900];
    int rc = g_dmode[i] == DMODE_SELF ? INSTADD_E_SELF : g_dplan_rc[i];
    const char *esp = g_dmode[i] == DMODE_NOROOM && rc == INSTADD_E_ESP ? esp_strerror(g_dplan[i].esp_rc) : 0;
    if (g_dmode[i] == DMODE_SMALL)
        strcpy(txt, "# Why\n- This disk is too small. HavenDOS needs 15 MB.\n\n# What you can do\n- Use another disk.\n");
    else
        klog_snprintf(txt, sizeof txt, "# Why\n- %c%s.\n%s%s%s\n# What you can do\n- %s\n",
                      pi_up(havendos_install_add_strerror(rc)[0]), havendos_install_add_strerror(rc) + 1,
                      esp ? "- " : "", esp ? esp : "", esp ? "\n" : "", havendos_install_add_todo(rc));
    char ti[48]; klog_snprintf(ti, sizeof ti, "Disk %d can't be used", i);
    if (g_dmode[i] == DMODE_WIPE) strcpy(ti, "Installing beside isn't possible");
    pi_doc("files", ti, "Nothing was written to this disk.", 1, txt, "Back", 0);
}

/* what this disk's row says, and in which colour (0 good, 1 warn, 2 no) */
static int pi_note(int i, char *o, int cap)
{
    char sz[16];
    gpt_gap_t gg[8];
    switch (g_dmode[i]) {
    case DMODE_ADD:
        mb_or_gb(g_dplan[i].part_sectors, sz);
        if (havendos_install_gaps(i, gg, 8) > 1) klog_snprintf(o, cap, "Everything on it stays. You choose the free space next.");
        else klog_snprintf(o, cap, "Everything on it stays. HavenDOS uses %s of free space.", sz);
        return 0;
    case DMODE_WIPE:
        if (!g_dmbr[i]) klog_snprintf(o, cap, "Has no partitions. The whole disk is ERASED and used.");
        else if (g_dplan_rc[i] == INSTADD_E_ALREADY) klog_snprintf(o, cap, "HavenDOS is on it. Installing again ERASES the whole disk.");
        else klog_snprintf(o, cap, "Can only be ERASED: %s.", havendos_install_add_shortstr(g_dplan_rc[i]));
        return 1;
    case DMODE_PREVIEW: klog_snprintf(o, cap, "Preview only: HavenDOS cannot write to this disk."); return 1;
    case DMODE_DONE:    klog_snprintf(o, cap, "HavenDOS is already installed on it."); return 0;
    case DMODE_SELF:    klog_snprintf(o, cap, "HavenDOS is running from this disk."); return 2;
    case DMODE_SMALL:   klog_snprintf(o, cap, "Too small: HavenDOS needs 15 MB."); return 2;
    }
    klog_snprintf(o, cap, "%s", havendos_install_add_strerror(g_dplan_rc[i]));
    return 2;
}

/* one row of a list of cards; 1 when it was clicked */
static int pi_row(prect_t r, int on, const char *a, const char *b2, const char *right, uint32_t cb, const pxui_in_t *in)
{
    const pxui_theme_t *t = pxui_theme();
    int fp = t->px, hot = pxui_hit(r, in);
    uint32_t bg = on ? t->raised : hot ? t->panel : t->field;
    px_round(r.x, r.y, r.w, r.h, 10, on ? t->accent : t->border, t->bg);
    px_round(r.x + 1 + on, r.y + 1 + on, r.w - 2 - 2 * on, r.h - 2 - 2 * on, 9, bg, on ? t->accent : t->border);
    int d = fp + 2, cx = r.x + fp, cy = r.y + (r.h - d) / 2;
    px_round(cx, cy, d, d, d / 2, on ? t->accent : t->border, bg);
    px_round(cx + 2, cy + 2, d - 4, d - 4, d / 2 - 2, on ? t->on_accent : t->field, on ? t->accent : t->border);
    int x = cx + d + fp, h1 = px_text_h(fp + 1, 1), h2 = px_text_h(fp, 0), y = r.y + (r.h - h1 - h2) / 2;
    int rw = right ? px_text_w(right, fp + 1, 1) : 0;
    px_text(x, y, a, fp + 1, 1, t->text, bg, r.x + r.w - x - rw - 2 * fp);
    if (right) px_text(r.x + r.w - rw - fp, y, right, fp + 1, 1, t->text, bg, 0);
    px_text(x, y + h1, b2, fp, 0, cb, bg, r.x + r.w - x - fp);
    return hot && in->released;
}

static void pi_already(int drive)
{
    static char txt[900];
    if (g_dplan[drive].mbr) {
        pi_doc("install", "Already installed", "This disk has HavenDOS on it.", 1, S_ALREADY_MBR, "Back", 0);
        return;
    }
    klog_snprintf(txt, sizeof txt,
        "HavenDOS is already on disk %d, and nothing is wrong with it. The free space this installer would have used is now the HavenDOS partition.\n\n"
        "# What you can do\n"
        "- To use it: shut down, take the install stick out and start from the disk.\n"
        "- To upgrade it: start it and run Updates.\n"
        "- To start over: remove HavenDOS from the other system, or delete only the partition named HAVENDOS there, and come back.\n\n"
        "A second copy on the same disk is refused on purpose: with two partitions named HAVENDOS the boot menu would start whichever it found first.\n", drive);
    pi_doc("install", "Already installed", "This disk has HavenDOS on it.", 1, txt, "Back", 0);
}

/* the disks: the number of the one chosen, or -1 */
static int pi_pick(int ndisks)
{
    static int sel, top;
    pxui_in_t in; pi_fresh(&in);
    if (sel >= ndisks) sel = 0;
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return -1;
        prect_t c = stage_page(&s, "files", "Choose the disk", "Where HavenDOS goes. Nothing is written yet.", 1, PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        const char *rn; int raid = stor_diag(&rn) == STOR_RAID;     /* a disk may be missing here */
        int fp = s.fp, rh = fp * 4, gap = 8, foot = fp * (raid ? 7 : 5), clicked = 0;
        int rows = (b.h - foot + gap) / (rh + gap); if (rows < 1) rows = 1;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = top; i < ndisks && i < top + rows; i++) {
            char a[64], n[128], sz[16];
            prect_t r = { b.x, b.y + (i - top) * (rh + gap), b.w, rh };
            int lvl = pi_note(i, n, sizeof n);
            mb_or_gb(disk_sectors(i), sz);
            klog_snprintf(a, sizeof a, "Disk %d, %s", i, blk_bus_name(i));
            if (pi_row(r, i == sel, a, n, sz, lvl == 0 ? pi_good() : lvl == 1 ? pi_warn() : t->muted, &in)) { sel = i; clicked = 1; }
        }
        if (clicked) { int dbl = in.dbl; pi_fresh(&in); if (!dbl) { stage_show(); continue; } in.key = '\n'; }
        int y = b.y + rows * (rh + gap) + 2;
        if (ndisks > rows) {
            char m[48]; klog_snprintf(m, sizeof m, "Disk %d of %d. Up and Down show the others.", sel + 1, ndisks);
            px_text(b.x, y, m, fp, 0, t->muted, t->bg, b.w); y += px_text_h(fp, 0) + 2;
        }
        /* why this one cannot be used, and what would change that */
        int m = g_dmode[sel], ok = m == DMODE_ADD || m == DMODE_WIPE || m == DMODE_PREVIEW || m == DMODE_DONE;
        if (raid) {
            char l[96]; klog_snprintf(l, sizeof l, "Disks behind %s aren't in this list: HavenDOS can't read them.", rn);
            px_text(b.x, b.y + b.h - px_text_h(fp, 0), l, fp, 0, pi_warn(), t->bg, b.w);
        }
        const char *why = 0;
        if (!ok) why = "This disk can't be used. Continue shows why.";
        else if (g_dmbr[sel] && m != DMODE_DONE) why = "The next page asks whether to keep what is on it.";
        else if (m == DMODE_ADD) why = "The next page shows exactly what would be written.";
        else if (m == DMODE_WIPE) why = "Everything on this disk would be lost. The next page asks first.";
        if (why) stage_wrap(b.x, y, b.w, why, fp, !ok ? pi_warn() : t->muted, t->bg, 1);
        int k = stage_buttons(c, "Continue", "Back", 1, &in);
        stage_show();
        if (k == 2) return -1;
        if (k == 1) {
            if (!ok) { pi_whynot(sel); pi_fresh(&in); continue; }
            if (m == DMODE_DONE) { pi_already(sel); pi_fresh(&in); continue; }
            return sel;
        }
        stage_wait(&in, 0);
        if (in.key == KEY_UP && sel) sel--;
        if (in.key == KEY_DOWN && sel < ndisks - 1) sel++;
    }
}

/* more than one free space: which. 1 chosen (the plan is made again), 0 back */
static int pi_gap(int drive)
{
    gpt_gap_t g[8];
    static gpt_part_t parts[GPT_MAX_PARTS];
    int n = havendos_install_gaps(drive, g, 8), sel = 0;
    if (n <= 1) return 1;
    int np = disk_parts(drive, parts, GPT_MAX_PARTS);
    if (np < 0) np = 0;
    for (int i = 1; i < n; i++) if (g[i].sectors < g[sel].sectors) sel = i;      /* the smallest, as before */
    pxui_in_t in; pi_fresh(&in);
    int top = 0;
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 0;
        prect_t c = stage_page(&s, "files", "Choose the free space", "This disk has more than one. Pick the one you made for HavenDOS.", 1, PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, rh = fp * 4, gap = 8, rows = (b.h - fp * 3 + gap) / (rh + gap), clicked = 0;
        if (rows < 1) rows = 1;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = top; i < n && i < top + rows; i++) {
            char a[40], l[140], sz[16];
            prect_t r = { b.x, b.y + (i - top) * (rh + gap), b.w, rh };
            mb_or_gb(g[i].first_lba, sz);
            klog_snprintf(a, sizeof a, "Free space at %s", sz);
            klog_snprintf(l, sizeof l, "Between %s and %s", part_beside(parts, np, g[i].first_lba, 1), part_beside(parts, np, g[i].last_lba + 1, 0));
            mb_or_gb(g[i].sectors, sz);
            if (pi_row(r, i == sel, a, l, sz, t->muted, &in)) { sel = i; clicked = 1; }
        }
        if (clicked) { pi_fresh(&in); stage_show(); continue; }
        {
            char sz[16], l[96];
            uint64_t use = g[sel].sectors; if (use > INSTADD_MAX_SECTORS) use = INSTADD_MAX_SECTORS;
            mb_or_gb(use, sz);
            klog_snprintf(l, sizeof l, "HavenDOS would use about %s of it; the rest stays free.", sz);
            px_text(b.x, b.y + b.h - px_text_h(fp, 0), l, fp, 0, pi_good(), t->bg, b.w);
        }
        int k = stage_buttons(c, "Continue", "Back", 1, &in);
        stage_show();
        if (k == 2) return 0;
        if (k == 1) {
            havendos_install_set_gap(g[sel].first_lba);
            g_dplan_rc[drive] = havendos_install_additive(drive, 1, &g_dplan[drive], 0);
            return 1;
        }
        stage_wait(&in, 0);
        if (in.key == KEY_UP && sel) sel--;
        if (in.key == KEY_DOWN && sel < n - 1) sel++;
    }
}

/* v0.9.21.8: a disk with old-style (MBR) partitions: keep them, or erase it?
   1 beside, 2 erase, 0 back. It never starts on erasing, and when beside isn't
   possible Continue says why instead of doing the other thing. */
static int pi_how(int drive)
{
    int can = g_dmode[drive] == DMODE_ADD, sel = 0;
    char sub[64], sz[16], l1[120];
    pxui_in_t in; pi_fresh(&in);
    mb_or_gb(disk_sectors(drive), sz);
    klog_snprintf(sub, sizeof sub, "Disk %d, %s, %s", drive, blk_bus_name(drive), sz);
    mb_or_gb(g_dplan[drive].part_sectors, sz);
    if (can) klog_snprintf(l1, sizeof l1, "Every partition stays as it is. HavenDOS uses %s.", sz);
    else klog_snprintf(l1, sizeof l1, "Not possible: %s. Continue shows more.", havendos_install_add_shortstr(g_dplan_rc[drive]));
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 0;
        prect_t c = stage_page(&s, "files", "Keep what is on this disk?", sub, 1, PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, rh = fp * 5, clicked = 0, y = b.y;
        prect_t r1 = { b.x, y, b.w, rh }, r2 = { b.x, y + rh + 10, b.w, rh };
        if (pi_row(r1, sel == 0, "Keep everything, install in the free space", l1, 0, can ? pi_good() : pi_warn(), &in)) { sel = 0; clicked = 1; }
        if (pi_row(r2, sel == 1, "Erase the whole disk", g_dplan[drive].mbr_windows ? "Windows and every file on this disk are lost for good."
                                                                                   : "Every partition and every file on it are lost for good.", 0, pi_bad(), &in)) { sel = 1; clicked = 1; }
        if (clicked) { pi_fresh(&in); stage_show(); continue; }
        stage_wrap(b.x, r2.y + rh + fp, b.w, sel ? "The next page asks once more before anything is erased." : can ? "The next page shows exactly what would be written." : "Nothing is written to this disk.",
                   fp, t->muted, t->bg, 1);
        int k = stage_buttons(c, "Continue", "Back", 1, &in);
        stage_show();
        if (k == 2) return 0;
        if (k == 1) {
            if (sel) return 2;
            if (can) return 1;
            pi_whynot(drive); pi_fresh(&in); continue;
        }
        stage_wait(&in, 0);
        if (in.key == KEY_UP) sel = 0;
        if (in.key == KEY_DOWN) sel = 1;
    }
}

/* the plan of an install beside what is there, in the numbers of the dry
   run: 1 go on, 0 back */
static int pi_plan(int drive, int writable)
{
    const inst_add_t *pl = &g_dplan[drive];
    static char t[2600]; char l[260], a[16], z[16], sz[16];
    t[0] = 0;
#define PUT(...) do { klog_snprintf(l, sizeof l, __VA_ARGS__); strcat(t, l); } while (0)
    if (!writable) PUT("This is a preview only: HavenDOS cannot write to this disk yet, so nothing below will happen.\n\n");
    PUT("Disk %d (%s) keeps its partition table and every partition on it.\n\n", drive, blk_bus_name(drive));
    if (pl->mbr) {
        static gpt_part_t parts[4];
        int n = disk_parts(drive, parts, 4);
        if (pl->mbr_windows) {                  /* first: the page scrolls */
            PUT("# Before you go on\n");
            PUT("- Did you use Shut down in Windows? Go back, start Windows once more and choose Restart, then come here again. After Shut down, Windows may not have saved everything to the disk.\n\n");
        }
        PUT("# These stay exactly as they are\n");
        for (int i = 0; i < n; i++) PUT("- %c%s\n", pi_up(parts[i].name[0]), parts[i].name + 1);
        PUT("\n");
    }
    PUT("# A new partition, in free space\n");
    mb_or_gb(pl->part_sectors, sz); lba_str(pl->part_first, a); lba_str(pl->part_last, z);
    PUT("- %s, FAT%d, named HAVENDOS\n", sz, pl->fs_type == 32 ? 32 : 16);
    PUT("- sectors %s to %s\n", a, z);
    if (pl->mbr) {
        PUT("- hidden from Windows, which gives it no drive letter\n\n");
        PUT("# Outside the new partition\n");
        PUT("- sector 0: the start code and one entry in the partition table\n");
        PUT("- sectors %d to %d: the boot loader, in unused space before the first partition\n", (int)pl->area_first, (int)pl->area_last);
        PUT("- no other sector is touched\n\n");
        PUT("# How the computer starts afterwards\n");
        if (pl->mbr_starts) {
            const char *w = pl->mbr_windows ? "Windows" : "the system that was here before";
            PUT("- with a menu: HavenDOS, or %s\n", w);
            if (pl->mbr_windows) PUT("- if you choose nothing, Windows starts after 8 seconds\n");
            PUT("- the way it starts now is saved, and comes back when you remove HavenDOS\n");
        } else PUT("- only in the BIOS's Legacy (CSM) mode. A PC without that mode can't start HavenDOS from this disk\n");
        goto show;
    }
    PUT("\n");
    if (pl->esp_new_sectors) {
        mb_or_gb(pl->esp_new_sectors, sz);
        PUT("# An EFI partition, because this disk has none\n");
        PUT("- %s at the start of the free space; HavenDOS goes after it\n", sz);
        PUT("- it lets the computer start without another system's loader\n");
        if (pl->disk_has_linux) PUT("- Linux is on this disk; its partitions are not touched\n");
        PUT("\n");
    }
    PUT("# Files added to the EFI partition\n");
    PUT("- /EFI/HAVENDOS/grubx64.efi and grub.cfg\n");
    PUT("- /EFI/BOOT/BOOTX64.EFI\n");
    if (pl->esp.has_fallback && pl->esp.fallback_is_ours) PUT("- the BOOTX64.EFI there now is HavenDOS's own and is replaced\n");
    else if (pl->esp.already_saved) PUT("- the BOOTX64.EFI there now is already saved as %s\n", pl->esp.backup_name);
    else if (pl->esp.has_fallback) PUT("- the BOOTX64.EFI there now is copied to %s first, and only replaced once that copy is checked\n", pl->esp.backup_name);
    if (pl->esp.has_microsoft) PUT("- Windows' own boot files are not written to; the boot menu offers Windows and HavenDOS\n");
    PUT("\n# Outside the new partition%s\n", pl->esp_new_sectors ? "s" : "");
    PUT("Four sectors of the partition table are written: ");
    for (int i = 0; i < pl->n_outside && i < 4; i++) { lba_str(pl->outside[i], a); PUT("%s%s", i ? ", " : "", a); }
    PUT(". No other sector is touched.\n");
show:;
#undef PUT
    int k = pi_doc("legal", writable ? "What will be written" : "What would be written", "Nothing has been written yet.", 2, t,
                   writable ? "Continue" : "Back", writable ? "Back" : 0);
    return writable && k == 1;
}

/* YES typed out: 1 */
static int pi_confirm(int drive, int wipe)
{
    char conf[8] = ""; int ci = 0, told = 0;
    pxui_in_t in; pi_fresh(&in);
    char sub[64], sz[16];
    const inst_add_t *pl = &g_dplan[drive];
    mb_or_gb(disk_sectors(drive), sz);
    klog_snprintf(sub, sizeof sub, "Disk %d, %s, %s", drive, blk_bus_name(drive), sz);
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 0;
        prect_t c = stage_page(&s, "install", wipe ? "Erase this disk?" : "Install beside what is there?", sub, 3, PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, y = b.y + fp / 2;
        static const char *const keep[4] = { "Nothing is deleted.", "No partition is moved, resized or formatted.",
                                             "No file on the EFI partition is replaced without a checked copy.", "This is still a write to a disk with your data: have a backup." };
        char w3[96];
        uint32_t ps = g_dblank[drive] ? havendos_blankdisk_sectors(disk_sectors(drive)) : havendos_wholedisk_sectors(disk_sectors(drive));
        mb_or_gb(ps, sz);
        klog_snprintf(w3, sizeof w3, "One FAT%d partition of %s with HavenDOS, and %s.", instadd_fs_for(ps) == 32 ? 32 : 16, sz,
                      g_dblank[drive] ? "boot loaders for UEFI and BIOS" : "its boot loader");
        const char *wl[4] = { "EVERYTHING on this disk is erased, for good.", "Every partition and every file on it is gone afterwards.", w3, "Is this the right disk? Check its size above." };
        for (int i = 0; i < 4; i++) {
            uint32_t col = wipe ? (i < 2 ? pi_bad() : t->text) : (i < 3 ? pi_good() : pi_warn());
            int d = fp / 2;
            px_round(b.x + 2, y + (px_text_h(fp + 1, 0) - d) / 2, d, d, d / 2, col, t->bg);
            y += stage_wrap(b.x + fp + 6, y, b.w - fp - 6, wipe ? wl[i] : i == 2 && pl->mbr ? pl->mbr_windows ? "The way Windows starts now is saved, and stays in the menu." : "The way this disk starts now is saved." : keep[i], fp + 1, wipe && i < 2 ? pi_bad() : t->text, t->bg, 1) + fp / 2;
        }
        y += fp;
        px_text(b.x, y, told ? "Type the word YES here first, with the keyboard" : "Type YES to go on", fp, told, told ? pi_warn() : t->muted, t->bg, 0);
        y += px_text_h(fp, 0) + 4;
        int h = px_text_h(fp + 1, 1) + 16;
        px_round(b.x - 1, y - 1, fp * 14 + 2, h + 2, 10, t->accent, t->bg);
        px_round(b.x, y, fp * 14, h, 9, t->field, t->accent);
        int cx = b.x + 12 + px_text(b.x + 12, y + 8, conf, fp + 1, 1, t->text, t->field, 0);
        px_fill(cx + 1, y + 7, 2, h - 14, t->accent);
        int yes = !strcmp(conf, "YES");
        int k = stage_buttons(c, wipe ? "Erase and install" : "Install", "Back", 1, &in);
        stage_show();
        if (k == 2) return 0;
        if (k == 1 && yes) return 1;
        if (k == 1) { told = 1; pi_fresh(&in); continue; }
        stage_wait(&in, 0);
        int q = in.key;
        if ((q == '\b' || q == 127) && ci) conf[--ci] = 0;
        else if (ci < 7) {
            if (q >= 'a' && q <= 'z') q -= 32;
            if (q >= 'A' && q <= 'Z') { conf[ci++] = (char)q; conf[ci] = 0; }
        }
    }
}

static int g_pi_drive;
static void pi_progress(int step, int total, const char *msg)
{
    stage_t s; prect_t b;
    if (!stage_frame(&s)) return;
    char sub[64]; klog_snprintf(sub, sizeof sub, "Onto disk %d (%s). Leave the computer on.", g_pi_drive, blk_bus_name(g_pi_drive));
    stage_page(&s, "install", "Installing HavenDOS", sub, 4, PI_N, &b);
    const pxui_theme_t *t = pxui_theme();
    int fp = s.fp, pc = total > 0 ? step * 100 / total : 0;
    char n[8]; if (pc > 100) pc = 100;
    klog_snprintf(n, sizeof n, "%d%%", pc);
    stage_ctext(b.x + b.w / 2, b.y + b.h / 2 - fp * 6, n, 48, 1, t->text, t->bg, 0);
    prect_t p = { b.x + b.w / 10, b.y + b.h / 2, b.w * 8 / 10, 10 };
    pxui_progress(p, pc);
    stage_ctext(b.x + b.w / 2, p.y + fp * 2, msg ? msg : "", fp + 1, 0, t->muted, t->bg, b.w);
    stage_show();
}

static void pi_done(void)
{
    int sys = from_system();
    uint32_t t0 = boot_ms();
    pxui_in_t in; pi_fresh(&in);
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) break;
        int left = 10 - (int)((boot_ms() - t0) / 1000u);
        prect_t c = stage_page(&s, "install", "HavenDOS is installed", "Version " HAVENDOS_VER, 4, PI_N, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, r = fp * 3, cx = b.x + b.w / 2, cy = b.y + b.h / 2 - fp * 4;
        px_round(cx - r, cy - r, 2 * r, 2 * r, r, 0x30b158, t->bg);
        px_line(cx - r * 45 / 100, cy + 2, cx - r / 8, cy + r / 3, 5, 0xffffff, 0x30b158);
        px_line(cx - r / 8, cy + r / 3, cx + r / 2, cy - r / 3, 5, 0xffffff, 0x30b158);
        stage_ctext(cx, cy + r + fp + 4, sys ? "The new disk starts on its own." : "Take the install stick or disc out now.", fp + 4, 1, t->text, t->bg, b.w);
        char l[64];
        if (sys) strcpy(l, "This system keeps running from the disk it was on.");
        else klog_snprintf(l, sizeof l, "The computer restarts in %d second%s.", left, left == 1 ? "" : "s");
        stage_ctext(cx, cy + r + fp * 3 + 8, l, fp + 1, 0, t->muted, t->bg, b.w);
        int k = stage_buttons(c, sys ? "Close" : "Restart now", 0, 1, &in);
        stage_show();
        if (k == 1 || (!sys && left <= 0)) break;
        stage_wait(&in, sys ? 0 : 250);
    }
    if (!sys) machine_reset();
}

static void pi_failed(const char *why, const char *more, const char *beside)
{
    static char t[700];
    klog_snprintf(t, sizeof t, "%s\n%s\n\n# What this means\n- %s\n- The Boot Log has the details: start the live desktop to read it.\n",
                  why, more ? more : "",
                  beside ? beside : "The disk may be half written. Installing again starts from the beginning.");
    pi_doc("install", "The installation failed", "Nothing more is written.", 4, t, "Back to the disks", 0);
}

/* 0: no pixels, the text installer runs. The answer to "Close" is a return. */
static int wizard_px(void)
{
    if (!stage_open()) return 0;
    int ndisks = disk_scan();
    plan_disks();
    for (;;) {
        if (pi_welcome(ndisks) == 2) {
            if (from_system()) { havendos_install_image_release(); break; }
            machine_reset();
        }
        int drive;
        while ((drive = pi_pick(ndisks)) >= 0) {
            g_pi_drive = drive;
            if (g_dmode[drive] == DMODE_PREVIEW) { pi_plan(drive, 0); continue; }
            int how = g_dmode[drive] == DMODE_ADD ? 1 : 2;
            if (g_dmbr[drive] && !(how = pi_how(drive))) continue;
            if (how == 1) {
                inst_add_t rep;
                havendos_install_set_gap(0);
                g_dplan_rc[drive] = havendos_install_additive(drive, 1, &g_dplan[drive], 0);
                if (!pi_gap(drive) || g_dplan_rc[drive] != INSTADD_OK) continue;
                if (!pi_plan(drive, 1) || !pi_confirm(drive, 0)) continue;
                pi_progress(0, 8, "Preparing");
                int ret = havendos_install_additive(drive, 0, &rep, pi_progress);
                plan_disks();
                if (ret != INSTADD_OK) {
                    pi_failed(havendos_install_add_strerror(ret), ret == INSTADD_E_ESP ? esp_strerror(rep.esp_rc) : 0, beside_failed(ret));
                    continue;
                }
            } else {
                if (!pi_confirm(drive, 1)) continue;
                pi_progress(0, 8, "Preparing");
                int ret = havendos_install_to_drive(drive, pi_progress);
                if (ret) { pi_failed(install_why(ret), 0, 0); plan_disks(); continue; }
                plan_disks();
            }
            pi_done();
            break;
        }
        if (drive >= 0 && from_system()) break;
    }
    stage_close();
    return 1;
}
