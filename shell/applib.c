/* shell/applib.c -- v0.9.19: the App Library.

   Kyan, 21 Dec: "An App Library for community made apps". He chose
   (card, 21 Dec) Python apps first: an app is MicroPython code with an
   icon, run in a window by the `haven` module
   (third_party/micropython/port/modhaven.c). It cannot touch memory, other
   apps' files or the system's: imports come from its own folder, files go
   to its own DATA folder, the network only if it asked for it.

   WHERE APPS COME FROM. apps/<id>/ in MGKFN/HavenDOS. A pull request adds
   or changes one; Kyan reviews and merges it; the "App Library catalogue"
   workflow builds the catalogue (tools/apps/build_catalog.py), signs it
   with the release key and publishes it on the branch apps-catalog.
   This app downloads catalog.signed from there, checks the
   signature against include/update_key.h (message "havendos-apps-v1\n"
   + the catalogue, so it can never be taken for an update's), and then
   trusts a package or icon only if its size and SHA-512 are the
   catalogue's. A catalogue older (by its serial) than one already seen
   is refused, so an old signed one cannot bring back an old app.

   ON DISK. APPS/<id>/ holds the package's files, APP.INF (written here,
   from the signed catalogue: name, version, main, net ...) and DATA/ (the
   app's own files, haven.read/write). APPS/SERIAL is the newest
   catalogue serial seen; APPS/SOURCE, if present, is another catalogue
   address (a mirror, or a test server).

   IN THE MENUS. Each installed app is "app.<id>" in the desktop's app
   registry (shell/desktop.c, applib slots), with its icon.png registered
   under the same name (wm_icon_register), so Start, the taskbar, pins and
   Alt+Tab treat it like a built-in one. */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/string.h"
#include "../include/toast.h"
#include "../include/http.h"
#include "../include/png.h"
#include "../include/klog.h"
#include "../include/version.h"
#include "../include/kpoll.h"
#include "../include/update_key.h"
#include "../include/bgjob.h"
#include "../include/task.h"
#include "../third_party/monocypher/monocypher-ed25519.h"

extern void *kmalloc(size_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern int   vfs_delete(const char *name);
extern int   vfs_mkdir(const char *name);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern int   python_main(const char *path);
extern void  python_set_output(void (*fn)(const char *s, int n));
extern void  haven_sandbox(const char *root, int net);
extern int   desktop_open_app(const char *id);
extern void  desktop_apps_changed(void) __attribute__((weak));
extern int   chrome_take_close(void) __attribute__((weak));
extern void  vga_clear(void);
extern void  vga_puts(const char *s);
extern int   keyboard_waitchar(void);

#define CAT_DEFAULT "https://raw.githubusercontent.com/MGKFN/HavenDOS/apps-catalog/"
#define MAXC  128            /* apps in the catalogue */
#define MAXI  32             /* apps installed (desktop.c has as many slots) */
#define ICS   128            /* the icon size kept (cards 64, details 96: box-filtered) */
#define PKG_MAX (48u * 1024 * 1024)

/* v0.9.20: what a package is ("kind" in the catalogue; none: python) */
enum { K_PYTHON, K_NATIVE, K_FIRMWARE };
#define HX_FILE (sizeof(void *) == 8 ? "app64.hx" : "app32.hx")
extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);
extern uint32_t boot_ms(void);
extern int   nativeapp_python(const char *id, const char *root, const char *file, int net, void (*out)(const char *s, int n), int *rc, char *why, int cap);
extern int   userland_ready(void);
extern int   ring3apps_count(void), ring3apps_find(const char *id), ring3apps_on(int i), ring3apps_set(int i, int on);
extern const char *ring3apps_id(int i), *ring3apps_name(int i);          /* shell/ring3apps.c */
extern int   cfg_ring3_apps(void);
extern int   nativeapp_ring3(const char *id, const char *root);
extern int   nativeapp_set_ring3(const char *root, int on);
extern int   nativeapp_run(const char *id, const char *root, const char *file, int net, const char *opened, char *why, int cap);

extern void kpoll_sleep_ms(uint32_t ms);
extern void notif_push(const char *msg);

/* ── small helpers ──────────────────────────────────────────────── */

static void cpyn(char *d, const char *s, int n) { int i = 0; while (s && s[i] && i < n - 1) { d[i] = s[i]; i++; } d[i] = 0; }
static void cat2(char *d, const char *a, const char *b, int n) { cpyn(d, a, n); int l = (int)strlen(d); cpyn(d + l, b, n - l); }

/* 1.2.10 vs 1.2.9: by numbers, part by part. <0, 0, >0 */
int applib_vercmp(const char *a, const char *b)
{
    while (*a || *b) {
        uint32_t x = 0, y = 0;
        while (*a >= '0' && *a <= '9') x = x * 10 + (uint32_t)(*a++ - '0');
        while (*b >= '0' && *b <= '9') y = y * 10 + (uint32_t)(*b++ - '0');
        if (x != y) return x < y ? -1 : 1;
        if (*a == '.') a++;
        if (*b == '.') b++;
        if (*a && (*a < '0' || *a > '9') && *a != '.') a++;
        if (*b && (*b < '0' || *b > '9') && *b != '.') b++;
    }
    return 0;
}

/* the same rules as tools/apps/build_catalog.py */
int applib_id_ok(const char *s)
{
    int n = 0;
    if (!s || !(*s >= 'a' && *s <= 'z')) return 0;
    for (; s[n]; n++) if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= '0' && s[n] <= '9'))) return 0;
    return n >= 1 && n <= 8;
}
int applib_file_ok(const char *s)
{
    int n = 0, ext = -1;
    if (!s || !*s) return 0;
    for (int i = 0; s[i]; i++) {
        char c = s[i];
        if (c == '.') { if (ext >= 0 || i == 0) return 0; ext = i; continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
        n++;
    }
    int base = ext >= 0 ? ext : (int)strlen(s);
    int el = ext >= 0 ? (int)strlen(s) - ext - 1 : 0;
    if (base < 1 || base > 8) return 0;
    if (ext >= 0 && (el < 1 || el > 3)) return 0;
    return 1;
}

/* 0 when equal, as crypto_verify64 (not in this build's Monocypher) */
static int same64(const uint8_t *a, const uint8_t *b) { uint8_t d = 0; for (int i = 0; i < 64; i++) d |= (uint8_t)(a[i] ^ b[i]); return d != 0; }
static int atou(const char *s) { uint32_t v = 0; while (*s >= '0' && *s <= '9' && v < 100000000u) v = v * 10 + (uint32_t)(*s++ - '0'); return (int)v; }
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int unhex(const char *s, uint8_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        int a = hexv(s[2 * i]), b = a < 0 ? -1 : hexv(s[2 * i + 1]);
        if (a < 0 || b < 0) return -1;
        out[i] = (uint8_t)(a * 16 + b);
    }
    return 0;
}

/* ── installed apps ─────────────────────────────────────────────── */

typedef struct {
    char id[12], regid[16], name[28], version[16], author[36], category[14], main[16], min[16];
    int  net, kind;
    char opens[32];          /* the file types it opens: "png bmp" */
    int  icon;               /* its icon has been read */
} inst_t;
static inst_t g_in[MAXI];
static int g_nin;            /* all of them; the firmware packages are last */
static int g_nrun;           /* the ones that can be opened: Start has these */
static char g_opened[MAXI][256];   /* the document the next run of a slot starts with */

static void app_dir(char *d, const char *id) { cat2(d, "APPS/", id, 32); }

