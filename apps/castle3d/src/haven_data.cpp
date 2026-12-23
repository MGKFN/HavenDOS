/* haven_data.cpp -- where the game's files come from, on HavenDOS.
 *
 * Copyright (C) 2026 Tech Haven Studios. GPL 2 or later: see COPYING.TXT.
 *
 * The app comes with a small game of its own (the files *.hvn). Someone who
 * owns Wolfenstein 3D or Spear of Destiny can add the original's files: the
 * app is opened with one of them, or with a .w3d, which is a .zip of them
 * under another name. They are copied to the app's own folder. */
#include <haven.h>
#include "wl_def.h"
#include <sys/stat.h>

const char *datadirs[MAXDATADIRS] = { "." };
int         numdatadirs = 1;
const char *datadir = ".";
extern const char *param_game;

/* ── datadir.h ── */
char *FileCaseExists(const char *path) { return hv_file_size(path) >= 0 ? strdup(path) : NULL; }
char *DataFilePath(const char *name, const char *ext)
{
    char p[32];
    snprintf(p, sizeof p, "%s%s", name, ext);
    return strdup(p);
}
static bool have(const char *name, const char *ext)
{
    char p[32];
    snprintf(p, sizeof p, "%s%s", name, ext);
    return hv_file_size(p) > 0;
}
static const char *const kinds[] = { "vswap.", "maphead.", "gamemaps.", "vgahead.", "vgagraph.", "vgadict.", "audiohed.", "audiot.", "maptemp." };
static int count(const char *ext)                /* of the 8 a game needs */
{
    int n = 0;
    for (int i = 0; i < 8; i++) n += have(kinds[i], ext) || (i == 2 && have(kinds[8], ext));
    return n;
}
bool DataSetComplete(const char *, const char *ext, const char *) { return count(ext) == 8; }
char *DataDirListString(void) { return strdup(""); }
void SetupConfigDir(void) { configdir[0] = 0; }
const char *ConfigFilePath(void)                 /* one for each game: it holds the scores */
{
    static char p[16];
    snprintf(p, sizeof p, "config.%s", param_game ? param_game : "hvn");
    return p;
}

