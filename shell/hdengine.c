/* shell/hdengine.c -- HavenDefender's scanner, v0.9.21.6. include/hdengine.h
 * says what it is for.
 *
 * A file is found in one of three ways:
 *
 *   its fingerprint   SHA-1 or SHA-256 is one of the malware in defs.bin. That
 *                     finds exactly that file: a byte more, and it is another
 *   what is in it     a rule: up to eight pieces of text that all have to be
 *                     in it, in a file of the right kind
 *   what it hides     a program that calls itself holiday.jpg
 *
 * All the pieces of all the rules are looked for in one pass: two bytes at a
 * time against a bitmap, and only where that says "maybe" against the pieces
 * themselves. The time does not grow with the number of rules.
 *
 * Every number in the definitions is checked before it is used, as in any file
 * that came from somewhere else, although only signed ones get this far. */
#include "../include/hdengine.h"
#include "../include/string.h"
#include "../include/ziparc.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"

extern void *kmalloc(size_t);
extern void  kfree(void *);
extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);
extern void  bg_breathe(void);

#define XORB     0x5C
#define PART_MAX 80
#define PARTS    512
#define RULES    256
#define POOL     16384
#define CARRY    (PART_MAX - 1)
#define ZIP_DEEP 2
#define ZIP_FILE (64u << 20)             /* a bigger one in a zip is not unpacked */
#define ZIP_ALL  (256u << 20)            /* nor more than this of one zip */

/* tools/defender/build_defs.py has the same list */
enum { K_PE = 1, K_ELF = 2, K_PY = 4, K_H = 8, K_SCRIPT = 16, K_OFFICE = 32, K_LNK = 64, K_AUTORUN = 128, K_BOOT = 256, K_COM = 512, K_TEXT = 1024, K_HX = 2048, K_ANY = 4096 };

typedef struct { uint32_t kinds; uint16_t name, first; uint8_t level, at0, n; } rule_t;
typedef struct { uint16_t at, next; uint8_t len; } part_t;

static struct {
    const uint8_t *h1, *h2; uint32_t n1, n2, nn, serial;
    const char *names; uint32_t nb;
    rule_t   r[RULES]; int nr;
    part_t   p[PARTS]; int np;
    uint8_t  pool[POOL];
    uint8_t  two[8192];                  /* pairs of bytes a piece begins with */
    uint16_t head[256];                  /* piece + 1 */
} G;
static int g_open;                       /* files being scanned: G stays as it is */

struct hd_ctx {
    br_sha1_context s1; br_sha256_context s2;
    char     name[224];
    uint8_t  first[1024]; uint32_t nfirst, n;
    uint8_t  carry[CARRY]; int nc;
    uint8_t  hit[PARTS / 8];
};
uint32_t hd_ctx_size(void) { return sizeof(hd_ctx_t); }

static uint32_t r16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }
static uint8_t  low(uint8_t c) { return c >= 'A' && c <= 'Z' ? (uint8_t)(c + 32) : c; }

/* ── the definitions ─────────────────────────────────────────────────── */

