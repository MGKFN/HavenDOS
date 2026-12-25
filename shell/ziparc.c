/* shell/ziparc.c -- .zip files: looking in, extracting, making. v0.9.21.
 *
 * Roadmap: "Zip in Files -- open a zip, extract it, make one". Files called
 * them "ZIP archive" and could do nothing with them; the Terminal's `zip`
 * wrote a format of its own that no other system reads.
 *
 * Compressing and expanding are kernel/png.c's (RFC 1951, tested there and
 * with other people's zips in tests/test_ziparc.c). Here is the container
 * (PKWARE's APPNOTE 6.3): stored and deflated entries, up to 4 GB, no
 * passwords, no zip64. A zip may come from anywhere, so every number in it
 * is checked against the file, and a name that would leave the folder it is
 * extracted to is not written.
 *
 * A zip is read into memory whole: the file systems below read and write
 * whole files. Extracting and making are background jobs (BG_FILES).
 */
#include "../include/ziparc.h"
#include "../include/png.h"
#include "../include/string.h"
extern void *kmalloc(size_t);
extern void  kfree(void *);

static uint32_t r16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }
static uint8_t *w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); return p + 2; }
static uint8_t *w32(uint8_t *p, uint32_t v) { return w16(w16(p, v & 0xFFFF), v >> 16); }

/* ── reading ─────────────────────────────────────────────────────────── */
int zip_scan(const uint8_t *f, uint32_t n, zipent_t **out, int *count, const char **why)
{
    *out = 0; *count = 0;
    *why = "This is not a zip file, or its end is missing.";
    if (n < 22) return 0;
    uint32_t e = n - 22;
    while (r32(f + e) != 0x06054b50u) { if (!e || n - e > 66000u) return 0; e--; }
    uint32_t num = r16(f + e + 10), at = r32(f + e + 16);
    if (num == 0xFFFF || at == 0xFFFFFFFFu) { *why = "This zip is of the very large kind (zip64), which HavenDOS can't read."; return 0; }
    *why = "This zip is damaged.";
    if (at > n || (n - at) / 46 < num) return 0;
    zipent_t *a = (zipent_t *)kmalloc(sizeof *a * (num ? num : 1));
    if (!a) { *why = "Not enough memory for it."; return 0; }
    for (uint32_t i = 0; i < num; i++) {
        const uint8_t *h = f + at;
        if (at > n || n - at < 46 || r32(h) != 0x02014b50u) { kfree(a); return 0; }
        uint32_t nl = r16(h + 28), xl = r16(h + 30), cl = r16(h + 32), lo = r32(h + 42), cs = r32(h + 20);
        if (n - at < 46 + nl + xl + cl || lo > n || n - lo < 30 || r32(f + lo) != 0x04034b50u) { kfree(a); return 0; }
        uint32_t d = lo + 30 + r16(f + lo + 26) + r16(f + lo + 28);
        if (d > n || n - d < cs) { kfree(a); return 0; }
        zipent_t *z = &a[i];
        z->name = at + 46; z->nlen = (uint16_t)nl; z->data = d;
        z->csize = cs; z->size = r32(h + 24); z->crc = r32(h + 16);
        z->method = r16(h + 10) > 255 ? 255 : (uint8_t)r16(h + 10);
        z->locked = r16(h + 8) & 1; z->utf8 = r16(h + 8) >> 11 & 1;
        z->dir = nl && (h[46 + nl - 1] == '/' || h[46 + nl - 1] == '\\');
        at += 46 + nl + xl + cl;
    }
    *out = a; *count = (int)num;
    return 1;
}
/* Names are UTF-8, or in the old PC character set: letters HavenDOS has go
   to its one-byte text, the rest become _. */
