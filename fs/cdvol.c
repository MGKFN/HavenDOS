/* ════════════════════════════════════════════════════════════════════
   fs/cdvol.c -- a CD as the folder /CD, v0.9.17.

   Read only, like a CD. Found on:

     - an IDE/ATAPI drive (drivers/atapi.c) -- older PCs, and QEMU's CD;
     - a USB CD/DVD drive (usb/msc.c, SCSI type 05), read as 2048-byte
       blocks through the block layer's 512-byte sectors.

   (A SATA drive on AHCI is found by drivers/ahci.c but has no packet
   read there yet; it is named, not used.)

   The file system is ISO 9660 with Joliet when the disc has it: Joliet
   keeps long names and lower case, which a CD burned on Windows or a Mac
   almost always does. Names are matched without case and without the
   ";1" version ISO 9660 puts on them.

   An AUDIO CD has no file system: its tracks are listed as
   Track01.wav, Track02.wav ... and reading one reads the track's
   sectors with READ CD (2352 bytes each, 44.1 kHz 16-bit stereo) under
   a WAV header -- so the Music app and `play` play them like files.
   That needs an ATAPI drive that does READ CD for audio (most do).

   The disc is looked at again when /CD is listed and three seconds have
   passed, so a disc changed in the drive is seen.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/atapi.h"
#include "../include/msc.h"
#include "../include/klog.h"

extern uint32_t get_ticks(void);
extern void *kmalloc(size_t);
extern void  kfree(void *);

#define SEC 2048

static int  g_src;               /* 0 none, 1 ATAPI, 2 USB */
static int  g_msc;               /* the USB drive's msc index */
static int  g_have;              /* a disc that reads */
static int  g_joliet;
static int  g_audio;             /* an audio CD: tracks instead of files */
static uint32_t g_root_lba, g_root_size;
static uint32_t g_checked;       /* get_ticks() of the last look */
static char g_label[33];
static uint8_t g_sec[SEC];
static uint32_t g_sec_lba = 0xFFFFFFFFu;

/* audio tracks from the TOC */
#define MAX_TRK 99
static uint32_t g_trk_lba[MAX_TRK + 1];   /* +1: the lead-out */
static int      g_ntrk;

static int read_sec(uint32_t lba, uint8_t *buf)
{
    if (g_src == 1) return atapi_read_sector(lba, buf);
    if (g_src == 2) {
        for (int i = 0; i < 4; i++)
            if (!msc_read_sector(g_msc, (uint64_t)lba * 4u + (uint32_t)i, buf + i * 512)) return 0;   /* blk-dispatch-ok: a CD drive is not a block-layer disk (2048-byte, read only) */
        return 1;
    }
    return 0;
}

static const uint8_t *sec(uint32_t lba)
{
    if (lba == g_sec_lba) return g_sec;
    if (!read_sec(lba, g_sec)) { g_sec_lba = 0xFFFFFFFFu; return 0; }
    g_sec_lba = lba;
    return g_sec;
}

static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

/* the TOC: 1 if it has at least one audio track */
static int read_toc(void)
{
    g_ntrk = 0;
    if (g_src != 1) return 0;
    uint8_t pkt[12] = { 0x43, 0, 0, 0, 0, 0, 1, 0x03, 0x24, 0, 0, 0 };   /* LBA format, from track 1 */
    static uint8_t toc[804];
    int n = atapi_packet_in(pkt, toc, sizeof toc);
    if (n < 12) return 0;
    int len = ((toc[0] << 8) | toc[1]) + 2;
    if (len > n) len = n;
    int audio = 0;
    for (int p = 4; p + 8 <= len && g_ntrk <= MAX_TRK; p += 8) {
        int ctl = toc[p + 1] & 0x0F, tno = toc[p + 2];
        uint32_t lba = be32(toc + p + 4);
        if (tno == 0xAA) { g_trk_lba[g_ntrk] = lba; break; }        /* lead-out */
        if (g_ntrk == MAX_TRK) break;
        if (!(ctl & 4)) audio = 1;
        g_trk_lba[g_ntrk++] = lba;
    }
    if (!audio || !g_ntrk) g_ntrk = 0;
    return g_ntrk > 0;
}