static void inf_value(const char *inf, const char *key, char *out, int n)
{
    int kl = (int)strlen(key);
    out[0] = 0;
    for (const char *p = inf; *p; ) {
        if (!strncmp(p, key, (size_t)kl) && p[kl] == '=') {
            p += kl + 1; int i = 0;
            while (*p && *p != '\n' && *p != '\r' && i < n - 1) out[i++] = *p++;
            out[i] = 0; return;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
}

static void register_icon(const char *id, const char *regid)
{
    char p[48]; app_dir(p, id); strcat(p, "/icon.png");
    uint32_t cap = 512 * 1024;
    uint8_t *f = (uint8_t *)kmalloc(cap);
    if (!f) return;
    int n = vfs_read(p, (char *)f, cap);
    if (n > 0) {
        int w, h;
        uint32_t *px = image_decode_argb(f, (uint32_t)n, &w, &h);
        if (px) { if (w <= 1024 && h <= 1024) wm_icon_register(regid, px, w, h); kfree(px); }
    }
    kfree(f);
}

static char g_scan_names[MAXI][12];
static int  g_scan_n;
static void scan_cb(const char *name, int is_dir, uint32_t size)
{
    (void)size;
    if (is_dir && g_scan_n < MAXI && applib_id_ok(name)) cpyn(g_scan_names[g_scan_n++], name, 12);
}

/* Reads APPS/ again; registers icons; tells the desktop.
   v0.9.20.2: an install in the background ends here while the desktop draws
   Start from the same table. So the new table is made beside the old one,
   nothing switches in between, and only the icons that changed are read. */
static char g_fresh[12];     /* the app whose files are new: its icon too */
static int g_scanned;
void applib_scan(void)
{
    g_scanned = 1;
    inst_t *nw = (inst_t *)kmalloc(sizeof(inst_t) * MAXI);
    if (!nw) return;
    memset(nw, 0, sizeof(inst_t) * MAXI);
    task_lock();
    g_scan_n = 0;
    if (vfs_is_dir("APPS")) vfs_list_dir("APPS", scan_cb);
    char inf[1024];
    int n_in = 0, n_run = 0;
    for (int pass = 0; pass < 2; pass++)
    for (int k = 0; k < g_scan_n && n_in < MAXI; k++) {
        char p[48]; app_dir(p, g_scan_names[k]); strcat(p, "/APP.INF");
        int n = vfs_read(p, inf, sizeof inf - 1);
        if (n <= 0) continue;
        inf[n] = 0;
        char kd[12]; inf_value(inf, "kind", kd, sizeof kd);
        int kind = !strcmp(kd, "native") ? K_NATIVE : !strcmp(kd, "firmware") ? K_FIRMWARE : K_PYTHON;
        if ((kind == K_FIRMWARE) != pass) continue;
        inst_t *a = &nw[n_in];
        memset(a, 0, sizeof *a);
        a->kind = kind;
        inf_value(inf, "opens", a->opens, sizeof a->opens);
        cpyn(a->id, g_scan_names[k], sizeof a->id);
        cat2(a->regid, "app.", a->id, sizeof a->regid);
        inf_value(inf, "name", a->name, sizeof a->name);
        inf_value(inf, "version", a->version, sizeof a->version);
        inf_value(inf, "author", a->author, sizeof a->author);
        inf_value(inf, "category", a->category, sizeof a->category);
        inf_value(inf, "main", a->main, sizeof a->main);
        inf_value(inf, "min", a->min, sizeof a->min);
        char nb[4]; inf_value(inf, "net", nb, sizeof nb); a->net = nb[0] == '1';
        if (!a->name[0] || !applib_file_ok(a->main)) continue;
        n_in++;
        if (!pass) n_run = n_in;
    }
    for (int i = 0; i < g_nin; i++) {
        int k = 0;
        while (k < n_in && strcmp(nw[k].id, g_in[i].id)) k++;
        if (k == n_in) wm_icon_unregister(g_in[i].regid);
        else nw[k].icon = g_in[i].icon && strcmp(nw[k].id, g_fresh) && !strcmp(nw[k].version, g_in[i].version);
    }
    memcpy(g_in, nw, sizeof(inst_t) * MAXI);
    g_nin = n_in; g_nrun = n_run;
    for (int i = 0; i < g_nin; i++)
        if (!g_in[i].icon) { g_in[i].icon = 1; register_icon(g_in[i].id, g_in[i].regid); }
    g_fresh[0] = 0;
    if (desktop_apps_changed) desktop_apps_changed();
    task_unlock();
    kfree(nw);
}

/* v0.9.20.3: Shell only never starts the desktop, which scans at boot */
int applib_count(void) { if (!g_scanned) applib_scan(); return g_nrun; }
const char *applib_regid(int i)    { return i >= 0 && i < g_nin ? g_in[i].regid : ""; }
const char *applib_name(int i)     { return i >= 0 && i < g_nin ? g_in[i].name : ""; }
const char *applib_category(int i) { return i >= 0 && i < g_nin ? g_in[i].category : ""; }
/* v0.9.20: the installed app that opens files ending in .ext, or -1 */
int applib_opener(const char *ext)
{
    for (int i = 0; i < g_nrun; i++)
        for (const char *p = g_in[i].opens; *p; ) {
            int n = 0;
            while (ext[n] && p[n] == (ext[n] >= 'A' && ext[n] <= 'Z' ? ext[n] + 32 : ext[n])) n++;
            if (n && !ext[n] && (!p[n] || p[n] == ' ')) return i;
            while (*p && *p != ' ') p++;
            while (*p == ' ') p++;
        }
    return -1;
}
int applib_open_with(int slot, const char *path)
{
    if (slot < 0 || slot >= g_nrun) return -1;
    cpyn(g_opened[slot], path, sizeof g_opened[slot]);
    return desktop_open_app(g_in[slot].regid);
}
static int inst_find(const char *id);
/* v0.9.20.2: the document for an app that is running already */
int applib_take_opened(const char *id, char *out, int cap)
{
    int k = inst_find(id);
    if (k < 0 || !g_opened[k][0]) return 0;
    cpyn(out, g_opened[k], (size_t)cap); g_opened[k][0] = 0;
    return 1;
}
static int inst_find(const char *id) { for (int i = 0; i < g_nin; i++) if (!strcmp(g_in[i].id, id)) return i; return -1; }

/* ── running one ────────────────────────────────────────────────── */

/* What a running app printed, the last 2 KB -- shown if it crashes. Per
   task: several apps can run at once, and the hook has no context. */
#define OUTCAP 2048
static struct { int task; int n; char *buf; } g_runs[8];
extern int task_current(void);
static void out_hook(const char *s, int n)
{
    int t = task_current();
    for (int k = 0; k < 8; k++) {
        if (!g_runs[k].buf || g_runs[k].task != t) continue;
        char *o = g_runs[k].buf;
        for (int i = 0; i < n; i++) {
            if (g_runs[k].n >= OUTCAP - 1) { memmove(o, o + 1024, (size_t)(g_runs[k].n - 1024)); g_runs[k].n -= 1024; }
            o[g_runs[k].n++] = s[i];
        }
        o[g_runs[k].n] = 0;
        return;
    }
}

static int writing(const char *id);
static void retro_carry(void);
static void applib_run(int slot)
{
    if (slot < 0 || slot >= g_nin) return;
    inst_t a = g_in[slot];                 /* a copy: a rescan may move the table */
    if (!pxui_begin()) {
        vga_clear(); vga_puts("App Library apps draw in pixels: open them from the desktop. Press a key.");
        keyboard_waitchar(); return;
    }
    if (writing(a.id)) {
        static const char *const ok[] = { "Close" };
        char title[48]; cat2(title, a.name, " is being updated", sizeof title);
        pxui_dialog(title, "Its files are being replaced. Open it again in a moment.", ok, 1);
        pxui_end();
        return;
    }
    pxui_end();
    char root[32]; app_dir(root, a.id);
    klog(KLOG_INFO, "applib: run %s %s (%s%s)", a.id, a.version, a.main, a.net ? ", net" : "");
    if (a.kind == K_NATIVE) {
        if (!strcmp(a.id, "retropc")) retro_carry();
        char opened[256], why[96];
        strcpy(opened, g_opened[slot]); g_opened[slot][0] = 0;
        int bad = nativeapp_run(a.id, root, HX_FILE, a.net, opened, why, sizeof why);
        if (bad) {
            static const char *const ok[] = { "Close" };
            char title[48]; cat2(title, a.name, bad < 0 ? " did not open" : " stopped", sizeof title);
            if (pxui_begin()) { pxui_dialog(title, why, ok, 1); pxui_end(); }
        }
        return;
    }
    int run = -1;
    for (int k = 0; k < 8 && run < 0; k++) if (!g_runs[k].buf) run = k;
    char *out = (char *)kmalloc(OUTCAP);
    if (run >= 0 && out) { out[0] = 0; g_runs[run].task = task_current(); g_runs[run].n = 0; g_runs[run].buf = out; }
    int rc = 0;
    if (userland_ready() && nativeapp_ring3(a.id, root)) {
        /* v0.9.22: with memory of its own, in ring 3 (ring3/pyhost.c). What
           it prints comes the same way; why is what the CPU stopped it for */
        char why[96];
        if (nativeapp_python(a.id, root, a.main, a.net, out_hook, &rc, why, sizeof why)) { out_hook(why, (int)strlen(why)); rc = -1; }
    } else {
        haven_sandbox(root, a.net);
        python_set_output(out_hook);
        rc = python_main(a.main);
        python_set_output(0);
        haven_sandbox("", 0);
    }
    if (run >= 0 && out) g_runs[run].buf = 0;
    /* a crash: show what Python said, the end of it */
    const char *said = out ? out : "";
    const char *tb = strstr(said, "Traceback");
    if (rc < 0 || tb) {
        /* the log gets it all, a line each; the person the last line (what
           went wrong) and the line before it that says where */
        char what[200] = "", where[80] = "";
        for (const char *p = tb ? tb : said; *p; ) {
            char l[200]; int n = 0;
            while (*p && *p != '\n') { if (n < 199 && *p != '\r') l[n++] = *p; p++; }
            l[n] = 0;
            if (*p) p++;
            const char *q = l; while (*q == ' ') q++;
            if (!*q) continue;
            klog(KLOG_WARN, "applib: %s stopped: %s", a.id, q);
            if (!strncmp(q, "File ", 5)) cpyn(where, q, sizeof where);
            else cpyn(what, q, sizeof what);
        }
        static const char *const ok[] = { "Close" };
        char title[48], msg[300]; cat2(title, a.name, " stopped", sizeof title);
        cpyn(msg, what[0] ? what : "It ended with an error.", sizeof msg);
        if (where[0]) { strcat(msg, "  ("); strcat(msg, where); strcat(msg, ")"); }
        if (pxui_begin()) { pxui_dialog(title, msg, ok, 1); pxui_end(); }
    }
    if (out) kfree(out);
}

/* v0.9.21.7: Retro PC was a part of the system up to 0.9.21.6, and kept its
   disks in RETRO. It is an app now (apps/retropc). When it runs, what it can
   use of them goes to where it looks: K-DOS's hard disk, the person's own
   floppies with theirs, and the hard disks of images on a stick, which wait
   as x.old for the image to be opened. The old files stay where they are.
   `carried` has a line for each file that is done, so that one that failed
   is tried again, and one the person took off the shelf stays away. */
#define RPD "APPS/retropc/DATA/"
#define RP_HD 516096u                                   /* the emulated PC's hard disk */
static struct { char name[40]; uint32_t size; } g_rp[24];
static int g_rpn;
static char g_rpdone[2048];
static int rp_ext(const char *n, const char *ext)       /* the name's length without it, or 0 */
{
    int k = (int)strlen(n);
    return k > 4 && n[k - 4] == '.' && (n[k - 3] | 32) == ext[0] && (n[k - 2] | 32) == ext[1] && (n[k - 1] | 32) == ext[2] ? k - 4 : 0;
}
static int rp_done(const char *n)
{
    int k = (int)strlen(n);
    for (const char *p = g_rpdone; *p; ) {
        const char *e = p; while (*e && *e != '\n') e++;
        if (e - p == k && !strncmp(p, n, (size_t)k)) return 1;
        p = *e ? e + 1 : e;
    }
    return 0;
}
static void rp_cb(const char *n, int dir, uint32_t size)
{
    int img = rp_ext(n, "img"), hdd = rp_ext(n, "hdd");
    if (dir || (int)strlen(n) >= (int)sizeof g_rp[0].name || g_rpn >= 24 || rp_done(n)) return;
    if ((img && size >= 512 && size <= 2949120u) || (hdd && size == RP_HD)) { strcpy(g_rp[g_rpn].name, n); g_rp[g_rpn++].size = size; }
}
/* 1 it is there. tail: written behind it. Half a file is taken away again */
static int rp_copy(const char *from, uint32_t size, const char *to, const char *tail)
{
    uint32_t t = tail ? (uint32_t)strlen(tail) : 0;
    char *b = (char *)kmalloc(size + t + 1);
    int ok = b && vfs_read(from, b, size) == (int)size;
    if (ok) {
        memcpy(b + size, tail ? tail : "", t);
        ok = vfs_write(to, b, size + t) == (int)(size + t);
        if (!ok) vfs_delete(to);
    }
    if (b) kfree(b);
    return ok;
}
/* the name the app would give it: letters and digits, eight at most */
static void rp_base(char *b, const char *n)
{
    int k = 0;
    for (; *n && *n != '.' && k < 8; n++) {
        char c = *n >= 'A' && *n <= 'Z' ? (char)(*n + 32) : *n;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) b[k++] = c;
    }
    b[k] = 0;
    if (!k) strcpy(b, "floppy");
}
static char *rp_path(char *d, const char *base, const char *ext) { cat2(d, RPD, base, 40); strcat(d, ext); return d; }
static int rp_taken(const char *b)
{
    static const char *const own[] = { "freedos", "elks", "mikeos", "kdos11b", "bootos31", "bootos50", "bootos52" };
    char p[40];
    for (int i = 0; i < 7; i++) if (!strcmp(b, own[i])) return 1;
    return vfs_exists(rp_path(p, b, ".img")) || vfs_exists(rp_path(p, b, ".nam"));
}
static int rp_floppy(const char *name, uint32_t size, int k)        /* k: its length without .IMG */
{
    char from[48], to[40], hd[48], base[12], title[40];
    rp_base(base, name);
    for (int t = 2; rp_taken(base); t++) {
        int l = (int)strlen(base);
        if (t > 99) return 0;
        if (t > 2) l -= t > 10 ? 2 : 1;
        if (l > 6) l = 6;
        if (t > 9) base[l++] = (char)('0' + t / 10);
        base[l++] = (char)('0' + t % 10); base[l] = 0;
    }
    cpyn(title, name, k + 1);
    cat2(from, "RETRO/", name, sizeof from); cat2(hd, "RETRO/", title, sizeof hd); strcat(hd, ".HDD");
    int ok = rp_copy(from, size, rp_path(to, base, ".img"), 0);
    if (ok && vfs_exists(hd)) ok = rp_copy(hd, RP_HD, rp_path(to, base, ".hdd"), 0);
    if (ok) ok = vfs_write(rp_path(to, base, ".nam"), title, (uint32_t)k) == k;
    if (!ok) { vfs_delete(rp_path(to, base, ".img")); vfs_delete(rp_path(to, base, ".hdd")); vfs_delete(rp_path(to, base, ".nam")); }
    return ok;
}
static int rp_disk(const char *name, int k)
{
    char from[48], to[40], base[12], title[40], img[48];
    cpyn(title, name, k + 1); cat2(from, "RETRO/", name, sizeof from);
    cat2(img, "RETRO/", title, sizeof img); strcat(img, ".IMG");
    if (vfs_exists(img)) return 1;                                  /* it goes with its floppy */
    rp_base(base, name);
    if (!strcmp(title, "KDOS11B")) return vfs_exists(rp_path(to, base, ".hdd")) || rp_copy(from, RP_HD, rp_path(to, base, ".hdd"), 0);
    rp_path(to, base, ".old");
    return vfs_exists(to) || rp_copy(from, RP_HD, to, title);
}
static void retro_carry(void)
{
    int n = 0, bad = 0, l;
    if (!vfs_is_dir("RETRO")) return;
    l = vfs_exists(RPD "carried") ? vfs_read(RPD "carried", g_rpdone, sizeof g_rpdone - 1) : 0;
    g_rpdone[l > 0 ? l : 0] = 0;
    g_rpn = 0; vfs_list_dir("RETRO", rp_cb);
    if (!g_rpn) return;
    vfs_mkdir("APPS/retropc/DATA");
    for (int i = 0; i < g_rpn; i++) {
        const char *f = g_rp[i].name;
        int k = rp_ext(f, "img");
        if (strlen(g_rpdone) + strlen(f) + 2 > sizeof g_rpdone) break;
        if (k ? rp_floppy(f, g_rp[i].size, k) : rp_disk(f, rp_ext(f, "hdd"))) { strcat(g_rpdone, f); strcat(g_rpdone, "\n"); n++; }
        else { klog(KLOG_WARN, "applib: RETRO/%s could not be copied to the new Retro PC", f); bad++; }
    }
    if (n) { vfs_write(RPD "carried", g_rpdone, (uint32_t)strlen(g_rpdone)); klog(KLOG_INFO, "applib: %d disk(s) of the old Retro PC are in the app now", n); }
    if (bad) toast_warning("Not all old Retro PC disks could be copied");
}
/* `retro [file]`, and File Manager on a .img or .iso when no app opens it */
void applib_retro(const char *path)
{
    applib_scan();
    int k = inst_find("retropc");
    if (k >= 0 && k < g_nrun) {
        if (path && path[0]) applib_open_with(k, path); else desktop_open_app(g_in[k].regid);
        return;
    }
    static const char *const b[] = { "Open the App Library", "Close" };
    if (!pxui_begin()) { vga_puts("Retro PC is an app now: app install retropc\n"); return; }
    int a = pxui_dialog("Retro PC is an app now", "It boots old systems from floppies and CDs. Get it in the App Library, under Apps. What you saved in it before is still there.", b, 2);
    pxui_end();
    if (a == 0) desktop_open_app("applib");
}

/* One function a slot: the desktop's registry and its window code tell
   apps apart by their function. */
#define SLOT(n) static void slot##n(void) { applib_run(n); }
SLOT(0) SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
SLOT(8) SLOT(9) SLOT(10) SLOT(11) SLOT(12) SLOT(13) SLOT(14) SLOT(15)
SLOT(16) SLOT(17) SLOT(18) SLOT(19) SLOT(20) SLOT(21) SLOT(22) SLOT(23)
SLOT(24) SLOT(25) SLOT(26) SLOT(27) SLOT(28) SLOT(29) SLOT(30) SLOT(31)
static void (*const g_slot[MAXI])(void) = {
    slot0, slot1, slot2, slot3, slot4, slot5, slot6, slot7, slot8, slot9, slot10, slot11, slot12, slot13, slot14, slot15,
    slot16, slot17, slot18, slot19, slot20, slot21, slot22, slot23, slot24, slot25, slot26, slot27, slot28, slot29, slot30, slot31 };
void (*applib_fn(int i))(void) { return i >= 0 && i < MAXI ? g_slot[i] : 0; }
int applib_is_fn(void (*fn)(void)) { for (int i = 0; i < MAXI; i++) if (g_slot[i] == fn) return 1; return 0; }

/* ── the catalogue ──────────────────────────────────────────────── */

typedef struct {
    char id[12], name[28], version[16], author[36], category[14], summary[64], min[16], main[16], pkg[32], icon[24];
    char desc[640];
    int  net, size, iconsize, kind;
    char opens[32];
    uint8_t sha[64], iconsha[64];
    uint32_t *ic;            /* ICS x ICS ARGB, or 0 */
    int  icst;               /* 0 not yet, 1 have it, -1 failed */
} ce_t;
static ce_t *g_c;            /* MAXC of them */
static int   g_nc, g_loaded;
static char  g_err[160];
static char  g_base[160];

static void base_url(void)
{
    char b[160];
    int n = vfs_exists("APPS/SOURCE") ? vfs_read("APPS/SOURCE", b, sizeof b - 1) : -1;
    if (n > 8) {
        b[n] = 0;
        for (int i = 0; b[i]; i++) if (b[i] == '\r' || b[i] == '\n' || b[i] == ' ') { b[i] = 0; break; }
        if (!strncmp(b, "https://", 8) || !strncmp(b, "http://", 7)) {
            cpyn(g_base, b, sizeof g_base);
            if (g_base[strlen(g_base) - 1] != '/') strcat(g_base, "/");
            return;
        }
    }
    strcpy(g_base, CAT_DEFAULT);
}

/* ── what is asked of the App Library ───────────────────────────────

   v0.9.20.2. Kyan, 23 Dec: "i cant do smth else at the same time same for
   app downloads". Everything that uses the internet here -- the catalogue,
   the icons, the packages -- is done by one background job (kind BG_APPS,
   include/bgjob.h) that works through what the window and the `app`
   command ask for, and ends when there is nothing left. So the window is
   never stuck, may be closed while a download goes on, and several apps
   can be asked for: they come one after another. Only that job changes
   g_c and unpacks a download, so nothing here needs a lock. */
enum { Q_FREE, Q_WAIT, Q_LOAD, Q_WRITE, Q_DONE };
typedef struct {
    char id[12], name[28];
    int  update, state, bad, pct, told;
    uint32_t no;             /* their order */
    char err[160];
} req_t;
#define QN 8
static req_t    g_q[QN];
static uint32_t g_qno;
static req_t   *g_now;                       /* the one being downloaded */
static uint32_t g_cat_asked, g_cat_done, g_cat_gen;     /* gen: g_c was filled anew */
static int      g_cat_bad, g_cat_run;         /* run: it is being read now */
static char     g_cat_err[160];
static int      g_icons;                     /* a window wants the icons */

/* the newest request for an app, or 0 */
static req_t *q_find(const char *id)
{
    req_t *q = 0;
    for (int i = 0; i < QN; i++)
        if (g_q[i].state != Q_FREE && !strcmp(g_q[i].id, id) && (!q || g_q[i].no > q->no)) q = &g_q[i];
    return q;
}
static req_t *q_active(const char *id) { req_t *q = q_find(id); return q && q->state != Q_DONE ? q : 0; }
static int writing(const char *id) { req_t *q = q_active(id); return q && q->state == Q_WRITE; }

static int g_want;           /* the size of the package that comes now */
static void fetch_progress(int cur, int total)
{
    static uint32_t last;
    if (!g_now || !g_want || boot_ms() - last < 120) return;
    last = boot_ms();
    if (total <= 0) total = g_want;
    g_now->pct = (int)((uint32_t)cur / ((uint32_t)total / 100u + 1u));
    bg_progress(g_now->pct);
}

/* SHA-512 of something big: the others get their turn in between */
static void sha512_long(uint8_t out[64], const uint8_t *b, uint32_t n)
{
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    for (uint32_t i = 0; i < n; i += 65536u) {
        crypto_sha512_update(&c, b + i, n - i < 65536u ? n - i : 65536u);
        bg_breathe();
    }
    crypto_sha512_final(&c, out);
}

/* body into buf (cap bytes); the length, or -1 with g_err set */
static int fetch(const char *name, uint8_t *buf, int cap)
{
    char url[224]; cat2(url, g_base, name, sizeof url);
    http_resp_t r; memset(&r, 0, sizeof r);
    r.progress = fetch_progress;
    r.body = buf; r.body_max = cap; r.follow_redirect = 1;
    int st = http_get(url, &r);
    if (st < 0) {
        if (st == HTTP_ERR_DNS) strcpy(g_err, "No internet: connect in Settings > Wi-Fi, or plug in a phone or a cable.");
        else { strcpy(g_err, "Could not reach the App Library: "); strcat(g_err, http_strerror(st)); }
        klog(KLOG_WARN, "applib: %s: %s", url, http_strerror(st));
        return -1;
    }
    if (st != 200 || r.body_len < 0 || r.body_len >= cap) {
        klog_snprintf(g_err, sizeof g_err, "The App Library answered %d for %s", st, name);
        klog(KLOG_WARN, "applib: %s: status %d, %d bytes", url, st, r.body_len);
        return -1;
    }
    return r.body_len;
}

static uint32_t read_serial(void)
{
    char b[16]; int n = vfs_read("APPS/SERIAL", b, sizeof b - 1);
    if (n <= 0) return 0;
    b[n] = 0; uint32_t v = 0;
    for (int i = 0; b[i] >= '0' && b[i] <= '9'; i++) v = v * 10 + (uint32_t)(b[i] - '0');
    return v;
}

/* Parse a checked catalogue into g_c. 0, or -1 with g_err. */
static int parse_catalog(char *t, uint32_t *serial)
{
    g_nc = 0; *serial = 0;
    ce_t *c = 0; int head = 0;
    for (char *line = t; line && *line; ) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *sp = strchr(line, ' ');
        const char *v = sp ? sp + 1 : "";
        if (sp) *sp = 0;
        if (!head) {
            if (strcmp(line, "havendos-apps") || strcmp(v, "1")) { strcpy(g_err, "The catalogue is in a newer format: update HavenDOS first."); return -1; }
            head = 1;
        } else if (!strcmp(line, "serial")) {
            for (const char *q = v; *q >= '0' && *q <= '9'; q++) *serial = *serial * 10 + (uint32_t)(*q - '0');
        } else if (!strcmp(line, "app")) {
            if (g_nc < MAXC && applib_id_ok(v)) { c = &g_c[g_nc]; memset(c, 0, sizeof *c); cpyn(c->id, v, sizeof c->id); }
            else c = 0;
        } else if (c) {
            if (!strcmp(line, "name")) cpyn(c->name, v, sizeof c->name);
            else if (!strcmp(line, "version")) cpyn(c->version, v, sizeof c->version);
            else if (!strcmp(line, "author")) cpyn(c->author, v, sizeof c->author);
            else if (!strcmp(line, "category")) cpyn(c->category, v, sizeof c->category);
            else if (!strcmp(line, "summary")) cpyn(c->summary, v, sizeof c->summary);
            else if (!strcmp(line, "desc")) {
                int l = (int)strlen(c->desc);
                if (l && l < (int)sizeof c->desc - 2) { c->desc[l++] = '\n'; c->desc[l] = 0; }
                cpyn(c->desc + l, v, (int)sizeof c->desc - l);
            }
            else if (!strcmp(line, "perm")) { if (!strcmp(v, "net")) c->net = 1; }
            else if (!strcmp(line, "min")) cpyn(c->min, v, sizeof c->min);
            else if (!strcmp(line, "kind")) c->kind = !strcmp(v, "native") ? K_NATIVE : !strcmp(v, "firmware") ? K_FIRMWARE : !strcmp(v, "python") ? K_PYTHON : -1;
            else if (!strcmp(line, "opens")) cpyn(c->opens, v, sizeof c->opens);
            else if (!strcmp(line, "main")) cpyn(c->main, v, sizeof c->main);
            else if (!strcmp(line, "size")) c->size = atou(v);
            else if (!strcmp(line, "sha512")) { if (strlen(v) != 128 || unhex(v, c->sha, 64)) c->size = -1; }
            else if (!strcmp(line, "pkg")) cpyn(c->pkg, v, sizeof c->pkg);
            else if (!strcmp(line, "icon")) cpyn(c->icon, v, sizeof c->icon);
            else if (!strcmp(line, "iconsize")) c->iconsize = atou(v);
            else if (!strcmp(line, "iconsha")) { if (strlen(v) != 128 || unhex(v, c->iconsha, 64)) c->iconsize = -1; }
            else if (!strcmp(line, "end")) {
                if (c->kind >= 0 && c->name[0] && c->version[0] && c->size > 0 && (uint32_t)c->size <= PKG_MAX && c->pkg[0]
                    && applib_file_ok(c->main) && c->iconsize > 0 && c->iconsize <= 512 * 1024) g_nc++;
                c = 0;
            }
        }
        line = nl ? nl + 1 : 0;
    }
    if (!head) { strcpy(g_err, "That is not an App Library catalogue."); return -1; }
    return 0;
}