int zip_path(const uint8_t *f, const zipent_t *e, char *out, int cap)
{
    static const uint8_t cp437[128] = {
        0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,0xEF,0xEE,0xEC,0xC4,0xC5,
        0xC9,0xE6,0xC6,0xF4,0xF6,0xF2,0xFB,0xF9,0xFF,0xD6,0xDC,0xA2,0xA3,0xA5,0,0,
        0xE1,0xED,0xF3,0xFA,0xF1,0xD1,0xAA,0xBA,0xBF,0,0xAC,0xBD,0xBC,0xA1,0xAB,0xBB };
    const uint8_t *s = f + e->name;
    int n = 0, seg = 0;
    /* made by a program that writes UTF-8 without saying so? */
    int utf = e->utf8;
    if (!utf) {
        utf = 1;
        for (int i = 0; i < e->nlen && utf; i++) if (s[i] >= 0x80) {
            int k = s[i] >= 0xF0 ? 3 : s[i] >= 0xE0 ? 2 : s[i] >= 0xC2 ? 1 : 0;
            if (!k || i + k >= e->nlen + 0) utf = k && i + k < e->nlen;
            for (int j = 1; j <= k && utf; j++) if ((s[i + j] & 0xC0) != 0x80) utf = 0;
            i += k;
        }
    }
    for (int i = 0; i <= e->nlen; i++) {
        uint32_t c = i < e->nlen ? s[i] : '/';
        if (c == '\\') c = '/';
        if (c >= 0x80 && utf) {
            int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3Fu >> k;
            while (k-- && i + 1 < e->nlen) c = c << 6 | (s[++i] & 0x3F);
            if (c >= 0x300 && c < 0x370 && n > seg) {     /* an accent of its own (a Mac's names) */
                static const char *const T[3] = { "aeiounyAEIOU", "\xE4\xEB\xEF\xF6\xFCn\xFF\xC4\xCB\xCF\xD6\xDC", "\xE1\xE9\xED\xF3\xFAn\xFD\xC1\xC9\xCD\xD3\xDA" };
                int t = c == 0x308 ? 1 : c == 0x301 ? 2 : 0;
                for (int k2 = 0; t && T[0][k2]; k2++) if (out[n - 1] == T[0][k2]) { out[n - 1] = T[t][k2]; break; }
                continue;
            }
            if (c > 255 || c < 0xA0) c = '_';
        } else if (c >= 0x80) { c = cp437[c - 0x80]; if (!c) c = '_'; }
        if (c == '/') {
            int l = n - seg;
            while (l > 0 && (out[n - 1] == ' ' || out[n - 1] == '.') && !(l == 1 && out[seg] == '.') && !(l == 2 && out[seg] == '.' && out[seg + 1] == '.')) { n--; l--; }   /* FAT has no such names */
            if (!l) { if (i < e->nlen && !seg) return 0; continue; }      /* "/x" */
            if (out[seg] == '.' && (l == 1 || (l == 2 && out[seg + 1] == '.'))) { if (l == 2) return 0; n = seg; continue; }
            if (i >= e->nlen) break;
            if (n >= cap - 2) return 0;
            out[n++] = '/'; seg = n;
            continue;
        }
        if (c < 32 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            if (c == ':' && n - seg == 1 && !seg) return 0;               /* "C:..." */
            c = '_';
        }
        if (n >= cap - 1) return 0;
        out[n++] = (char)c;
    }
    while (n && out[n - 1] == '/') n--;
    out[n] = 0;
    return n;
}
int zip_data(const uint8_t *f, const zipent_t *e, uint8_t *out, const char **why)
{
    if (e->locked) { *why = "it has a password"; return 0; }
    *why = "it is damaged";
    if (e->method == 0) { if (e->csize != e->size) return 0; memcpy(out, f + e->data, e->size); }
    else if (e->method == 8) { if (png_inflate_raw(f + e->data, e->csize, out, e->size) != (int)e->size) return 0; }
    else { *why = "it is packed in a way HavenDOS doesn't know"; return 0; }
    return png_crc32(0, out, e->size) == e->crc;
}

