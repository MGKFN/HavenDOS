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
   This app downloads catalog.txt and catalog.sig from there, checks the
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
#include "../include/update_key.h"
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
#define PKG_MAX (5u * 1024 * 1024)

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
    int  net;
} inst_t;
static inst_t g_in[MAXI];
static int g_nin;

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

/* Reads APPS/ again; registers icons; tells the desktop. */
void applib_scan(void)
{
    for (int i = 0; i < g_nin; i++) wm_icon_unregister(g_in[i].regid);
    g_nin = 0; g_scan_n = 0;
    if (vfs_is_dir("APPS")) vfs_list_dir("APPS", scan_cb);
    char inf[1024];
    for (int k = 0; k < g_scan_n && g_nin < MAXI; k++) {
        char p[48]; app_dir(p, g_scan_names[k]); strcat(p, "/APP.INF");
        int n = vfs_read(p, inf, sizeof inf - 1);
        if (n <= 0) continue;
        inf[n] = 0;
        inst_t *a = &g_in[g_nin];
        memset(a, 0, sizeof *a);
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
        register_icon(a->id, a->regid);
        g_nin++;
    }
    if (desktop_apps_changed) desktop_apps_changed();
}

int applib_count(void) { return g_nin; }
const char *applib_regid(int i)    { return i >= 0 && i < g_nin ? g_in[i].regid : ""; }
const char *applib_name(int i)     { return i >= 0 && i < g_nin ? g_in[i].name : ""; }
const char *applib_category(int i) { return i >= 0 && i < g_nin ? g_in[i].category : ""; }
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

