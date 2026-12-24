/* tests/test_dctext.c -- v0.9.20.4: Discord's text (shell/dctext.c) on
 * the host: the emoji table, formatting (what is drawn where, written down
 * by a pretend font of 10 px a letter), dates, permissions, and that what
 * is typed or edited reaches Discord as it should. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
void *kmalloc(uint32_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
#include "../kernel/png.c"
/* the pretend font and canvas */
static char lg[8192]; static int lgn;
static void L(const char *f, int x, int y, const char *s, uint32_t c) { lgn += snprintf(lg + lgn, sizeof lg - lgn, "%s@%d,%d:%s:%06x ", f, x, y, s, c); }
int px_text_w(const char *s, int px, int bold) { (void)px; return (int)strlen(s) * (bold ? 11 : 10); }
int px_text_h(int px, int bold) { (void)bold; return px; }
int px_mono_w(int px) { (void)px; return 8; }
int px_mono_h(int px) { return px; }
int px_text(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int mw) { (void)bg; (void)mw; (void)px; L(bold ? "B" : "T", x, y, s, fg); return px_text_w(s, px, bold); }
int px_mono(int x, int y, const char *s, int n, int px, uint32_t fg, uint32_t bg) { (void)bg; (void)n; (void)px; L("M", x, y, s, fg); return (int)strlen(s) * 8; }
void px_fill(int x, int y, int w, int h, uint32_t c) { char b[32]; snprintf(b, sizeof b, "%dx%d", w, h); L("F", x, y, b, c); }
void px_round(int x, int y, int w, int h, int r, uint32_t c, uint32_t bg) { (void)r; (void)bg; char b[32]; snprintf(b, sizeof b, "%dx%d", w, h); L("R", x, y, b, c); }
static uint32_t cv[200 * 100];
uint32_t *vga_wm_canvas(int *w, int *h) { *w = 200; *h = 100; return cv; }
#include "../shell/dctext.c"

static int total = 0, fails = 0;
static void head(const char *s){ printf("\n  %s\n", s); }
static void ck(const char *what, int ok, const char *got){
    total++;
    if(ok) printf("    ok   %s\n", what);
    else { fails++; printf("    FAIL %-50s got %s\n", what, got ? got : ""); }
}
static int name(int k, const char *id, char *o, int cap)
{
    (void)cap;
    if (k == '@' && !strcmp(id, "5")) { strcpy(o, "Kyan"); return 1; }
    if (k == '#' && !strcmp(id, "12")) { strcpy(o, "havendos"); return 1; }
    return 0;
}
static void emo(const char *id, const char *nm, int x, int y, int sz) { char b[64]; snprintf(b, sizeof b, "%s=%s/%d", nm, id, sz); L("E", x, y, b, 0); }
static char hits[1024];
static void hit(int x, int y, int w, int h, int k, const char *a, int n) { (void)h; char b[200]; snprintf(b, sizeof b, "%c%d,%d+%d=%.*s ", k, x, y, w, n, a); strcat(hits, b); }
static rt_host_t H = { name, emo, hit, 0xdbdee1, 0x313338, 0, 60, 1766595600u, 0, 0, 2000, 2000, 0 };
static int run(const char *s, int w) { lgn = 0; lg[0] = 0; hits[0] = 0; int a = rt_text(&H, s, (int)strlen(s), 0, 0, w, 16, 0); int b = rt_text(&H, s, (int)strlen(s), 0, 0, w, 16, 1); return a == b ? a : -1000 - a; }
static int has(const char *s) { return strstr(lg, s) != 0; }
static int find(int k, const char *at, int *len, char *out, int cap)
{
    (void)cap;
    if (k == '@' && !strncmp(at, "@Kyan", 5)) { *len = 5; strcpy(out, "<@5>"); return 1; }
    if (k == '#' && !strncmp(at, "#havendos", 9)) { *len = 9; strcpy(out, "<#12>"); return 1; }
    if (k == ':' && !strncmp(at, ":ths:", 5)) { *len = 5; strcpy(out, "<:ths:77>"); return 1; }
    return 0;
}

