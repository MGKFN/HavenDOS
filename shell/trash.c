/* shell/trash.c -- v0.9.13: the Trash.

   Kyan wanted "a trash can that's on the Home Screen". Until now Delete
   in Files was final (`rm` still is: the Shell does what it is told).
   Now Files and the desktop MOVE a file into the folder TRASH at the top
   of the system disk, and TRASH.CFG remembers where each one came from:

       <name in TRASH>\t<the path it had>\n

   The Trash window lists them; Restore puts one back, Delete forever and
   Empty Trash really delete -- each asks first, because that cannot be
   undone. Folders are not trashed (Files deletes only empty ones anyway).

   Names in TRASH stay 8.3-legal, because the HP's system disk is FAT16:
   a clash becomes TRSH0001.EXT, TRSH0002.EXT, ... */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/string.h"
#include "../include/toast.h"
#include "../include/trash.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_delete(const char *name);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern int   vfs_rename(const char *old, const char *newname);
extern int   vfs_mkdir(const char *name);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern int   chrome_take_close(void) __attribute__((weak));

#define TR_DIR   "TRASH"
#define TR_INDEX "TRASH.CFG"
#define TR_MAX   128
#define TR_BIG   (8u * 1024u * 1024u)

#include "../include/fmpath.h"
typedef struct { char name[16]; char from[FM_PATH]; uint32_t size; } tr_item_t;
static tr_item_t g_it[TR_MAX];
static int g_n;

/* ── the index ──────────────────────────────────────────────────── */

static uint32_t g_sz_seen; static const char *g_sz_want; static int g_sz_hit;
static void size_cb(const char *name, int isdir, uint32_t size)
{
    if (!isdir && g_sz_want && !strcmp(name, g_sz_want)) { g_sz_seen = size; g_sz_hit = 1; }
}
static uint32_t file_size(const char *dir, const char *name)
{
    g_sz_seen = 0; g_sz_want = name; g_sz_hit = 0;
    vfs_list_dir(dir, size_cb);
    g_sz_want = 0;
    return g_sz_hit ? g_sz_seen : 0xFFFFFFFFu;
}

