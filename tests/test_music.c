/* tests/test_music.c -- the library of the Music app (shell/music.c),
   v0.9.21.3: the order of the songs and the Find box. The window itself is
   for harness/round_09213.py. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../shell/music.c"

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    static const char *const in[] = { "USB/Album/10 - Ten.mp3", "zebra.wav", "USB/Album/2 - Two.mp3", "Apple.mp3", "MUSIC/banana.mp3", "USB/Album/1 - One.mp3", "CD/apple.mp3", "MUSIC/007.mp3" };
    static const char *const out[] = { "USB/Album/1 - One.mp3", "USB/Album/2 - Two.mp3", "MUSIC/007.mp3", "USB/Album/10 - Ten.mp3", "Apple.mp3", "CD/apple.mp3", "MUSIC/banana.mp3", "zebra.wav" };
    g_n = 8;
    for (int i = 0; i < g_n; i++) strcpy(g_lib[i], in[i]);
    sort_lib();
    for (int i = 0; i < g_n; i++) CHECK(!strcmp(g_lib[i], out[i]), "place %d is %s, not %s", i, out[i], g_lib[i]);
    find_songs(); CHECK(g_vn == 8, "an empty box shows all");
    strcpy(g_lq, "ALBUM t"); find_songs(); CHECK(g_vn == 2 && g_vis[0] == 1 && g_vis[1] == 3, "every word, in the folder or the name (%d)", g_vn);
    strcpy(g_lq, "  apple "); find_songs(); CHECK(g_vn == 2, "spaces around it (%d)", g_vn);
    strcpy(g_lq, "nothing"); find_songs(); CHECK(g_vn == 0, "nothing matches");
    CHECK(shown_at(6) == 6 && !g_lq[0] && g_vn == 8, "a hidden song that is asked for empties the box");
    strcpy(g_lq, "banana"); find_songs(); CHECK(shown_at(6) == 0 && g_lq[0], "a song that shows leaves it");
    /* 512 of them, backwards */
    g_n = LIB_MAX;
    for (int i = 0; i < g_n; i++) sprintf(g_lib[i], "USB/Song %d.mp3", g_n - i);
    sort_lib();
    int ok = 1;
    for (int i = 0; i < g_n; i++) { char w[40]; sprintf(w, "USB/Song %d.mp3", i + 1); if (strcmp(w, g_lib[i])) ok = 0; }
    CHECK(ok, "a full library in order");
    printf("%d/%d passed\n", pass, pass + fail);
    return fail != 0;
}