typedef struct { uint32_t n1, n2, nn, nr, nb, rb; const uint8_t *h1, *h2, *names, *rules; } lay_t;
static int layout(const uint8_t *d, uint32_t n, lay_t *l)
{
    if (n < 32 || memcmp(d, "HDF1", 4)) return 0;
    l->n1 = r32(d + 8); l->n2 = r32(d + 12); l->nn = r32(d + 16); l->nr = r32(d + 20); l->nb = r32(d + 24); l->rb = r32(d + 28);
    if (l->n1 > 2000000u || l->n2 > 2000000u || l->nn > 65535u || l->nr > RULES || l->nb > (1u << 24) || l->rb > (1u << 20)) return 0;
    if (32u + (l->n1 + l->n2) * 10u + l->nb + l->rb != n || !l->nn || !l->nb) return 0;
    l->h1 = d + 32; l->h2 = l->h1 + l->n1 * 10u; l->names = l->h2 + l->n2 * 10u; l->rules = l->names + l->nb;
    if (l->names[l->nb - 1]) return 0;
    uint32_t z = 0;
    for (uint32_t i = 0; i < l->nb; i++) z += !l->names[i];
    if (z != l->nn) return 0;
    for (int t = 0; t < 2; t++) {                          /* in order, or the search misses some */
        const uint8_t *h = t ? l->h2 : l->h1; uint32_t c = t ? l->n2 : l->n1;
        for (uint32_t i = 0; i < c; i++) if (r16(h + i * 10u + 8) >= l->nn || (i && memcmp(h + i * 10u - 10, h + i * 10u, 8) > 0)) return 0;
    }
    uint32_t at = 0, parts = 0, pool = 0;
    for (uint32_t i = 0; i < l->nr; i++) {
        if (l->rb - at < 9) return 0;
        const uint8_t *q = l->rules + at; int k = q[8];
        if (q[0] < 1 || q[0] > 2 || r16(q + 6) >= l->nn || !k || k > 8) return 0;
        at += 9;
        for (int j = 0; j < k; j++) {
            if (at >= l->rb) return 0;
            uint32_t m = l->rules[at++];
            if (m < 3 || m > PART_MAX || l->rb - at < m) return 0;
            at += m; parts++; pool += m;
        }
    }
    return at == l->rb && parts <= PARTS && pool <= POOL;
}
int      hd_check(const uint8_t *d, uint32_t n) { lay_t l; return layout(d, n, &l); }
uint32_t hd_serial_of(const uint8_t *d) { return r32(d + 4); }
int hd_load(const uint8_t *d, uint32_t n)
{
    lay_t l;
    if (g_open || !layout(d, n, &l)) return 0;
    memset(&G, 0, sizeof G);
    G.h1 = l.h1; G.n1 = l.n1; G.h2 = l.h2; G.n2 = l.n2; G.names = (const char *)l.names; G.nb = l.nb; G.nn = l.nn; G.serial = r32(d + 4);
    const uint8_t *q = l.rules; uint32_t pool = 0;
    for (uint32_t i = 0; i < l.nr; i++) {
        rule_t *r = &G.r[G.nr++];
        r->level = q[0]; r->at0 = q[1] & 1; r->kinds = r32(q + 2); r->name = (uint16_t)r16(q + 6); r->n = q[8]; r->first = (uint16_t)G.np;
        q += 9;
        for (int j = 0; j < r->n; j++) {
            part_t *p = &G.p[G.np]; int m = *q++;
            p->at = (uint16_t)pool; p->len = (uint8_t)m;
            for (int k = 0; k < m; k++) G.pool[pool + k] = low(q[k] ^ XORB);
            const uint8_t *s = G.pool + pool; uint32_t two = s[0] | (uint32_t)s[1] << 8, h = (s[0] * 31u + s[1]) & 255u;
            G.two[two >> 3] |= (uint8_t)(1u << (two & 7));
            p->next = G.head[h]; G.head[h] = (uint16_t)(G.np + 1);
            pool += (uint32_t)m; q += m; G.np++;
        }
    }
    return 1;
}
uint32_t hd_serial(void) { return G.serial; }
uint32_t hd_known(void)  { return G.n1; }    /* each has a SHA-1; most a SHA-256 as well */
uint32_t hd_rules(void)  { return (uint32_t)G.nr; }

static const char *name_of(uint32_t i)
{
    const char *s = G.names;
    while (i--) s += strlen(s) + 1;
    return s;
}
static int look_up(const uint8_t *t, uint32_t n, const uint8_t *h)
{
    uint32_t a = 0, b = n;
    while (a < b) {
        uint32_t m = (a + b) / 2; int c = memcmp(t + m * 10u, h, 8);
        if (!c) return (int)r16(t + m * 10u + 8);
        if (c < 0) a = m + 1; else b = m;
    }
    return -1;
}

/* ── one file ────────────────────────────────────────────────────────── */