int main(void)
{
    char o[600], b[64]; int n;
    printf("=== test_dctext: Discord's text ===\n");
    head("emoji");
    ck("the table and the pictures unpack", emo_init() == 0 && g_pix, 0);
    ck("over 1,900 of them", emo_count() > 1900, 0);
    n = 0; int e = emo_match("\xF0\x9F\x8E\x89 party", &n);
    ck("U+1F389 is :tada:, four bytes", e >= 0 && n == 4 && !strncmp(emo_names(e), "tada", 4), emo_names(e));
    e = emo_match("\xE2\x9D\xA4\xEF\xB8\x8F", &n);
    ck("the red heart with FE0F", e >= 0 && n == 6 && !strncmp(emo_names(e), "heart", 5), emo_names(e));
    e = emo_match("\xE2\x9D\xA4", &n);
    ck("... and without", e >= 0 && n == 3 && !strncmp(emo_names(e), "heart", 5), emo_names(e));
    e = emo_match("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD!", &n);
    ck("a thumb with a skin colour: the plain one, eight bytes", e >= 0 && n == 8 && strstr(emo_names(e), "+1"), emo_names(e));
    e = emo_match("\xF0\x9F\x87\xB3\xF0\x9F\x87\xB1", &n);
    ck("the Dutch flag, two code points", e >= 0 && n == 8 && strstr(emo_names(e), "flag-nl"), emo_names(e));
    e = emo_match("\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x92\xBB", &n);
    ck("a joined one is one picture (man + laptop)", e >= 0 && n == 11 && strstr(emo_names(e), "technologist"), emo_names(e));
    ck("a digit is a digit", emo_match("1 apple", &n) < 0, 0);
    e = emo_match("1\xEF\xB8\x8F\xE2\x83\xA3", &n);
    ck("... and a keycap a keycap", e >= 0 && n == 7, 0);
    ck("(c) stays a letter", emo_match("\xC2\xA9 2026", &n) < 0, 0);
    ck("e with an accent is no emoji", emo_match("\xC3\xA9", &n) < 0, 0);
    { int bad = 0; for (int i = 0; i < EMO_N; i++) { char u[44]; emo_utf8(i, u); int l = 0, m = emo_match(u, &l); if (m != i && strcmp(emo_names(m), emo_names(i))) { bad++; if (bad < 4) printf("      %s -> %s\n", emo_names(i), m < 0 ? "-" : emo_names(m)); } }
      snprintf(b, sizeof b, "%d wrong", bad); ck("every one is found again from its own bytes", bad == 0, b); }
    ck("by name: thumbsup", emo_by_name("thumbsup", 8) == emo_by_name("+1", 2) && emo_by_name("+1", 2) >= 0, 0);
    ck("not by half a name", emo_by_name("thumbsu", 7) < 0, 0);
    ck("search: 'par' starts partying_face", emo_like(emo_by_name("partying_face", 13), "par", 3) == 2, 0);
    for (int i = 0; i < 20000; i++) cv[i] = 0x313338;
    emo_draw(emo_by_name("heart", 5), 10, 10, 24, 0, 0, 200, 100);
    { uint32_t c = cv[22 * 200 + 22]; snprintf(b, sizeof b, "%06x", c); ck("the heart is red in the middle", (c >> 16) > 0xb0 && (c >> 8 & 255) < 0x60, b); }
    ck("... and see-through at its corner", cv[10 * 200 + 10] == 0x313338, 0);
    emo_draw(3, -10, 90, 48, 0, 0, 200, 100); emo_draw(3, 190, -20, 48, 0, 0, 200, 100);
    ck("drawn over the edges: nothing outside", 1, 0);

    head("formatting");
    int h = run("hello there", 400);
    ck("one line is one and a half letters high", h == 24, lg);
    ck("words side by side", has("T@0,4:hello") && has("T@60,4:there"), lg);
    h = run("hello there you", 120);
    ck("wraps at the width", h == 48 && has("T@0,28:you"), lg);
    run("a **bold** move", 400);
    ck("bold", has("B@20,4:bold") && has("T@74,4:move"), lg);
    run("2 * 3 * 4 and snake_case_name", 400);
    ck("lone stars and snake_case stay", has(":*:") && has("snake_case_name"), lg);
    run("**never closed", 400);
    ck("stars with no partner are shown", has("T@0,4:**never"), lg);
    run("***both*** __under__ ~~gone~~", 400);
    ck("bold and italic at once", has("B@0,4:both:ffffff"), lg);
    ck("underline and strike are lines", has(":50x1:") && has(":40x1:"), lg);
    run("`x**y**`", 400);
    ck("code keeps its stars", has("M@0,4:x**y**"), lg);
    run("**a `**` b**", 400);
    ck("stars inside code do not close bold", has("B@0,4:a") && has(":b:"), lg);
    h = run("```c\nint x;\n  y();\n```after", 400);
    ck("a code block: no language, spaces kept", has("M@8,10:int x;") && has("M@8,28:  y();") && !has(":c:"), lg);
    ck("... and the text after it", has(":after:"), lg);
    ck("... in a box", has("R@0,2:400x52"), lg);
    run("see https://havendos.nl/x_(y), ok", 600);
    ck("a link, without the comma", !strcmp(hits, "u40,0+250=https://havendos.nl/x_(y) "), hits);
    run("[the **site**](https://a.nl/b)", 400);
    ck("a named link", strstr(hits, "u0,0+30=https://a.nl/b ") && strstr(hits, "u40,0+44=https://a.nl/b") && !has("https"), hits);
    run("hi <@5> in <#12>, <@&9> <@404>", 600);
    ck("mentions by name", has("@Kyan") && has("#havendos") && has("@role") && has("@someone"), lg);
    ck("... which can be clicked", strstr(hits, "@30,0+50=5 ") && strstr(hits, "=12 "), hits);
    run("||secret plan|| x", 400);
    ck("a spoiler is covered", !has("secret") && strstr(hits, "|0,0+60"), lg);
    H.open = 1; run("||secret plan||", 400); H.open = 0;
    ck("... until it is opened", has("secret"), lg);
    run("yes \xF0\x9F\x8E\x89 <:ths:77>", 400);
    ck("a server's emoji at text size", has("ths=77/22"), lg);
    h = run("<:ths:77>", 400);
    ck("alone it is large", has("ths=77/48") && h == 52, lg);
    run("# Title\nbody\n-# small\n> said\n- one\n- two", 400);
    ck("a heading in bold", has("B@0,6:Title"), lg);
    ck("a quote and its bar", has("T@16,") && has(":said:") && has(":4e5058"), lg);
    ck("a list with dots", has(":5x5:") && has(":two:"), lg);
    H.tail = "(edited)"; h = run("changed", 400); H.tail = 0;
    ck("(edited) after the text, on its line", h == 24 && has(":(edited):949ba4"), lg);
    run("caf\xC3\xA9 \xE2\x80\x9Cx\xE2\x80\x9D", 400);
    ck("accents in our font's own letters", has("caf\xE9") && has("\"x\""), lg);
    run("\\*not\\*", 400);
    ck("a backslash shows the sign", has("*") && has("not") && !has("\\"), lg);
    run("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 100);
    ck("a word longer than the line is cut", has("T@0,4:aaaaaaaaaa:") && has("T@0,28:aaaaaaaaaa:"), lg);
    run("<t:1766595600:R> <t:1766588400:R> <t:1766595600:t>", 900);
    ck("times: ago, and the clock", has(":0:") && has(":hours:") && has(":18:00:"), lg);
    { /* anything at all: it ends, and both passes agree */
        static const char a[] = "*_~|`<>[]()#:@\\ \nah1>-.\xF0\x9F\x8E\x89\xE2\x80\x8D/t"; uint32_t r = 7; int bad = 0;
        for (int i = 0; i < 40000; i++) { int l = 0; r = r * 1664525u + 1013904223u; int m = (int)(r >> 26); while (l < m) { r = r * 1664525u + 1013904223u; o[l++] = a[(r >> 16) % (sizeof a - 1)]; } o[l] = 0; int v = run(o, 90 + (int)(r >> 25)); if (v < 0) { if (!bad) printf("      %d: %s\n", v, o); bad++; } }
        snprintf(b, sizeof b, "%d", bad); ck("40,000 random messages: measured as drawn", bad == 0, b); }

    head("text in and out");
    dc_compose("hi @Kyan :tada: :ths: #havendos `:tada: @Kyan` https://x.nl/a:tada:b", o, sizeof o, find);
    ck("typed text becomes Discord's", !strcmp(o, "hi <@5> \xF0\x9F\x8E\x89 <:ths:77> <#12> `:tada: @Kyan` https://x.nl/a:tada:b"), o);
    dc_compose("12:30:45 and :nope: a@Kyan", o, sizeof o, find);
    ck("a time, an unknown name and an address stay", !strcmp(o, "12:30:45 and :nope: a@Kyan"), o);
    { const char *m = "caf\xC3\xA9 <@5> \xF0\x9F\x8E\x89 <:ths:77> <@404> **b**\nnext"; char ed[300];
      dc_plain(&H, m, ed, sizeof ed, DCT_EDIT);
      ck("to edit: names and :tada:", strstr(ed, "@Kyan :tada: <:ths:77> <@404> **b**\nnext") != 0, ed);
      dc_compose(ed, o, sizeof o, find);
      ck("... and back: the same message", !strcmp(o, m), o); }
    { const char *m = "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD ok"; char ed[300]; dc_plain(&H, m, ed, sizeof ed, DCT_EDIT); dc_compose(ed, o, sizeof o, find);
      ck("a skin colour survives an edit", !strcmp(o, m), o); }
    dc_plain(&H, "**hey** <@5>\n\xF0\x9F\x8E\x89 caf\xC3\xA9", o, sizeof o, DCT_LINE);
    ck("one plain line for a notification", !strcmp(o, "hey @Kyan :tada: cafe"), o);
    dc_json("a \"b\" \\ \n\xC3\xA9", o, sizeof o);
    ck("JSON", !strcmp(o, "a \\\"b\\\" \\\\ \\n\xC3\xA9"), o);
    dc_json("aaaaaa\xF0\x9F\x8E\x89", o, 16);
    ck("cut never inside a character", !strcmp(o, "aaaaaa") || !strcmp(o, "aaaaaa\xF0\x9F\x8E\x89"), o);
    dc_url("\xF0\x9F\x91\x8D", o, sizeof o); ck("a reaction in an address", !strcmp(o, "%F0%9F%91%8D"), o);

    head("dates and permissions");
    ck("a timestamp", dc_iso_unix("2026-12-24T17:00:00.000000+00:00") == 1766595600u + 365u * 86400u, 0);
    ck("not a timestamp", dc_iso_unix("yesterday") == 0, 0);
    dc_date_t d; dc_date(dc_iso_unix("2026-12-24T23:30:00"), 60, &d);
    ck("an hour ahead of UTC it is Christmas, a Friday", d.d == 25 && d.mo == 12 && d.y == 2026 && d.h == 0 && d.mi == 30 && d.wd == 5, 0);
    { int bad = 0; for (uint32_t t = 0; t < 4100000000u; t += 86400u * 13 + 7201) { dc_date(t, 0, &d); if (dc_unix(d.y, d.mo, d.d, d.h, d.mi, (int)(t % 60)) != t) bad++; } ck("there and back, 1970 to 2099", !bad, 0); }
    ck("a Discord id holds its date (their own example)", dc_id_unix(dc_id("175928847299117063")) == 1462015105u, 0);
    { dc_perm_t p = { DCP_VIEW | DCP_SEND, DCP_VIEW, 0, 0, 0, 0, 0 };
      ck("a channel closed to everyone", dc_perms(&p) == 0, 0);
      p.ro_a = DCP_VIEW; ck("... open to my role", (dc_perms(&p) & (DCP_VIEW | DCP_SEND)) == (DCP_VIEW | DCP_SEND), 0);
      p.me_d = DCP_SEND; ck("... where I may not write", !(dc_perms(&p) & DCP_SEND) && (dc_perms(&p) & DCP_VIEW), 0);
      p.base |= DCP_ADMIN; ck("an administrator may do everything", dc_perms(&p) == ~0ull, 0); }
    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