static void index_load(void)
{
    static char buf[TR_MAX * (FM_PATH + 18)];
    g_n = 0;
    int n = vfs_read(TR_INDEX, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    char *p = buf;
    while (*p && g_n < TR_MAX) {
        char *e = p; while (*e && *e != '\n') e++;
        char save = *e; *e = 0;
        char *tab = strchr(p, '\t');
        if (tab) {
            *tab = 0;
            tr_item_t *t = &g_it[g_n];
            strncpy(t->name, p, sizeof t->name - 1); t->name[sizeof t->name - 1] = 0;
            strncpy(t->from, tab + 1, sizeof t->from - 1); t->from[sizeof t->from - 1] = 0;
            { int l = (int)strlen(t->from); if (l && t->from[l - 1] == '\r') t->from[l - 1] = 0; }
            char full[40]; strcpy(full, TR_DIR "/"); strcat(full, t->name);
            /* an entry whose file is gone (deleted from the Shell) is dropped */
            if (vfs_exists(full)) { t->size = file_size(TR_DIR, t->name); g_n++; }
            *tab = '\t';
        }
        *e = save;
        p = *e ? e + 1 : e;
    }
}

static void index_save(void)
{
    static char buf[TR_MAX * (FM_PATH + 18)];
    int o = 0;
    for (int i = 0; i < g_n; i++) {
        int a = (int)strlen(g_it[i].name), b = (int)strlen(g_it[i].from);
        if (o + a + b + 2 >= (int)sizeof buf) break;
        memcpy(buf + o, g_it[i].name, (size_t)a); o += a; buf[o++] = '\t';
        memcpy(buf + o, g_it[i].from, (size_t)b); o += b; buf[o++] = '\n';
    }
    if (o) vfs_write(TR_INDEX, buf, (uint32_t)o);
    else { vfs_write(TR_INDEX, "", 0); }
}

int trash_count(void) { index_load(); return g_n; }

/* ── moving ─────────────────────────────────────────────────────── */

/* move or, where the file system can't (FAT16 renames only inside one
   folder; /usb is another disk), copy, check and delete */
static int move_file(const char *from, const char *to, const char **why)
{
    vfs_rename(from, to);
    if (vfs_exists(to) && !vfs_exists(from)) return 1;
    if (vfs_exists(to)) { *why = "it was copied, but the original would not go"; return 0; }
    /* the size, from the folder listing */
    char dir[FM_PATH]; const char *base = from;
    for (const char *p = from; *p; p++) if (*p == '/') base = p + 1;
    int dl = (int)(base - from) - 1; if (dl < 0) dl = 0;
    memcpy(dir, from, (size_t)dl); dir[dl] = 0;
    uint32_t size = file_size(dir, base);
    if (size == 0xFFFFFFFFu) size = TR_BIG;     /* unknown: read up to the cap */
    if (size > TR_BIG) { *why = "it is over 8 MB"; return 0; }
    char *b = (char *)kmalloc(size ? size : 1);
    if (!b) { *why = "there is not enough memory"; return 0; }
    int n = vfs_read(from, b, size ? size : 1);
    if (n < 0) { kfree(b); *why = "it would not read"; return 0; }
    int w = vfs_write(to, b, (uint32_t)n);
    kfree(b);
    if (w != n) { vfs_delete(to); *why = "the copy would not write (disk full?)"; return 0; }
    vfs_delete(from);
    if (vfs_exists(from)) { vfs_delete(to); *why = "the original would not delete"; return 0; }
    return 1;
}

static void ext_of(const char *name, char *ext)   /* up to 3, with the dot */
{
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    ext[0] = 0;
    if (dot && dot[1]) { int k = 0; ext[k++] = '.'; for (const char *p = dot + 1; *p && k < 4; p++) ext[k++] = *p; ext[k] = 0; }
}

static int name_83(const char *n)
{
    int base = 0, ext = -1;
    for (const char *p = n; *p; p++) {
        if (*p == '.') { if (ext >= 0) return 0; ext = 0; continue; }
        if (*p == ' ' || *p == '/') return 0;
        if (ext >= 0) ext++; else base++;
    }
    return base >= 1 && base <= 8 && ext <= 3;
}

int trash_move(const char *path, const char **why)
{
    static const char *dummy;
    if (!why) why = &dummy;
    *why = "";
    if (!path || !path[0] || !vfs_exists(path)) { *why = "it is not there"; return 0; }
    if (vfs_is_dir(path)) { *why = "folders are not put in the Trash"; return 0; }
    if (!strncmp(path, TR_DIR "/", 6)) { *why = "it is already in the Trash"; return 0; }
    if (!vfs_exists(TR_DIR)) vfs_mkdir(TR_DIR);
    index_load();
    if (g_n >= TR_MAX) { *why = "the Trash is full -- empty it first"; return 0; }
    const char *base = path;
    for (const char *p = path; *p; p++) if (*p == '/') base = p + 1;
    char nm[16], to[40];
    if (name_83(base) && strlen(base) < sizeof nm) strcpy(nm, base);
    else nm[0] = 0;
    strcpy(to, TR_DIR "/"); strcat(to, nm);
    if (!nm[0] || vfs_exists(to)) {
        char ext[6]; ext_of(base, ext);
        for (int k = 1; k < 10000; k++) {
            char d[8]; strcpy(nm, "TRSH");
            d[0] = (char)('0' + k / 1000 % 10); d[1] = (char)('0' + k / 100 % 10);
            d[2] = (char)('0' + k / 10 % 10); d[3] = (char)('0' + k % 10); d[4] = 0;
            strcat(nm, d); strcat(nm, ext);
            strcpy(to, TR_DIR "/"); strcat(to, nm);
            if (!vfs_exists(to)) break;
        }
    }
    if (!move_file(path, to, why)) return 0;
    tr_item_t *t = &g_it[g_n++];
    strncpy(t->name, nm, sizeof t->name - 1); t->name[sizeof t->name - 1] = 0;
    strncpy(t->from, path, sizeof t->from - 1); t->from[sizeof t->from - 1] = 0;
    index_save();
    return 1;
}

static int restore_at(int i, const char **why)
{
    char from[40]; strcpy(from, TR_DIR "/"); strcat(from, g_it[i].name);
    if (vfs_exists(g_it[i].from)) { *why = "something with that name is back in its place"; return 0; }
    /* its folder may have gone meanwhile */
    char dir[FM_PATH]; strncpy(dir, g_it[i].from, sizeof dir - 1); dir[sizeof dir - 1] = 0;
    char *slash = 0; for (char *p = dir; *p; p++) if (*p == '/') slash = p;
    if (slash && slash != dir) { *slash = 0; if (!vfs_exists(dir)) vfs_mkdir(dir); }
    if (!move_file(from, g_it[i].from, why)) return 0;
    memmove(&g_it[i], &g_it[i + 1], (size_t)(g_n - i - 1) * sizeof(tr_item_t));
    g_n--;
    index_save();
    return 1;
}

static int delete_at(int i)
{
    char f[40]; strcpy(f, TR_DIR "/"); strcat(f, g_it[i].name);
    vfs_delete(f);
    if (vfs_exists(f)) return 0;
    memmove(&g_it[i], &g_it[i + 1], (size_t)(g_n - i - 1) * sizeof(tr_item_t));
    g_n--;
    index_save();
    return 1;
}

/* ── the window ─────────────────────────────────────────────────── */

static void size_str(uint32_t v, char *out)
{
    if (v == 0xFFFFFFFFu) { strcpy(out, "?"); return; }
    if (v < 1024) { utoa(v, out, 10); strcat(out, " B"); return; }
    if (v < 1024u * 1024u) { utoa((v + 512) / 1024, out, 10); strcat(out, " KB"); return; }
    utoa(v / (1024u * 1024u), out, 10); strcat(out, " MB");
}

void app_trash(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in);
    if (!pxui_begin()) {
        extern void vga_clear(void); extern void vga_puts(const char *);
        extern int keyboard_waitchar(void);
        vga_clear(); vga_puts("The Trash draws in pixels: open it from the desktop. Press a key.");
        keyboard_waitchar();
        return;
    }
    pxui_end();
    index_load();
    int sel = 0, top = 0;
    static char rows[TR_MAX][FM_PATH + 24];
    static const char *items[TR_MAX];
    for (;;) {
        if (!pxui_begin()) break;
        pxui_hover_hits();
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), pad = 12, bh = lh + 16;
        px_fill(0, 0, W, H, t->bg);
        pxui_text_px(pad, pad, "Trash", lh + 8, 1, t->text, t->bg, W / 2);
        {
            char s[64]; utoa((uint32_t)g_n, s, 10);
            strcat(s, g_n == 1 ? " file" : " files");
            pxui_text(pad, pad + lh + 14, s, t->muted, t->bg, W - 2 * pad);
        }
        int by = pad + 2 * lh + 26;
        prect_t b_res = { pad, by, 120, bh }, b_del = { pad + 130, by, 150, bh }, b_emp = { W - pad - 140, by, 140, bh };
        int act_res = pxui_button(b_res, "Restore", 1, g_n > 0, &in);
        int act_del = pxui_button(b_del, "Delete forever", 0, g_n > 0, &in);
        int act_emp = pxui_button(b_emp, "Empty Trash", 0, g_n > 0, &in);
        prect_t lr = { pad, by + bh + pad, W - 2 * pad, H - (by + bh + pad) - lh - 2 * pad };
        for (int i = 0; i < g_n; i++) {
            char sz[16]; size_str(g_it[i].size, sz);
            strcpy(rows[i], g_it[i].from); strcat(rows[i], "      "); strcat(rows[i], sz);
            items[i] = rows[i];
        }
        int opened = 0;
        if (g_n) opened = pxui_list(lr, items, g_n, &sel, &top, 1, &in);
        else pxui_text(pad, lr.y + 10, "The Trash is empty. Files you delete in Files or drag onto the Trash icon land here.",
                       t->muted, t->bg, W - 2 * pad);
        pxui_text(pad, H - lh - pad, "Enter restores   Del deletes forever   Esc closes", t->muted, t->bg, W - 2 * pad);
        pxui_present();
        pxui_end();

        int key = in.key;
        int act = act_res || opened ? 1 : (act_del || key == 0x153) ? 2 : act_emp ? 3 : 0;
        memset(&in, 0, sizeof in);              /* used: not again next frame */
        if (sel >= g_n) sel = g_n ? g_n - 1 : 0;
        const char *why = "";
        if (act == 1 && g_n) {
            char from[FM_PATH]; strcpy(from, g_it[sel].from);
            if (restore_at(sel, &why)) {
                char m[160]; strcpy(m, "Restored "); strncat(m, from, 140); toast_info(m);
            } else {
                char m[160]; strcpy(m, "Could not restore: "); strncat(m, why, 140);
                static const char *const ok[] = { "OK" };
                pxui_dialog("Trash", m, ok, 1);
            }
        } else if (act == 2 && g_n) {
            static const char *const b[] = { "Delete forever", "Cancel" };
            char q[200]; strcpy(q, "Delete "); strncat(q, g_it[sel].from, 120); strcat(q, " for good? This cannot be undone.");
            if (pxui_dialog("Trash", q, b, 2) == 0 && !delete_at(sel)) toast_error("Trash: it would not delete");
        } else if (act == 3 && g_n) {
            static const char *const b[] = { "Empty Trash", "Cancel" };
            char q[96]; char n[12]; utoa((uint32_t)g_n, n, 10);
            strcpy(q, "Delete all "); strcat(q, n); strcat(q, " files in the Trash for good? This cannot be undone.");
            if (pxui_dialog("Trash", q, b, 2) == 0) {
                while (g_n && delete_at(g_n - 1)) {}
                if (g_n) toast_error("Trash: some files would not delete");
            }
        }
        if (act) { if (sel >= g_n) sel = g_n ? g_n - 1 : 0; continue; }
        if (pxui_wait(&in) == 0x1B) break;
        if (sel >= g_n) sel = g_n ? g_n - 1 : 0;
    }
}