/* ── writing ─────────────────────────────────────────────────────────── */
uint32_t zip_room(uint32_t size, int nlen) { return size + 30 + 2 * (uint32_t)nlen + 16; }
static int utf8_len(const char *s) { int n = 0; for (; *s; s++) n += 1 + ((uint8_t)*s >= 0x80); return n; }
static uint8_t *utf8_put(uint8_t *p, const char *s)
{
    for (; *s; s++) { uint8_t c = (uint8_t)*s; if (c < 0x80) *p++ = c; else { *p++ = (uint8_t)(0xC0 | c >> 6); *p++ = (uint8_t)(0x80 | (c & 0x3F)); } }
    return p;
}
int zip_add(zipw_t *z, const char *name, const uint8_t *d, uint32_t n, int dir)
{
    int nl = utf8_len(name) + (dir != 0);
    if (z->cap - z->n < zip_room(dir ? 0 : n, (int)strlen(name)) || z->dcap - z->nd < 46u + (uint32_t)nl || z->count >= 65000) return 0;
    uint32_t at = z->n, crc = 0, cs = 0, method = 0;
    uint8_t *body = z->b + at + 30 + nl;
    if (dir) n = 0;
    else {
        /* as a zlib stream: two bytes in front of what is wanted, four after.
           Those two go over the end of the name, which is written later. */
        crc = png_crc32(0, d, n);
        int got = n > 16 ? png_deflate_zlib(d, n, body - 2, n) : -1;
        if (got > 6) { cs = (uint32_t)got - 6; method = 8; }
        else { memcpy(body, d, n); cs = n; }
    }
    uint32_t cd = 1;
    for (int k = 0; k < 2; k++) {
        uint8_t *p = k ? z->dir + z->nd : z->b + at;
        p = w32(p, k ? 0x02014b50u : 0x04034b50u);
        if (k) p = w16(p, 20);
        p = w16(p, 20); p = w16(p, 0x800); p = w16(p, method); p = w32(p, z->stamp);
        p = w32(p, crc); p = w32(p, cs); p = w32(p, n); p = w16(p, (uint32_t)nl); p = w16(p, 0);
        if (k) { p = w16(p, 0); p = w16(p, 0); p = w16(p, 0); p = w32(p, dir ? 16 : 0); p = w32(p, at); }
        p = utf8_put(p, name); if (dir) *p++ = '/';
        if (k) cd = (uint32_t)(p - (z->dir + z->nd));
    }
    z->nd += cd; z->n = at + 30 + (uint32_t)nl + cs; z->count++;
    return 1;
}
uint32_t zip_finish(zipw_t *z)
{
    if (z->cap - z->n < z->nd + 22) return 0;
    uint32_t at = z->n;
    memcpy(z->b + at, z->dir, z->nd);
    uint8_t *p = z->b + at + z->nd;
    p = w32(p, 0x06054b50u); p = w16(p, 0); p = w16(p, 0); p = w16(p, (uint32_t)z->count); p = w16(p, (uint32_t)z->count);
    p = w32(p, z->nd); p = w32(p, at); w16(p, 0);
    return z->n = at + z->nd + 22;
}

#ifndef ZIP_TEST
#include "../include/fmpath.h"
#include "../include/bgjob.h"
#include "../include/klog.h"
#include "../include/rtc.h"
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/keys.h"
extern int  vfs_file_size(const char *), vfs_read(const char *, char *, uint32_t), vfs_write(const char *, const char *, uint32_t);
extern int  vfs_exists(const char *), vfs_mkdir(const char *), vfs_is_dir(const char *), vfs_delete(const char *);
extern void vfs_list_dir(const char *, void (*cb)(const char *, int, uint32_t));
extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);
extern void utoa(uint32_t v, char *o, int base);

/* whole files: pages, not the heap */
typedef struct { uint8_t *p; uint32_t pages; } big_t;
static int big_get(big_t *b, uint32_t n) { b->pages = n / 4096u + 1; b->p = (uint8_t *)pmm_alloc_contig(b->pages); return b->p != 0; }
static void big_free(big_t *b) { if (b->p) pmm_free_contig(b->p, b->pages); b->p = 0; }

static void join(char *o, int cap, const char *a, const char *b)
{
    o[0] = 0;
    if (a && a[0]) { strncpy(o, a, (size_t)cap - 1); o[cap - 1] = 0; int l = (int)strlen(o); if (l < cap - 1 && o[l - 1] != '/') strcat(o, "/"); }
    strncat(o, b, (size_t)(cap - 1 - (int)strlen(o)));
}
static const char *leaf(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }
void zip_free_name(char *out, int cap, const char *dir, const char *base, const char *ext)
{
    char nm[FM_NAME], num[12];
    for (int i = 1; i < 1000; i++) {
        nm[0] = 0; strncat(nm, base, FM_NAME - 16);
        if (i > 1) { strcat(nm, " "); utoa((uint32_t)i, num, 10); strcat(nm, num); }
        strcat(nm, ext);
        join(out, cap, dir, nm);
        if (!vfs_exists(out)) return;
    }
}
static int mkdirs(const char *path)                          /* the folders above it */
{
    char b[FM_PATH];
    for (int i = 0; path[i] && i < FM_PATH - 1; i++) {
        b[i] = path[i]; b[i + 1] = 0;
        if (path[i + 1] == '/' && i && !vfs_is_dir(b)) { vfs_mkdir(b); if (!vfs_is_dir(b)) return 0; }
    }
    return 1;
}

