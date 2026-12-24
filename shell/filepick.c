/* shell/filepick.c -- v0.9.20.2: the Open and Save As window.

   An app from the App Library reaches only its own folder. When it wants
   a document, HavenDOS asks: this window, drawn by the system over the
   app's, shows Home, this computer and the memory stick, and the app gets
   the one file that was picked (shell/nativeapp.c keeps the list of those
   and refuses every other path).

   file_pick() works inside a canvas that is begun, like pxui_dialog(),
   and returns when the person has chosen: 1 with the path, or 0. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/pxui.h"
#include "../include/keys.h"
#include "../include/wm.h"
#include "../include/filepick.h"

extern void *kmalloc(size_t size);
extern void  kfree(void *p);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern int   vfs_is_dir(const char *name);
extern int   vfs_exists(const char *name);
extern int   vfs_mkdir(const char *name);
extern const char *current_username(void);
extern int   usbv_present(void);
extern int   usbv_writable(void);
extern uint32_t get_ticks(void);

#define FP_MAX  256
#define FP_NAME 128
#define FP_DIR  200

typedef struct { char name[FP_NAME]; uint32_t size; int dir; } ent_t;
/* one window at a time asks; its list is made when it opens */
int fp_open;                                       /* the window is up; the test harnesses look here */
static struct { ent_t *e; int n; const char *exts; } g;

