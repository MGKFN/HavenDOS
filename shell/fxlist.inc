/* shell/fxlist.inc -- the list of File Manager: its order, the files that
 * are picked, and finding one by typing (v0.9.21.4)
 *
 * Included by shell/desktop.c (and tests/test_fxlist.c), which owns the list:
 * fm_names, fm_dirs, fm_sizes, fm_count and fm_kind(). No drawing here. */

enum { FXS_NAME, FXS_KIND, FXS_SIZE };
static int g_fx_by, g_fx_rev;                 /* sorted by, and backwards; kept while HavenDOS runs */
static uint8_t fm_mark[FM_MAX];               /* picked, besides the one under the bar */
static int g_fx_from;                         /* where a Shift selection starts */

static int fx_cmp_name(const char *a, const char *b)          /* capitals don't count */
{
    for(;; a++, b++){
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if(x != y) return (uint8_t)x < (uint8_t)y ? -1 : 1;
        if(!x) return 0;
    }
}
/* folders first, whatever the order; what is equal goes by name, A to Z */
static int fx_cmp(const char *na, int da, uint32_t za, const char *nb, int db, uint32_t zb)
{
    int c = 0;
    if(!da != !db) return da ? -1 : 1;
    if(g_fx_by == FXS_KIND) c = fx_cmp_name(fm_kind(na, da), fm_kind(nb, db));
    else if(g_fx_by == FXS_SIZE && !da) c = za < zb ? -1 : za > zb;
    if(!c){
        c = fx_cmp_name(na, nb);
        return g_fx_by == FXS_NAME && g_fx_rev ? -c : c;
    }
    return g_fx_rev ? -c : c;
}
static void fx_sort(void)
{
    static char n[FM_NAME];
    for(int i = 1; i < fm_count; i++){
        int d = fm_dirs[i], j = i - 1; uint32_t z = fm_sizes[i];
        memcpy(n, fm_names[i], FM_NAME);
        while(j >= 0 && fx_cmp(fm_names[j], fm_dirs[j], fm_sizes[j], n, d, z) > 0){
            memcpy(fm_names[j + 1], fm_names[j], FM_NAME); fm_dirs[j + 1] = fm_dirs[j]; fm_sizes[j + 1] = fm_sizes[j];
            j--;
        }
        memcpy(fm_names[j + 1], n, FM_NAME); fm_dirs[j + 1] = d; fm_sizes[j + 1] = z;
    }
}
/* a click on a column's title: that order, or the same one backwards.
   Sizes start with the largest: that is what somebody looks for. */
static void fx_order(int by)
{
    if(g_fx_by == by) g_fx_rev = !g_fx_rev;
    else { g_fx_by = by; g_fx_rev = by == FXS_SIZE; }
}

static void fx_unmark(void){ memset(fm_mark, 0, sizeof fm_mark); }
static int  fx_marked(void){ int n = 0; for(int i = 0; i < fm_count; i++) n += fm_mark[i]; return n; }
/* the row was at `was` and goes to k, with Shift or Ctrl held or neither */
static void fx_pick(int was, int k, int shift, int ctrl)
{
    if(k < 0 || k >= fm_count) return;
    if(ctrl){
        if(!fx_marked() && was >= 0 && was < fm_count && was != k) fm_mark[was] = 1;
        fm_mark[k] = !fm_mark[k]; g_fx_from = k;
        return;
    }
    if(shift){
        if(!fx_marked()) g_fx_from = was;
        if(g_fx_from < 0 || g_fx_from >= fm_count) g_fx_from = k;
        fx_unmark();
        for(int i = g_fx_from < k ? g_fx_from : k; i <= (g_fx_from < k ? k : g_fx_from); i++) fm_mark[i] = 1;
        return;
    }
    fx_unmark(); g_fx_from = k;
}

/* Typed letters go to the first name that starts with them. The same letter
   again goes to the next one; after a second it is a new word. -1: none. */
static char g_fx_typed[24]; static uint32_t g_fx_typed_t;
static int fx_type(int sel, int key, uint32_t now)
{
    int n = (int)strlen(g_fx_typed), again;
    if(n && now - g_fx_typed_t > 100u) n = 0;
    g_fx_typed_t = now;
    if(key == ' ' && !n){ g_fx_typed[0] = 0; return -1; }
    if(key >= 'a' && key <= 'z') key -= 32;
    again = n == 1 && g_fx_typed[0] == (char)key;
    if(!again && n < (int)sizeof g_fx_typed - 1) g_fx_typed[n++] = (char)key;
    g_fx_typed[n] = 0;
    for(int i = 0; i < fm_count; i++){
        int k = (sel + i + (n == 1)) % fm_count, m = 0;      /* one letter: not the one it is on */
        while(m < n){ char c = fm_names[k][m]; if(c >= 'a' && c <= 'z') c = (char)(c - 32); if(c != g_fx_typed[m]) break; m++; }
        if(m == n) return k;
    }
    return -1;
}
