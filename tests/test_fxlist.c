/* tests/test_fxlist.c -- File Manager's list: its order, picking several files,
 * and finding one by typing (shell/fxlist.inc, v0.9.21.4) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#define FM_MAX 256
#define FM_NAME 64
static char fm_names[FM_MAX][FM_NAME]; static int fm_dirs[FM_MAX], fm_count; static uint32_t fm_sizes[FM_MAX];
static const char *fm_kind(const char *n, int d)
{
    const char *p = strrchr(n, '.');
    return d ? "Folder" : !p ? "File" : !strcmp(p, ".TXT") ? "Text" : !strcmp(p, ".MP3") ? "Music" : "File";
}
#include "../shell/fxlist.inc"

static int g_ok, g_bad;
static void ck(const char *what, int ok) { if (ok) g_ok++; else { g_bad++; printf("  FAIL %s\n", what); } }
static void add(const char *n, int d, uint32_t z) { strcpy(fm_names[fm_count], n); fm_dirs[fm_count] = d; fm_sizes[fm_count++] = z; }
static int is(const char *want)
{
    char s[400] = ""; for (int i = 0; i < fm_count; i++) { if (i) strcat(s, " "); strcat(s, fm_names[i]); }
    if (strcmp(s, want)) printf("  got: %s\n", s);
    return !strcmp(s, want);
}
static int marks(const char *want) { for (int i = 0; i < fm_count; i++) if (fm_mark[i] != (want[i] == 'x')) return 0; return 1; }

int main(void)
{
    add("b.TXT", 0, 5); add("Zed", 1, 0); add("a.MP3", 0, 900); add("C.TXT", 0, 70); add("apps", 1, 0); add("d", 0, 70);
    fx_sort(); ck("by name, folders first, capitals don't count", is("apps Zed a.MP3 b.TXT C.TXT d"));
    fx_order(FXS_NAME); fx_sort(); ck("by name again: backwards, folders still first", is("Zed apps d C.TXT b.TXT a.MP3"));
    fx_order(FXS_SIZE); fx_sort(); ck("by size: the largest first, equal ones by name", is("apps Zed a.MP3 C.TXT d b.TXT"));
    fx_order(FXS_SIZE); fx_sort(); ck("by size again: the smallest first", is("apps Zed b.TXT C.TXT d a.MP3"));
    fx_order(FXS_KIND); fx_sort(); ck("by kind, then by name", is("apps Zed d a.MP3 b.TXT C.TXT"));
    fx_order(FXS_KIND); fx_sort(); ck("by kind backwards, names still A to Z", is("apps Zed b.TXT C.TXT a.MP3 d"));
    fx_order(FXS_NAME); fx_sort(); ck("back to names: A to Z", is("apps Zed a.MP3 b.TXT C.TXT d"));

    fx_pick(0, 2, 0, 0); ck("a click picks nothing extra", !fx_marked());
    fx_pick(2, 4, 0, 1); ck("Ctrl+click: the one before and this one", marks("..x.x."));
    fx_pick(4, 5, 0, 1); ck("Ctrl+click: one more", marks("..x.xx"));
    fx_pick(5, 4, 0, 1); ck("Ctrl+click again takes it off", marks("..x..x"));
    fx_pick(4, 4, 0, 1); ck("and puts it back", marks("..x.xx"));
    fx_pick(4, 3, 0, 0); ck("a click lets all go", !fx_marked());
    fx_pick(3, 5, 1, 0); ck("Shift+click: from the bar to here", marks("...xxx"));
    fx_pick(5, 1, 1, 0); ck("Shift+click the other way, from the same place", marks(".xxx.."));
    fx_pick(1, 2, 1, 0); ck("Shift and an arrow make it smaller", marks("..xx.."));
    fx_unmark(); fx_pick(2, 2, 0, 1); ck("Ctrl+click on the bar's own row picks it", marks("..x..."));
    fx_pick(2, 99, 0, 1); fx_pick(2, -1, 1, 0); ck("rows that aren't there do nothing", marks("..x..."));
    fx_unmark(); g_fx_from = 200; fm_mark[0] = 1; fx_pick(0, 3, 1, 0); ck("a start that is gone", marks("...x.."));
    fx_unmark();

    fm_count = 0; add("alpha", 0, 1); add("Beta", 0, 1); add("bison", 0, 1); add("blue", 0, 1); add("my file", 0, 1); add("myth", 0, 1);
    ck("b: the first with b", fx_type(0, 'b', 1000) == 1);
    ck("b again: the next", fx_type(1, 'b', 1050) == 2);
    ck("and again", fx_type(2, 'b', 1100) == 3);
    ck("and round to the first", fx_type(3, 'b', 1150) == 1);
    ck("a word: b, l", fx_type(1, 'l', 1200) == 3);
    ck("nothing starts with that: stay", fx_type(3, 'q', 1210) == -1);
    ck("a new word after a second", fx_type(3, 'm', 1400) == 4);
    ck("capitals don't count", fx_type(4, 'Y', 1410) == 4);
    ck("a space inside a name", fx_type(4, ' ', 1420) == 4);
    ck("and on after the space", fx_type(4, 'f', 1430) == 4);
    ck("a space first is no search", fx_type(4, ' ', 9000) == -1);
    ck("one letter goes on from where the bar is", fx_type(4, 'm', 9500) == 5);
    int ok = 1; for (int i = 0; i < 200; i++) fx_type(0, 'a' + i % 26, 10000); ok = strlen(g_fx_typed) < sizeof g_fx_typed; ck("a very long word fits", ok);

    /* sorted for real, for many random lists */
    srand(4); int sorted = 1, same = 1;
    for (int r = 0; r < 300; r++) {
        fm_count = 0; int n = rand() % 60; uint32_t sum = 0, sum2 = 0;
        for (int i = 0; i < n; i++) { char b[20]; sprintf(b, "%c%d%s", 'a' + rand() % 4, rand() % 90, rand() % 2 ? ".TXT" : ".MP3"); add(b, rand() % 4 == 0, (uint32_t)rand() * 3u); sum += fm_sizes[i]; }
        g_fx_by = rand() % 3; g_fx_rev = rand() % 2; fx_sort();
        for (int i = 0; i < n; i++) sum2 += fm_sizes[i];
        for (int i = 1; i < n; i++) if (fx_cmp(fm_names[i-1], fm_dirs[i-1], fm_sizes[i-1], fm_names[i], fm_dirs[i], fm_sizes[i]) > 0) sorted = 0;
        if (sum != sum2 || fm_count != n) same = 0;
    }
    ck("random lists end up in order", sorted); ck("and nothing is lost", same);
    printf("%d/%d passed\n", g_ok, g_ok + g_bad);
    return g_bad != 0;
}