static int mount_src(void)
{
    g_have = 0; g_joliet = 0; g_audio = 0; g_sec_lba = 0xFFFFFFFFu; g_label[0] = 0;
    /* the volume descriptors, from 16 */
    int pvd = 0;
    for (uint32_t lba = 16; lba < 32; lba++) {
        const uint8_t *d = sec(lba);
        if (!d || memcmp(d + 1, "CD001", 5)) break;
        if (d[0] == 255) break;
        if (d[0] == 1 && !pvd) {
            pvd = 1;
            g_root_lba = le32(d + 156 + 2); g_root_size = le32(d + 156 + 10);
            int k = 0; for (; k < 32 && d[40 + k]; k++) g_label[k] = (char)d[40 + k];
            while (k && g_label[k - 1] == ' ') k--;
            g_label[k] = 0;
        }
        if (d[0] == 2 && d[88] == '%' && d[89] == '/' && (d[90] == '@' || d[90] == 'C' || d[90] == 'E')) {
            g_joliet = 1;
            g_root_lba = le32(d + 156 + 2); g_root_size = le32(d + 156 + 10);
        }
    }
    if (pvd) { g_have = 1; return 1; }
    /* no file system: an audio CD? */
    if (read_toc()) { g_have = 1; g_audio = 1; strcpy(g_label, "Audio CD"); return 1; }
    return 0;
}

/* A USB CD/DVD drive is looked at first -- somebody plugged it in to use
   it -- and the ATAPI drive after (in QEMU and on older PCs that is often
   the disc the system started from). The first one with a disc wins. */
static int mount(void)
{
    for (int i = 0; i < msc_count(); i++)
        if (msc_is_cd(i)) {
            g_src = 2; g_msc = i;
            if (mount_src()) return 1;
        }
    if (atapi_detected()) {
        g_src = 1;
        if (mount_src()) return 1;
    }
    g_src = 0; g_have = 0;
    return 0;
}

int cdv_present(void)
{
    uint32_t now = get_ticks();
    if (g_checked && now - g_checked < 300u) return g_have;
    g_checked = now ? now : 1;
    int was = g_have; char old[33]; strcpy(old, g_label);
    mount();
    if (g_have && (!was || strcmp(old, g_label)))
        /* bus-label-ok: a boot-log line naming which drive answered */
        klog(KLOG_INFO, "cd: %s disc \"%s\"%s", g_src == 1 ? "ATAPI" : "USB", g_label,
             g_audio ? "" : g_joliet ? " (Joliet)" : " (ISO 9660)");
    return g_have;
}
const char *cdv_label(void) { return g_have ? g_label : ""; }
int cdv_is_audio(void) { return g_have && g_audio; }

/* is this a path under /CD? the rest after it in *rest */
int cdv_path(const char *p, const char **rest)
{
    if (!p) return 0;
    while (*p == '/') p++;
    if ((p[0] == 'C' || p[0] == 'c') && (p[1] == 'D' || p[1] == 'd') && (p[2] == 0 || p[2] == '/')) {
        *rest = p + 2;
        while (**rest == '/') (*rest)++;
        return 1;
    }
    return 0;
}

/* a directory record's name, as plain text */
static void rec_name(const uint8_t *r, char *out, int cap)
{
    int nl = r[32], k = 0;
    const uint8_t *n = r + 33;
    if (g_joliet) {
        for (int i = 0; i + 1 < nl && k < cap - 1; i += 2) {
            uint16_t c = (uint16_t)(n[i] << 8 | n[i + 1]);
            out[k++] = c < 0x80 ? (char)c : '_';
        }
    } else {
        for (int i = 0; i < nl && k < cap - 1; i++) out[k++] = (char)n[i];
    }
    out[k] = 0;
    char *semi = 0;
    for (char *q = out; *q; q++) if (*q == ';') semi = q;
    if (semi) *semi = 0;
    k = (int)strlen(out);
    if (k && out[k - 1] == '.') out[k - 1] = 0;
}

static int ieq(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
        if (!x) return 1;
    }
    return 1;
}

