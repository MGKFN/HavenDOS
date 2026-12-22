/* ================================================================
   shell/pxreport.c -- a report in pixels, v0.9.19.3.

   The info apps (PCI Devices, USB Devices, Boot Log, Self Test, Login
   Audit Log) are a command's output with a title over it. They kept the
   text style because each one is a shell command printing lines. This
   runs the same command with its output captured (vga_capture, the
   thing `save` and `>` use), and shows the lines in a window of the
   0.9.19 look: a card, a fixed-width font so the columns still line
   up, OK green and FAIL red, the wheel and the arrows to scroll, R to
   run it again.

   px_report() returns 0 with no window, and the caller prints the
   command to the console as before.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "vga.h"
#include "pxui.h"
#include "pxgx.h"
#include "wm.h"

#define RP_CAP   (96 * 1024)
#define RP_LINES 3000
static char     g_rp[RP_CAP];
static int      g_rpn, g_nl;
static uint16_t g_lo[RP_LINES];          /* each line's length */
static int      g_ls[RP_LINES];          /* where each line starts */
#define VR_MAX 6000
static int      g_vs[VR_MAX];
static uint16_t g_vl[VR_MAX], g_vh[VR_MAX];

static void rp_put(char c){
    if(c == '\r') return;
    if(g_rpn < RP_CAP - 1) g_rp[g_rpn++] = c;
}
static void rp_split(void){
    g_nl = 0;
    int s = 0;
    for(int i = 0; i <= g_rpn && g_nl < RP_LINES; i++){
        if(i == g_rpn || g_rp[i] == '\n'){
            g_ls[g_nl] = s; g_lo[g_nl] = (uint16_t)(i - s > 65535 ? 65535 : i - s); g_nl++;
            s = i + 1;
        }
    }
    while(g_nl > 1 && g_lo[g_nl - 1] == 0) g_nl--;     /* trailing blank lines */
}
static void rp_run(void (*gen)(void)){
    g_rpn = 0;
    vga_capture(rp_put);
    gen();
    vga_capture(0);
    rp_split();
}
static int has(const char *s, int n, const char *w){
    int m = (int)strlen(w);
    for(int i = 0; i + m <= n; i++) if(!memcmp(s + i, w, (size_t)m)) return 1;
    return 0;
}

int px_report(const char *title, const char *hint, void (*gen)(void))
{
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rp_run(gen);
    int top = 0;
    pxui_take_wheel(1);
    for(;;){
        if(!gx_begin(&g, title, hint ? hint : "Wheel or arrows scroll   R runs it again   Esc closes")) break;
        char nl[12]; gx_u2s((uint32_t)g_nl, nl); gx_chip(&g, "Lines", nl);
        int bw = gx_button_w(&g, "Refresh");
        int again = gx_button(&g, g.chip_x - bw, 10, "Refresh", 0, &in);
        int fp = g.fp - 1 < 12 ? 12 : g.fp - 1;
        int cw = px_text_w("0", fp, 0) + 1, lh = px_text_h(fp, 0) + 3;
        int cx = 18, cy = g.top, cwid = g.W - 36, chei = g.bot - g.top;
        px_round(cx, cy, cwid, chei, 12, g.card, g.bg);
        int rows = (chei - 20) / lh; if(rows < 1) rows = 1;
        int cols = (cwid - 32) / (cw > 0 ? cw : 8); if(cols < 8) cols = 8;
        /* long lines wrap to the window: visual rows, rebuilt each frame */
        int nv = 0;
        for(int i = 0; i < g_nl && nv < VR_MAX; i++){
            int n = g_lo[i], o = 0;
            do { g_vs[nv] = g_ls[i] + o; g_vl[nv] = (uint16_t)(n - o > cols ? cols : n - o); g_vh[nv] = (uint16_t)i; nv++; o += cols; } while(o < n && nv < VR_MAX);
        }
        if(in.wheel) top -= in.wheel * 3;
        if(top > nv - rows) top = nv - rows;
        if(top < 0) top = 0;
        for(int r = 0; r < rows && top + r < nv; r++){
            int v = top + r, i = g_vh[v], n = g_vl[v];
            const char *s = g_rp + g_vs[v];
            const char *ls = g_rp + g_ls[i]; int ln = g_lo[i];
            uint32_t fg = g.tx; int bold = 0;
            if(has(ls, ln, "FAIL") || has(ls, ln, "ERROR") || has(ls, ln, "error") || has(ls, ln, "PANIC")) fg = 0xff453a;
            else if(has(ls, ln, "WARN") || has(ls, ln, "warn")) fg = 0xff9f0a;
            else if(has(ls, ln, "[ OK ]") || has(ls, ln, " OK") || has(ls, ln, "PASS")) fg = 0x30d158;
            if(ln && ls[0] != ' ' && ls[ln - 1] == ':') { bold = 1; fg = g.dark ? 0x64d2ff : 0x0a64d6; }
            if(ln && ls[0] == '-' && ln > 3 && ls[1] == '-') fg = g.mu;
            int y = cy + 10 + r * lh;
            char ch[2] = { 0, 0 };
            for(int k = 0; k < n && k < cols; k++){
                char c = s[k];
                if(c == ' ') continue;
                if((unsigned char)c < 32) c = ' ';
                ch[0] = c;
                px_text(cx + 16 + k * cw, y, ch, fp, bold, fg, g.card, cw + 2);
            }
        }
        if(!g_nl) px_text(cx + 16, cy + 12, "(nothing was printed)", fp, 0, g.mu, g.card, cwid);
        if(nv > rows){
            prect_t sb = { cx + cwid - 8, cy + 8, 4, chei - 16 };
            pxui_scrollbar(sb, nv, rows, &top, &in);
        }
        gx_end();
        if(again){ memset(&in, 0, sizeof in); in.key = -1; rp_run(gen); continue; }
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'r' || k == 'R'){ rp_run(gen); continue; }
        if(k == KEY_DOWN) top++;
        if(k == KEY_UP) top--;
        if(k == KEY_PGDN) top += rows - 1;
        if(k == KEY_PGUP) top -= rows - 1;
        if(k == KEY_HOME) top = 0;
        if(k == KEY_END) top = VR_MAX;
    }
    pxui_take_wheel(0);
    return 1;
}