/* the pieces that begin at 0 .. at - 1 of b, which is n long */
static void look(hd_ctx_t *c, const uint8_t *b, uint32_t n, uint32_t at)
{
    if (n < 3) return;
    if (at > n - 2) at = n - 2;
    uint8_t x = low(b[0]);
    for (uint32_t i = 0; i < at; i++) {
        uint8_t y = low(b[i + 1]);
        uint32_t two = x | (uint32_t)y << 8;
        if (G.two[two >> 3] >> (two & 7) & 1)
            for (int k = G.head[(x * 31u + y) & 255u]; k; k = G.p[k - 1].next) {
                const part_t *p = &G.p[k - 1]; const uint8_t *s = G.pool + p->at;
                if (p->len > n - i || c->hit[(k - 1) >> 3] >> ((k - 1) & 7) & 1) continue;
                int j = 0;
                while (j < p->len && low(b[i + (uint32_t)j]) == s[j]) j++;
                if (j == p->len) c->hit[(k - 1) >> 3] |= (uint8_t)(1u << ((k - 1) & 7));
            }
        x = y;
    }
}
void hd_begin(hd_ctx_t *c, const char *name)
{
    memset(c, 0, sizeof *c);
    strncpy(c->name, name, sizeof c->name - 1);
    br_sha1_init(&c->s1); br_sha256_init(&c->s2);
    g_open++;
}
void hd_drop(hd_ctx_t *c) { (void)c; if (g_open) g_open--; }
void hd_feed(hd_ctx_t *c, const uint8_t *d, uint32_t n)
{
    if (!n) return;
    br_sha1_update(&c->s1, d, n); br_sha256_update(&c->s2, d, n);
    if (c->nfirst < sizeof c->first) {
        uint32_t k = sizeof c->first - c->nfirst; if (k > n) k = n;
        memcpy(c->first + c->nfirst, d, k); c->nfirst += k;
    }
    c->n += n;
    /* a piece can begin in what came before: its last 79 bytes are kept */
    uint8_t t[2 * CARRY]; uint32_t k = n < CARRY ? n : CARRY, all = (uint32_t)c->nc + k;
    memcpy(t, c->carry, (size_t)c->nc); memcpy(t + c->nc, d, k);
    if (n >= CARRY) {
        look(c, t, all, (uint32_t)c->nc);
        look(c, d, n, n - CARRY);
        memcpy(c->carry, d + n - CARRY, CARRY); c->nc = CARRY;
    } else {
        uint32_t go = all > CARRY ? all - CARRY : 0;
        look(c, t, all, go);
        memcpy(c->carry, t + go, all - go); c->nc = (int)(all - go);
    }
}