static void free_icons(void)
{
    for (int i = 0; i < g_nc; i++) if (g_c[i].ic) { kfree(g_c[i].ic); g_c[i].ic = 0; }
}

/* Download, check and read the catalogue. 0, or -1 with g_err. */
static int load_catalog(void)
{
    g_err[0] = 0;
    base_url();
    if (!g_c) g_c = (ce_t *)kmalloc(sizeof(ce_t) * MAXC);
    if (!g_c) { strcpy(g_err, "Not enough memory."); return -1; }
    const int cap = 256 * 1024;
    uint8_t *buf = (uint8_t *)kmalloc((size_t)cap + 32);
    if (!buf) { strcpy(g_err, "Not enough memory."); return -1; }
    /* One file holds the signature (128 hex digits and a newline) and then
       the list. As two files they could come from different publishes, because
       GitHub caches each file on its own for a few minutes. */
    enum { SIGL = 129 };
    const char *pre = "havendos-apps-v1\n";
    int pl = (int)strlen(pre);
    int n = fetch("catalog.signed", buf, cap);
    if (n < 0) { kfree(buf); return -1; }
    char sigtxt[SIGL];
    uint8_t sig[64];
    int sok = n > SIGL && buf[SIGL - 1] == '\n';
    if (sok) { memcpy(sigtxt, buf, SIGL - 1); sigtxt[SIGL - 1] = 0; sok = !unhex(sigtxt, sig, 64); }
    if (!sok) {
        strcpy(g_err, "The catalogue is not signed, so it was not trusted.");
        kfree(buf); return -1;
    }
    /* what was signed is the prefix and the list: the prefix goes over the
       end of the signature, which has been read */
    uint8_t *msg = buf + SIGL - pl;
    memcpy(msg, pre, (size_t)pl);
    n -= SIGL;
    if (crypto_ed25519_check(sig, upd_pubkey, msg, (size_t)(pl + n)) != 0) {
        strcpy(g_err, "The catalogue's signature is wrong, so it was not trusted.");
        klog(KLOG_WARN, "applib: catalogue signature BAD (%d bytes from %s)", n, g_base);
        kfree(buf); return -1;
    }
    /* good: only now does the list on screen give way to it, all at once
       (no disk or network until g_cat_gen says it is another list) */
    uint32_t seen = read_serial();
    free_icons(); g_nc = 0; g_cat_gen++;
    char *t = (char *)buf + SIGL;
    t[n] = 0;
    uint32_t serial;
    if (parse_catalog(t, &serial)) { kfree(buf); return -1; }
    kfree(buf);
    if (serial < seen) {
        klog_snprintf(g_err, sizeof g_err, "This catalogue (%u) is older than one already seen (%u), so it was not trusted.", serial, seen);
        g_nc = 0; return -1;
    }
    g_loaded = 1;
    if (serial > seen) {
        char s[16]; utoa(serial, s, 10);
        if (!vfs_is_dir("APPS")) vfs_mkdir("APPS");
        vfs_write("APPS/SERIAL", s, (uint32_t)strlen(s));
    }
    klog(KLOG_INFO, "applib: catalogue %u: %d apps, signature good", serial, g_nc);
    return 0;
}