/* ── the jobs ── */
static struct { char a[FM_PATH], b[FM_PATH]; int only; } J;
static char g_last[120];                                     /* how it ended, for File Manager's line */
static int end_with(const char *s) { strncpy(g_last, s, sizeof g_last - 1); bg_say(g_last); return 0; }

static int extract_job(void *arg)
{
    (void)arg;
    big_t f = { 0, 0 }; zipent_t *e = 0; int n = 0, done = 0, bad = 0; const char *why = "", *first = 0;
    char m[120], full[FM_PATH], rel[FM_PATH], fnm[60] = "";
    int size = vfs_file_size(J.a);
    if (size < 0) return end_with("The zip would not read.");
    if (!big_get(&f, (uint32_t)size)) return end_with("Not enough memory: this zip is too big.");
    bg_say("Reading the zip...");
    if (vfs_read(J.a, (char *)f.p, (uint32_t)size) != size) { big_free(&f); return end_with("The zip would not read."); }
    if (!zip_scan(f.p, (uint32_t)size, &e, &n, &why)) { big_free(&f); return end_with(why); }
    if (J.only < 0) { mkdirs(J.b); vfs_mkdir(J.b); }
    for (int i = 0; i < n; i++) {
        if (J.only >= 0 && i != J.only) continue;
        if (!zip_path(f.p, &e[i], rel, sizeof rel)) { if (e[i].nlen) { bad++; if (!first) first = "a name in it is not allowed"; } continue; }
        join(full, sizeof full, J.b, J.only >= 0 ? leaf(rel) : rel);
        if (strlen(J.b) + strlen(rel) + 2 >= FM_PATH) { bad++; if (!first) first = "a name in it is too long"; continue; }
        if (e[i].dir) { mkdirs(full); vfs_mkdir(full); continue; }
        if (J.only >= 0 && vfs_exists(full)) {               /* never over a file that is there */
            char base[FM_NAME], ext[16] = ""; const char *l = leaf(rel);
            strncpy(base, l, sizeof base - 1); base[sizeof base - 1] = 0;
            for (int k = (int)strlen(base) - 1; k > 0 && (int)strlen(base) - k < 15; k--) if (base[k] == '.') { strcpy(ext, base + k); base[k] = 0; break; }
            zip_free_name(full, sizeof full, J.b, base, ext);
        }
        bg_progress(n > 1 ? i * 100 / n : -1);
        klog_snprintf(m, sizeof m, "Extracting %s", leaf(rel)); bg_say(m);
        big_t o;
        why = "there is not enough memory for it";
        if (e[i].size > 0x7FFFFFF0u || !big_get(&o, e[i].size)) { bad++; if (!first) { first = why; strncpy(fnm, leaf(rel), sizeof fnm - 1); } continue; }
        int ok = zip_data(f.p, &e[i], o.p, &why);
        if (ok) {
            mkdirs(full);
            if (vfs_write(full, (const char *)o.p, e[i].size) != (int)e[i].size) {
                vfs_delete(full); big_free(&o); big_free(&f); kfree(e);
                klog_snprintf(m, sizeof m, "Stopped at %s: it would not write. Is the disk full?", leaf(rel));
                return end_with(m);
            }
            done++;
        } else { bad++; if (!first) { first = why; strncpy(fnm, leaf(rel), sizeof fnm - 1); } }
        big_free(&o);
        bg_breathe();
    }
    big_free(&f); kfree(e);
    if (bad) klog_snprintf(m, sizeof m, "%d extracted, %d not (%s%s%s)", done, bad, fnm, fnm[0] ? ": " : "", first ? first : "");
    else if (J.only >= 0) klog_snprintf(m, sizeof m, "Extracted %s", leaf(full));
    else klog_snprintf(m, sizeof m, "Extracted %d file%s to %s", done, done == 1 ? "" : "s", leaf(J.b));
    end_with(m);
    return done;
}