/* ── a .zip ── */
struct bits { const byte *p, *e; uint32_t v; int n, bad; };
static int get(bits *b, int n)
{
    while (b->n < n) {
        if (b->p >= b->e) { b->bad = 1; return 0; }
        b->v |= (uint32_t)*b->p++ << b->n; b->n += 8;
    }
    int r = (int)(b->v & ((1u << n) - 1));
    b->v >>= n; b->n -= n;
    return r;
}
struct huff { short count[16], sym[288]; };
static void build(huff *h, const byte *len, int n)
{
    int at[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0; at[1] = 0;
    for (int i = 1; i < 15; i++) at[i + 1] = at[i] + h->count[i];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = (short)i;
}
static int sym(bits *b, const huff *h)
{
    int code = 0, first = 0, idx = 0;
    for (int l = 1; l < 16; l++) {
        code |= get(b, 1);
        int c = h->count[l];
        if (code - c < first) return h->sym[idx + code - first];
        idx += c; first = (first + c) << 1; code <<= 1;
    }
    b->bad = 1;
    return 0;
}
static bool inflate(const byte *src, uint32_t n, byte *out, uint32_t len)
{
    static const short lbase[] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const byte  lext[] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const short dbase[] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const byte  dext[] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    static const byte  order[] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    static huff lit, dist;
    byte l[320];
    bits b = { src, src + n, 0, 0, 0 };
    uint32_t at = 0;
    for (int last = 0; !last && !b.bad; ) {
        last = get(&b, 1);
        int type = get(&b, 2);
        if (type == 0) {
            b.v = 0; b.n = 0;
            if (b.e - b.p < 4) return false;
            uint32_t k = b.p[0] | (uint32_t)b.p[1] << 8;
            b.p += 4;
            if (k > (uint32_t)(b.e - b.p) || k > len - at) return false;
            memcpy(out + at, b.p, k);
            b.p += k; at += k;
            continue;
        }
        if (type == 1) {
            for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            build(&lit, l, 288);
            memset(l, 5, 30);
            build(&dist, l, 30);
        } else if (type == 2) {
            int nl = get(&b, 5) + 257, nd = get(&b, 5) + 1, nc = get(&b, 4) + 4, i = 0;
            if (nl > 286 || nd > 30) return false;
            memset(l, 0, 19);
            for (; i < nc; i++) l[order[i]] = (byte)get(&b, 3);
            build(&lit, l, 19);
            for (i = 0; i < nl + nd && !b.bad; ) {
                int s = sym(&b, &lit), v = 0, k = 1;
                if (s < 16) v = s;
                else if (s == 16) { if (!i) return false; v = l[i - 1]; k = 3 + get(&b, 2); }
                else k = s == 17 ? 3 + get(&b, 3) : 11 + get(&b, 7);
                if (i + k > nl + nd) return false;
                while (k--) l[i++] = (byte)v;
            }
            build(&dist, l + nl, nd);            /* before lit: that one was still in use */
            build(&lit, l, nl);
        } else return false;
        while (!b.bad) {
            int s = sym(&b, &lit);
            if (s == 256) break;
            if (s < 256) { if (at >= len) return false; out[at++] = (byte)s; continue; }
            if ((s -= 257) >= 29) return false;
            uint32_t k = (uint32_t)(lbase[s] + get(&b, lext[s]));
            if ((s = sym(&b, &dist)) >= 30) return false;
            uint32_t d = (uint32_t)(dbase[s] + get(&b, dext[s]));
            if (d > at || k > len - at) return false;
            for (; k; k--, at++) out[at] = out[at - d];
        }
    }
    return !b.bad && at == len;
}
static uint32_t le(const byte *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }

/* ── adding the original's files ── */
static const char *wanted(const char *path, char *name)      /* its ending, if it is one of a game's files */
{
    const char *f = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') f = p + 1;
    if (strlen(f) > 12) return NULL;
    for (int i = 0; ; i++) { name[i] = (char)tolower(f[i]); if (!f[i]) break; }
    for (size_t k = 0; k < lengthof(kinds); k++) {
        size_t n = strlen(kinds[k]);
        if (strncmp(name, kinds[k], n)) continue;
        for (size_t g = 0; g + 1 < lengthof(gamenames); g++) if (!strcmp(name + n, gamenames[g])) return gamenames[g];     /* not our own */
    }
    return NULL;
}
static int unzip(const byte *z, int n, const char **game)
{
    int end = n - 22, files = 0;
    char name[16], path[256];
    while (end >= 0 && le(z + end, 4) != 0x06054B50) end--;
    if (end < 0) return -1;
    uint32_t at = le(z + end + 16, 4), len = (uint32_t)n;
    for (uint32_t i = le(z + end + 10, 2); i; i--) {
        if (at > len - 46 || le(z + at, 4) != 0x02014B50) return -1;
        uint32_t method = le(z + at + 10, 2), packed = le(z + at + 20, 4), size = le(z + at + 24, 4), nl = le(z + at + 28, 2), lo = le(z + at + 42, 4);
        if (at + 46 + nl > len) return -1;
        snprintf(path, sizeof path, "%.*s", (int)nl, (const char *)z + at + 46);
        at += 46 + nl + le(z + at + 30, 2) + le(z + at + 32, 2);
        const char *g = wanted(path, name);
        if (!g) continue;
        if (lo > len - 30 || size > 8u << 20) return -1;
        uint32_t data = lo + 30 + le(z + lo + 26, 2) + le(z + lo + 28, 2);
        if (data > len || packed > len - data) return -1;
        byte *out = (byte *)malloc(size + 1);
        if (!out) return -1;
        bool ok = method == 0 ? packed == size : method == 8 && inflate(z + data, packed, out, size);
        if (ok && method == 0) memcpy(out, z + data, size);
        if (ok) ok = hv_write(name, out, size) == (int)size;
        free(out);
        if (!ok) return -1;
        *game = g; files++;
    }
    return files;
}
static const char *title(const char *g)
{
    return !strcmp(g, "hvn") ? "Castle 3D" : g[0] == 's' ? "Spear of Destiny" : "Wolfenstein 3D";
}
static void take_opened(void)
{
    char path[128], name[16], msg[256];
    const char *g = NULL;
    if (!hv_opened(path, sizeof path)) return;
    int size = hv_opened_size(), n = 0;
    byte *b = size > 0 ? (byte *)malloc((size_t)size + 1) : NULL;
    if (!b || hv_opened_read(b, (uint32_t)size) != size) { hv_message("Castle 3D", "That file could not be read."); free(b); return; }
    if (size > 22 && le(b, 4) == 0x04034B50) n = unzip(b, size, &g);
    else if ((g = wanted(path, name)) != NULL) n = hv_write(name, b, (uint32_t)size) == size ? 1 : -1;
    free(b);
    if (n < 0) { hv_message("Castle 3D", "That file is damaged, or the disk is full."); return; }
    if (!n) { hv_message("Castle 3D", "There are no game files in there. The app looks for vswap, maphead, gamemaps, vgahead, vgagraph, vgadict, audiohed and audiot, as they are in the folder of Wolfenstein 3D or Spear of Destiny."); return; }
    if (count(g) < 8) {
        snprintf(msg, sizeof msg, "%d of the 8 files of %s are here now. Still to open:", count(g), title(g));
        for (int i = 0; i < 8; i++)
            if (!have(kinds[i], g) && !(i == 2 && have(kinds[8], g))) { strlcat(msg, " ", sizeof msg); strlcat(msg, kinds[i], sizeof msg); strlcat(msg, g, sizeof msg); }
        hv_message("Castle 3D", msg);
        return;
    }
    param_game = g;
}

/* Which game to play. Asks only if there is more than ours. */
void BuildDataDirList(void)
{
    hv_input in;
    const char *g[4], *names[4];
    int n = 0;
    hv_poll(&in);                                    /* dialogs need the window */
    take_opened();
    if (param_game) return;
    for (size_t i = 0; i < lengthof(gamenames) && n < 4; i++)
        if (count(gamenames[i]) == 8) { g[n] = gamenames[i]; names[n++] = title(gamenames[i]); }
    if (n > 1) {
        int k = hv_dialog("Castle 3D", "Which game do you want to play?", names, n);
        if (k < 0) exit(0);
        param_game = g[k];
    } else if (n) param_game = g[0];
}
