/* shell/gamekit.c -- see include/gamekit.h */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/gamekit.h"

extern int  vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int  vfs_write(const char *name, const char *data, uint32_t size);
extern int  vfs_mkdir(const char *p);
extern const char *current_username(void);

#define GK_MAX  64
#define GK_NAME 12
static struct { char name[GK_NAME]; uint32_t v; uint8_t mine; } g_kv[GK_MAX];     /* mine: changed here, not saved yet */
static int  g_kept, g_dirty;
static char g_user[40];

static void path(char *p)
{
    p[0] = 0; strcat(p, "HOME/"); strncat(p, g_user, 38);
    vfs_mkdir(p);
    strcat(p, "/GAMES.TXT");
}
static int seek(const char *name)
{
    for (int i = 0; i < g_kept; i++) if (!strncmp(g_kv[i].name, name, GK_NAME - 1)) return i;
    return -1;
}
/* What the file says. A game in ring 3 has a copy of this in its own memory,
   so another game can have written since: what was changed here stays, all
   else is the file's. */
static void take(void)
{
    static char b[GK_MAX * (GK_NAME + 12)];
    char p[64]; path(p);
    int n = vfs_read(p, b, sizeof b - 1);
    b[n > 0 ? n : 0] = 0;
    for (const char *s = b; *s; ) {
        char name[GK_NAME]; memset(name, 0, sizeof name);
        int k = 0, digits = 0; uint32_t v = 0;
        while (*s > ' ') { if (k < GK_NAME - 1) name[k++] = *s; s++; }
        while (*s == ' ') s++;
        while (*s >= '0' && *s <= '9') { v = v * 10 + (uint32_t)(*s++ - '0'); digits++; }
        while (*s && *s != '\n') s++;
        while (*s && *s <= ' ') s++;
        if (!k || !digits) continue;
        int i = seek(name);
        if (i < 0) {
            if (g_kept >= GK_MAX) continue;
            i = g_kept++; memcpy(g_kv[i].name, name, GK_NAME); g_kv[i].mine = 0;
        }
        if (!g_kv[i].mine) g_kv[i].v = v;
    }
}
static void load(void)
{
    const char *u = current_username();
    if (!u || !u[0]) u = "guest";
    if (!strcmp(u, g_user)) return;
    memset(g_user, 0, sizeof g_user); strncpy(g_user, u, sizeof g_user - 1);
    g_kept = g_dirty = 0;
    take();
}
static int find(const char *name)
{
    load();
    return seek(name);
}
uint32_t gk_get(const char *name, uint32_t otherwise)
{
    int i = find(name);
    return i < 0 ? otherwise : g_kv[i].v;
}
void gk_put(const char *name, uint32_t v)
{
    int i = find(name);
    if (i < 0) {
        if (g_kept >= GK_MAX) return;
        i = g_kept++;
        memset(g_kv[i].name, 0, GK_NAME); strncpy(g_kv[i].name, name, GK_NAME - 1);
    } else if (g_kv[i].v == v) return;
    g_kv[i].v = v; g_kv[i].mine = 1; g_dirty = 1;
}
int gk_best(const char *name, uint32_t v)
{
    if (!v || v <= gk_get(name, 0)) return 0;
    gk_put(name, v); return 1;
}
int gk_least(const char *name, uint32_t v)
{
    uint32_t o = gk_get(name, 0);
    if (!v || (o && v >= o)) return 0;
    gk_put(name, v); return 1;
}
void gk_save(void)
{
    static char b[GK_MAX * (GK_NAME + 12)];
    if (!g_dirty) return;
    take();
    int n = 0;
    for (int i = 0; i < g_kept; i++) {
        char t[12]; int d = 0; uint32_t v = g_kv[i].v;
        for (const char *s = g_kv[i].name; *s; s++) b[n++] = *s;
        b[n++] = ' ';
        do { t[d++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (d) b[n++] = t[--d];
        b[n++] = '\n';
    }
    char p[64]; path(p);
    if (vfs_write(p, b, (uint32_t)n) >= 0) { g_dirty = 0; for (int i = 0; i < g_kept; i++) g_kv[i].mine = 0; }
}

int gk_2048(uint32_t b[16], int dir, uint8_t to[16], uint32_t *gained)
{
    int moved = 0;
    for (int i = 0; i < 16; i++) to[i] = 0xff;
    for (int k = 0; k < 4; k++) {
        uint32_t o[4] = { 0, 0, 0, 0 };
        int at[4], n = 0, open = 0;                  /* open: o[n-1] can still take one */
        for (int i = 0; i < 4; i++) {                /* the line's squares, from the side it slides to */
            int j = dir & 1 ? 3 - i : i;
            at[i] = dir < 2 ? k * 4 + j : j * 4 + k;
        }
        for (int i = 0; i < 4; i++) {
            uint32_t v = b[at[i]];
            if (!v) continue;
            if (open && o[n - 1] == v) { o[n - 1] = v * 2; *gained += v * 2; open = 0; }
            else { o[n++] = v; open = 1; }
            to[at[i]] = (uint8_t)at[n - 1];
            if (n - 1 != i) moved = 1;
        }
        for (int i = 0; i < 4; i++) b[at[i]] = o[i];
    }
    return moved;
}
int gk_2048_can(const uint32_t b[16])
{
    for (int i = 0; i < 16; i++) {
        if (!b[i]) return 1;
        if (i % 4 < 3 && b[i] == b[i + 1]) return 1;
        if (i < 12 && b[i] == b[i + 4]) return 1;
    }
    return 0;
}