/* walk one directory: cb per entry; stops when cb returns 1 */
typedef int (*rec_cb)(const char *name, int isdir, uint32_t lba, uint32_t size, void *ctx);
static void dir_walk(uint32_t lba, uint32_t size, rec_cb cb, void *ctx)
{
    uint32_t secs = (size + SEC - 1) / SEC;
    if (secs > 256) secs = 256;
    for (uint32_t s = 0; s < secs; s++) {
        const uint8_t *d = sec(lba + s);
        if (!d) return;
        static uint8_t copy[SEC];               /* the callback may read sectors */
        memcpy(copy, d, SEC);
        for (int p = 0; p < SEC; ) {
            int len = copy[p];
            if (!len) break;                     /* the rest of this sector is padding */
            if (p + len > SEC) break;
            const uint8_t *r = copy + p;
            int nl = r[32];
            if (!(nl == 1 && (r[33] == 0 || r[33] == 1))) {   /* not . and .. */
                char nm[128]; rec_name(r, nm, sizeof nm);
                if (!(r[25] & 1) && cb(nm, (r[25] & 2) != 0, le32(r + 2), le32(r + 10), ctx)) return;
            }
            p += len;
        }
    }
}

typedef struct { const char *want; int wl; int found, isdir; uint32_t lba, size; } find_t;
static int find_cb(const char *name, int isdir, uint32_t lba, uint32_t size, void *ctx)
{
    find_t *f = (find_t *)ctx;
    if ((int)strlen(name) == f->wl && ieq(name, f->want, f->wl)) {
        f->found = 1; f->isdir = isdir; f->lba = lba; f->size = size; return 1;
    }
    return 0;
}

/* resolve a path below /CD; 1 = found */
static int lookup(const char *rest, int *isdir, uint32_t *lba, uint32_t *size)
{
    uint32_t l = g_root_lba, s = g_root_size; int d = 1;
    const char *p = rest;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *e = p; while (*e && *e != '/') e++;
        if (!d) return 0;
        find_t f = { p, (int)(e - p), 0, 0, 0, 0 };
        dir_walk(l, s, find_cb, &f);
        if (!f.found) return 0;
        l = f.lba; s = f.size; d = f.isdir;
        p = e;
    }
    *isdir = d; *lba = l; *size = s;
    return 1;
}

/* ── audio tracks as files ───────────────────────────────────────── */
static int track_of(const char *rest)
{
    while (*rest == '/') rest++;
    if (!ieq(rest, "TRACK", 5) || !(rest[5] >= '0' && rest[5] <= '9') || !(rest[6] >= '0' && rest[6] <= '9')) return -1;
    if (!ieq(rest + 7, ".WAV", 5)) return -1;
    int t = (rest[5] - '0') * 10 + (rest[6] - '0') - 1;
    return (t >= 0 && t < g_ntrk) ? t : -1;
}
static uint32_t track_bytes(int t) { return (g_trk_lba[t + 1] - g_trk_lba[t]) * 2352u; }

static int read_track(int t, char *buf, uint32_t max)
{
    uint32_t bytes = track_bytes(t);
    if (max < 44) return -1;
    uint8_t *h = (uint8_t *)buf;
    memcpy(h, "RIFF", 4); uint32_t v = bytes + 36;
    h[4] = (uint8_t)v; h[5] = (uint8_t)(v >> 8); h[6] = (uint8_t)(v >> 16); h[7] = (uint8_t)(v >> 24);
    memcpy(h + 8, "WAVEfmt ", 8);
    static const uint8_t fmt[20] = { 16,0,0,0, 1,0, 2,0, 0x44,0xAC,0,0, 0x10,0xB1,2,0, 4,0, 16,0 };
    memcpy(h + 16, fmt, 20);
    memcpy(h + 36, "data", 4);
    h[40] = (uint8_t)bytes; h[41] = (uint8_t)(bytes >> 8); h[42] = (uint8_t)(bytes >> 16); h[43] = (uint8_t)(bytes >> 24);
    uint32_t got = 44;
    uint32_t lba = g_trk_lba[t], end = g_trk_lba[t + 1];
    while (lba < end && got + 2352u <= max) {
        uint32_t n = end - lba, room = (max - got) / 2352u;
        if (n > 27) n = 27;                       /* 27 x 2352 fits the 16-bit byte count */
        if (n > room) n = room;
        uint8_t pkt[12] = { 0xBE, 0x04, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba,
                            0, 0, (uint8_t)n, 0x10, 0, 0 };   /* CD-DA, user data */
        int r = atapi_packet_in(pkt, (uint8_t *)buf + got, n * 2352u);
        if (r <= 0) break;
        got += (uint32_t)r; lba += n;
    }
    return got > 44 ? (int)got : -1;
}