/* One icon a call, the next one not yet tried; 1 if it tried one. */
static int load_next_icon(void)
{
    for (int i = 0; i < g_nc; i++) {
        ce_t *c = &g_c[i];
        if (c->icst) continue;
        c->icst = -1;
        uint8_t *b = (uint8_t *)kmalloc((size_t)c->iconsize + 16);
        if (!b) return 1;
        int n = fetch(c->icon, b, c->iconsize + 16);
        g_err[0] = 0;                     /* an icon is not worth a red line */
        uint8_t h[64];
        if (n == c->iconsize) {
            crypto_sha512(h, b, (size_t)n);
            if (!same64(h, c->iconsha)) {
                int w, hh;
                uint32_t *px = image_decode_argb(b, (uint32_t)n, &w, &hh);
                if (px && w > 0 && hh > 0) {
                    c->ic = (uint32_t *)kmalloc(ICS * ICS * 4);
                    if (c->ic) {
                        for (int y = 0; y < ICS; y++)
                            for (int x = 0; x < ICS; x++) {
                                /* box filter, alpha weighted */
                                int x0 = x * w / ICS, x1 = (x + 1) * w / ICS, y0 = y * hh / ICS, y1 = (y + 1) * hh / ICS;
                                if (x1 <= x0) x1 = x0 + 1;
                                if (y1 <= y0) y1 = y0 + 1;
                                uint32_t ar = 0, ag = 0, ab = 0, aa = 0, k = 0;
                                for (int yy = y0; yy < y1; yy++)
                                    for (int xx = x0; xx < x1; xx++) {
                                        uint32_t v = px[yy * w + xx], a = v >> 24;
                                        ar += ((v >> 16) & 255) * a; ag += ((v >> 8) & 255) * a; ab += (v & 255) * a; aa += a; k++;
                                    }
                                c->ic[y * ICS + x] = aa ? ((aa / k) << 24) | ((ar / aa) << 16) | ((ag / aa) << 8) | (ab / aa) : 0;
                            }
                        c->icst = 1;
                    }
                }
                if (px) kfree(px);
            } else klog(KLOG_WARN, "applib: icon of %s: SHA-512 is not the catalogue's", c->id);
        }
        kfree(b);
        return 1;
    }
    return 0;
}

/* ── install, update, remove ────────────────────────────────────── */

static char g_del_names[64][16];
static int  g_del_n;
static void del_cb(const char *name, int is_dir, uint32_t size)
{
    (void)size;
    if (g_del_n < 64 && name[0] != '.' && (!is_dir || !strcmp(name, "DATA") || !strcmp(name, "data")))
        cpyn(g_del_names[g_del_n++], name, 16);
}
/* Every file in dir; DATA too when keep_data is 0. */
static void clear_dir(const char *dir, int keep_data)
{
    g_del_n = 0;
    vfs_list_dir(dir, del_cb);
    char names[64][16]; int n = g_del_n;
    memcpy(names, g_del_names, sizeof names);
    for (int i = 0; i < n; i++) {
        char p[64]; cat2(p, dir, "/", sizeof p); strcat(p, names[i]);
        if (vfs_is_dir(p)) {
            if (keep_data) continue;
            clear_dir(p, 0);
        }
        vfs_delete(p);
    }
}

static int write_inf(const ce_t *c)
{
    char inf[768], p[48];
    inf[0] = 0;
    strcat(inf, "name="); strcat(inf, c->name); strcat(inf, "\n");
    strcat(inf, "version="); strcat(inf, c->version); strcat(inf, "\n");
    strcat(inf, "author="); strcat(inf, c->author); strcat(inf, "\n");
    strcat(inf, "category="); strcat(inf, c->category); strcat(inf, "\n");
    strcat(inf, "main="); strcat(inf, c->main); strcat(inf, "\n");
    strcat(inf, "min="); strcat(inf, c->min); strcat(inf, "\n");
    strcat(inf, c->net ? "net=1\n" : "net=0\n");
    strcat(inf, c->kind == K_NATIVE ? "kind=native\n" : c->kind == K_FIRMWARE ? "kind=firmware\n" : "kind=python\n");
    if (c->opens[0]) { strcat(inf, "opens="); strcat(inf, c->opens); strcat(inf, "\n"); }
    app_dir(p, c->id); strcat(p, "/APP.INF");
    return vfs_write(p, inf, (uint32_t)strlen(inf)) == (int)strlen(inf) ? 0 : -1;
}

/* v0.9.20: a firmware package's files go to /FIRMWARE, where the drivers
   look (drivers/mt7902.c, usb/btusb.c). Beside each goes its SHA-512, <8
   letters>.S5: the driver takes a file it has no built-in hash for only
   when that is right -- it was, when the signed package was unpacked. */
static int fw_path(char *p, int cap, const char *name, int sum)
{
    cat2(p, "/FIRMWARE/", name, cap);
    int d = 10;
    for (int i = 10; p[i]; i++) { if (p[i] >= 'a' && p[i] <= 'z') p[i] -= 32; }
    if (!sum) return 1;
    while (p[d] && p[d] != '.') d++;
    if (d + 4 > cap) return 0;
    strcpy(p + d, ".S5");
    return 1;
}
static int fw_put(const char *name, const uint8_t *data, uint32_t n)
{
    char p[48], hex[132]; uint8_t h[64];
    if (!vfs_is_dir("/FIRMWARE")) vfs_mkdir("/FIRMWARE");
    fw_path(p, sizeof p, name, 0);
    if (vfs_write(p, (const char *)data, n) != (int)n) return -1;
    sha512_long(h, data, n);
    for (int i = 0; i < 64; i++) { hex[2 * i] = "0123456789abcdef"[h[i] >> 4]; hex[2 * i + 1] = "0123456789abcdef"[h[i] & 15]; }
    fw_path(p, sizeof p, name, 1);
    return vfs_write(p, hex, 128) == 128 ? 0 : -1;
}
/* For the drivers: 1 if data is what a signed package put at /FIRMWARE/NAME */
int applib_firmware_ok(const char *path, const uint8_t *data, uint32_t n)
{
    char p[48], hex[132]; uint8_t h[64], w[64];
    const char *name = path;
    for (const char *q = path; *q; q++) if (*q == '/') name = q + 1;
    if (!fw_path(p, sizeof p, name, 1) || !vfs_exists(p) || vfs_read(p, hex, 129) < 128 || unhex(hex, w, 64)) return 0;
    sha512_long(h, data, n);
    return !same64(h, w);
}
static int is_fw_file(const char *name) { int l = (int)strlen(name); return l > 4 && !strcmp(name + l - 4, ".bin"); }

static int install_(const ce_t *c, uint8_t *b);
static int unpack(const ce_t *c, const uint8_t *b, int n);
/* Download, check and unpack one app. 0, or -1 with g_err. */
static int install(const ce_t *cat)
{
    g_err[0] = 0;
    ce_t *c = (ce_t *)kmalloc(sizeof *c);
    if (!c) { strcpy(g_err, "Not enough memory."); return -1; }
    *c = *cat;
    /* not kmalloc: a big app is more than the heap holds in one piece */
    uint32_t pages = ((uint32_t)c->size + 16u + 4095u) / 4096u;
    uint8_t *b = (uint8_t *)pmm_alloc_contig(pages);
    int rc = -1;
    if (!b) strcpy(g_err, "Not enough memory for this app.");
    else {
        g_want = c->size;
        rc = install_(c, b);
        g_want = 0;
    }
    if (b) pmm_free_contig(b, pages);
    kfree(c);
    return rc;
}
static int install_(const ce_t *c, uint8_t *b)
{
    int n = fetch(c->pkg, b, c->size + 16);
    if (n < 0) return -1;
    uint8_t h[64];
    sha512_long(h, b, (uint32_t)n);
    if (n != c->size || same64(h, c->sha)) {
        strcpy(g_err, "The download is not what the catalogue signed: not installed.");
        klog(KLOG_WARN, "applib: %s: package %d bytes, catalogue says %d, or SHA-512 differs", c->id, n, c->size);
        return -1;
    }
    if (g_now) g_now->state = Q_WRITE;
    bg_critical(1);                   /* no restart with half an app on the disk */
    int rc = unpack(c, b, n);
    bg_critical(0);
    return rc;
}

/* b is the package, checked against the signed catalogue (or, for `app
   add`, taken on the person's word): its files into APPS/<id>. */