/* what is in a folder, all the way down */
typedef struct { char *p; uint32_t n, cap; int bad; uint32_t total, most, names; int count; } tree_t;   /* records: dir(1) size(4) name 0 */
static tree_t *g_t; static const char *g_tdir;
static void tree_cb(const char *name, int dir, uint32_t size)
{
    tree_t *t = g_t;
    uint32_t l = (uint32_t)(strlen(g_tdir) + strlen(name) + 2);
    if (!strcmp(name, ".") || !strcmp(name, "..")) return;
    if (l >= FM_PATH || t->n + l + 5 > t->cap) { t->bad = 1; return; }
    char *q = t->p + t->n;
    q[0] = (char)dir; memcpy(q + 1, &size, 4); q += 5; q[0] = 0;
    if (g_tdir[0]) { strcat(q, g_tdir); strcat(q, "/"); }
    strcat(q, name);
    t->n += l + 5 - (g_tdir[0] ? 0 : 1); t->count++;
    t->names += l * 2;
    if (!dir) { t->total += size; if (size > t->most) t->most = size; if (t->total > 0x7F000000u) t->bad = 1; }
}
static int make_job(void *arg)
{
    (void)arg;
    char m[120], full[FM_PATH]; const char *top = leaf(J.a);
    tree_t t; memset(&t, 0, sizeof t);
    t.cap = 256u * 1024u; t.p = (char *)kmalloc(t.cap);
    if (!t.p) return end_with("Not enough memory for it.");
    int root = (int)(top - J.a), isdir = vfs_is_dir(J.a);
    g_t = &t; g_tdir = "";
    if (isdir) {
        tree_cb(top, 1, 0);
        for (uint32_t at = 0; at < t.n && !t.bad; ) {
            char *q = t.p + at + 5;
            if (t.p[at]) { full[0] = 0; strncat(full, J.a, (size_t)root); strncat(full, q, FM_PATH - 1 - root); g_tdir = q; vfs_list_dir(full, tree_cb); bg_breathe(); g_t = &t; }
            at += 5 + (uint32_t)strlen(q) + 1;
        }
    } else { int s = vfs_file_size(J.a); if (s < 0) { kfree(t.p); return end_with("It would not read."); } tree_cb(top, 0, (uint32_t)s); }
    if (t.bad) { kfree(t.p); return end_with("That is too much for one zip."); }
    zipw_t z; memset(&z, 0, sizeof z);
    big_t out = { 0, 0 }, in = { 0, 0 }, dir = { 0, 0 };
    z.dcap = t.names + (uint32_t)t.count * 48u + 64; z.cap = t.total + t.names + (uint32_t)t.count * 48u + z.dcap + 64;
    if (!big_get(&out, z.cap) || !big_get(&in, t.most) || !big_get(&dir, z.dcap)) {
        big_free(&out); big_free(&in); big_free(&dir); kfree(t.p);
        return end_with("Not enough memory: that is too much for one zip.");
    }
    z.b = out.p; z.dir = dir.p;
    { uint8_t h, mi, s, d, mo; uint16_t y; rtc_get_time(&h, &mi, &s); rtc_get_date(&d, &mo, &y);
      z.stamp = (uint32_t)(h << 11 | mi << 5 | s / 2) | (uint32_t)((y > 1980 ? y - 1980 : 0) << 9 | mo << 5 | d) << 16; }
    const char *err = 0; int i = 0;
    for (uint32_t at = 0; at < t.n && !err; i++) {
        char *q = t.p + at + 5; uint32_t size; memcpy(&size, t.p + at + 1, 4);
        if (t.p[at]) { if (!zip_add(&z, q, 0, 0, 1)) err = "That is too much for one zip."; }
        else {
            full[0] = 0; strncat(full, J.a, (size_t)root); strncat(full, q, FM_PATH - 1 - root);
            klog_snprintf(m, sizeof m, "Adding %s", leaf(q)); bg_say(m); bg_progress(i * 100 / t.count);
            if (size && vfs_read(full, (char *)in.p, size) != (int)size) { klog_snprintf(m, sizeof m, "%s would not read, so no zip was made.", leaf(q)); err = m; }
            else if (!zip_add(&z, q, in.p, size, 0)) err = "That is too much for one zip.";
            bg_breathe();
        }
        at += 5 + (uint32_t)strlen(q) + 1;
    }
    uint32_t n = err ? 0 : zip_finish(&z);
    if (!err) { bg_say("Writing the zip..."); if (!n || vfs_write(J.b, (const char *)out.p, n) != (int)n) { vfs_delete(J.b); err = "The zip would not write. Is the disk full?"; } }
    big_free(&out); big_free(&in); big_free(&dir); kfree(t.p);
    if (err) return end_with(err);
    klog_snprintf(m, sizeof m, "Made %s", leaf(J.b));
    end_with(m);
    return 1;
}
int zip_start_extract(const char *zip, const char *folder, int only)
{
    if (bg_busy(BG_FILES)) return 0;
    strncpy(J.a, zip, FM_PATH - 1); strncpy(J.b, folder, FM_PATH - 1); J.only = only;
    return bg_start(BG_FILES, "Extracting", extract_job, 0);
}
int zip_start_make(const char *path, const char *zip)
{
    if (bg_busy(BG_FILES)) return 0;
    strncpy(J.a, path, FM_PATH - 1); strncpy(J.b, zip, FM_PATH - 1);
    return bg_start(BG_FILES, "Making a zip", make_job, 0);
}