static const char *ext_at(const char *s, int back)   /* the last ending (0), the one before (1), or "" */
{
    static char e[2][8]; char *o = e[back & 1];
    const char *b = s, *end; o[0] = 0;
    for (const char *p = s; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    end = b + strlen(b);
    for (int k = 0; ; k++) {
        const char *p = end - (end > b);
        while (p > b && *p != '.') p--;
        if (p <= b) return o;
        if (k == back) { int n = 0; for (const char *q = p + 1; q < end && n < 7; q++) { if (*q == ' ') continue; o[n++] = (char)low((uint8_t)*q); } o[n] = 0; return o; }
        end = p;
    }
}
static int one_of(const char *e, const char *list)
{
    int n = (int)strlen(e);
    if (!n) return 0;
    for (const char *p = list; *p; ) {
        int k = 0; while (p[k] && p[k] != ',') k++;
        if (k == n && !strncmp(p, e, (size_t)n)) return 1;
        p += k + (p[k] == ',');
    }
    return 0;
}
static const char *leaf(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }
static int is_named(const char *path, const char *want)
{
    const char *b = leaf(path); int i = 0;
    while (b[i] && low((uint8_t)b[i]) == (uint8_t)want[i]) i++;
    return !b[i] && !want[i];
}
#define DOCS  "txt,pdf,doc,docx,xls,xlsx,ppt,pptx,odt,rtf,csv,jpg,jpeg,png,gif,bmp,webp,mp3,wav,mp4,avi,mov"
#define RUNS  "exe,scr,com,pif,bat,cmd,vbs,vbe,js,jse,wsf,hta,ps1,lnk,msi,py,hx,h,boot"

static int is_pe(const uint8_t *f, uint32_t n)
{
    if (n < 64 || f[0] != 'M' || f[1] != 'Z') return 0;
    uint32_t e = r32(f + 60);
    return e >= n - 1 || (f[e] == 'P' && f[e + 1] == 'E');  /* past the first 1024 bytes: take MZ's word */
}
static uint32_t kinds_of(const hd_ctx_t *c)
{
    const uint8_t *f = c->first; uint32_t n = c->nfirst, k = K_ANY;
    const char *e = ext_at(c->name, 0);
    int zero = 0;
    for (uint32_t i = 0; i < n; i++) zero |= !f[i];
    if (is_pe(f, n)) k |= K_PE;
    if (n > 4 && !memcmp(f, "\x7f" "ELF", 4)) k |= K_ELF;
    if (one_of(e, "hx")) k |= K_HX;
    if (n > 8 && !memcmp(f, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8)) k |= K_OFFICE;
    if (n > 20 && !memcmp(f, "\x4C\0\0\0\x01\x14\x02\0", 8)) k |= K_LNK;
    if (n >= 512 && f[510] == 0x55 && f[511] == 0xAA && !(k & (K_PE | K_ELF))) k |= K_BOOT;
    if (one_of(e, "img,ima,dsk,vfd")) k |= K_BOOT;
    if (one_of(e, "com") && !(k & (K_PE | K_ELF))) k |= K_COM;
    if (is_named(c->name, "autorun.inf")) k |= K_AUTORUN;
    if (one_of(e, "py")) k |= K_PY;
    if (one_of(e, "h,boot")) k |= K_H;
    if (one_of(e, "bat,cmd,vbs,vbe,js,jse,wsf,hta,ps1,psm1,sh,bash,php,asp,aspx,jsp,pl,rb,py") || (n > 2 && f[0] == '#' && f[1] == '!')) k |= K_SCRIPT;
    if (!zero && n && !(k & (K_PE | K_ELF | K_PY | K_H | K_SCRIPT))) k |= K_TEXT;
    return k;
}
static void found(hd_found_t *f, int level, int how, const char *name)
{
    if (level <= f->level) return;
    f->level = level; f->how = how;
    strncpy(f->name, name, sizeof f->name - 1); f->name[sizeof f->name - 1] = 0;
}
void hd_end(hd_ctx_t *c, hd_found_t *f)
{
    uint8_t h[20]; int i;
    memset(f, 0, sizeof *f);
    look(c, c->carry, (uint32_t)c->nc, (uint32_t)c->nc);
    br_sha1_out(&c->s1, h); br_sha256_out(&c->s2, f->sha);
    if (g_open) g_open--;
    if (!c->n || !G.serial) return;
    if ((i = look_up(G.h1, G.n1, h)) >= 0 || (i = look_up(G.h2, G.n2, f->sha)) >= 0) { found(f, HD_MALWARE, HDW_HASH, name_of((uint32_t)i)); return; }
    uint32_t k = kinds_of(c);
    for (i = 0; i < G.nr; i++) {
        const rule_t *r = &G.r[i];
        if (!(r->kinds & k) || r->level <= f->level) continue;
        if (r->at0) {
            const part_t *p = &G.p[r->first]; uint32_t j = 0;
            if (c->n > 128 || c->n < p->len) continue;
            while (j < p->len && low(c->first[j]) == G.pool[p->at + j]) j++;
            if (j < p->len) continue;
            while (j < c->n && (c->first[j] == ' ' || c->first[j] == '\t' || c->first[j] == '\r' || c->first[j] == '\n' || c->first[j] == 26)) j++;
            if (j < c->n) continue;
        } else {
            int j = 0;
            while (j < r->n && (c->hit[(r->first + j) >> 3] >> ((r->first + j) & 7) & 1)) j++;
            if (j < r->n) continue;
        }
        found(f, r->level, HDW_RULE, name_of(r->name));
    }
    char e0[8], e1[8]; strcpy(e0, ext_at(c->name, 0)); strcpy(e1, ext_at(c->name, 1));
    if ((k & (K_PE | K_ELF)) && one_of(e0, DOCS)) found(f, HD_SUSPECT, HDW_DISGUISE, "Disguised/Program");
    if (one_of(e0, RUNS) && one_of(e1, DOCS)) found(f, HD_SUSPECT, HDW_DISGUISE, "Disguised/DoubleName");
}

/* ── zips ────────────────────────────────────────────────────────────── */

int hd_is_zip(const uint8_t *d, uint32_t n) { return n > 30 && d[0] == 'P' && d[1] == 'K' && d[2] == 3 && d[3] == 4; }

static int scan(const char *name, const uint8_t *d, uint32_t n, hd_found_t *f, int deep, uint32_t *room)
{
    hd_ctx_t *c = (hd_ctx_t *)kmalloc(sizeof *c);
    memset(f, 0, sizeof *f);
    if (!c) return 0;
    hd_begin(c, name);
    for (uint32_t i = 0; i < n; i += 65536u) { hd_feed(c, d + i, n - i < 65536u ? n - i : 65536u); bg_breathe(); }
    hd_end(c, f);
    kfree(c);
    if (f->level == HD_MALWARE || deep >= ZIP_DEEP || !hd_is_zip(d, n)) return 1;
    zipent_t *e; int k; const char *why;
    if (!zip_scan(d, n, &e, &k, &why)) return 1;
    uint32_t all = 0;
    for (int i = 0; i < k; i++) all = all + e[i].size < all ? 0xFFFFFFFFu : all + e[i].size;
    if (all > (1u << 30) && all / 500u > n) found(f, HD_SUSPECT, HDW_BOMB, "Zip/Bomb");
    for (int i = 0; i < k && f->level < HD_MALWARE; i++) {
        char p[224]; hd_found_t g;
        if (e[i].dir || !e[i].size) continue;
        if (e[i].locked) { f->locked++; continue; }
        /* unpacking costs the bytes that go in too: a thousand entries can
           point at the same ones */
        uint32_t cost = e[i].size > e[i].csize ? e[i].size : e[i].csize;
        if (e[i].size > ZIP_FILE || cost > *room) { f->missed++; continue; }
        if (!zip_path(d, &e[i], p, sizeof p)) strcpy(p, "file");
        uint32_t pages = e[i].size / 4096u + 1;
        uint8_t *b = (uint8_t *)pmm_alloc_contig(pages);
        if (!b) { f->missed++; continue; }
        *room -= cost;
        if (!zip_data(d, &e[i], b, &why) || !scan(p, b, e[i].size, &g, deep + 1, room)) f->missed++;
        else {
            f->locked += g.locked; f->missed += g.missed;
            if (g.level > f->level) {
                found(f, g.level, g.how, g.name);
                strncpy(f->inner, leaf(p), sizeof f->inner - 1); f->inner[sizeof f->inner - 1] = 0;
            }
        }
        pmm_free_contig(b, pages);
        bg_breathe();
    }
    kfree(e);
    return 1;
}
int hd_scan(const char *name, const uint8_t *d, uint32_t n, hd_found_t *f)
{
    uint32_t room = ZIP_ALL;
    return scan(name, d, n, f, 0, &room);
}

/* ── readable? ───────────────────────────────────────────────────────── */
int hd_readable(const uint8_t *d, uint32_t n)
{
    static const char *const magic[] = { "\x89PNG", "\xFF\xD8\xFF", "GIF8", "BM", "%PDF", "PK\x03\x04", "PK\x05\x06", "\xD0\xCF\x11\xE0", "ID3", "RIFF", "\xFF\xFB", "\xFF\xF3", "\x1F\x8B", "OggS", "fLaC", "\x7f" "ELF", "MZ", "{\\rtf" };
    if (!n) return 1;
    for (unsigned i = 0; i < sizeof magic / sizeof magic[0]; i++) { uint32_t l = (uint32_t)strlen(magic[i]); if (n >= l && !memcmp(d, magic[i], l)) return 1; }
    if (n > 12 && !memcmp(d + 4, "ftyp", 4)) return 1;
    /* text: in the first 4 KB nearly only letters, digits, spaces and signs.
       base64 has no spaces and no line of a normal length */
    uint32_t m = n < 4096 ? n : 4096, bad = 0, gap = 0, run = 0, most = 0;
    for (uint32_t i = 0; i < m; i++) {
        uint8_t c = d[i];
        if ((c < 32 && c != '\n' && c != '\r' && c != '\t' && c != 12) || c == 127) bad++;
        else if (c >= 0x80 && c < 0xA0) bad++;
        if (c <= 32) { gap++; run = 0; } else if (++run > most) most = run;
    }
    if (bad * 50u > m) return 0;
    if (m >= 64 && most > 200 && gap * 100u < m) return 0;
    return 1;
}