static int unpack(const ce_t *c, const uint8_t *b, int n)
{
    /* check every entry before writing any */
    int files = 0, have_main = 0;
    for (int pass = 0; pass < 2; pass++) {
        const uint8_t *p = b, *end = b + n;
        if (n < 5 || memcmp(p, "HAP1\n", 5)) { strcpy(g_err, "Not an app package."); return -1; }
        p += 5;
        if (pass == 1) {
            char d[32]; app_dir(d, c->id);
            if (!vfs_is_dir("APPS")) vfs_mkdir("APPS");
            if (vfs_is_dir(d)) clear_dir(d, 1);
            else vfs_mkdir(d);
        }
        for (;;) {
            if (p + 2 <= end && p[0] == 'E' && p[1] == '\n') break;
            if (p + 2 > end || p[0] != 'F' || p[1] != ' ') { strcpy(g_err, "The package is damaged."); return -1; }
            p += 2;
            uint32_t sz = 0;
            while (p < end && *p >= '0' && *p <= '9') sz = sz * 10 + (uint32_t)(*p++ - '0');
            if (p >= end || *p != ' ') { strcpy(g_err, "The package is damaged."); return -1; }
            p++;
            char name[16]; int k = 0;
            while (p < end && *p != '\n' && k < 15) name[k++] = (char)*p++;
            name[k] = 0;
            if (p >= end || *p != '\n' || !applib_file_ok(name) || sz > (uint32_t)(end - p - 1)) {
                strcpy(g_err, "The package has a file it should not."); return -1;
            }
            p++;
            if (pass == 0) { files++; if (!strcmp(name, c->main)) have_main = 1; }
            else {
                if (c->kind == K_FIRMWARE && is_fw_file(name)) {
                    if (fw_put(name, p, sz)) { strcpy(g_err, "Could not write to /FIRMWARE (is the disk full?)."); return -1; }
                    p += sz;
                    bg_breathe();
                    continue;
                }
                char fp[48]; app_dir(fp, c->id); strcat(fp, "/"); strcat(fp, name);
                if (vfs_write(fp, (const char *)p, sz) != (int)sz) {
                    char d[32]; app_dir(d, c->id); clear_dir(d, 1);      /* give back what half an app took */
                    strcpy(g_err, "Could not write the app's files (is the disk full?)."); return -1;
                }
                bg_breathe();
            }
            p += sz;
        }
        if (pass == 0 && (!files || !have_main)) { strcpy(g_err, "The package has no main file."); return -1; }
    }
    cpyn(g_fresh, c->id, sizeof g_fresh);
    if (write_inf(c)) { strcpy(g_err, "Could not write APP.INF."); return -1; }
    klog(KLOG_INFO, "applib: installed %s %s (%d files)", c->id, c->version, files);
    return 0;
}

static void uninstall(const char *id)
{
    char d[32]; app_dir(d, id);
    int k = inst_find(id);
    if (k >= 0 && g_in[k].kind == K_FIRMWARE)
        for (char *f = g_in[k].opens; *f; ) {         /* for firmware: the files it put there */
            char name[16], p[48]; int n = 0;
            while (*f && *f != ' ' && n < 11) name[n++] = *f++;
            strcpy(name + n, ".bin");
            while (*f == ' ') f++;
            if (!applib_file_ok(name)) break;
            fw_path(p, sizeof p, name, 0); vfs_delete(p);
            fw_path(p, sizeof p, name, 1); vfs_delete(p);
        }
    clear_dir(d, 0);
    vfs_delete(d);
    klog(KLOG_INFO, "applib: removed %s", id);
}

/* ── the job ────────────────────────────────────────────────────── */

static ce_t *cat_find(const char *id) { for (int i = 0; i < g_nc; i++) if (!strcmp(g_c[i].id, id)) return &g_c[i]; return 0; }

static void do_request(req_t *q)
{
    char m[64];
    cat2(m, q->update ? "Updating " : "Installing ", q->name, sizeof m);
    bg_say(m);
    q->state = Q_LOAD; q->pct = 0;
    g_now = q;
    ce_t *c = cat_find(q->id);
    int bad = -1;
    if (c) bad = install(c);
    else strcpy(g_err, "It is no longer in the App Library.");
    g_now = 0;
    if (!bad) applib_scan();
    cpyn(q->err, bad ? g_err[0] ? g_err : "Install failed" : "", sizeof q->err);
    g_err[0] = 0;
    q->bad = bad; q->state = Q_DONE;
    cat2(m, q->name, bad ? q->update ? " was not updated" : " was not installed" : q->update ? " is up to date" : " is installed", sizeof m);
    bg_say(m);
    notif_push(m);
}
static int apps_fn(void *arg)
{
    (void)arg;
    for (;;) {
        if (g_cat_asked != g_cat_done) {
            uint32_t w = g_cat_asked;
            bg_say("Getting the App Library");
            g_cat_run = 1;
            g_cat_bad = load_catalog();
            g_cat_run = 0;
            cpyn(g_cat_err, g_err, sizeof g_cat_err);
            g_err[0] = 0;
            g_cat_done = w;
            bg_say("");
            continue;
        }
        req_t *q = 0;
        for (int i = 0; i < QN; i++) if (g_q[i].state == Q_WAIT && (!q || g_q[i].no < q->no)) q = &g_q[i];
        if (q) { do_request(q); continue; }
        if (!g_icons || !load_next_icon()) return 0;
        bg_say("Getting the icons");
    }
}
/* The job, if it is not running. What it left half done, it crashed on. */
static void apps_kick(void)
{
    if (bg_busy(BG_APPS)) return;
    for (int i = 0; i < QN; i++)
        if (g_q[i].state == Q_LOAD || g_q[i].state == Q_WRITE) {
            g_q[i].state = Q_DONE; g_q[i].bad = -1;
            strcpy(g_q[i].err, "The install stopped by an error: try again.");
        }
    g_now = 0; g_want = 0;
    if (g_cat_run) {
        g_cat_run = 0; g_cat_done = g_cat_asked; g_cat_bad = -1;
        strcpy(g_cat_err, "The App Library could not be read.");
    }
    int work = g_cat_asked != g_cat_done;
    for (int i = 0; i < QN; i++) work |= g_q[i].state == Q_WAIT;
    for (int i = 0; i < g_nc && g_icons; i++) work |= !g_c[i].icst;
    if (work) bg_start(BG_APPS, "The App Library", apps_fn, 0);
}
static uint32_t cat_ask(void)
{
    uint32_t n = g_cat_asked;
    if (n == g_cat_done) n = ++g_cat_asked;
    apps_kick();
    return n;
}
/* Ask for an app. 0: too many are waiting. */
static req_t *q_add(const char *id, const char *name, int update)
{
    req_t *q = q_active(id);
    if (q) return q;
    for (int i = 0; i < QN; i++)
        if (g_q[i].state == Q_FREE || (g_q[i].state == Q_DONE && (!q || (q->state == Q_DONE && g_q[i].no < q->no)))) q = &g_q[i];
    if (!q) return 0;
    memset(q, 0, sizeof *q);
    cpyn(q->id, id, sizeof q->id); cpyn(q->name, name, sizeof q->name);
    q->update = update; q->no = ++g_qno; q->state = Q_WAIT;
    apps_kick();
    return q;
}

/* ── the window ─────────────────────────────────────────────────── */

static int g_blit_top;             /* v0.9.20.2: rows above this stay as they are (the header, over the list) */
static void blit_icon(int x, int y, const uint32_t *ic, int s)
{
    int cw, ch; uint32_t *cv = vga_wm_canvas(&cw, &ch);
    if (!cv || !ic) return;
    for (int yy = 0; yy < s; yy++) {
        int dy = y + yy; if (dy < g_blit_top || dy >= ch) continue;
        for (int xx = 0; xx < s; xx++) {
            int dx = x + xx; if (dx < 0 || dx >= cw) continue;
            /* the source pixels under this one, averaged (alpha weighted) */
            int x0 = xx * ICS / s, x1 = (xx + 1) * ICS / s, y0 = yy * ICS / s, y1 = (yy + 1) * ICS / s;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            uint32_t ar = 0, ag = 0, ab = 0, aa = 0, k = 0;
            for (int sy = y0; sy < y1; sy++)
                for (int sx = x0; sx < x1; sx++) {
                    uint32_t u = ic[sy * ICS + sx], ua = u >> 24;
                    ar += ((u >> 16) & 255) * ua; ag += ((u >> 8) & 255) * ua; ab += (u & 255) * ua; aa += ua; k++;
                }
            if (!aa) continue;
            uint32_t a = aa / k, v = (a << 24) | ((ar / aa) << 16) | ((ag / aa) << 8) | (ab / aa);
            uint32_t *d = &cv[dy * cw + dx];
            if (a == 255) { *d = v & 0xFFFFFF; continue; }
            uint32_t rb = (((v & 0xFF00FFu) * a) + ((*d & 0xFF00FFu) * (255 - a))) >> 8;
            uint32_t g  = (((v & 0x00FF00u) * a) + ((*d & 0x00FF00u) * (255 - a))) >> 8;
            *d = (rb & 0xFF00FFu) | (g & 0x00FF00u);
        }
    }
}
static void placeholder_icon(int x, int y, int s, const char *name, const pxui_theme_t *t)
{
    px_round(x, y, s, s, s / 4, t->accent, t->bg);
    char l[2] = { name && name[0] ? name[0] : '?', 0 };
    pxui_text_px(x + s / 2 - px_text_w(l, s / 2, 1) / 2, y + s / 2 - px_text_h(s / 2, 1) / 2, l, s / 2, 1, t->on_accent, t->accent, s);
}

static int has_update(const ce_t *c)
{
    int k = inst_find(c->id);
    return k >= 0 && applib_vercmp(g_in[k].version, c->version) < 0;
}
static int too_new(const ce_t *c) { return c->min[0] && applib_vercmp(HAVENDOS_VER_NUM, c->min) < 0; }

static int ci_contains(const char *h, const char *n)
{
    if (!*n) return 1;
    for (; *h; h++) {
        int i = 0;
        while (n[i] && h[i]) {
            char a = h[i], b = n[i];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            i++;
        }
        if (!n[i]) return 1;
    }
    return 0;
}

static int confirm(const char *title, const char *msg, const char *yes)
{
    const char *b[2] = { yes, "Cancel" };
    int r = pxui_dialog(title, msg, b, 2);
    return r == 0;
}

static void do_install(const ce_t *c, int is_update)
{
    char id[12], name[28];                    /* the list may change while it is asked */
    strcpy(id, c->id); strcpy(name, c->name);
    if (!is_update && c->net) {
        char m[160]; cat2(m, name, " wants to use the internet. Its files stay in its own folder either way.", sizeof m);
        if (!confirm("Install?", m, "Install")) return;
    }
    if (!q_add(id, name, is_update)) toast_info("Eight apps are waiting already: try again when one is done.");
}

/* How far an app's download is, where its button was */
static void draw_request(const req_t *q, prect_t r, uint32_t bg)
{
    const pxui_theme_t *t = pxui_theme();
    char l[24]; int lh = pxui_line_h(), y = r.y + (r.h - lh - 12) / 2;
    if (q->state == Q_LOAD) klog_snprintf(l, sizeof l, "%d %%", q->pct);
    else strcpy(l, q->state == Q_WAIT ? "Waiting" : q->update ? "Updating" : "Installing");
    pxui_text(r.x + (r.w - pxui_text_w(l)) / 2, y, l, t->muted, bg, r.w);
    int pct = q->state == Q_LOAD ? q->pct : q->state == Q_WRITE ? 100 : 0, w = r.w * pct / 100;
    px_round(r.x, y + lh + 6, r.w, 6, 3, t->border, bg);
    if (w >= 6) px_round(r.x, y + lh + 6, w, 6, 3, t->accent, t->border);
}

