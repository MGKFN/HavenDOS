/* shell/defender.c -- HavenDefender, v0.9.21.6: scans, live protection, the
 * ransomware shield and the quarantine. shell/hdengine.c decides what is
 * malware; this file decides when to ask it, and what happens then.
 *
 * Kyan, 29 Dec 2026: "Build in defender against real virus malware etc".
 *
 * WHEN FILES ARE LOOKED AT
 *   written    every vfs_write() comes past hdef_pre_write(), so a download,
 *              a copy from a stick and Save As are all seen before a byte is
 *              on the disk
 *   opened     File Manager, `python`, `boot`, Retro PC and `app add`
 *   a stick    when it goes in (behind, HDK_USB)
 *   asked for  the scans in the app, File Manager's menu and `defender scan`
 *
 * THE SHIELD. Ransomware needs no fingerprint: a program that turns one file
 * after another into noise is one. While a Python or H program runs, the first
 * change it makes to a file that was there before keeps the old contents in
 * memory; when three files became noise, ten were deleted or twenty written
 * over, it is stopped and they are put back.
 *
 * WHAT IT CANNOT DO, and the app says so: new malware nobody has published
 * yet, unless it does something the rules or the shield know; apps from the
 * App Library in ring 0, which can go past the file system (their packages are
 * signed, that is their protection); and programs of Windows do not run here,
 * so those are found for the sake of the PC the stick goes to next.
 *
 * QUARANTINE  QUARANT/Q0001.HDQ with every byte changed (XOR), so nothing can
 * run or open it, and so no other scanner trips over it; INDEX.TXT says where
 * it came from, ALLOW.TXT which files the person trusts (SHA-256),
 * HISTORY.TXT what happened, DEFS.DAT the newest definitions as they were
 * downloaded, signature and all: it is checked again at every start.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/defender.h"
#include "../include/bgjob.h"
#include "../include/klog.h"
#include "../include/task.h"
#include "../include/rtc.h"
#include "../include/vga.h"
#include "../include/toast.h"
#include "../include/blkdev.h"
#include "../include/usbvol.h"
#include "../include/http.h"
#include "../include/net.h"
#include "../include/update_key.h"
#include "../third_party/monocypher/monocypher-ed25519.h"

extern void *kmalloc(size_t);
extern void  kfree(void *);
extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);
extern int   vfs_read(const char *, char *, uint32_t), vfs_read_at(const char *, uint32_t, char *, uint32_t);
extern int   vfs_write(const char *, const char *, uint32_t), vfs_delete(const char *), vfs_rename(const char *, const char *);
extern int   vfs_exists(const char *), vfs_is_dir(const char *), vfs_mkdir(const char *), vfs_file_size(const char *), vfs_using_fat16(void);
extern void  vfs_list_dir(const char *, void (*cb)(const char *, int, uint32_t));
extern int   cfg_defender(void); extern void cfg_set_defender(int), cfg_save(void);
extern int   current_user_admin(void);
extern const char *current_username(void);
extern uint32_t get_ticks(void);
extern uint32_t usb_hotplug_settled(void);
extern void  notif_push(const char *);
extern int   vga_wm_on(void), wm_idle_ok(void);
extern int   keyboard_waitchar(void);
extern int   login_is_up(void);                          /* shell/login.c */
extern int   shield_panel_run(const char *title, const char *a, const char *b, const char *c, const char *yes, const char *no, int bad);  /* shell/startmenu.c */
extern int   desktop_open_app(const char *);

#define QDIR   "QUARANT"
#define STICK  "USB"          /* bus-label-ok: the name of the stick's folder, a path, not a label on a disk */
#define QN     64
#define HITS   64
#define ALLOWS 128
#define HLINES 100
#define HLEN   200
#define WHOLE  (32u << 20)                   /* bigger files are read in pieces */
#define PIECE  (256u << 10)

__asm__(".section .rodata\n.balign 16\nhd_defs:\n.incbin \"defender/defs.bin\"\nhd_defs_end:\n.previous\n");
extern const uint8_t hd_defs[], hd_defs_end[];

static int      g_started, g_loaded, g_newer, g_blocked;
static uint32_t g_seq;
static uint8_t  g_self[TASK_MAX + TASK_JOBS + 1];      /* this task's file work is our own */
static int slot(void) { int s = task_ready() ? task_current() : 0; return s < 0 || s > TASK_MAX + TASK_JOBS ? 0 : s; }
#define SELF_ON()  g_self[slot()]++
#define SELF_OFF() g_self[slot()]--

uint32_t hdef_seq(void)     { return g_seq; }
int      hdef_blocked(void) { return g_blocked; }
int      hdef_on(int w)     { return (cfg_defender() & w) != 0; }
int hdef_switch(int w, int on)
{
    if (!on && !current_user_admin()) return 0;
    cfg_set_defender(on ? cfg_defender() | w : cfg_defender() & ~w);
    cfg_save(); g_seq++;
    return 1;
}