int zip_command(int make, const char *from, const char *to, void (*line)(const char *s))
{
    if (bg_busy(BG_FILES)) { line("Another zip is still being made or extracted."); return 0; }
    strncpy(J.a, from, FM_PATH - 1); strncpy(J.b, to, FM_PATH - 1); J.only = -1;
    return bg_run(BG_FILES, make ? "Making a zip" : "Extracting", make ? make_job : extract_job, 0, line) > 0;
}

/* ── the page in File Manager ── */
static void size_text(uint32_t v, char *o)
{
    if (v < 1024) klog_snprintf(o, 20, "%u B", v);
    else if (v < 1024u * 1024u) klog_snprintf(o, 20, "%u KB", (v + 512) / 1024);
    else klog_snprintf(o, 20, "%u.%u MB", v >> 20, (v & 0xFFFFF) * 10 >> 20);
}
void zip_view(const char *path)
{
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    big_t f = { 0, 0 }; zipent_t *e = 0; int n = 0, sel = -1, top = 0; const char *why = 0;
    int size = vfs_file_size(path);
    if (size < 0) why = "The zip would not read.";
    else if (!big_get(&f, (uint32_t)size)) why = "Not enough memory: this zip is too big.";
    else if (vfs_read(path, (char *)f.p, (uint32_t)size) != size) why = "The zip would not read.";
    else zip_scan(f.p, (uint32_t)size, &e, &n, &why);
    if (e) why = 0;
    uint32_t total = 0; int files = 0;
    for (int i = 0; i < n; i++) if (!e[i].dir) { files++; total += e[i].size; }
    char dir[FM_PATH]; strncpy(dir, path, FM_PATH - 1); dir[FM_PATH - 1] = 0;
    { int c = 0; for (int i = 0; dir[i]; i++) if (dir[i] == '/') c = i; dir[c] = 0; }
    if (!bg_busy(BG_FILES)) g_last[0] = 0;                   /* how the last one ended is not about this one */
    for (;;) {
        if (!pxui_begin()) break;
        pxui_hover_hits();
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, rh = fp * 2 + 2, busy = bg_busy(BG_FILES);
        prect_t all = { 0, 0, W, H }; pxui_fill(all, t->bg);
        int isz = px_icon_size(fp * 3);
        px_icon(16, 14, wm_icon_find("_zip") >= 0 ? wm_icon_find("_zip") : wm_icon_find("_file"), isz, t->bg);
        px_text(28 + isz, 14, leaf(path), fp + 2, 1, t->text, t->bg, W - isz - 40);
        char s[120], z[20]; size_text(total, z);
        if (why) strcpy(s, "");
        else klog_snprintf(s, sizeof s, "%d file%s, %s when extracted", files, files == 1 ? "" : "s", z);
        px_text(28 + isz, 14 + px_text_h(fp + 2, 1) + 4, s, fp, 0, t->muted, t->bg, W - isz - 40);
        int bh = fp * 2 + 8, y = 14 + isz + 16, by = H - bh - 14, lh = by - y - 12 - (fp + 10);
        int rows = lh / rh; if (rows < 1) rows = 1;
        prect_t lr = { 16, y, W - 32, rows * rh + 8 };
        pxui_panel(lr, t->panel);
        if (why) px_text(28, y + 14, why, fp, 0, t->text, t->panel, W - 56);
        if (in.wheel) top -= in.wheel * 3;
        if (in.key == KEY_DOWN && sel < n - 1) sel++;
        if (in.key == KEY_UP && sel > 0) sel--;
        if (in.key == KEY_DOWN || in.key == KEY_UP) { if (sel < top) top = sel; if (sel >= top + rows) top = sel - rows + 1; }
        if (top > n - rows) top = n - rows;
        if (top < 0) top = 0;
        for (int i = 0; i < rows && top + i < n; i++) {
            const zipent_t *q = &e[top + i]; char nm[FM_PATH];
            prect_t r = { 20, y + 4 + i * rh, W - 40, rh - 1 };
            if (in.pressed && pxui_hit(r, &in)) sel = top + i;
            uint32_t bg = top + i == sel ? t->accent : t->panel, fg = top + i == sel ? t->on_accent : t->text, mu = top + i == sel ? t->on_accent : t->muted;
            if (bg != t->panel) px_round(r.x, r.y, r.w, r.h, fp / 3, bg, t->panel);
            if (!zip_path(f.p, q, nm, sizeof nm)) strcpy(nm, "(a name that is not allowed)");
            int ic = px_icon_size(rh - 8), ty = r.y + (r.h - px_text_h(fp, 0)) / 2;
            px_icon(r.x + 8, r.y + (r.h - ic) / 2, wm_icon_find(q->dir ? "_folder" : "_file"), ic, bg);
            px_text(r.x + 16 + ic, ty, nm, fp, 0, fg, bg, r.w - ic - 24 - fp * 6);
            if (!q->dir) { size_text(q->size, z); px_text(r.x + r.w - 10 - px_text_w(z, fp, 0), ty, z, fp, 0, mu, bg, 0); }
        }
        if (n > rows) { prect_t sb = { W - 26, y + 4, 6, rows * rh }; pxui_scrollbar(sb, n, rows, &top, &in); }
        px_text(18, by - fp - 10, busy || g_last[0] ? bg_status(BG_FILES) : "", fp - 1, 0, t->muted, t->bg, W - 36);
        const char *l1 = "Extract all", *l2 = "Extract this file", *l3 = "Back";
        int w1 = px_text_w(l1, fp, 0) + 36, w2 = px_text_w(l2, fp, 0) + 36, w3 = px_text_w(l3, fp, 0) + 36;
        prect_t b1 = { W - 16 - w1, by, w1, bh }, b2 = { b1.x - 10 - w2, by, w2, bh }, b3 = { 16, by, w3, bh };
        int one = sel >= 0 && !e[sel].dir;
        int go = pxui_button(b1, l1, 1, n > 0 && !busy, &in), go1 = pxui_button(b2, l2, 0, one && !busy, &in), back = pxui_button(b3, l3, 0, 1, &in);
        pxui_present(); pxui_end();
        if (in.key == '\n' && n && !busy) go = 1;
        if (go || go1) {
            char base[FM_NAME], to[FM_PATH];
            strncpy(base, leaf(path), sizeof base - 1); base[sizeof base - 1] = 0;
            for (int k = (int)strlen(base) - 1; k > 0; k--) if (base[k] == '.') { base[k] = 0; break; }
            if (go) zip_free_name(to, sizeof to, dir, base, ""); else strcpy(to, dir);
            zip_start_extract(path, to, go ? -1 : sel);
            if (go) break;                                   /* File Manager shows how it goes, and the folder */
            memset(&in, 0, sizeof in); in.key = -1; continue;
        }
        if (back || in.key == 0x1B || in.key == '\b') break;
        pxui_wait(&in);
    }
    if (e) kfree(e);
    big_free(&f);
}
#endif