void app_applib(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if (!pxui_begin()) {
        vga_clear(); vga_puts("The App Library draws in pixels: open it from the desktop. Press a key.");
        keyboard_waitchar(); return;
    }
    pxui_end();
    int tab = 0, sel = -1, again = 1, kf = 0;   /* kf: the card the keys are on */
    /* v0.9.20.2: the list moves by pixels, not by a card at a time (Kyan,
       23 Dec): top is where it is, goal where it glides to, grab the
       scrollbar under the button (how far below its top) */
    int top = 0, goal = 0, grab = -1; uint32_t moved = 0;
    /* a control above ended the frame (pxui_end) and did something:
       draw again at once, with this frame's input spent */
#define RESTART { memset(&in, 0, sizeof in); in.key = -1; again = 1; continue; }
    char q[48] = ""; int qfocus = 0;
    pxui_take_wheel(1);
    char sid[12] = "";                        /* the app of sel, if the list changes */
    uint32_t gen = g_cat_gen, cat_seen;
    pxui_watch_jobs(1);                       /* a frame whenever the job has news */
    g_icons = 1;
    if (!g_loaded) cat_ask(); else apps_kick();
    cat_seen = g_loaded ? g_cat_done : g_cat_done + 1;
    for (;;) {
        apps_kick();
        if (gen != g_cat_gen) {
            gen = g_cat_gen;
            if (sel >= 0) { ce_t *c = cat_find(sid); sel = c ? (int)(c - g_c) : -1; }
        }
        for (int i = 0; i < QN; i++)
            if (g_q[i].state == Q_DONE && !g_q[i].told) { g_q[i].told = 1; if (g_q[i].bad) toast_error(g_q[i].err); }
        int cat_busy = g_cat_asked != g_cat_done;
        if (!cat_busy && cat_seen != g_cat_done) { cat_seen = g_cat_done; if (g_cat_bad && g_loaded) toast_error(g_cat_err); }
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), pad = 20;
        px_fill(0, 0, W, H, t->bg);
        g_blit_top = 0;
        pxui_hover_hits();

        int nupd = 0;
        for (int i = 0; i < g_nc; i++) if (has_update(&g_c[i])) nupd++;

        if (sel >= 0 && sel < g_nc) {
            /* ── one app ── */
            ce_t *c = &g_c[sel];
            prect_t back = { pad, pad, 96, lh + 14 };
            if (pxui_button(back, "< Back", 0, 1, &in) || in.key == '\b') { sel = -1; pxui_end(); RESTART }
            int y = back.y + back.h + 20, isz = 96;
            if (c->icst == 1) blit_icon(pad, y, c->ic, isz); else placeholder_icon(pad, y, isz, c->name, t);
            int tx = pad + isz + 20;
            pxui_text_px(tx, y + 4, c->name, t->px * 2, 1, t->text, t->bg, W - tx - pad);
            char line[128]; cat2(line, c->author, "", sizeof line);
            pxui_text(tx, y + 4 + px_text_h(t->px * 2, 1) + 6, line, t->muted, t->bg, W - tx - pad);
            char kb[12]; utoa((uint32_t)((c->size + 1023) / 1024), kb, 10);
            cat2(line, c->category, "  -  version ", sizeof line); strcat(line, c->version); strcat(line, "  -  "); strcat(line, kb); strcat(line, " KB");
            pxui_text(tx, y + 4 + px_text_h(t->px * 2, 1) + 6 + lh + 4, line, t->muted, t->bg, W - tx - pad);
            /* the buttons */
            int k = inst_find(c->id), by = y + isz + 20, bx = pad, bw = 140, bh = lh + 16;
            req_t *rq = q_find(c->id);
            if (rq && rq->state != Q_DONE) {
                draw_request(rq, (prect_t){ bx, by, 2 * bw, bh }, t->bg);
                pxui_text(bx + 2 * bw + 20, by + 8, "You can do something else meanwhile, or close this window.", t->muted, t->bg, W - pad - (bx + 2 * bw + 20));
            } else if (too_new(c)) {
                cat2(line, "Needs HavenDOS ", c->min, sizeof line); strcat(line, " or newer: update first (Updates app).");
                pxui_text(bx, by + 8, line, t->danger, t->bg, W - 2 * pad);
            } else if (k < 0) {
                prect_t r = { bx, by, bw, bh };
                if (pxui_button(r, "Install", 1, 1, &in) || in.key == '\n') { pxui_end(); do_install(c, 0); RESTART }
            } else {
                if (c->kind != K_FIRMWARE) {
                    prect_t r = { bx, by, bw, bh };
                    if (pxui_button(r, "Open", 1, 1, &in) || in.key == '\n') { pxui_end(); desktop_open_app(g_in[k].regid); RESTART }
                    bx += bw + 12;
                }
                if (has_update(c)) {
                    prect_t u = { bx, by, bw, bh };
                    if (pxui_button(u, "Update", 0, 1, &in)) { pxui_end(); do_install(c, 1); RESTART }
                    bx += bw + 12;
                }
                prect_t d = { bx, by, bw, bh };
                if (pxui_button(d, "Remove", 0, 1, &in)) {
                    pxui_end();
                    char id[12]; strcpy(id, c->id);
                    char m[120]; cat2(m, "Remove ", c->name, sizeof m);
                    strcat(m, c->kind == K_FIRMWARE ? "? The hardware stops working until it is installed again." : " and the files it saved?");
                    if (confirm("Remove app", m, "Remove")) {
                        if (q_active(id)) toast_info("It is being installed: remove it when that is done.");
                        else { uninstall(id); applib_scan(); toast_info("Removed"); }
                    }
                    RESTART
                }
            }
            y = by + bh + 24;
            if (rq && rq->state == Q_DONE && rq->bad) { pxui_text(pad, y, rq->err, t->danger, t->bg, W - 2 * pad); y += lh + 14; }
            if (c->kind != K_FIRMWARE) {
                pxui_text_px(pad, y, "Permissions", t->px, 1, t->text, t->bg, W - 2 * pad); y += lh + 6;
                pxui_text(pad, y, c->net ? "Uses the internet." : "No internet.", t->muted, t->bg, W - 2 * pad); y += lh + 2;
                /* a native app is not walled in the way Python is: do not say it is */
                char root[32]; app_dir(root, c->id);
                pxui_text(pad, y, c->kind == K_NATIVE ? userland_ready() && nativeapp_ring3(c->id, root)
                                                      ? "Runs in ring 3: a crash stays in the app. Checked and signed by the HavenDOS project."
                                                      : "Runs as a full program, not in a sandbox. Checked and signed by the HavenDOS project."
                                                      : "Keeps its files in its own folder; cannot read yours or other apps'.", t->muted, t->bg, W - 2 * pad); y += lh + 18;
            }
            pxui_text_px(pad, y, "About", t->px, 1, t->text, t->bg, W - 2 * pad); y += lh + 6;
            if (c->summary[0]) { pxui_text(pad, y, c->summary, t->text, t->bg, W - 2 * pad); y += lh + 6; }
            for (const char *p = c->desc; *p && y < H - lh; ) {
                char l[208]; int i = 0;
                while (*p && *p != '\n' && i < 207) l[i++] = *p++;
                l[i] = 0; if (*p == '\n') p++;
                pxui_text(pad, y, l, t->muted, t->bg, W - 2 * pad); y += lh + 4;
            }
        } else {
            /* ── the lists ── */
            pxui_text_px(pad, pad, "App Library", t->px * 2, 1, t->text, t->bg, W / 2);
            int ty = pad + px_text_h(t->px * 2, 1) + 14;
            static const char *const TABS[3] = { "Discover", "Installed", "Updates" };
            int tx = pad;
            for (int i = 0; i < 3; i++) {
                char lab[24]; strcpy(lab, TABS[i]);
                if (i == 2 && nupd) { char nb[8]; utoa((uint32_t)nupd, nb, 10); strcat(lab, " ("); strcat(lab, nb); strcat(lab, ")"); }
                prect_t r = { tx, ty, pxui_text_w(lab) + 36, lh + 14 };
                if (pxui_button(r, lab, tab == i, 1, &in) && tab != i) { tab = i; top = goal = 0; kf = 0; }
                tx += r.w + 8;
            }
            prect_t sr = { W - pad - 260, ty, 260, lh + 14 };
            if (sr.x > tx + 12) pxui_textfield(sr, q, sizeof q, &qfocus, "Search", &in);
            if (g_loaded || g_nin) {
                prect_t rr = { W - pad - 110, pad + 6, 110, lh + 14 };
                if (pxui_button(rr, cat_busy ? "Loading" : "Refresh", 0, !cat_busy, &in) || (in.key == 0x13F /* F5 */ && !cat_busy)) {
                    pxui_end(); cat_ask(); RESTART
                }
            }
            int y0 = ty + lh + 14 + 20;

            if (cat_busy && !g_loaded) {
                pxui_text(pad, y0, "Getting the App Library...", t->muted, t->bg, W - 2 * pad);
                y0 += lh + 20;
            } else if (g_cat_bad && !g_loaded) {
                pxui_text(pad, y0, g_cat_err, t->danger, t->bg, W - 2 * pad);
                prect_t r = { pad, y0 + lh + 16, 120, lh + 14 };
                if (pxui_button(r, "Try again", 1, 1, &in)) { pxui_end(); cat_ask(); RESTART }
                y0 += lh * 2 + 50;
            }

            /* which cards: catalogue entries, or installed apps the catalogue lacks */
            int list[MAXC + MAXI], nl = 0;
            for (int i = 0; i < g_nc; i++) {
                ce_t *c = &g_c[i];
                if (tab == 1 && inst_find(c->id) < 0) continue;
                if (tab == 2 && !has_update(c)) continue;
                if (!ci_contains(c->name, q) && !ci_contains(c->summary, q) && !ci_contains(c->author, q)) continue;
                list[nl++] = i;
            }
            if (tab == 1)
                for (int k = 0; k < g_nin; k++) {
                    int known = 0;
                    for (int i = 0; i < g_nc; i++) if (!strcmp(g_c[i].id, g_in[k].id)) known = 1;
                    if (!known && ci_contains(g_in[k].name, q)) list[nl++] = MAXC + k;
                }
            if (!nl) {
                const char *m = tab == 2 ? "Everything is up to date." : tab == 1 ? "No apps installed yet: find some under Discover."
                              : !g_loaded ? "" : q[0] ? "Nothing matches that." : "The App Library is empty for now.";
                pxui_text(pad, y0, m, t->muted, t->bg, W - 2 * pad);
            }
            /* a grid of cards */
            int cw = 340, chh = 96, gap = 14;
            int cols = (W - 2 * pad + gap) / (cw + gap); if (cols < 1) cols = 1;
            cw = (W - 2 * pad - (cols - 1) * gap) / cols;
            int rows = (nl + cols - 1) / cols;
            int vis = H - y0 - 4, all = rows * (chh + gap) - gap + pad;     /* what shows, and all of it */
            if (vis < chh) vis = chh;
            int maxtop = all > vis ? all - vis : 0;
            /* the keys: arrows move between cards, Enter opens one,
               Tab and Shift+Tab change the tab */
            if (!qfocus && nl) {
                if (in.key == 0x14D) kf++;
                if (in.key == 0x14B) kf--;
                if (in.key == 0x150) kf += cols;
                if (in.key == 0x148) kf -= cols;
                if (in.key == 0x147) kf = 0;          /* Home */
                if (in.key == 0x14F) kf = nl - 1;     /* End */
            }
            if (!qfocus && in.focus_next) { tab = (tab + 3 + in.focus_next) % 3; top = goal = 0; kf = 0; }
            if (kf >= nl) kf = nl - 1;
            if (kf < 0) kf = 0;
            if (in.key >= 0x147 && in.key <= 0x150 && !qfocus) {
                int ky = kf / cols * (chh + gap);                          /* all of its card in view */
                if (ky < goal) goal = ky;
                if (ky + chh + 6 > goal + vis) goal = ky + chh + 6 - vis;
            }
            if (!qfocus && (in.key == 0x149 || in.key == 0x151)) goal += (in.key == 0x149 ? -1 : 1) * (vis - gap - lh);   /* PgUp, PgDn */
            goal -= in.wheel * (chh + gap) * 3 / 4;
            /* the scrollbar: a drag moves the list with it, a click beside it a page */
            prect_t bar = { W - 12, y0, 10, vis - 4 };
            int bh = maxtop ? bar.h * vis / all : 0; if (bh < 32) bh = 32;
            int by = maxtop ? bar.y + (bar.h - bh) * top / maxtop : bar.y;
            if (maxtop && in.pressed && pxui_hit(bar, &in)) {
                if (in.my >= by && in.my < by + bh) grab = in.my - by;
                else goal += (in.my < by ? -1 : 1) * (vis - gap - lh);
                in.pressed = 0;
            }
            if (!in.down || !maxtop) grab = -1;
            if (grab >= 0) goal = top = (in.my - grab - bar.y) * maxtop / (bar.h - bh > 0 ? bar.h - bh : 1);
            if (goal > maxtop) goal = maxtop;
            if (goal < 0) goal = 0;
            if (top > maxtop) top = maxtop;
            if (top < 0) top = 0;
            /* glide: a quarter of what is left every 16 ms */
            {
                uint32_t now = boot_ms(), el = now - moved;
                if (top == goal) moved = now;
                else {
                    if (el > 48) el = 16;                  /* it stood still until now */
                    for (; el >= 8 && top != goal; el -= el < 16 ? el : 16) {
                        int d = (goal - top) / 4;
                        top += d ? d : goal > top ? 1 : -1;
                    }
                    moved = now;
                }
            }
            if (maxtop) by = bar.y + (bar.h - bh) * top / maxtop;
            if (in.my < y0) in.pressed = 0;                /* a card slid under the header is not there */
            px_canvas_clip(0, y0 - 3, W, H); g_blit_top = y0 - 3;
            prect_t under = { 0, y0, W, H - y0 };
            int in_list = pxui_hit(under, &in);
            if (!qfocus && in.key == '\n' && nl && list[kf] < MAXC) { sel = list[kf]; strcpy(sid, g_c[sel].id); pxui_end(); RESTART }
            for (int j = top / (chh + gap) * cols; j < nl; j++) {
                int col = j % cols, row = j / cols;
                prect_t r = { pad + col * (cw + gap), y0 + row * (chh + gap) - top, cw, chh };
                if (r.y >= H) break;
                int hov = pxui_hit(r, &in) && in_list && grab < 0;
                uint32_t cb = hov ? t->raised : t->panel;
                if (j == kf && !qfocus) px_round(r.x - 2, r.y - 2, r.w + 4, r.h + 4, t->rad + 8, t->accent, t->bg);
                px_round(r.x, r.y, r.w, r.h, t->rad + 6, cb, j == kf && !qfocus ? t->accent : t->bg);
                int isz = 64, ix = r.x + 16, iy = r.y + (r.h - isz) / 2;
                const char *nm, *sub, *who; int act = 0; ce_t *c = 0; int k;
                if (list[j] >= MAXC) { k = list[j] - MAXC; nm = g_in[k].name; sub = "Installed; no longer in the App Library"; who = g_in[k].author; }
                else {
                    c = &g_c[list[j]]; nm = c->name; sub = c->summary; who = c->author;
                    k = inst_find(c->id);
                    act = too_new(c) ? 0 : k < 0 ? 1 : has_update(c) ? 2 : c->kind == K_FIRMWARE ? 0 : 3;
                }
                if (c && c->icst == 1) blit_icon(ix, iy, c->ic, isz);
                else if (k >= 0 && wm_icon_find(g_in[k].regid) >= 0) px_icon(ix + (isz - 48) / 2, iy + (isz - 48) / 2, wm_icon_find(g_in[k].regid), 48, cb);
                else placeholder_icon(ix, iy, isz, nm, t);
                int tx2 = ix + isz + 14, bw = 88, tw = r.x + r.w - tx2 - bw - 24;
                pxui_text_px(tx2, r.y + 14, nm, t->px, 1, t->text, cb, tw);
                pxui_text(tx2, r.y + 14 + lh + 2, who, t->muted, cb, tw);
                pxui_text(tx2, r.y + 14 + 2 * lh + 6, sub, t->muted, cb, tw);
                static const char *const ACT[4] = { "", "Get", "Update", "Open" };
                if (c && too_new(c)) {
                    char nd[32]; cat2(nd, "Needs ", c->min, sizeof nd);
                    pxui_text(r.x + r.w - 14 - pxui_text_w(nd), r.y + (r.h - lh) / 2, nd, t->muted, cb, bw + 60);
                }
                prect_t b = { r.x + r.w - bw - 14, r.y + (r.h - (lh + 12)) / 2, bw, lh + 12 };
                int used = 0;
                req_t *rq = c ? q_active(c->id) : 0;
                if (rq) { act = 0; draw_request(rq, b, cb); }
                if (act && pxui_button(b, ACT[act], act != 3, 1, &in)) {
                    used = 1; pxui_end();
                    if (act == 3) desktop_open_app(g_in[k].regid);
                    else do_install(c, act == 2);
                    break;
                }
                if (!used && in.pressed && hov && c) { sel = list[j]; strcpy(sid, c->id); }
                else if (!used && in.pressed && hov && !c && k >= 0 && k < g_nrun) desktop_open_app(g_in[k].regid);
            }
            g_blit_top = 0;
            if (!px_canvas_active()) RESTART        /* a card's button ended the frame */
            px_canvas_clip(0, 0, W, H);
            if (maxtop) {
                int hot = grab >= 0 || pxui_hit(bar, &in);
                prect_t th = { bar.x + (hot ? 1 : 3), by, hot ? 8 : 5, bh };
                px_round(th.x, th.y, th.w, th.h, th.w / 2, hot ? t->muted : t->border, t->bg);
            }
            if (top != goal || grab >= 0) again = 2;   /* still gliding: the next frame at once */
        }
        pxui_present();
        pxui_end();
        /* after any input, one more frame at once, so what it changed shows */
        int glide = again == 2;
        int was = again || in.key >= 0 || in.pressed || in.released || in.wheel;
        again = 0;
        if (glide) kpoll_sleep_ms(8);
        if (was) pxui_poll(&in);
        else pxui_wait(&in);
        if (in.key == 0x1B) {
            if (chrome_take_close && chrome_take_close()) break;   /* the window's X */
            if (sel >= 0) { sel = -1; in.key = -1; again = 1; }
            else if (!qfocus) break;
        }
    }
