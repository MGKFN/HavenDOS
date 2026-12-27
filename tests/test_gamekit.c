/* tests/test_gamekit.c -- the scores the games keep, and 2048's rules
   (shell/gamekit.c) */
#include <stdio.h>
#include <string.h>
#include "../shell/gamekit.c"
static int bad, n;
#define OK(x) do { n++; if (!(x)) { bad++; printf("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static char file[4096], where[64]; static int len = -1, writes; static const char *user = "kyan";
int vfs_read(const char *p, char *b, uint32_t z) { strcpy(where, p); if (len < 0) return -1; int k = len < (int)z ? len : (int)z; memcpy(b, file, (size_t)k); return k; }
int vfs_write(const char *p, const char *d, uint32_t z) { strcpy(where, p); memcpy(file, d, z); len = (int)z; file[z] = 0; writes++; return (int)z; }
int vfs_mkdir(const char *p) { (void)p; return 0; }
const char *current_username(void) { return user; }

static int row(uint32_t a, uint32_t b, uint32_t c, uint32_t d, int dir, uint32_t w, uint32_t x, uint32_t y, uint32_t z, uint32_t pts)
{
    uint32_t t[16] = { a, b, c, d }, g = 0; uint8_t to[16];
    int m = gk_2048(t, dir, to, &g);
    return t[0] == w && t[1] == x && t[2] == y && t[3] == z && g == pts && m == !(a == w && b == x && c == y && d == z);
}
int main(void)
{
    /* nothing kept yet */
    OK(gk_get("snake", 7) == 7); gk_save(); OK(writes == 0);
    OK(gk_best("snake", 50)); OK(!gk_best("snake", 50)); OK(!gk_best("snake", 40)); OK(gk_get("snake", 0) == 50);
    OK(gk_least("memory", 20)); OK(!gk_least("memory", 21)); OK(gk_least("memory", 12)); OK(!gk_least("memory", 0));
    OK(writes == 0); gk_save(); OK(writes == 1); gk_save(); OK(writes == 1);
    OK(!strcmp(where, "HOME/kyan/GAMES.TXT")); OK(!strcmp(file, "snake 50\nmemory 12\n"));
    gk_put("snake", 50); gk_save(); OK(writes == 1);
    /* another game, with a copy of its own, wrote meanwhile: both are kept */
    strcpy(file, "snake 50\nmemory 12\npong 3\nmemory 12\n"); len = (int)strlen(file);
    gk_put("snake", 70); gk_save(); OK(!strcmp(file, "snake 70\nmemory 12\npong 3\n")); OK(gk_get("pong", 0) == 3);
    strcpy(file, "snake 90\nmemory 12\n"); len = (int)strlen(file); gk_put("memory", 11); gk_save(); OK(!strcmp(file, "snake 90\nmemory 11\npong 3\n"));
    gk_put("snake", 50); gk_save(); writes = 1; user = "gast"; gk_get("a", 0); user = "kyan"; strcpy(file, "snake 50\nmemory 12\n"); len = (int)strlen(file); gk_get("snake", 0);
    /* somebody else has their own, and the first one's come back */
    user = "gast"; len = -1; OK(gk_get("snake", 0) == 0); gk_put("snake", 4000000000u); gk_save();
    OK(!strcmp(where, "HOME/gast/GAMES.TXT")); OK(!strcmp(file, "snake 4000000000\n"));
    user = "kyan"; strcpy(file, "snake 50\r\nmemory 12\n\nrubbish\nalso x\n  a_name_that_is_long 3\nlast 9"); len = (int)strlen(file);
    OK(gk_get("snake", 0) == 50); OK(gk_get("memory", 0) == 12); OK(gk_get("last", 0) == 9); OK(gk_get("rubbish", 5) == 5);
    OK(gk_get("a_name_that_is_long", 0) == 3);
    /* full: what is there still changes, nothing runs over */
    for (int i = 0; i < 100; i++) { char k[12]; snprintf(k, sizeof k, "k%d", i); gk_put(k, 4294967295u); }
    gk_put("snake", 60); OK(gk_get("snake", 0) == 60); gk_save(); OK(len < (int)sizeof file && g_kept == GK_MAX);
    user = "x"; gk_get("a", 0); user = "kyan"; OK(gk_get("snake", 0) == 60);

    /* 2048 */
    OK(row(2, 2, 0, 0, 0, 4, 0, 0, 0, 4)); OK(row(2, 2, 2, 2, 0, 4, 4, 0, 0, 8)); OK(row(4, 2, 2, 0, 0, 4, 4, 0, 0, 4));
    OK(row(2, 2, 2, 0, 0, 4, 2, 0, 0, 4)); OK(row(2, 2, 2, 0, 1, 0, 0, 2, 4, 4)); OK(row(2, 4, 8, 16, 0, 2, 4, 8, 16, 0));
    OK(row(0, 0, 0, 2, 1, 0, 0, 0, 2, 0)); OK(row(2, 0, 0, 2, 1, 0, 0, 0, 4, 4)); OK(row(0, 2, 0, 4, 0, 2, 4, 0, 0, 0));
    {   uint32_t b[16] = { 2, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 0,  4, 0, 0, 0 }, g = 0; uint8_t to[16];
        OK(gk_2048(b, 2, to, &g) && b[0] == 4 && b[4] == 4 && !b[8] && g == 4);
        OK(to[0] == 0 && to[8] == 0 && to[12] == 4 && to[1] == 0xff);
        g = 0; OK(gk_2048(b, 3, to, &g) && b[12] == 8 && g == 8 && to[0] == 12 && to[4] == 12); }
    {   uint32_t f[16]; for (int i = 0; i < 16; i++) f[i] = (i / 4 + i) & 1 ? 2 : 4;
        OK(!gk_2048_can(f)); f[5] = 0; OK(gk_2048_can(f)); f[5] = f[9]; OK(gk_2048_can(f)); }
    /* no tile is ever lost: the sum stays, and `to` is where its value went */
    {   uint32_t s = 12345; int wrong = 0;
        for (int r = 0; r < 20000; r++) {
            uint32_t b[16], a[16], t[16] = { 0 }, g = 0, x = 0, y = 0; uint8_t to[16];
            for (int i = 0; i < 16; i++) { s = s * 1103515245u + 12345u; uint32_t v = s >> 16 & 7; b[i] = v < 3 ? 0 : 1u << (v - 2); a[i] = b[i]; x += b[i]; }
            int m = gk_2048(b, r & 3, to, &g);
            for (int i = 0; i < 16; i++) { y += b[i]; if (a[i]) t[to[i]] += a[i]; else if (to[i] != 0xff) wrong++; }
            if (x != y || memcmp(t, b, sizeof t) || m != !!memcmp(a, b, sizeof a)) wrong++;
        }
        OK(!wrong); }
    printf("  %d/%d passed\n", n - bad, n);
    return bad != 0;
}