static char up(char c){ return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int cmp(const char *a, const char *b)
{
    while (*a && up(*a) == up(*b)) { a++; b++; }
    return (uint8_t)up(*a) - (uint8_t)up(*b);
}
/* does the name end in one of "docx txt"? No list: every file does */
int file_pick_ext(const char *name, const char *exts)
{
    const char *dot = 0;
    if (!exts || !exts[0]) return 1;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p + 1;
    if (!dot) return 0;
    for (const char *p = exts; *p; ) {
        int n = 0;
        while (dot[n] && p[n] && p[n] != ' ' && up(p[n]) == up(dot[n])) n++;
        if (!dot[n] && (!p[n] || p[n] == ' ')) return 1;
        while (*p && *p != ' ') p++;
        while (*p == ' ') p++;
    }
    return 0;
}
static void add_cb(const char *name, int is_dir, uint32_t size)
{
    if (g.n >= FP_MAX || name[0] == '.' || (!is_dir && !file_pick_ext(name, g.exts))) return;
    ent_t *e = &g.e[g.n];
    strncpy(e->name, name, FP_NAME - 1); e->name[FP_NAME - 1] = 0;
    e->size = size; e->dir = is_dir;
    int i = g.n++;                      /* folders first, then by name */
    ent_t t = *e;
    while (i > 0 && (t.dir != g.e[i - 1].dir ? t.dir : cmp(t.name, g.e[i - 1].name) < 0)) { g.e[i] = g.e[i - 1]; i--; }
    g.e[i] = t;
}
static int join(char *o, int cap, const char *dir, const char *name)
{
    if ((int)strlen(dir) + (int)strlen(name) + 2 > cap) return 0;
    strcpy(o, dir);
    if (o[0]) strcat(o, "/");
    strcat(o, name);
    return 1;
}
static void parent(char *d)
{
    int l = (int)strlen(d);
    while (l > 0 && d[l - 1] != '/') l--;
    if (l > 0) l--;
    d[l] = 0;
}
static void home(char *d)
{
    strcpy(d, "HOME/"); strncat(d, current_username(), 40);
    if (!vfs_is_dir(d)) d[0] = 0;
}
static int is_usb(const char *d){ if (*d == '/') d++; return up(d[0]) == 'U' && up(d[1]) == 'S' && up(d[2]) == 'B' && (!d[3] || d[3] == '/'); }

/* A name a FAT disk takes, and one that stays in this folder. The dots at
   its end would be dropped by Windows, so they are refused too. */
int file_pick_name_ok(const char *s)
{
    int n = (int)strlen(s);
    if (n < 1 || n > 120 || s[n - 1] == '.' || s[n - 1] == ' ' || s[0] == ' ' || s[0] == '.') return 0;
    for (; *s; s++) if ((uint8_t)*s < 32 || (uint8_t)*s > 126 || strchr("\\/:*?\"<>|", *s)) return 0;
    return 1;
}

static int row_icon(const ent_t *e)
{
    return wm_icon_find(e->dir ? "_folder" : file_pick_ext(e->name, "txt md csv") ? "edit" :
                        file_pick_ext(e->name, "png jpg jpeg bmp gif") ? "images" : "_file");
}
static void size_text(uint32_t v, char *o)
{
    if (v < 1024) { utoa(v, o, 10); strcat(o, " B"); return; }
    if (v < 1024u * 1024u) { utoa((v + 512) / 1024, o, 10); strcat(o, " KB"); return; }
    utoa(v / (1024u * 1024u), o, 10); strcat(o, " MB");
}

/* The folder it opens in: the one of `path` when that has one, else the
   last one used, else Home. For saving, path's name is the suggestion. */
int file_pick(int save, const char *title, const char *exts, char *path, int cap)
{
    static char last[FP_DIR];
    char dir[FP_DIR], name[FP_NAME] = "", full[FP_DIR + FP_NAME];
    int was = px_canvas_active(), r = -1, reload = 1, sel = -1, top = 0, focus = save, has_usb = 0, press = 0;
    uint32_t looked = 0;
    const char *msg = "";
    if (fp_open || cap < 8) return 0;
    if (!was && !pxui_begin()) return 0;
    if (!(g.e = (ent_t *)kmalloc(sizeof(ent_t) * FP_MAX))) { if (!was) pxui_end(); return 0; }
    fp_open = 1; g.exts = exts;

    dir[0] = 0;
    if ((int)strlen(path) < FP_DIR) strcpy(dir, path);
    { const char *b = path; for (const char *p = path; *p; p++) if (*p == '/') b = p + 1;
      strncpy(name, save ? b : "", FP_NAME - 1);
      int had = b != path;
      parent(dir);
      if (!had || (dir[0] && !vfs_is_dir(dir))) { strcpy(dir, last); if (!dir[0] || !vfs_is_dir(dir)) home(dir); } }

    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    while (r < 0) {
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, lh = pxui_line_h(), rh = lh + 10;
        if (get_ticks() - looked > 200u || !looked) {        /* a stick may come or go meanwhile */
            int u = usbv_present();
            if (u != has_usb && !u && is_usb(dir)) { home(dir); reload = 1; }
            has_usb = u; looked = get_ticks() | 1;
        }
        if (reload) { g.n = 0; vfs_list_dir(dir, add_cb); sel = -1; top = 0; reload = 0; }

        int w = W - 40 > fp * 52 ? fp * 52 : W - 16, h = H - 40 > fp * 34 ? fp * 34 : H - 12;
        int x = (W - w) / 2, y = (H - h) / 2, pad = 16, sb = fp * 10;
        if (sb > w / 3) sb = w / 3;
        px_round(x - 1, y - 1, w + 2, h + 2, t->rad + 1, t->border, t->bg);
        px_round(x, y, w, h, t->rad, t->bg, t->border);
        px_text(x + pad, y + 12, title, fp + 3, 1, t->text, t->bg, w - 2 * pad);

        int by = y + 20 + lh + 8, foot = save ? 2 * rh + 30 : rh + 24, bh = y + h - foot - by;
        /* places */
        struct { const char *label, *icon; char p[64]; } pl[3]; int npl = 0;
        pl[npl].label = "Home"; pl[npl].icon = "_user"; home(pl[npl].p); npl++;
        pl[npl].label = "This computer"; pl[npl].icon = "_hdd"; pl[npl].p[0] = 0; npl++;
        /* bus-label-ok: the folder /USB, a path */
        if (has_usb) { pl[npl].label = "Memory stick"; pl[npl].icon = "_usbdrive"; strcpy(pl[npl].p, "/USB"); npl++; }
        int here = -1;                                  /* the place this folder is in */
        for (int i = 0; i < npl; i++) if (pl[i].p[0] && !strncmp(dir, pl[i].p, strlen(pl[i].p))) { here = i; break; }
        if (here < 0) here = 1;
        int isz = px_icon_size(lh + 2);
        for (int i = 0; i < npl; i++) {
            prect_t q = { x + 10, by + i * (rh + 2), sb - 14, rh };
            uint32_t b = i == here ? t->raised : pxui_hit(q, &in) ? t->panel : t->bg;
            if (b != t->bg) px_round(q.x, q.y, q.w, q.h, t->rad, b, t->bg);
            px_icon(q.x + 6, q.y + (rh - isz) / 2, wm_icon_find(pl[i].icon), isz, b);
            px_text(q.x + 12 + isz, q.y + (rh - lh) / 2, pl[i].label, fp, i == here, t->text, b, q.w - isz - 16);
            if (in.released && pxui_hit(q, &in)) { strcpy(dir, pl[i].p); reload = 1; msg = ""; }
        }
        /* where this is, and the way up */
        int lx = x + sb + 4, lw = w - sb - pad - 4;
        prect_t ub = { lx, by, rh, rh };
        uint32_t ubg = dir[0] && pxui_hit(ub, &in) ? t->raised : t->bg, uc = dir[0] ? t->text : t->border;
        px_round(ub.x, ub.y, rh, rh, rh / 2, ubg, t->bg);
        px_line(ub.x + rh / 2 + 2, by + rh / 2 - 5, ub.x + rh / 2 - 3, by + rh / 2, 2, uc, ubg);
        px_line(ub.x + rh / 2 - 3, by + rh / 2, ub.x + rh / 2 + 2, by + rh / 2 + 5, 2, uc, ubg);
        int go_up = dir[0] && ((in.released && pxui_hit(ub, &in)) || (!save && in.key == '\b'));
        px_text(lx + rh + 6, by + (rh - lh) / 2, dir[0] ? dir : "This computer", fp, 1, t->text, t->bg, lw - rh - 6);
        /* the files */
        int ly = by + rh + 6, lhh = bh - rh - 6, rows = lhh / rh, open = 0;
        if (rows < 1) rows = 1;
        prect_t body = { lx, ly, lw - (g.n > rows ? 14 : 0), rows * rh };
        if (in.pressed) press = 1;
        if (in.pressed && pxui_hit(body, &in)) {
            int k = top + (in.my - ly) / rh;
            if (k < g.n) {
                if (in.dbl && k == sel) open = 1;
                sel = k;
                if (save && !g.e[k].dir) strcpy(name, g.e[k].name);
            }
        }
        if (in.wheel) top -= in.wheel * 3;
        if (in.key == KEY_DOWN && sel < g.n - 1) sel++;
        if (in.key == KEY_UP && sel > 0) sel--;
        if (in.key == KEY_PGDN) sel = sel + rows < g.n ? sel + rows : g.n - 1;
        if (in.key == KEY_PGUP) sel = sel > rows ? sel - rows : g.n ? 0 : -1;
        if (in.key >= 0x100 && sel >= 0) {
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
            if (save && !g.e[sel].dir) strcpy(name, g.e[sel].name);
        }
        if (!save && in.key > 32 && in.key < 127) {      /* a letter goes to the next name with it */
            for (int i = 1; i <= g.n; i++) { int k = ((sel < 0 ? -1 : sel) + i + g.n) % g.n; if (up(g.e[k].name[0]) == up((char)in.key)) { sel = k; break; } }
            if (sel >= 0 && (sel < top || sel >= top + rows)) top = sel;
        }
        if (top > g.n - rows) top = g.n - rows;
        if (top < 0) top = 0;
        px_round(lx, ly - 2, lw, rows * rh + 4, t->rad, t->field, t->bg);
        for (int i = 0; i < rows && top + i < g.n; i++) {
            const ent_t *e = &g.e[top + i];
            prect_t q = { lx + 3, ly + i * rh + 1, body.w - 6, rh - 2 };
            int on = top + i == sel;
            uint32_t b = on ? t->sel : pxui_hit(q, &in) ? t->raised : t->field, fg = on ? t->sel_text : t->text;
            char z[24] = "";
            if (!e->dir) size_text(e->size, z);
            int zw = px_text_w(z, fp, 0);
            if (b != t->field) px_round(q.x, q.y, q.w, q.h, t->rad / 2, b, t->field);
            px_icon(q.x + 6, q.y + (q.h - isz) / 2, row_icon(e), isz, b);
            px_text(q.x + 14 + isz, q.y + (q.h - lh) / 2, e->name, fp, 0, fg, b, q.w - isz - zw - 34);
            if (z[0]) px_text(q.x + q.w - zw - 10, q.y + (q.h - lh) / 2, z, fp, 0, on ? fg : t->muted, b, 0);
        }
        if (!g.n) px_text(lx + 14, ly + 10, save ? "No documents here yet." : "Nothing here that this app opens.", fp, 0, t->muted, t->field, lw - 28);
        if (g.n > rows) { prect_t s = { lx + lw - 14, ly, 12, rows * rh }; pxui_scrollbar(s, g.n, rows, &top, &in); }

        /* the bottom: a name to save under, and the buttons */
        int fy = y + h - foot + 10;
        if (save) {
            prect_t f = { lx, fy, lw, rh };
            px_text(x + pad, fy + (rh - lh) / 2, "Name", fp, 0, t->muted, t->bg, sb - pad);
            pxui_in_t fin = in;
            if (fin.key == '\n' || fin.key == '\r' || fin.key == '\t') fin.key = -1;
            pxui_textfield(f, name, FP_NAME - 8, &focus, "A name for it", &fin);
            fy += rh + 8;
        }
        int bw = px_text_w("New folder", fp, 0) + 28;
        prect_t b1 = { x + w - pad - bw, fy, bw, rh }, b2 = { b1.x - bw - 8, fy, bw, rh }, b3 = { lx, fy, bw, rh };
        int ok = save ? name[0] != 0 : sel >= 0;
        int go = pxui_button(b1, save ? "Save" : "Open", 1, ok, &in) && press;
        if (pxui_button(b2, "Cancel", 0, 1, &in) && press) r = 0;
        int newf = save && pxui_button(b3, "New folder", 0, 1, &in) && press;
        int mx = save ? b3.x + b3.w + 10 : lx;
        px_text(mx, fy + (rh - lh) / 2, msg, fp - 1, 0, t->danger, t->bg, b2.x - mx - 8);
        prect_t box = { x - 1, y - 1, w + 2, h + 2 };
        pxui_present_rect(box);

        /* what was asked for */
        if (in.key == '\n' || in.key == '\r') go = 1;
        if (in.key == 0x1B) r = 0;
        if (go_up) { parent(dir); reload = 1; msg = ""; }
        else if (newf) {
            char nf[64] = "";
            memset(&in, 0, sizeof in);
            if (pxui_prompt("New folder", "Name for the new folder", nf, sizeof nf, 0)) {
                if (!file_pick_name_ok(nf)) msg = "Not a name for a folder.";
                else if (!join(full, sizeof full, dir, nf) || (vfs_mkdir(full), !vfs_is_dir(full))) msg = "The folder was not made.";
                else { strcpy(dir, full); reload = 1; msg = ""; }
            }
        }
        else if ((open || go) && sel >= 0 && g.e[sel].dir && !(save && go && name[0] && in.key != '\n' && in.key != '\r')) {
            if (join(full, sizeof full, dir, g.e[sel].name) && strlen(full) < FP_DIR) { strcpy(dir, full); reload = 1; msg = ""; }
        }
        else if (!save && (open || go) && sel >= 0) {
            if (join(full, sizeof full, dir, g.e[sel].name) && (int)strlen(full) < cap) r = 1;
            else msg = "That path is too long.";
        }
        else if (save && (open || go) && name[0]) {
            /* the kind is added when it was not typed: the first in the list */
            char nm[FP_NAME]; strcpy(nm, name);
            if (exts && exts[0] && !file_pick_ext(nm, exts)) {
                int k = (int)strlen(nm);
                nm[k++] = '.';
                for (const char *p = exts; *p && *p != ' ' && k < FP_NAME - 1; p++) nm[k++] = *p;
                nm[k] = 0;
            }
            if (!file_pick_name_ok(nm)) msg = "A name cannot have \\ / : * ? \" < > | in it.";
            else if (is_usb(dir) && !usbv_writable()) msg = "This stick can only be read (exFAT).";
            else if (!join(full, sizeof full, dir, nm) || (int)strlen(full) >= cap) msg = "That path is too long.";
            else if (vfs_is_dir(full)) msg = "A folder has that name.";
            else if (vfs_exists(full)) {
                static const char *const yn[] = { "Replace", "Cancel" };
                char q[FP_NAME + 64];
                strcpy(q, nm); strcat(q, " is already here. Replace it?");
                memset(&in, 0, sizeof in);
                if (pxui_dialog("Replace the file?", q, yn, 2) == 0) r = 1;
            } else r = 1;
        }
        if (r < 0) pxui_wait_max(&in, 2100);         /* a stick plugged in now shows up */
    }
    if (r == 1) { strcpy(path, full); strcpy(last, dir); }
    kfree(g.e); g.e = 0; fp_open = 0;
    if (!was) pxui_end();
    return r == 1;
}