#undef RESTART
    g_icons = 0;                              /* a download goes on without the window */
    pxui_watch_jobs(0);
    pxui_take_wheel(0);
}

/* Haven Browser comes with HavenDOS. Its package (apps/havenweb, built from
   this source) is carried in the kernel and unpacked by the App Library's own
   code, so from then on it is an app like the others: it runs in ring 3, gets
   its updates from the catalogue, and can be removed.
   APPS/BUNDLED says which version was put there. Without that file a person
   who removes the browser would find it back at the next start. */
#define BUNDLED "APPS/BUNDLED"
__asm__(".section .rodata\n.balign 16\nhavenweb_hap:\n.incbin \"apps/havenweb/build/havenweb.hap\"\nhavenweb_hap_end:\n.previous\n");
extern const uint8_t havenweb_hap[], havenweb_hap_end[];
static const uint8_t *hap_find(const uint8_t *b, int n, const char *want, uint32_t *len);
static void bundled_browser(void)
{
    int n = (int)(havenweb_hap_end - havenweb_hap);
    uint32_t len = 0;
    const uint8_t *info = hap_find(havenweb_hap, n, "app.inf", &len);
    char inf[1024], have[16], value[16];
    ce_t *c = (ce_t *)kmalloc(sizeof *c);
    if (!c) return;
    memset(c, 0, sizeof *c);
    if (info && len < sizeof inf) {
        memcpy(inf, info, len); inf[len] = 0;
        inf_value(inf, "id", c->id, sizeof c->id);
        inf_value(inf, "name", c->name, sizeof c->name);
        inf_value(inf, "version", c->version, sizeof c->version);
        inf_value(inf, "author", c->author, sizeof c->author);
        inf_value(inf, "category", c->category, sizeof c->category);
        inf_value(inf, "main", c->main, sizeof c->main);
        inf_value(inf, "min", c->min, sizeof c->min);
        inf_value(inf, "net", value, sizeof value); c->net = value[0] == '1';
        c->kind = K_NATIVE;
    }
    if (strcmp(c->id, "havenweb") || !c->name[0] || !applib_file_ok(c->main) || too_new(c)) {
        klog(KLOG_WARN, "applib: the browser in this kernel is not a package it can use");
        kfree(c); return;
    }
    int r = vfs_read("APPS/havenweb/APP.INF", inf, sizeof inf - 1);
    have[0] = 0;
    if (r > 0) { inf[r] = 0; inf_value(inf, "version", have, sizeof have); }
    /* An older one is replaced (DATA stays), a newer one left alone. Without
       the note it was never put there, or not to the end: APP.INF is the first
       file of the package, so it proves nothing. With the note and no browser,
       the person took it away. */
    int cmp = r > 0 ? applib_vercmp(have, c->version) : 0;
    if (cmp < 0 || (!cmp && !vfs_exists(BUNDLED))) {
        vfs_delete(BUNDLED);               /* a start that is cut off here tries again */
        g_err[0] = 0;
        if (unpack(c, havenweb_hap, n)) {
            klog(KLOG_WARN, "applib: the browser was not installed: %s", g_err);
            g_err[0] = 0; kfree(c); return;
        }
        r = 1;
    }
    if (r > 0 && !vfs_exists(BUNDLED)) vfs_write(BUNDLED, c->version, (uint32_t)strlen(c->version));
    kfree(c);
}

/* at boot, from the desktop: the installed apps into Start */
void applib_boot(void) { bundled_browser(); applib_scan(); }

/* ── the `app` command ──────────────────────────────────────────── */

extern int vga_cols(void);
static void put_row(const char *id, const char *name, const char *ver, const char *what)
{
    char l[128]; int n = 0;
    const char *f[3] = { id, name, ver }; static const int w[3] = { 10, 26, 10 };
    for (int k = 0; k < 3; k++) {
        int i = 0;
        for (; f[k][i] && i < w[k] - 1; i++) l[n++] = f[k][i];
        for (; i < w[k]; i++) l[n++] = ' ';
    }
    int max = vga_cols() - n;             /* one line each */
    if (max > (int)sizeof l - n) max = (int)sizeof l - n;
    if (max > 1) cpyn(l + n, what, max); else l[n] = 0;
    vga_puts(l); vga_puts("\n");
}
/* The job does it; this waits for it and shows how far it is, and every
   other window works meanwhile. */
static int cmd_get(const ce_t *c, int update)
{
    req_t *q = q_add(c->id, c->name, update);
    if (!q) { vga_puts("Eight apps are waiting already: try again when one is done.\n"); return -1; }
    uint32_t no = q->no;
    char name[28]; strcpy(name, q->name);
    vga_puts(update ? "Updating " : "Installing "); vga_puts(name); vga_puts(" ");
    bg_follow_t f = { 0, { 0 } };
    for (int dots = 0; q->no == no && q->state != Q_DONE; ) {
        for (; dots < q->pct * 40 / 100; dots++) vga_puts(".");
        if (bg_follow(&f)) { vga_puts("\nIt goes on in the background.\n"); return -1; }
        apps_kick();
    }
    bg_follow_end(&f);
    vga_puts("\n");
    if (q->no == no && q->bad) { vga_puts(q->err); vga_puts("\n"); q->told = 1; return -1; }
    vga_puts(name); vga_puts(update ? " is up to date.\n" : " is installed.\n");
    return 0;
}
static int cmd_catalog(void)
{
    /* during a download the list that is there will do */
    if (g_loaded && g_now) return 0;
    uint32_t n = cat_ask();
    bg_follow_t f = { 0, { 0 } };
    while ((int32_t)(g_cat_done - n) < 0) {
        if (bg_follow(&f)) return -1;
        apps_kick();
    }
    bg_follow_end(&f);
    if (g_cat_bad) { vga_puts(g_cat_err); vga_puts("\n"); }
    return g_cat_bad;
}

/* `app add <file.hap>`: a package from a disk, made by sdk/hvbuild.py. It
   carries its own app.inf, and nobody signed it, so it asks first. */
