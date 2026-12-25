/* shell/trash.c -- v0.9.13: the Trash.

   Kyan wanted "a trash can that's on the Home Screen". Until now Delete
   in Files was final (`rm` still is: the Shell does what it is told).
   Now Files and the desktop MOVE a file into the folder TRASH at the top
   of the system disk, and TRASH.CFG remembers where each one came from:

       <name in TRASH>\t<the path it had>\n

   v0.9.21.1: the Trash was an app with a window of its own; it is a folder in
   File Manager now (Kyan, 25 Dec: "Trash should not be app should be a
   folder on file manager"), and this file only what is under it. Restore
   puts a file back; deleting for good is asked about there, because it
   cannot be undone. Folders are not trashed (Files deletes only empty ones
   anyway).

   Names in TRASH stay 8.3-legal, because the HP's system disk is FAT16:
   a clash becomes TRSH0001.EXT, TRSH0002.EXT, ... */
#include "../include/types.h"
#include "../include/string.h"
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
extern const char *current_username(void);

#define TR_DIR   "TRASH"
#define TR_INDEX "TRASH.CFG"
#define TR_MAX   128
#define TR_BIG   (8u * 1024u * 1024u)

#include "../include/fmpath.h"
/* from "": not put there by us (`mv` in the Terminal) */
typedef struct { char name[FM_NAME]; char from[FM_PATH]; uint32_t size; } tr_item_t;
#define TR_FULL (sizeof TR_DIR + FM_NAME)
static tr_item_t g_it[TR_MAX];
static int g_n;
static uint32_t g_seq;                 /* changes when what is in the Trash does */
static char g_buf[TR_MAX * (FM_PATH + 18)];

/* ── the index ──────────────────────────────────────────────────── */

static char lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int same(const char *a, const char *b)      /* FAT16 lists its names in capitals */
{
    while (*a && lc(*a) == lc(*b)) a++, b++;
    return !*a && !*b;
}
static uint32_t g_sz_seen; static const char *g_sz_want; static int g_sz_hit;
static void size_cb(const char *name, int isdir, uint32_t size)
{
    if (!isdir && g_sz_want && same(name, g_sz_want)) { g_sz_seen = size; g_sz_hit = 1; }
}
static uint32_t file_size(const char *dir, const char *name)
{
    g_sz_seen = 0; g_sz_want = name; g_sz_hit = 0;
    vfs_list_dir(dir, size_cb);
    g_sz_want = 0;
    return g_sz_hit ? g_sz_seen : 0xFFFFFFFFu;
}

/* what is in the folder: the size of each, and what the index doesn't know
   of -- it took room on the disk and could not be seen or emptied */
static void dir_cb(const char *name, int isdir, uint32_t size)
{
    if (isdir || name[0] == '.' || strlen(name) >= FM_NAME) return;
    for (int i = 0; i < g_n; i++) if (same(g_it[i].name, name)) { g_it[i].size = size; return; }
    if (g_n >= TR_MAX) return;
    memset(&g_it[g_n], 0, sizeof g_it[0]);
    strcpy(g_it[g_n].name, name); g_it[g_n].size = size;
    g_n++;
}
static void index_load(void)
{
    char *buf = g_buf;
    g_n = 0;
    int n = vfs_read(TR_INDEX, buf, sizeof g_buf - 1);
    if (n < 0) n = 0;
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
            char full[TR_FULL]; strcpy(full, TR_DIR "/"); strcat(full, t->name);
            /* an entry whose file is gone (deleted from the Shell) is dropped */
            if (vfs_exists(full)) { t->size = 0; g_n++; }
            *tab = '\t';
        }
        *e = save;
        p = *e ? e + 1 : e;
    }
    if (vfs_is_dir(TR_DIR)) vfs_list_dir(TR_DIR, dir_cb);
}

static void index_save(void)
{
    char *buf = g_buf;
    int o = 0;
    g_seq++;
    for (int i = 0; i < g_n; i++) {
        if (!g_it[i].from[0]) continue;
        int a = (int)strlen(g_it[i].name), b = (int)strlen(g_it[i].from);
        if (o + a + b + 2 >= (int)sizeof g_buf) break;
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
    if (trash_is(path) || !strncmp(path, TR_DIR "/", 6) || !strncmp(path, "/" TR_DIR "/", 7)) { *why = "it is already in the Trash"; return 0; }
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
    memset(t, 0, sizeof *t);
    strncpy(t->name, nm, sizeof t->name - 1); t->name[sizeof t->name - 1] = 0;
    strncpy(t->from, path, sizeof t->from - 1); t->from[sizeof t->from - 1] = 0;
    index_save();
    return 1;
}

static int restore_at(int i, const char **why)
{
    char from[TR_FULL]; strcpy(from, TR_DIR "/"); strcat(from, g_it[i].name);
    if (!g_it[i].from[0]) {                        /* nobody knows: your home folder */
        char h[64]; strcpy(h, "HOME/"); strncat(h, current_username(), 40);
        if (vfs_is_dir(h)) { strcpy(g_it[i].from, h); strcat(g_it[i].from, "/"); }
        strncat(g_it[i].from, g_it[i].name, FM_PATH - 1 - strlen(g_it[i].from));
        int r = restore_at(i, why);
        if (!r) g_it[i].from[0] = 0;
        return r;
    }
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
    char f[TR_FULL]; strcpy(f, TR_DIR "/"); strcat(f, g_it[i].name);
    vfs_delete(f);
    if (vfs_exists(f)) return 0;
    memmove(&g_it[i], &g_it[i + 1], (size_t)(g_n - i - 1) * sizeof(tr_item_t));
    g_n--;
    index_save();
    return 1;
}

/* ── for File Manager's Trash folder (shell/desktop.c) ───────────── */

static const char *base_of(const char *p)
{
    const char *b = p;
    for (; *p; p++) if (*p == '/') b = p + 1;
    return b;
}
int         trash_load(void)  { index_load(); return g_n; }
const char *trash_name(int i) { return g_it[i].from[0] ? base_of(g_it[i].from) : g_it[i].name; }
const char *trash_from(int i) { return g_it[i].from; }
uint32_t    trash_size(int i) { return g_it[i].size; }
int         trash_restore(int i, const char **why) { return i >= 0 && i < g_n && restore_at(i, why); }
int         trash_delete(int i) { return i >= 0 && i < g_n && delete_at(i); }
int         trash_empty(void)
{
    int k = g_n;
    while (k-- > 0) delete_at(k);          /* one that won't go does not keep the others */
    return g_n;
}
uint32_t    trash_seq(void) { return g_seq; }
int         trash_is(const char *path)
{
    static const char d[] = TR_DIR;
    int k = 0;
    if (path[0] == '/') path++;
    while (d[k] && (path[k] & ~32) == d[k]) k++;
    return !d[k] && (!path[k] || (path[k] == '/' && !path[k + 1]));
}