/* ── the VFS entry points ────────────────────────────────────────── */
typedef struct { void (*cb)(const char *, int, uint32_t); } list_t;
static int list_cb(const char *name, int isdir, uint32_t lba, uint32_t size, void *ctx)
{
    (void)lba;
    ((list_t *)ctx)->cb(name, isdir, isdir ? 0 : size);
    return 0;
}

void cdv_list_dir(const char *rest, void (*cb)(const char *, int, uint32_t))
{
    if (!cdv_present()) return;
    if (g_audio) {
        while (*rest == '/') rest++;
        if (*rest) return;
        for (int t = 0; t < g_ntrk; t++) {
            char n[16] = "Track00.wav";
            n[5] = (char)('0' + (t + 1) / 10); n[6] = (char)('0' + (t + 1) % 10);
            cb(n, 0, track_bytes(t) + 44u);
        }
        return;
    }
    int d; uint32_t l, s;
    if (!lookup(rest, &d, &l, &s) || !d) return;
    list_t c = { cb };
    dir_walk(l, s, list_cb, &c);
}

int cdv_is_dir(const char *rest)
{
    if (!cdv_present()) return 0;
    while (*rest == '/') rest++;
    if (!*rest) return 1;
    if (g_audio) return 0;
    int d; uint32_t l, s;
    return lookup(rest, &d, &l, &s) && d;
}

int cdv_exists(const char *rest)
{
    if (!cdv_present()) return 0;
    while (*rest == '/') rest++;
    if (!*rest) return 1;
    if (g_audio) return track_of(rest) >= 0;
    int d; uint32_t l, s;
    return lookup(rest, &d, &l, &s);
}

int cdv_read(const char *rest, char *buf, uint32_t max)
{
    if (!cdv_present()) return -1;
    if (g_audio) { int t = track_of(rest); return t < 0 ? -1 : read_track(t, buf, max); }
    int d; uint32_t l, s;
    if (!lookup(rest, &d, &l, &s) || d) return -1;
    uint32_t n = s < max ? s : max, got = 0;
    static uint8_t tmp[SEC];
    while (got < n) {
        uint32_t lba = l + got / SEC;
        uint32_t take = n - got > SEC ? SEC : n - got;
        if (take == SEC && g_src == 1) {          /* straight into the buffer */
            if (!atapi_read_sector(lba, (uint8_t *)buf + got)) return got ? (int)got : -1;
        } else {
            if (!read_sec(lba, tmp)) return got ? (int)got : -1;
            memcpy(buf + got, tmp, take);
        }
        got += take;
    }
    return (int)got;
}

/* v0.9.21: a piece of a file on a data disc, and how long it is */
int cdv_read_at(const char *rest, uint32_t off, char *buf, uint32_t len)
{
    int d; uint32_t l, s, got = 0;
    static uint8_t tmp[SEC];
    if (!cdv_present() || g_audio || !lookup(rest, &d, &l, &s) || d) return -1;
    if (off >= s) return 0;
    if (len > s - off) len = s - off;
    while (got < len) {
        uint32_t o = (off + got) % SEC, take = SEC - o < len - got ? SEC - o : len - got;
        if (!read_sec(l + (off + got) / SEC, tmp)) return got ? (int)got : -1;
        memcpy(buf + got, tmp + o, take);
        got += take;
    }
    return (int)got;
}
int cdv_size(const char *rest)
{
    int d; uint32_t l, s;
    return cdv_present() && !g_audio && lookup(rest, &d, &l, &s) && !d ? (int)s : -1;
}

/* for the `cd` command's view: the drive and the disc */
/* bus-label-ok: the kind of drive the disc is in, for `sound`/`cd` status lines */
const char *cdv_source(void) { return g_src == 1 ? "ATAPI" : g_src == 2 ? "USB" : "none"; }
int cdv_tracks(void) { return g_audio ? g_ntrk : 0; }