static const uint8_t *hap_find(const uint8_t *b, int n, const char *want, uint32_t *len)
{
    const uint8_t *p = b + 5, *end = b + n;
    if (n < 7 || memcmp(b, "HAP1\n", 5)) return 0;
    while (end - p > 4 && p[0] == 'F' && p[1] == ' ') {
        uint32_t sz = 0; int k = 0; char name[16];
        for (p += 2; p < end && *p >= '0' && *p <= '9'; p++) sz = sz * 10 + (uint32_t)(*p - '0');
        if (p < end) p++;
        while (p < end && *p != '\n') { if (k < 15) name[k++] = (char)*p; p++; }
        name[k] = 0;
        if (p >= end || sz > (uint32_t)(end - p - 1)) return 0;
        p++;
        if (!strcmp(name, want)) { *len = sz; return p; }
        p += sz;
    }
    return 0;
}
static int32_t g_fsize; static char g_fname[32];
static void fsize_cb(const char *name, int is_dir, uint32_t size)
{
    int i = 0;
    for (; name[i] && g_fname[i]; i++) if ((name[i] | 32) != (g_fname[i] | 32)) return;
    if (!name[i] && !g_fname[i] && !is_dir) g_fsize = (int32_t)size;
}
static void cmd_add(const char *path)
{
    char dir[96]; int cut = -1;
    cpyn(dir, path, sizeof dir);
    for (int i = 0; dir[i]; i++) if (dir[i] == '/') cut = i;
    cpyn(g_fname, dir + cut + 1, sizeof g_fname);
    if (cut >= 0) dir[cut ? cut : 1] = 0; else strcpy(dir, ".");
    g_fsize = -1;
    vfs_list_dir(dir, fsize_cb);
    /* the live system's own disk does not list files in its root: read it
       to see how long it is */
    int known = g_fsize >= 0;
    if (!known && vfs_exists(path) && !vfs_is_dir(path)) g_fsize = 8 << 20;
    if (g_fsize < 16 || (uint32_t)g_fsize > PKG_MAX) { vga_puts("There is no package there: app add /USB/MYAPP.HAP\n"); return; }
    { extern int hdef_open_ok(const char *);             /* v0.9.21.6 */
      if (!hdef_open_ok(path)) { vga_puts("HavenDefender stopped it: it was not added.\n"); return; } }
    uint32_t pages = ((uint32_t)g_fsize + 16u + 4095u) / 4096u, il = 0;
    uint8_t *b = (uint8_t *)pmm_alloc_contig(pages);
    ce_t *c = (ce_t *)kmalloc(sizeof *c);
    char inf[768]; const uint8_t *ip = 0;
    if (b && c) {
        int n = vfs_read(path, (char *)b, (uint32_t)g_fsize + 1u);
        memset(c, 0, sizeof *c);
        if (known ? n == g_fsize : n > 16 && n < g_fsize) ip = hap_find(b, n, "app.inf", &il);
        if (ip && il < sizeof inf) {
            memcpy(inf, ip, il); inf[il] = 0;
            char v[16];
            inf_value(inf, "id", c->id, sizeof c->id); inf_value(inf, "name", c->name, sizeof c->name);
            inf_value(inf, "version", c->version, sizeof c->version); inf_value(inf, "author", c->author, sizeof c->author);
            inf_value(inf, "category", c->category, sizeof c->category); inf_value(inf, "main", c->main, sizeof c->main);
            inf_value(inf, "min", c->min, sizeof c->min); inf_value(inf, "opens", c->opens, sizeof c->opens);
            inf_value(inf, "net", v, sizeof v); c->net = v[0] == '1';
            inf_value(inf, "kind", v, sizeof v); c->kind = !strcmp(v, "native") ? K_NATIVE : K_PYTHON;
        }
        g_err[0] = 0;
        if (!ip || !applib_id_ok(c->id) || !c->name[0] || !applib_file_ok(c->main)) vga_puts("That is not a package made with the HavenDOS SDK.\n");
        else if (too_new(c)) { vga_puts("It needs HavenDOS "); vga_puts(c->min); vga_puts(".\n"); }
        else if (q_active(c->id)) vga_puts("That app is being installed: try again when it is done.\n");
        else {
            vga_puts(c->name); vga_puts(" "); vga_puts(c->version); vga_puts(" by "); vga_puts(c->author);
            vga_puts("\nNobody checked this package. ");
            vga_puts(c->kind == K_NATIVE ? "It can do anything on this computer.\n" : "It runs in the Python sandbox.\n");
            vga_puts("Install it only if you made it or trust who did. Install? (y/n) ");
            int k = keyboard_waitchar();
            vga_puts(k == 'y' || k == 'Y' ? "y\n" : "n\n");
            if (k == 'y' || k == 'Y') {
                if (unpack(c, b, n)) { vga_puts(g_err); vga_puts("\n"); }
                else { applib_scan(); vga_puts(c->name); vga_puts(" is installed: it is in Start.\n"); }
            }
        }
    } else vga_puts("Not enough memory.\n");
    if (c) kfree(c);
    if (b) pmm_free_contig(b, pages);
}

/* v0.9.20: a word the shell does not know. An installed app opens by its
   id (or by the command it had when it was inside HavenDOS); one that can
   be had says how. 0: not an app. */
int applib_shell_word(const char *w)
{
    static const char *const was[] = { "paint", "quiz", "hacker", "fortune", "asciiart" };      /* bpkg's */
    const char *id = strcmp(w, "ascii-art") ? w : "asciiart";
    applib_scan();
    int k = inst_find(id);
    if (k >= 0 && k < g_nrun) {
        if (desktop_open_app(g_in[k].regid) < 0) vga_puts("Apps open on the desktop.\n");
        return 1;
    }
    int is = cat_find(id) != 0;
    for (unsigned i = 0; i < sizeof was / sizeof was[0]; i++) is |= !strcmp(id, was[i]);
    if (!is) return 0;
    vga_puts(w); vga_puts(" is in the App Library: app install "); vga_puts(id); vga_puts("\n");
    return 1;
}

/* How many apps have memory of their own, of how many that can. For Settings. */
int applib_ring3_count(int *of)
{
    int k = 0;
    if (!g_scanned) applib_scan();
    for (int i = 0; i < g_nrun; i++) { char root[32]; app_dir(root, g_in[i].id); k += nativeapp_ring3(g_in[i].id, root) != 0; }
    for (int i = 0; i < ring3apps_count(); i++) k += ring3apps_on(i) != 0;
    *of = g_nrun + ring3apps_count();
    return k;
}
/* app ring3 [<id> [on|off|auto]]: which apps have memory of their own, and
   cannot reach the rest of HavenDOS (shell/nativeapp.c). `auto` is what
   Settings > Security says for all of them. */
static void cmd_ring3(const char *arg)
{
    char id[16]; int n = 0;
    while (*arg && *arg != ' ') { if (n < 15) id[n++] = *arg; arg++; }
    id[n] = 0;
    while (*arg == ' ') arg++;
    int k = n ? inst_find(id) : -1, on = !strcmp(arg, "on") ? 1 : !strcmp(arg, "off") ? 0 : !strcmp(arg, "auto") ? -1 : -2;
    static const char *const where[2] = { "ring 0: part of the system", "ring 3: memory of its own" };
    int b = n && k < 0 ? ring3apps_find(id) : -1;                /* a built-in one */
    if (b >= 0) {
        if (*arg && on < -1) { vga_puts("app ring3 <id> on|off|auto\n"); return; }
        if (*arg && ring3apps_set(b, on) < 0) { vga_puts("That could not be saved.\n"); return; }
        put_row(id, ring3apps_name(b), "", where[ring3apps_on(b)]);
        return;
    }
    if (n && (k < 0 || k >= g_nrun)) { vga_puts("That app is not installed: `app` lists the ones that are.\n"); return; }
    if (n && *arg) {
        char root[32]; app_dir(root, id);
        if (on < -1) { vga_puts("app ring3 <id> on|off|auto\n"); return; }
        if (nativeapp_set_ring3(root, on) < 0) { vga_puts("That could not be saved.\n"); return; }
    }
    for (int i = 0; i < g_nrun; i++) {
        if (n && i != k) continue;
        char root[32]; app_dir(root, g_in[i].id);
        put_row(g_in[i].id, g_in[i].name, "", where[nativeapp_ring3(g_in[i].id, root) != 0]);
    }
    for (int i = 0; !n && i < ring3apps_count(); i++) put_row(ring3apps_id(i), ring3apps_name(i), "", where[ring3apps_on(i)]);
    if (!n) { vga_puts("For all apps at once: Settings > Security, now "); vga_puts(cfg_ring3_apps() ? "on.\n" : "off.\n"); }
}

/* app [list | search <word> | install <id> | remove <id> | update [<id>] |
   open <id> | ring3 ...] -- the same catalogue, checks and folders as the
   window. */
void app_shell_cmd(const char *verb, const char *arg)
{
    applib_scan();
    if (!verb[0] || !strcmp(verb, "installed")) {
        if (!g_nin) vga_puts("No apps installed. `app list` shows what there is.\n");
        for (int i = 0; i < g_nin; i++) put_row(g_in[i].id, g_in[i].name, g_in[i].version, g_in[i].category);
        return;
    }
    int k = arg[0] ? inst_find(arg) : -1;
    if (!strcmp(verb, "remove")) {
        if (k < 0) { vga_puts("That app is not installed: `app` lists the ones that are.\n"); return; }
        if (q_active(arg)) { vga_puts("That app is being installed: remove it when that is done.\n"); return; }
        char name[28]; strcpy(name, g_in[k].name);
        uninstall(arg); applib_scan();
        vga_puts(name); vga_puts(" is removed.\n");
        return;
    }
    if (!strcmp(verb, "open")) {
        if (k < 0 || k >= g_nrun) vga_puts("That app is not installed: `app` lists the ones that are.\n");
        else if (desktop_open_app(g_in[k].regid) < 0) vga_puts("Apps open on the desktop.\n");
        return;
    }
    if (!strcmp(verb, "add") && arg[0]) { cmd_add(arg); return; }
    if (!strcmp(verb, "ring3")) { cmd_ring3(arg); return; }
    int ls = !strcmp(verb, "list"), se = !strcmp(verb, "search"), in = !strcmp(verb, "install"), up = !strcmp(verb, "update");
    if ((!ls && !se && !in && !up) || ((se || in) && !arg[0])) {
        vga_puts("app                 the installed apps\napp list            everything in the App Library\n"
                 "app search <word>\napp install <id>\napp update [<id>]\napp remove <id>\napp open <id>\n"
                 "app add <file.hap>  a package from a disk\n"
                 "app ring3           which apps run with memory of their own\n");
        return;
    }
    if (cmd_catalog()) return;
    if (ls || se) {
        int shown = 0;
        for (int i = 0; i < g_nc; i++) {
            ce_t *c = &g_c[i];
            if (se && !ci_contains(c->name, arg) && !ci_contains(c->summary, arg) && !ci_contains(c->id, arg)) continue;
            char what[96];
            cat2(what, too_new(c) ? "needs a newer HavenDOS" : has_update(c) ? "update ready" : inst_find(c->id) >= 0 ? "installed" : c->summary, "", sizeof what);
            put_row(c->id, c->name, c->version, what);
            shown++;
        }
        if (!shown) vga_puts("Nothing matches that.\n");
        return;
    }
    if (up && !arg[0]) {
        int n = 0;
        for (int i = 0; i < g_nc; i++) if (has_update(&g_c[i]) && !too_new(&g_c[i])) { n++; if (cmd_get(&g_c[i], 1)) return; }
        if (!n) vga_puts("Every app is up to date.\n");
        return;
    }
    ce_t *c = cat_find(arg);
    if (!c) { vga_puts("There is no app with that id: `app list` shows them.\n"); return; }
    if (too_new(c)) { vga_puts("It needs HavenDOS "); vga_puts(c->min); vga_puts(": run `update` first.\n"); return; }
    if (k >= 0 && !has_update(c)) { vga_puts("It is installed, and up to date.\n"); return; }
    if (k < 0 && c->net) vga_puts("This app uses the internet.\n");
    cmd_get(c, k >= 0);
}