static void applib_run(int slot)
{
    if (slot < 0 || slot >= g_nin) return;
    inst_t a = g_in[slot];                 /* a copy: a rescan may move the table */
    if (!pxui_begin()) {
        vga_clear(); vga_puts("App Library apps draw in pixels: open them from the desktop. Press a key.");
        keyboard_waitchar(); return;
    }
    pxui_end();
    char root[32]; app_dir(root, a.id);
    klog(KLOG_INFO, "applib: run %s %s (%s%s)", a.id, a.version, a.main, a.net ? ", net" : "");
    int run = -1;
    for (int k = 0; k < 8 && run < 0; k++) if (!g_runs[k].buf) run = k;
    char *out = (char *)kmalloc(OUTCAP);
    if (run >= 0 && out) { out[0] = 0; g_runs[run].task = task_current(); g_runs[run].n = 0; g_runs[run].buf = out; }
    haven_sandbox(root, a.net);
    python_set_output(out_hook);
    int rc = python_main(a.main);
    python_set_output(0);
    haven_sandbox("", 0);
    if (run >= 0 && out) g_runs[run].buf = 0;
    /* a crash: show what Python said, the end of it */
    const char *said = out ? out : "";
    const char *tb = strstr(said, "Traceback");
    if (rc < 0 || tb) {
        const char *m = tb ? tb : said;
        int l = (int)strlen(m);
        if (l > 600) m += l - 600;
        klog(KLOG_WARN, "applib: %s stopped: %s", a.id, m);
        static const char *const ok[] = { "Close" };
        char title[48]; cat2(title, a.name, " stopped", sizeof title);
        if (pxui_begin()) { pxui_dialog(title, m[0] ? m : "It ended with an error.", ok, 1); pxui_end(); }
    }
    if (out) kfree(out);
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
    int  net, size, iconsize;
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

/* body into buf (cap bytes); the length, or -1 with g_err set */
static int fetch(const char *name, uint8_t *buf, int cap)
{
    char url[224]; cat2(url, g_base, name, sizeof url);
    http_resp_t r; memset(&r, 0, sizeof r);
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
            else if (!strcmp(line, "main")) cpyn(c->main, v, sizeof c->main);
            else if (!strcmp(line, "size")) c->size = atou(v);
            else if (!strcmp(line, "sha512")) { if (strlen(v) != 128 || unhex(v, c->sha, 64)) c->size = -1; }
            else if (!strcmp(line, "pkg")) cpyn(c->pkg, v, sizeof c->pkg);
            else if (!strcmp(line, "icon")) cpyn(c->icon, v, sizeof c->icon);
            else if (!strcmp(line, "iconsize")) c->iconsize = atou(v);
            else if (!strcmp(line, "iconsha")) { if (strlen(v) != 128 || unhex(v, c->iconsha, 64)) c->iconsize = -1; }
            else if (!strcmp(line, "end")) {
                if (c->name[0] && c->version[0] && c->size > 0 && (uint32_t)c->size <= PKG_MAX && c->pkg[0]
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
    const char *pre = "havendos-apps-v1\n";
    int pl = (int)strlen(pre);
    memcpy(buf, pre, (size_t)pl);
    int n = fetch("catalog.txt", buf + pl, cap - pl);
    if (n < 0) { kfree(buf); return -1; }
    char sigtxt[160];
    int sn = fetch("catalog.sig", (uint8_t *)sigtxt, sizeof sigtxt);
    uint8_t sig[64];
    if (sn < 128 || unhex(sigtxt, sig, 64)) {
        if (sn >= 0) strcpy(g_err, "The catalogue is not signed, so it was not trusted.");
        kfree(buf); return -1;
    }
    if (crypto_ed25519_check(sig, upd_pubkey, buf, (size_t)(pl + n)) != 0) {
        strcpy(g_err, "The catalogue's signature is wrong, so it was not trusted.");
        klog(KLOG_WARN, "applib: catalogue signature BAD (%d bytes from %s)", n, g_base);
        kfree(buf); return -1;
    }
    /* good: only now does the list on screen give way to it */
    free_icons(); g_nc = 0;
    char *t = (char *)buf + pl;
    t[n] = 0;
    uint32_t serial;
    if (parse_catalog(t, &serial)) { kfree(buf); return -1; }
    kfree(buf);
    uint32_t seen = read_serial();
    if (serial < seen) {
        klog_snprintf(g_err, sizeof g_err, "This catalogue (%u) is older than one already seen (%u), so it was not trusted.", serial, seen);
        g_nc = 0; return -1;
    }
    if (serial > seen) {
        char s[16]; utoa(serial, s, 10);
        if (!vfs_is_dir("APPS")) vfs_mkdir("APPS");
        vfs_write("APPS/SERIAL", s, (uint32_t)strlen(s));
    }
    klog(KLOG_INFO, "applib: catalogue %u: %d apps, signature good", serial, g_nc);
    g_loaded = 1;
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
    char inf[512], p[48];
    inf[0] = 0;
    strcat(inf, "name="); strcat(inf, c->name); strcat(inf, "\n");
    strcat(inf, "version="); strcat(inf, c->version); strcat(inf, "\n");
    strcat(inf, "author="); strcat(inf, c->author); strcat(inf, "\n");
    strcat(inf, "category="); strcat(inf, c->category); strcat(inf, "\n");
    strcat(inf, "main="); strcat(inf, c->main); strcat(inf, "\n");
    strcat(inf, "min="); strcat(inf, c->min); strcat(inf, "\n");
    strcat(inf, c->net ? "net=1\n" : "net=0\n");
    app_dir(p, c->id); strcat(p, "/APP.INF");
    return vfs_write(p, inf, (uint32_t)strlen(inf)) == (int)strlen(inf) ? 0 : -1;
}

/* Download, check and unpack one app. 0, or -1 with g_err. */
static int install(const ce_t *c)
{
    g_err[0] = 0;
    uint8_t *b = (uint8_t *)kmalloc((size_t)c->size + 16);
    if (!b) { strcpy(g_err, "Not enough memory for this app."); return -1; }
    int n = fetch(c->pkg, b, c->size + 16);
    if (n < 0) { kfree(b); return -1; }
    uint8_t h[64];
    crypto_sha512(h, b, (size_t)n);
    if (n != c->size || same64(h, c->sha)) {
        strcpy(g_err, "The download is not what the catalogue signed: not installed.");
        klog(KLOG_WARN, "applib: %s: package %d bytes, catalogue says %d, or SHA-512 differs", c->id, n, c->size);
        kfree(b); return -1;
    }
    /* check every entry before writing any */
    int files = 0, have_main = 0;
    for (int pass = 0; pass < 2; pass++) {
        const uint8_t *p = b, *end = b + n;
        if (n < 5 || memcmp(p, "HAP1\n", 5)) { strcpy(g_err, "Not an app package."); kfree(b); return -1; }
        p += 5;
        if (pass == 1) {
            char d[32]; app_dir(d, c->id);
            if (!vfs_is_dir("APPS")) vfs_mkdir("APPS");
            if (vfs_is_dir(d)) clear_dir(d, 1);
            else vfs_mkdir(d);
        }
        for (;;) {
            if (p + 2 <= end && p[0] == 'E' && p[1] == '\n') break;
            if (p + 2 > end || p[0] != 'F' || p[1] != ' ') { strcpy(g_err, "The package is damaged."); kfree(b); return -1; }
            p += 2;
            uint32_t sz = 0;
            while (p < end && *p >= '0' && *p <= '9') sz = sz * 10 + (uint32_t)(*p++ - '0');
            if (p >= end || *p != ' ') { strcpy(g_err, "The package is damaged."); kfree(b); return -1; }
            p++;
            char name[16]; int k = 0;
            while (p < end && *p != '\n' && k < 15) name[k++] = (char)*p++;
            name[k] = 0;
            if (p >= end || *p != '\n' || !applib_file_ok(name) || sz > (uint32_t)(end - p - 1)) {
                strcpy(g_err, "The package has a file it should not."); kfree(b); return -1;
            }
            p++;
            if (pass == 0) { files++; if (!strcmp(name, c->main)) have_main = 1; }
            else {
                char fp[48]; app_dir(fp, c->id); strcat(fp, "/"); strcat(fp, name);
                if (vfs_write(fp, (const char *)p, sz) != (int)sz) {
                    strcpy(g_err, "Could not write the app's files (is the disk full?)."); kfree(b); return -1;
                }
            }
            p += sz;
        }
        if (pass == 0 && (!files || !have_main)) { strcpy(g_err, "The package has no main file."); kfree(b); return -1; }
    }
    kfree(b);
    if (write_inf(c)) { strcpy(g_err, "Could not write APP.INF."); return -1; }
    klog(KLOG_INFO, "applib: installed %s %s (%d files)", c->id, c->version, files);
    return 0;
}

static void uninstall(const char *id)
{
    char d[32]; app_dir(d, id);
    clear_dir(d, 0);
    vfs_delete(d);
    klog(KLOG_INFO, "applib: removed %s", id);
}

/* ── the window ─────────────────────────────────────────────────── */

static void blit_icon(int x, int y, const uint32_t *ic, int s)
{
    int cw, ch; uint32_t *cv = vga_wm_canvas(&cw, &ch);
    if (!cv || !ic) return;
    for (int yy = 0; yy < s; yy++) {
        int dy = y + yy; if (dy < 0 || dy >= ch) continue;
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

static void status_frame(const char *msg)
{
    if (!pxui_begin()) return;
    const pxui_theme_t *t = pxui_theme();
    int W = pxui_w(), H = pxui_h(), lh = pxui_line_h();
    prect_t r = { W / 2 - 220, H / 2 - lh * 2, 440, lh * 4 };
    pxui_panel(r, t->panel);
    pxui_text(r.x + 20, r.y + lh * 3 / 2, msg, t->text, t->panel, r.w - 40);
    pxui_present();
    pxui_end();
}

static int confirm(const char *title, const char *msg, const char *yes)
{
    const char *b[2] = { yes, "Cancel" };
    int r = pxui_dialog(title, msg, b, 2);
    return r == 0;
}

static int do_install(ce_t *c, int is_update)
{
    if (!is_update && c->net) {
        char m[160]; cat2(m, c->name, " wants to use the internet. Its files stay in its own folder either way.", sizeof m);
        if (!confirm("Install?", m, "Install")) return 0;
    }
    char s[80]; cat2(s, is_update ? "Updating " : "Installing ", c->name, sizeof s); strcat(s, "...");
    status_frame(s);
    if (install(c)) { toast_error(g_err[0] ? g_err : "Install failed"); return -1; }
    applib_scan();
    char m[64]; cat2(m, c->name, is_update ? " is up to date" : " is installed: it is in Start", sizeof m);
    toast_success(m);
    return 0;
}

void app_applib(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if (!pxui_begin()) {
        vga_clear(); vga_puts("The App Library draws in pixels: open it from the desktop. Press a key.");
        keyboard_waitchar(); return;
    }
    pxui_end();
    int tab = 0, sel = -1, top = 0, again = 1, kf = 0;   /* kf: the card the keys are on */
    /* a control above ended the frame (pxui_end) and did something:
       draw again at once, with this frame's input spent */
#define RESTART { memset(&in, 0, sizeof in); in.key = -1; again = 1; continue; }
    char q[48] = ""; int qfocus = 0;
    pxui_take_wheel(1);
    if (!g_loaded) { status_frame("Getting the App Library..."); load_catalog(); }
    for (;;) {
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), pad = 20;
        px_fill(0, 0, W, H, t->bg);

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
            if (too_new(c)) {
                cat2(line, "Needs HavenDOS ", c->min, sizeof line); strcat(line, " or newer: update first (Updates app).");
                pxui_text(bx, by + 8, line, t->danger, t->bg, W - 2 * pad);
            } else if (k < 0) {
                prect_t r = { bx, by, bw, bh };
                if (pxui_button(r, "Install", 1, 1, &in) || in.key == '\n') { pxui_end(); do_install(c, 0); RESTART }
            } else {
                prect_t r = { bx, by, bw, bh };
                if (pxui_button(r, "Open", 1, 1, &in) || in.key == '\n') { pxui_end(); desktop_open_app(g_in[k].regid); RESTART }
                bx += bw + 12;
                if (has_update(c)) {
                    prect_t u = { bx, by, bw, bh };
                    if (pxui_button(u, "Update", 0, 1, &in)) { pxui_end(); do_install(c, 1); RESTART }
                    bx += bw + 12;
                }
                prect_t d = { bx, by, bw, bh };
                if (pxui_button(d, "Remove", 0, 1, &in)) {
                    pxui_end();
                    char m[120]; cat2(m, "Remove ", c->name, sizeof m); strcat(m, " and the files it saved?");
                    if (confirm("Remove app", m, "Remove")) { uninstall(c->id); applib_scan(); toast_info("Removed"); }
                    RESTART
                }
            }
            y = by + bh + 24;
            pxui_text_px(pad, y, "Permissions", t->px, 1, t->text, t->bg, W - 2 * pad); y += lh + 6;
            pxui_text(pad, y, c->net ? "Uses the internet." : "No internet.", t->muted, t->bg, W - 2 * pad); y += lh + 2;
            pxui_text(pad, y, "Keeps its files in its own folder; cannot read yours or other apps'.", t->muted, t->bg, W - 2 * pad); y += lh + 18;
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
                if (pxui_button(r, lab, tab == i, 1, &in) && tab != i) { tab = i; top = 0; }
                tx += r.w + 8;
            }
            prect_t sr = { W - pad - 260, ty, 260, lh + 14 };
            if (sr.x > tx + 12) pxui_textfield(sr, q, sizeof q, &qfocus, "Search", &in);
            if (g_loaded || g_nin) {
                prect_t rr = { W - pad - 110, pad + 6, 110, lh + 14 };
                if (pxui_button(rr, "Refresh", 0, 1, &in) || in.key == 0x13F /* F5 */) {
                    pxui_end(); status_frame("Getting the App Library...");
                    if (load_catalog()) toast_error(g_err);
                    RESTART
                }
            }
            int y0 = ty + lh + 14 + 20;

            if (g_err[0] && !g_loaded) {
                pxui_text(pad, y0, g_err, t->danger, t->bg, W - 2 * pad);
                prect_t r = { pad, y0 + lh + 16, 120, lh + 14 };
                if (pxui_button(r, "Try again", 1, 1, &in)) { pxui_end(); status_frame("Getting the App Library..."); load_catalog(); RESTART }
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
            int rows_vis = (H - y0 - pad) / (chh + gap); if (rows_vis < 1) rows_vis = 1;
            int rows = (nl + cols - 1) / cols;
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
            if (!qfocus && in.focus_next) { tab = (tab + 3 + in.focus_next) % 3; top = 0; kf = 0; }
            if (kf >= nl) kf = nl - 1;
            if (kf < 0) kf = 0;
            if (in.key >= 0x147 && in.key <= 0x150 && !qfocus) {
                if (kf / cols < top) top = kf / cols;
                if (kf / cols >= top + rows_vis) top = kf / cols - rows_vis + 1;
            }
            if (in.wheel) top -= in.wheel;
            if (top > rows - rows_vis) top = rows - rows_vis;
            if (top < 0) top = 0;
            if (!qfocus && in.key == '\n' && nl && list[kf] < MAXC) { sel = list[kf]; pxui_end(); RESTART }
            for (int j = top * cols; j < nl && j < (top + rows_vis) * cols; j++) {
                int col = j % cols, row = j / cols - top;
                prect_t r = { pad + col * (cw + gap), y0 + row * (chh + gap), cw, chh };
                int hov = pxui_hit(r, &in);
                uint32_t cb = hov ? t->raised : t->panel;
                if (j == kf && !qfocus) px_round(r.x - 2, r.y - 2, r.w + 4, r.h + 4, t->rad + 8, t->accent, t->bg);
                px_round(r.x, r.y, r.w, r.h, t->rad + 6, cb, j == kf && !qfocus ? t->accent : t->bg);
                int isz = 64, ix = r.x + 16, iy = r.y + (r.h - isz) / 2;
                const char *nm, *sub, *who; int act = 0; ce_t *c = 0; int k;
                if (list[j] >= MAXC) { k = list[j] - MAXC; nm = g_in[k].name; sub = "Installed; no longer in the App Library"; who = g_in[k].author; }
                else {
                    c = &g_c[list[j]]; nm = c->name; sub = c->summary; who = c->author;
                    k = inst_find(c->id);
                    act = too_new(c) ? 0 : k < 0 ? 1 : has_update(c) ? 2 : 3;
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
                if (act && pxui_button(b, ACT[act], act != 3, 1, &in)) {
                    used = 1; pxui_end();
                    if (act == 3) desktop_open_app(g_in[k].regid);
                    else do_install(c, act == 2);
                    break;
                }
                if (!used && in.pressed && hov && c) { sel = list[j]; }
                else if (!used && in.pressed && hov && !c && k >= 0) desktop_open_app(g_in[k].regid);
            }
            if (!px_canvas_active()) RESTART        /* a card's button ended the frame */
        }
        pxui_present();
        pxui_end();
        /* after any input, one more frame at once, so what it changed shows;
           icons arrive one a frame while nothing else happens */
        int was = again || in.key >= 0 || in.pressed || in.released || in.wheel;
        again = 0;
        if (was) pxui_poll(&in);
        else if (g_loaded && load_next_icon()) pxui_poll(&in);
        else pxui_wait(&in);
        if (in.key == 0x1B) {
            if (chrome_take_close && chrome_take_close()) break;   /* the window's X */
            if (sel >= 0) { sel = -1; in.key = -1; again = 1; }
            else if (!qfocus) break;
        }
    }
#undef RESTART
    pxui_take_wheel(0);
}

/* at boot, from the desktop: the installed apps into Start */
void applib_boot(void) { applib_scan(); }