/* ── words ───────────────────────────────────────────────────────────── */

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static const char *bare(const char *p) { while (*p == '/') p++; return p; }
static int under(const char *path, const char *dir)
{
    path = bare(path);
    while (*dir && up(*path) == *dir) { path++; dir++; }
    return !*dir && (!*path || *path == '/');
}
static const char *leaf(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }
static void cpy(char *o, const char *s, int cap) { int i = 0; for (; s[i] && i < cap - 1; i++) o[i] = s[i] == '\t' || s[i] == '\n' || s[i] == '\r' ? ' ' : s[i]; o[i] = 0; }
static void add(char *o, const char *s, int cap) { int n = (int)strlen(o); cpy(o + n, s, cap - n); }
static void now(char *o)
{
    uint8_t d = 1, m = 1, h = 0, mi = 0, s = 0; uint16_t y = 2026;
    rtc_get_date(&d, &m, &y); rtc_get_time(&h, &mi, &s);
    int v[5] = { y, m, d, h, mi }; char *p = o;
    for (int i = 0; i < 5; i++) {
        if (!i) { *p++ = (char)('0' + v[0] / 1000 % 10); *p++ = (char)('0' + v[0] / 100 % 10); }
        *p++ = (char)('0' + v[i] / 10 % 10); *p++ = (char)('0' + v[i] % 10);
        *p++ = "-- : "[i];
    }
    p[-1] = 0;
}
static void hex(char *o, const uint8_t *h) { for (int i = 0; i < 32; i++) { o[i * 2] = "0123456789abcdef"[h[i] >> 4]; o[i * 2 + 1] = "0123456789abcdef"[h[i] & 15]; } o[64] = 0; }
static int nib(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int unhex(const char *s, uint8_t *o, int n)
{
    for (int i = 0; i < n; i++) { int a = nib(s[i * 2]), b = a < 0 ? -1 : nib(s[i * 2 + 1]); if (b < 0) return 0; o[i] = (uint8_t)(a << 4 | b); }
    return 1;
}
const char *hdef_how_text(int how, int level)
{
    switch (how) {
    case HDW_HASH:     return "It is a known malware file: its fingerprint is on the list.";
    case HDW_RULE:     return level == HD_MALWARE ? "It has text in it that only this malware has." : "It does things that malware often does. It can be innocent.";
    case HDW_DISGUISE: return "It is a program that looks like a document or a picture.";
    case HDW_BOMB:     return "It is a small zip that unpacks to an enormous size.";
    }
    return "";
}
static int is_test(const char *name) { return !strncmp(name, "EICAR", 5); }
const char *hdef_hit_text(const hdef_hit_t *h)
{
    return is_test(h->name) ? "It is the test file that every virus scanner knows. It is harmless." : hdef_how_text(h->how, h->level);
}
const char *hd_how_text(const hd_found_t *f) { return hdef_how_text(f->how, f->level); }

/* ── the files in QUARANT ────────────────────────────────────────────── */

static hdef_q_t g_q[QN];      static int g_qn;
static uint8_t  g_al[ALLOWS][32]; static int g_aln;
static char     g_h[HLINES][HLEN]; static int g_hn;
static int      g_read, g_lost;                         /* lost: INDEX.TXT is there and would not read */

int             hdef_qn(void)   { hdef_ready(); return g_qn; }
const hdef_q_t *hdef_q(int i)   { return i >= 0 && i < g_qn ? &g_q[i] : 0; }
int             hdef_hn(void)   { hdef_ready(); return g_hn; }
const char     *hdef_h(int i)   { return i >= 0 && i < g_hn ? g_h[i] : ""; }

static char *slurp(const char *name, int *n)
{
    int k = vfs_exists(name) ? vfs_file_size(name) : -1;
    if (k < 0 || k > (4 << 20)) return 0;
    char *b = (char *)kmalloc((size_t)k + 1);
    if (!b) return 0;
    *n = k ? vfs_read(name, b, (uint32_t)k) : 0;
    if (*n < 0) { kfree(b); return 0; }
    b[*n] = 0;
    return b;
}
static char *line_of(char **p)                          /* the next line, without its end */
{
    char *l = *p, *e = l;
    if (!*l) return 0;
    while (*e && *e != '\n') e++;
    *p = *e ? e + 1 : e;
    if (e > l && e[-1] == '\r') e[-1] = 0;
    *e = 0;
    return l;
}
static int is_qname(const char *s)                      /* Q0001.HDQ */
{
    if (strlen(s) != 9 || s[0] != 'Q' || strcmp(s + 5, ".HDQ")) return 0;
    for (int i = 1; i < 5; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}
static void read_lists(void)
{
    int n; char *b, *p, *l;
    if (g_read) return;
    g_read = 1;
    b = slurp(QDIR "/INDEX.TXT", &n);
    g_lost = !b && vfs_exists(QDIR "/INDEX.TXT");
    if (b) {
        for (p = b; (l = line_of(&p)) != 0 && g_qn < QN; ) {
            char *f[7]; int k = 0;                       /* file raw size sha name when path */
            for (f[k++] = l; *l && k < 7; l++) if (*l == '\t') { *l = 0; f[k++] = l + 1; }
            hdef_q_t *q = &g_q[g_qn];
            memset(q, 0, sizeof *q);
            if (k < 7 || !is_qname(f[0]) || strlen(f[3]) != 64 || !unhex(f[3], q->sha, 32)) continue;
            strcpy(q->file, f[0]); q->raw = f[1][0] == '1';
            for (const char *s = f[2]; *s >= '0' && *s <= '9'; s++) q->size = q->size * 10u + (uint32_t)(*s - '0');
            cpy(q->name, f[4], sizeof q->name); cpy(q->when, f[5], sizeof q->when); cpy(q->path, f[6], sizeof q->path);
            char full[32]; strcpy(full, QDIR "/"); strcat(full, q->file);
            if (q->path[0] && vfs_exists(full)) g_qn++;
        }
        kfree(b);
    }
    if ((b = slurp(QDIR "/ALLOW.TXT", &n)) != 0) {
        for (p = b; (l = line_of(&p)) != 0 && g_aln < ALLOWS; ) if (strlen(l) >= 64 && unhex(l, g_al[g_aln], 32)) g_aln++;
        kfree(b);
    }
    if ((b = slurp(QDIR "/HISTORY.TXT", &n)) != 0) {
        for (p = b; (l = line_of(&p)) != 0; ) {
            if (g_hn == HLINES) { memmove(g_h[0], g_h[1], sizeof g_h - HLEN); g_hn--; }
            cpy(g_h[g_hn++], l, HLEN);
        }
        kfree(b);
    }
}
static int put_file(const char *name, const char *d, uint32_t n)
{
    SELF_ON();
    if (!vfs_is_dir(QDIR)) vfs_mkdir(QDIR);
    int ok = vfs_write(name, d, n) == (int)n;
    SELF_OFF();
    return ok;
}
static int save_index(void)
{
    if (g_lost) return 0;                               /* not over the list that is there */
    int cap = g_qn * 400 + 1, o = 0;
    char *b = (char *)kmalloc((size_t)cap);
    if (!b) return 0;
    for (int i = 0; i < g_qn; i++) {
        hdef_q_t *q = &g_q[i]; char h[65]; hex(h, q->sha);
        klog_snprintf(b + o, (size_t)(cap - o), "%s\t%d\t%u\t%s\t%s\t%s\t%s\n", q->file, q->raw, q->size, h, q->name, q->when, q->path);
        o += (int)strlen(b + o);
    }
    int ok = put_file(QDIR "/INDEX.TXT", b, (uint32_t)o);
    kfree(b);
    return ok;
}
static void note(const char *a, const char *b, const char *c)     /* into the history */
{
    char t[20], *l; now(t);
    if (g_hn == HLINES) { memmove(g_h[0], g_h[1], sizeof g_h - HLEN); g_hn--; }
    l = g_h[g_hn++];
    cpy(l, t, HLEN); add(l, "  ", HLEN); add(l, a, HLEN); add(l, b, HLEN); add(l, c, HLEN);
    klog(KLOG_INFO, "defender: %s", l + 18);
    int cap = g_hn * HLEN + 1, o = 0;
    char *x = (char *)kmalloc((size_t)cap);
    g_seq++;
    if (!x) return;
    for (int i = 0; i < g_hn; i++) { int n = (int)strlen(g_h[i]); memcpy(x + o, g_h[i], (size_t)n); o += n; x[o++] = '\n'; }
    put_file(QDIR "/HISTORY.TXT", x, (uint32_t)o);
    kfree(x);
}
static int allowed(const uint8_t *sha)
{
    read_lists();
    for (int i = 0; i < g_aln; i++) if (!memcmp(g_al[i], sha, 32)) return 1;
    return 0;
}
static void allow(const uint8_t *sha)
{
    if (allowed(sha)) return;
    if (g_aln == ALLOWS) { memmove(g_al[0], g_al[1], sizeof g_al - 32); g_aln--; }
    memcpy(g_al[g_aln++], sha, 32);
    char *b = (char *)kmalloc((size_t)g_aln * 65u + 1);
    if (!b) return;
    for (int i = 0; i < g_aln; i++) { hex(b + i * 65, g_al[i]); b[i * 65 + 64] = '\n'; }
    put_file(QDIR "/ALLOW.TXT", b, (uint32_t)g_aln * 65u);
    kfree(b);
}

/* ── the definitions ─────────────────────────────────────────────────── */

#define SIGL 129                                         /* 128 hex digits and a newline */
/* signed definitions: where they begin, or 0. The signature goes: the words
   that are signed with them are put over its end. */
static const uint8_t *signed_defs(uint8_t *b, int n)
{
    static const char pre[] = "havendos-defs-v1\n";
    enum { PL = sizeof pre - 1 };
    uint8_t sig[64];
    if (n <= SIGL || b[SIGL - 1] != '\n' || !unhex((char *)b, sig, 64)) return 0;
    memcpy(b + SIGL - PL, pre, PL);
    if (crypto_ed25519_check(sig, upd_pubkey, b + SIGL - PL, (size_t)(PL + n - SIGL))) return 0;
    return hd_check(b + SIGL, (uint32_t)(n - SIGL)) ? b + SIGL : 0;
}
static uint8_t *g_mine;                                  /* downloaded ones in use */
static int take(uint8_t *b, int n)                       /* 1: in use now, b is kept */
{
    const uint8_t *d = signed_defs(b, n);
    if (!d || hd_serial_of(d) <= hd_serial() || !hd_load(d, (uint32_t)(n - SIGL))) return 0;
    if (g_mine) kfree(g_mine);
    g_mine = b; g_newer = 1; g_seq++;
    return 1;
}
void hdef_ready(void)
{
    if (g_loaded) return;
    g_loaded = 1;
    if (!hd_load(hd_defs, (uint32_t)(hd_defs_end - hd_defs))) klog(KLOG_ERR, "defender: the definitions in the kernel are damaged");
    read_lists();
    int n; char *b = slurp(QDIR "/DEFS.DAT", &n);
    if (b && !take((uint8_t *)b, n)) kfree(b);
    klog(KLOG_INFO, "defender: definitions %u: %u malware files, %u rules", hd_serial(), hd_known(), hd_rules());
}
int hdef_defs_downloaded(void) { return g_newer; }

/* ── alerts: one after the other, over whatever is on the screen ─────── */

static struct { char title[48], a[FM_PATH], b[96], c[120]; int bad; } g_a[6];
static int g_an;
static void alert(const char *title, const char *a, const char *b, const char *c, int bad)
{
    char m[48];
    cpy(m, bad ? "Threat stopped: " : "HavenDefender: ", sizeof m); add(m, bad ? leaf(a) : title, sizeof m);
    notif_push(m);
    if (!vga_wm_on()) { toast_warning(m); return; }
    if (g_an == 6) return;                              /* the rest is in the history */
    cpy(g_a[g_an].title, title, sizeof g_a[0].title); cpy(g_a[g_an].a, a, sizeof g_a[0].a);
    cpy(g_a[g_an].b, b, sizeof g_a[0].b); cpy(g_a[g_an].c, c, sizeof g_a[0].c);
    g_a[g_an++].bad = bad;
}

/* ── quarantine ──────────────────────────────────────────────────────── */

typedef struct { uint8_t *p; uint32_t pages; } big_t;
static int  big_get(big_t *b, uint32_t n) { b->pages = n / 4096u + 1; b->p = (uint8_t *)pmm_alloc_contig(b->pages); return b->p != 0; }
static void big_free(big_t *b) { if (b->p) pmm_free_contig(b->p, b->pages); b->p = 0; }
static void change(uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) p[i] ^= 0xA5; }

static int is_ours(const char *p)    { return under(p, QDIR); }
static int is_system(const char *p)  { return under(p, "BOOT") || under(p, "EFI"); }

/* d: its contents when they never reached the disk, or 0: the file at path */
static int quarantine(const char *path, const uint8_t *d, uint32_t n, const char *name, const uint8_t *sha, const char **why)
{
    path = bare(path);
    read_lists();
    if (g_lost) { g_read = g_aln = g_hn = 0; read_lists(); }
    if (g_lost) { *why = "the list of the quarantine would not read"; return 0; }
    if (is_system(path)) { *why = "it belongs to HavenDOS itself"; return 0; }
    if (under(path, "CD")) { *why = "a CD can't be changed"; return 0; }
    if (g_qn >= QN) { *why = "the quarantine is full: delete something in it first"; return 0; }
    char to[32]; int k = 1;
    for (; k < 10000; k++) {
        strcpy(to, QDIR "/Q0000.HDQ");
        for (int i = 0, v = k; i < 4; i++, v /= 10) to[sizeof QDIR + 4 - i] = (char)('0' + v % 10);
        if (!vfs_exists(to)) break;
    }
    int ok = 0;
    if (!d) {
        int s = vfs_file_size(path);
        if (s < 0) { *why = "it is not there any more"; return 0; }
        n = (uint32_t)s;
    }
    /* on the list first, and saved: a file that is gone from its place and on
       no list could never be put back. read_lists() passes over a line whose
       file never came. */
    hdef_q_t *q = &g_q[g_qn++];
    memset(q, 0, sizeof *q);
    strcpy(q->file, leaf(to)); cpy(q->name, name, sizeof q->name); cpy(q->path, path, sizeof q->path);
    now(q->when); q->size = n; memcpy(q->sha, sha, 32);
    big_t b = { 0, 0 };
    if (n <= WHOLE && big_get(&b, n)) {
        if (d) memcpy(b.p, d, n);
        if (!d && n && vfs_read(path, (char *)b.p, n) != (int)n) { big_free(&b); g_qn--; *why = "it would not read"; return 0; }
        change(b.p, n);
        ok = put_file(to, (char *)b.p, n);
        big_free(&b);
        SELF_ON();
        if (!ok || !save_index()) { ok = 0; vfs_delete(to); *why = "the quarantine would not write. Is the disk full?"; }
        else if (!d) {
            vfs_delete(path);
            if (vfs_exists(path)) { vfs_delete(to); ok = 0; *why = under(path, STICK) ? "the stick can't be written to" : "it would not go"; }
        }
        SELF_OFF();
    } else if (!d && !under(path, STICK)) {              /* too big to copy: it moves, as it is */
        SELF_ON();
        if (!vfs_is_dir(QDIR)) vfs_mkdir(QDIR);
        q->raw = 1;
        if (!save_index()) *why = "the quarantine would not write. Is the disk full?";
        else {
            vfs_rename(path, to);
            ok = vfs_exists(to) && !vfs_exists(path);
            if (!ok) *why = "it is too big to move";
        }
        SELF_OFF();
    } else *why = "it is too big to move";
    if (!ok) { g_qn--; save_index(); return 0; }
    g_seq++;
    return 1;
}
static void drop_q(int i) { memmove(&g_q[i], &g_q[i + 1], (size_t)(g_qn - i - 1) * sizeof g_q[0]); g_qn--; save_index(); g_seq++; }
int hdef_restore(int i, const char **why)
{
    *why = "";
    if (i < 0 || i >= g_qn) { *why = "it is not in the quarantine any more"; return 0; }
    if (!current_user_admin()) { *why = "only an administrator can put a file back"; return 0; }
    hdef_q_t q = g_q[i]; char from[32]; big_t b; int ok = 0;
    strcpy(from, QDIR "/"); strcat(from, q.file);
    if (vfs_exists(q.path)) { *why = "a file with that name is in its place"; return 0; }
    if (under(q.path, STICK) && !usbv_present()) { *why = "it came from a USB stick that is not in this PC"; return 0; }
    allow(q.sha);
    SELF_ON();
    if (q.raw) { vfs_rename(from, q.path); ok = vfs_exists(q.path); }
    else if (big_get(&b, q.size)) {
        if (!q.size || vfs_read(from, (char *)b.p, q.size) == (int)q.size) {
            change(b.p, q.size);
            ok = vfs_write(q.path, (char *)b.p, q.size) == (int)q.size;
            if (ok) vfs_delete(from);
        }
        big_free(&b);
    }
    SELF_OFF();
    if (!ok) { *why = "it would not write. Is the disk full, or its folder gone?"; return 0; }
    drop_q(i);
    note("Put back and allowed: ", q.path, "");
    return 1;
}
int hdef_erase(int i)
{
    if (i < 0 || i >= g_qn) return 0;
    char f[32]; strcpy(f, QDIR "/"); strcat(f, g_q[i].file);
    SELF_ON(); vfs_delete(f); SELF_OFF();
    if (vfs_exists(f)) return 0;
    char p[FM_PATH]; strcpy(p, g_q[i].path);
    drop_q(i);
    note("Deleted for good: ", p, "");
    return 1;
}

/* ── one file on a disk ──────────────────────────────────────────────── */

/* 1: looked at. 0: it would not read, or it is too big for this disk's
   file system to give in pieces. */
static int look_at(const char *path, uint32_t size, hd_found_t *f)
{
    big_t b;
    memset(f, 0, sizeof *f);
    if (!size) return 1;
    if (size <= WHOLE && big_get(&b, size)) {
        int n = vfs_read(path, (char *)b.p, size), ok = n == (int)size;
        if (ok) ok = hd_scan(path, b.p, size, f);
        big_free(&b);
        return ok;
    }
    if (vfs_using_fat16() && !under(path, STICK) && !under(path, "CD")) return 0;
    hd_ctx_t *c = (hd_ctx_t *)kmalloc(hd_ctx_size());
    int ok = c && big_get(&b, PIECE);
    if (ok) {
        hd_begin(c, path);
        for (uint32_t at = 0; at < size && ok; at += PIECE) {
            uint32_t k = size - at < PIECE ? size - at : PIECE;
            ok = vfs_read_at(path, at, (char *)b.p, k) == (int)k;
            for (uint32_t i = 0; ok && i < k; i += 65536u) { hd_feed(c, b.p + i, k - i < 65536u ? k - i : 65536u); bg_breathe(); }
        }
        if (ok) hd_end(c, f); else hd_drop(c);
        big_free(&b);
    }
    if (c) kfree(c);
    return ok;
}

/* ── the shield ──────────────────────────────────────────────────────── */

#define KEPT 24
#define KEEP_ALL (16u << 20)
typedef struct {
    uint32_t tid;                                        /* whose it is: a program that was ended never says so */
    int      depth, stopped, trusted;                    /* trusted: the person allowed this program */
    char     path[FM_PATH];
    int      n, noise, made_noise, gone;                 /* files kept; turned into noise; new and noise; deleted */
    uint32_t bytes;
    struct { char path[FM_PATH]; big_t b; uint32_t n; int noisy; } was[KEPT];
    char     made[KEPT][FM_PATH]; int nmade;             /* its own files: it may do with them what it likes */
} prog_t;
static prog_t *g_p[TASK_MAX + TASK_JOBS + 1];
static uint32_t me_id(void) { return task_ready() ? task_id(task_current()) : 0; }
static void prog_free(int s)
{
    prog_t *p = g_p[s];
    if (!p) return;
    for (int i = 0; i < p->n; i++) big_free(&p->was[i].b);
    g_p[s] = 0;
    kfree(p);
}
static prog_t *mine(void)                                /* the program of this task, watched or not */
{
    int s = slot();
    if (g_p[s] && g_p[s]->tid != me_id()) prog_free(s);
    return g_p[s];
}
static prog_t *prog(void) { prog_t *p = mine(); return p && !p->trusted ? p : 0; }
static int same_path(const char *a, const char *b)
{
    a = bare(a); b = bare(b);
    while (*a && up(*a) == up(*b)) { a++; b++; }
    return !*a && !*b;
}
void hdef_prog_begin(const char *path)
{
    int s = slot();
    if (!g_started) return;
    if (mine()) { g_p[s]->depth++; return; }             /* one program in another: they are one */
    prog_t *p = (prog_t *)kmalloc(sizeof(prog_t));
    if (!p) return;
    memset(p, 0, sizeof *p);
    p->tid = me_id();
    if (path) {
        hd_found_t f; int n = vfs_file_size(path);
        cpy(p->path, bare(path), FM_PATH);
        p->trusted = n > 0 && n < (1 << 20) && look_at(path, (uint32_t)n, &f) && allowed(f.sha);
    }
    g_p[s] = p;
}
void hdef_prog_end(void)
{
    prog_t *p = mine();
    if (!p || p->depth-- > 0) return;
    prog_free(slot());
}
int hdef_prog_stopped(void) { prog_t *p = prog(); return p && p->stopped; }

static void prog_stop(prog_t *p, const char *what)
{
    int back = 0;
    char m[96], c[120], num[12]; extern void utoa(uint32_t, char *, int);
    p->stopped = 1;
    SELF_ON();
    for (int i = 0; i < p->n; i++) if (vfs_write(p->was[i].path, (char *)p->was[i].b.p, p->was[i].n) == (int)p->was[i].n) back++;
    SELF_OFF();
    g_blocked++;
    utoa((uint32_t)back, num, 10);
    cpy(c, num, sizeof c); add(c, back == 1 ? " file was put back as it was." : " files were put back as they were.", sizeof c);
    /* the program itself */
    hd_found_t f; const char *why = ""; int q = 0, n = p->path[0] ? vfs_file_size(p->path) : -1;
    if (n > 0 && look_at(p->path, (uint32_t)n, &f)) q = quarantine(p->path, 0, 0, "Behaviour/Ransomware", f.sha, &why);
    if (q) add(c, " The program is in quarantine.", sizeof c);
    cpy(m, "It ", sizeof m); add(m, what, sizeof m);
    note("Ransomware shield stopped ", p->path[0] ? p->path : "a program", back ? ", files put back" : "");
    alert("A program was stopped", p->path[0] ? p->path : "A program", m, c, 1);
}
/* the old contents of a file, before its first change. 0: there is no room */
static int keep(prog_t *p, const char *path, uint32_t n)
{
    if (p->n == KEPT || p->bytes + n > KEEP_ALL || !big_get(&p->was[p->n].b, n)) return 0;
    if (n && vfs_read(path, (char *)p->was[p->n].b.p, n) != (int)n) { big_free(&p->was[p->n].b); return 0; }
    cpy(p->was[p->n].path, path, FM_PATH);
    p->was[p->n].noisy = 0; p->was[p->n++].n = n; p->bytes += n;
    return 1;
}
/* d 0: it deletes the file. 1: it may */
static int shield(prog_t *p, const char *path, const uint8_t *d, uint32_t n)
{
    if (p->stopped) return 0;
    if (is_ours(path) || is_system(path)) return 0;      /* no program of a person has business there */
    if (!hdef_on(HDS_SHIELD)) return 1;
    for (int i = 0; i < p->nmade; i++) if (same_path(p->made[i], path)) return 1;
    int noise = d && n >= 16 && !hd_readable(d, n), at = -1, old = vfs_exists(path) ? vfs_file_size(path) : -1;
    for (int i = 0; i < p->n && at < 0; i++) if (same_path(p->was[i].path, path)) at = i;
    if (old < 0 && at < 0) {                             /* a new file */
        if (!d) return 1;
        if (noise) p->made_noise++;
        if (p->nmade < KEPT) cpy(p->made[p->nmade++], path, FM_PATH);
    } else {
        int fresh = at < 0, could = 1;
        if (fresh) { could = keep(p, path, (uint32_t)old); at = could ? p->n - 1 : -1; }
        if (!d) p->gone += fresh || old >= 0;
        else if (noise && !could) { prog_stop(p, "tried to scramble a file that is too big to keep a copy of."); return 0; }
        else if (noise && !p->was[at].noisy && hd_readable(p->was[at].b.p, p->was[at].n)) { p->was[at].noisy = 1; p->noise++; }
    }
    int pairs = p->made_noise < p->gone ? p->made_noise : p->gone;
    if (p->noise + pairs >= 3) { prog_stop(p, "turned your files into unreadable ones, as ransomware does."); return 0; }
    if (p->gone >= 10)         { prog_stop(p, "deleted ten of your files, one after the other."); return 0; }
    if (p->n >= 20)            { prog_stop(p, "wrote over twenty of your files."); return 0; }
    return 1;
}

/* ── the file system asks ────────────────────────────────────────────── */

int hdef_pre_delete(const char *path)
{
    prog_t *p = prog();
    return !p || g_self[slot()] || shield(p, path, 0, 0) ? 0 : -1;
}
int hdef_pre_write(const char *path, const char *data, uint32_t n)
{
    if (!g_started || g_self[slot()]) return 0;
    prog_t *p = prog();
    if (p && !shield(p, path, (const uint8_t *)data, n)) return -1;
    if (!hdef_on(HDS_LIVE) || !n || is_ours(path) || is_system(path)) return 0;
    hd_found_t *f = (hd_found_t *)kmalloc(sizeof *f);
    int bad = 0;
    if (!f) return 0;
    hdef_ready();
    hd_scan(path, (const uint8_t *)data, n, f);
    if (f->level == HD_MALWARE && !allowed(f->sha)) {
        const char *why = "";
        int q = quarantine(path, (const uint8_t *)data, n, f->name, f->sha, &why);
        bad = 1; g_blocked++;
        note(f->name, " was not saved: ", path);
        alert("Malware was stopped", bare(path), f->name, q ? "It was not saved. A copy that can't run is in quarantine." : "It was not saved.", 1);
    }
    kfree(f);
    return bad ? -1 : 0;
}

/* a yes or no from the person, in a panel or in the Terminal */
static int ask(const char *title, const char *a, const char *b, const char *c, const char *yes, const char *no)
{
    if (bg_in_job()) return 0;
    if (vga_wm_on()) return shield_panel_run(title, a, b, c, yes, no, 0) == 1;
    vga_puts("\n"); vga_puts(title); vga_puts(": "); vga_puts(a); vga_puts("\n"); vga_puts(b); vga_puts("\n"); vga_puts(c); vga_puts("\n"); vga_puts(yes); vga_puts("? (y/N) ");
    int k = keyboard_waitchar();
    vga_puts(k == 'y' || k == 'Y' ? "y\n" : "n\n");
    return k == 'y' || k == 'Y';
}
static int media(const char *p)                          /* films and music: long, and nothing runs them */
{
    static const char *const e[] = { "mp4", "avi", "mov", "mkv", "mp3", "wav", "ogg", "flac", 0 };
    const char *d = 0;
    for (; *p; p++) if (*p == '.') d = p + 1;
    for (int i = 0; d && e[i]; i++) { int k = 0; while (e[i][k] && (d[k] | 32) == e[i][k]) k++; if (!e[i][k] && !d[k]) return 1; }
    return 0;
}
/* the same for bytes that came past the file system: Retro PC reads a
   diskette off a stick by itself */
int hdef_bytes_ok(const char *name, const uint8_t *d, uint32_t n)
{
    if (!g_started || !hdef_on(HDS_LIVE) || !n || n > WHOLE) return 1;
    hd_found_t *f = (hd_found_t *)kmalloc(sizeof *f);
    int ok = 1;
    if (!f) return 1;
    hdef_ready();
    if (hd_scan(name, d, n, f) && f->level && !allowed(f->sha)) {
        if (f->level == HD_MALWARE) {
            ok = 0; g_blocked++;
            note(f->name, " was not opened: ", name);
            alert("Malware was stopped", name, f->name, "It was not opened, but it is still on the stick.", 1);
        } else {
            ok = ask("Open this file?", name, f->name, hd_how_text(f), "Open anyway", "Don't open");
            note(f->name, ok ? " opened anyway: " : " not opened: ", name);
        }
    }
    kfree(f);
    return ok;
}
int hdef_open_ok(const char *path)
{
    if (!g_started || !hdef_on(HDS_LIVE) || !path || !path[0] || is_ours(path)) return 1;
    int n = vfs_file_size(path), ok = 1;
    if (n <= 0 || (uint32_t)n > WHOLE || (media(path) && n > (4 << 20))) return 1;
    hd_found_t *f = (hd_found_t *)kmalloc(sizeof *f);
    if (!f) return 1;
    hdef_ready();
    if (look_at(path, (uint32_t)n, f) && f->level && !allowed(f->sha)) {
        const char *why = "";
        if (f->level == HD_MALWARE) {
            char c[120];
            ok = 0; g_blocked++;
            if (quarantine(path, 0, 0, f->name, f->sha, &why)) { note(f->name, " put in quarantine: ", path); cpy(c, "It was not opened, and is in quarantine now.", sizeof c); }
            else { note(f->name, " was not opened: ", path); cpy(c, "It was not opened, but it is still there: ", sizeof c); add(c, why, sizeof c); add(c, ".", sizeof c); }
            alert("Malware was stopped", bare(path), f->name, c, 1);
        } else {
            ok = ask("Open this file?", bare(path), f->name, hd_how_text(f), "Open anyway", "Don't open");
            note(f->name, ok ? " opened anyway: " : " not opened: ", path);
            if (ok && current_user_admin()) allow(f->sha);
        }
    }
    kfree(f);
    return ok;
}

/* ── scans ───────────────────────────────────────────────────────────── */

static hdef_scan_t g_s;
static hdef_hit_t *g_hit; static int g_nhit;
static volatile int g_stop;
static char g_upd[96];
const hdef_scan_t *hdef_last(void) { return &g_s; }
int               hdef_hits(void)  { return g_nhit; }
const hdef_hit_t *hdef_hit(int i)  { return i >= 0 && i < g_nhit ? &g_hit[i] : 0; }
void hdef_scan_stop(void)          { g_stop = 1; }
const char *hdef_update_said(void) { return g_upd; }

int hdef_hit_quarantine(int i, const char **why)
{
    *why = "";
    if (i < 0 || i >= g_nhit || g_hit[i].state != HDF_OPEN) return 0;
    if (!quarantine(g_hit[i].path, 0, 0, g_hit[i].name, g_hit[i].sha, why)) { g_hit[i].state = HDF_STUCK; g_seq++; return 0; }
    g_hit[i].state = HDF_QUARANTINED;
    note(g_hit[i].name, " put in quarantine: ", g_hit[i].path);
    return 1;
}
int hdef_hit_allow(int i)
{
    if (i < 0 || i >= g_nhit || !current_user_admin()) return 0;
    allow(g_hit[i].sha); g_hit[i].state = HDF_ALLOWED;
    note("Allowed: ", g_hit[i].path, "");
    return 1;
}
static void hit(const char *path, const hd_found_t *f)
{
    hdef_hit_t *h = g_nhit < HITS ? &g_hit[g_nhit] : 0;
    const char *why = "";
    int state = HDF_OPEN;
    if (f->level == HD_MALWARE) {
        g_s.threats++;
        state = quarantine(path, 0, 0, f->name, f->sha, &why) ? HDF_QUARANTINED : HDF_STUCK;
        note(f->name, state == HDF_QUARANTINED ? " put in quarantine: " : " found, but not moved: ", path);
    } else { g_s.suspects++; note(f->name, " looks suspicious: ", path); }
    if (h) {
        memset(h, 0, sizeof *h);
        cpy(h->path, path, sizeof h->path); strcpy(h->name, f->name); cpy(h->inner, f->inner, sizeof h->inner);
        h->level = (uint8_t)f->level; h->how = (uint8_t)f->how; h->state = (uint8_t)state; memcpy(h->sha, f->sha, 32);
        g_nhit++;
    }
    g_seq++;
}
static void one(const char *path, uint32_t size)
{
    hd_found_t *f = (hd_found_t *)kmalloc(sizeof *f);
    char m[120];
    if (!f) return;
    klog_snprintf(m, sizeof m, "Checking %s", leaf(path)); bg_say(m);
    cpy(g_s.what, path, sizeof g_s.what);
    if (!look_at(path, size, f)) g_s.skipped++;
    else {
        g_s.locked += (uint32_t)f->locked; g_s.skipped += (uint32_t)f->missed;
        if (f->level && !allowed(f->sha)) hit(path, f);
    }
    g_s.files++; g_s.kb += size / 1024u;
    if (g_s.total) bg_progress((int)(g_s.files >= g_s.total ? 99u : g_s.files * 100u / g_s.total));
    kfree(f);
    bg_breathe();
}

/* a folder and all below it. The folders still to do wait in one buffer, the
   names of the one being read in another: the callback runs inside the file
   system and may do no more than write them down. */
#define DIRS  (128u << 10)
#define NAMES (256u << 10)
static struct { char *b; uint32_t n, cap; int bad; } L;
static void list_cb(const char *name, int dir, uint32_t size)
{
    uint32_t l = (uint32_t)strlen(name);
    if (!l || !strcmp(name, ".") || !strcmp(name, "..")) return;
    if (L.n + l + 6 > L.cap) { L.bad++; return; }
    L.b[L.n] = (char)(dir ? 1 : 2); memcpy(L.b + L.n + 1, &size, 4); memcpy(L.b + L.n + 5, name, l + 1);
    L.n += l + 6;
}
static void walk(const char *root, int count)
{
    char *dirs = (char *)kmalloc(DIRS), *names = (char *)kmalloc(NAMES), d[FM_PATH], full[FM_PATH];
    uint32_t at = 0, end;
    if (!dirs || !names) { if (dirs) kfree(dirs); if (names) kfree(names); g_s.skipped++; return; }
    cpy(dirs, bare(root), FM_PATH); end = (uint32_t)strlen(dirs) + 1;
    while (at < end && !g_stop) {
        strcpy(d, dirs + at); int dl = (int)strlen(d);
        at += (uint32_t)dl + 1;
        L.b = names; L.n = 0; L.cap = NAMES; L.bad = 0;
        vfs_list_dir(d, list_cb);
        uint32_t n = L.n;
        if (!count) { g_s.skipped += (uint32_t)L.bad; g_s.dirs++; }
        for (uint32_t i = 0; i < n && !g_stop; ) {
            int dir = names[i] == 1; uint32_t size; const char *nm = names + i + 5;
            memcpy(&size, names + i + 1, 4); i += (uint32_t)strlen(nm) + 6;
            if (dl + (int)strlen(nm) + 2 > FM_PATH) { if (!count) g_s.skipped++; continue; }
            strcpy(full, d); if (dl) strcat(full, "/"); strcat(full, nm);
            if (is_ours(full)) continue;
            if (!dl && dir && (!strcmp(nm, STICK) || !strcmp(nm, "CD"))) continue;      /* another disk: a root of its own */
            if (dir) {
                uint32_t l = (uint32_t)strlen(full) + 1;
                /* what is done makes room for what is to come */
                if (end + l > DIRS && at) { memmove(dirs, dirs + at, end - at); end -= at; at = 0; }
                if (end + l > DIRS) { if (!count) g_s.skipped++; }
                else { memcpy(dirs + end, full, l); end += l; }
            } else if (count) g_s.total++;
            else one(full, size);
        }
        bg_breathe();
    }
    kfree(dirs); kfree(names);
}
static void boot_sectors(void)
{
    uint8_t *s = (uint8_t *)kmalloc(1024);
    hd_found_t *f = (hd_found_t *)kmalloc(sizeof *f);
    for (int i = 0; s && f && i < blk_count(); i++) {
        if (!blk_removable(i) || !blk_read(i, 0, s) || !blk_read(i, 1, s + 512)) continue;
        hd_scan("boot.img", s, 1024, f);
        if (f->level && !allowed(f->sha)) hit("The start (boot sector) of the USB stick", f);
    }
    if (s) kfree(s);
    if (f) kfree(f);
}
static int is_net(void) { return net_get_ip() != 0; }
static int update_now(void)
{
    const int cap = 4 << 20;
    char url[224]; int n = -1;
    char *src = slurp("APPS/SOURCE", &n);                /* another place, for tests; the signature is asked for there too */
    url[0] = 0;
    if (src && (!strncmp(src, "https://", 8) || !strncmp(src, "http://", 7))) { cpy(url, src, 200); for (char *p = url; *p; p++) if (*p == ' ') *p = 0; }
    if (src) kfree(src);
    if (!url[0]) strcpy(url, "https://raw.githubusercontent.com/MGKFN/HavenDOS/apps-catalog/");
    if (url[strlen(url) - 1] != '/') strcat(url, "/");
    strcat(url, "defender.signed");
    if (!is_net()) { cpy(g_upd, "No internet. Connect first in Settings > Wi-Fi.", sizeof g_upd); return 0; }
    uint8_t *b = (uint8_t *)kmalloc((size_t)cap);
    if (!b) { cpy(g_upd, "There is not enough memory.", sizeof g_upd); return 0; }
    bg_say("Looking for newer definitions...");
    http_resp_t r; memset(&r, 0, sizeof r);
    r.body = b; r.body_max = cap; r.follow_redirect = 1;
    int st = http_get(url, &r);
    n = st == 200 && r.body_len > 0 && r.body_len < cap ? r.body_len : -1;
    if (st < 0) { cpy(g_upd, "The definitions could not be fetched: ", sizeof g_upd); add(g_upd, http_strerror(st), sizeof g_upd); }
    else if (n < 0) klog_snprintf(g_upd, sizeof g_upd, "The definitions could not be fetched: the server said %d.", st);
    uint8_t *k = n > 0 ? (uint8_t *)kmalloc((size_t)n + 1) : 0;
    int got = 0;
    if (k) {
        memcpy(k, b, (size_t)n);
        const uint8_t *d = signed_defs(b, n);
        if (!d) cpy(g_upd, "The definitions that came were not signed by HavenDOS, so they were not used.", sizeof g_upd);
        else if (hd_serial_of(d) <= hd_serial()) cpy(g_upd, "You have the newest definitions.", sizeof g_upd);
        else {
            int kept = put_file(QDIR "/DEFS.DAT", (char *)k, (uint32_t)n);
            if (take(k, n)) {
                klog_snprintf(g_upd, sizeof g_upd, "New definitions: %u malware files, %u rules.%s", hd_known(), hd_rules(), kept ? "" : " They could not be saved.");
                note(g_upd, "", ""); k = 0; got = 1;
            } else cpy(g_upd, kept ? "The new definitions are used from the next start." : "The new definitions could not be saved. Is the disk full?", sizeof g_upd);
        }
    }
    if (k) kfree(k);
    kfree(b);
    klog(KLOG_INFO, "defender: update: %s", g_upd);
    bg_say(g_upd);
    return got;
}

static char g_path[FM_PATH];
static int scan_job(void *a)
{
    (void)a;
    static const char *const nm[] = { "Quick scan", "Full scan", "Memory stick", "Scan" };
    if (g_s.kind == HDK_UPDATE) { hdef_ready(); int r = update_now(); g_s.running = 0; g_seq++; return r; }
    uint32_t t0 = get_ticks();
    hdef_ready();
    if (!g_hit) g_hit = (hdef_hit_t *)kmalloc(sizeof(hdef_hit_t) * HITS);
    if (!g_hit) { g_s.running = 0; bg_say("There is not enough memory."); return -1; }
    bg_say("Counting the files...");
    for (int count = 1; count >= 0 && !g_stop; count--) {
        switch (g_s.kind) {
        case HDK_QUICK: walk("HOME", count); walk("APPS", count); if (vfs_is_dir("RETRO")) walk("RETRO", count); if (usbv_present()) walk(STICK, count); break;
        case HDK_FULL:  walk("", count); if (usbv_present()) walk(STICK, count); break;
        case HDK_USB:   walk(STICK, count); break;
        default:
            if (vfs_is_dir(g_path)) walk(g_path, count);
            else if (count) g_s.total++;
            else { int n = vfs_file_size(g_path); if (n < 0) g_s.skipped++; else one(g_path, (uint32_t)n); }
        }
    }
    if (g_s.kind != HDK_PATH && !g_stop) boot_sectors();
    g_s.secs = (get_ticks() - t0) / 100u; g_s.stopped = g_stop; g_s.running = 0; g_s.ended = 1; now(g_s.when);
    char m[120], h[64];
    klog_snprintf(h, sizeof h, "%s%s: ", nm[g_s.kind], g_stop ? " (stopped)" : "");
    klog_snprintf(m, sizeof m, "%u file%s, %u threat%s, %u suspicious", g_s.files, g_s.files == 1 ? "" : "s", g_s.threats, g_s.threats == 1 ? "" : "s", g_s.suspects);
    note(h, m, "");
    if (g_s.threats + g_s.suspects) {
        klog_snprintf(m, sizeof m, "%u threat%s, %u suspicious file%s", g_s.threats, g_s.threats == 1 ? "" : "s", g_s.suspects, g_s.suspects == 1 ? "" : "s");
        alert(g_s.threats ? "Malware was found" : "Suspicious files were found", g_s.kind == HDK_USB ? "On the USB stick" : nm[g_s.kind], m, "Open HavenDefender to see what was done.", g_s.threats != 0);
    } else if (!g_stop && g_s.kind != HDK_PATH) {
        klog_snprintf(m, sizeof m, "%s checked: %u files, no threats", nm[g_s.kind], g_s.files);
        notif_push(m);
    }
    klog_snprintf(m, sizeof m, g_stop ? "Stopped after %u files" : "%u files checked", g_s.files);
    bg_say(m);
    return (int)(g_s.threats + g_s.suspects);
}
int hdef_scan(int kind, const char *path)
{
    if (bg_busy(BG_DEFENDER) || g_s.running) return 0;
    if (kind != HDK_UPDATE) { memset(&g_s, 0, sizeof g_s); g_nhit = 0; }
    g_s.kind = kind; g_s.running = 1; g_stop = 0; g_seq++;
    if (path) cpy(g_path, bare(path), FM_PATH);
    if (!bg_start(BG_DEFENDER, kind == HDK_UPDATE ? "Updating HavenDefender" : "HavenDefender scan", scan_job, 0)) { g_s.running = 0; return 0; }
    return 1;
}
int hdef_update(void) { g_upd[0] = 0; return hdef_scan(HDK_UPDATE, 0); }

/* ── from the idle waits ─────────────────────────────────────────────── */

void hdef_start(void) { g_started = 1; }
void hdef_service(void)
{
    static int in, had, done;                            /* done: this stick has been looked at */
    static uint32_t seen, since, looked, upd, stick;
    if (in || !g_started) return;
    if (login_is_up()) {                                 /* a panel under the sign-in screen would take its keys */
        if (!usbv_present()) done = 0;
        return;
    }
    if (g_an && vga_wm_on() && wm_idle_ok()) {
        in = 1;
        int go = shield_panel_run(g_a[0].title, g_a[0].a, g_a[0].b, g_a[0].c, "Open HavenDefender", "OK", g_a[0].bad) == 1;
        memmove(&g_a[0], &g_a[1], sizeof g_a - sizeof g_a[0]); g_an--;
        if (go) { g_an = 0; desktop_open_app("defender"); }
        in = 0;
        return;
    }
    uint32_t t = get_ticks();
    if (t - looked < 100u || !vga_wm_on() || !wm_idle_ok()) return;
    looked = t;
    uint32_t s = usb_hotplug_settled();
    int have = usbv_present();
    if (s != seen || have != had) {
        seen = s; had = have; since = t;
        if (done && have && usbv_id() != stick) done = 0;    /* another one, without a moment of none */
    }
    if (!have) done = 0;
    /* a second and a half after it settled; and never the last free place for a job */
    if (have && !done && t - since > 150u && !bg_busy(BG_DEFENDER) && bg_any() < TASK_JOBS - 1) {
        done = 1; stick = usbv_id();
        if (hdef_on(HDS_USB)) hdef_scan(HDK_USB, 0);
    }
    if (hdef_on(HDS_UPDATE) && t > 18000u && (!upd || t - upd > 8640000u) && is_net() && !bg_busy(BG_DEFENDER) && bg_any() < TASK_JOBS - 1) {
        upd = t; hdef_update();                          /* three minutes after the start, then once a day */
    }
}
