/* shell/calc.c -- the Calculator: its history, and the app in pixels. Its text
   version is in shell/desktop.c. Also built for ring 3 (ring3/builtin.c). */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "vga.h"
#include "wm.h"
#include "pxui.h"
#include "chrome.h"
#include "calc.h"

extern int      vfs_read(const char *, char *, uint32_t);
extern int      vfs_write(const char *, const char *, uint32_t);
extern uint32_t get_ticks(void);
extern int      keyboard_mods(void);
extern int      clip_set(const char *s, int n);
extern int      clip_get(char *out, int max);

#define CALC_HIST_FILE ".calc_history"

char calc_hist[CALC_HIST][80];
int  calc_hist_count = 0;

void calc_load_history(void){
    char buf[CALC_HIST*82+4];
    int n=vfs_read(CALC_HIST_FILE,buf,sizeof(buf)-1);
    if(n<=0) return;
    buf[n]=0; calc_hist_count=0;
    char *line=buf;
    while(*line && calc_hist_count<CALC_HIST){
        char *end=line; while(*end&&*end!='\n')end++;
        char sv=*end; *end=0;
        if(line[0]){
            strncpy(calc_hist[calc_hist_count],line,79);
            calc_hist[calc_hist_count][79]=0;
            calc_hist_count++;
        }
        *end=sv; line=end; if(*line=='\n')line++;
    }
}

static void calc_save_history(void){
    char buf[CALC_HIST*82+4]; int bp=0;
    for(int i=0;i<calc_hist_count;i++){
        for(int j=0;calc_hist[i][j];j++) buf[bp++]=calc_hist[i][j];
        buf[bp++]='\n';
    }
    buf[bp]=0;
    vfs_write(CALC_HIST_FILE,buf,(uint32_t)bp);
}

void calc_push_history(const char *expr, int result){
    /* Build "expr = result" */
    char entry[80]; char rs[20];
    strncpy(entry,expr,60); entry[60]=0;
    strcat(entry," = ");
    itoa(result,rs,10); strcat(entry,rs);
    /* Shift if full */
    if(calc_hist_count>=CALC_HIST){
        for(int i=0;i<CALC_HIST-1;i++) strcpy(calc_hist[i],calc_hist[i+1]);
        calc_hist_count=CALC_HIST-1;
    }
    strncpy(calc_hist[calc_hist_count++],entry,79);
    calc_save_history();
}


/* ── Calculator in pixels (v0.9.19) ────────────────────────────────
   Keys like a pocket calculator, decimals kept as fixed point with six
   places (64-bit), the history down the side when there is room. */
#define CX_S 1000000LL
#define CX_MAX 0x7fffffffffffffffLL
enum { CX_WRONG = 1, CX_BIG };            /* not a sum; more than it can hold (about nine million million) */
static const char *g_cx; static int g_cx_err;
static long long cx_expr(void);
static void cx_ws(void){ while(*g_cx == ' ') g_cx++; }
static long long cx_big(void){ if(!g_cx_err) g_cx_err = CX_BIG; return 0; }
static long long cx_add(long long a, long long b){
    long long r;
    return __builtin_add_overflow(a, b, &r) || r == -CX_MAX - 1 ? cx_big() : r;
}
static long long cx_mul(long long a, long long b){
    int neg = 0; if(a < 0){ a = -a; neg ^= 1; } if(b < 0){ b = -b; neg ^= 1; }
    long long ai = a / CX_S, af = a % CX_S;
    if(ai && b > CX_MAX / ai) return cx_big();
    long long r = cx_add(ai * b, af * (b / CX_S) + af * (b % CX_S) / CX_S);
    return neg ? -r : r;
}
static long long cx_div(long long a, long long b){
    if(!b){ g_cx_err = CX_WRONG; return 0; }
    int neg = 0; if(a < 0){ a = -a; neg ^= 1; } if(b < 0){ b = -b; neg ^= 1; }
    unsigned long long d = (unsigned long long)b, r = (unsigned long long)(a % b);
    long long q = a / b;
    for(int i = 0; i < 6; i++){
        if(q > (CX_MAX - 9) / 10) return cx_big();
        if(r > ~0ULL / 10) d = (d + 5) / 10; else r *= 10;
        unsigned long long k = r / d; if(k > 9) k = 9;
        q = q * 10 + (long long)k; r -= k * d;
    }
    return neg ? -q : q;
}
/* digit by digit: the whole number under v's root, and three places more */
static long long cx_sqrt(long long v){
    if(v < 0){ g_cx_err = CX_WRONG; return 0; }
    unsigned long long x = (unsigned long long)v, r = 0, bit = 1ULL << 62;
    while(bit > x) bit >>= 2;
    for(; bit; bit >>= 2){ if(x >= r + bit){ x -= r + bit; r = (r >> 1) + bit; } else r >>= 1; }
    for(int i = 0; i < 3; i++){
        x *= 100; unsigned d = 9;
        while((r * 20 + d) * d > x) d--;
        x -= (r * 20 + d) * d; r = r * 10 + d;
    }
    return (long long)r;
}
static long long cx_pow(long long a, long long b){
    int neg = b < 0; if(neg) b = -b;
    if(b % (CX_S / 2)){ g_cx_err = CX_WRONG; return 0; }       /* whole powers, and halves: a root */
    long long n = b / CX_S, r = CX_S, half = b % CX_S ? cx_sqrt(a) : CX_S;
    if(a == CX_S || a == 0 || a == -CX_S){ r = !a && n ? 0 : a < 0 && n % 2 ? -CX_S : CX_S; n = 0; }
    for(; n && !g_cx_err; a = n > 1 ? cx_mul(a, a) : a, n >>= 1) if(n & 1) r = cx_mul(r, a);
    r = cx_mul(r, half);
    return neg ? cx_div(CX_S, r) : r;
}
static long long cx_factor(void){
    cx_ws();
    if(*g_cx == '-'){ g_cx++; return -cx_factor(); }           /* -3^2 is -9 */
    if(*g_cx == '+'){ g_cx++; return cx_factor(); }
    long long v = 0;
    if(*g_cx == '('){ g_cx++; v = cx_expr(); cx_ws(); if(*g_cx == ')') g_cx++; }
    else {
        int any = 0;
        while(*g_cx >= '0' && *g_cx <= '9'){ if(v < 922337203685LL) v = v * 10 + (*g_cx - '0'); else cx_big(); g_cx++; any = 1; }
        v *= CX_S;
        if(*g_cx == '.' || *g_cx == ','){
            g_cx++; long long f = CX_S / 10;
            while(*g_cx >= '0' && *g_cx <= '9'){ v += (*g_cx - '0') * f; f /= 10; g_cx++; any = 1; }
        }
        if(!any) g_cx_err = CX_WRONG;
    }
    cx_ws();
    if(*g_cx == '^'){ g_cx++; v = cx_pow(v, cx_factor()); cx_ws(); }
    /* a % with no number after it is "per cent" */
    if(*g_cx == '%'){ const char *p = g_cx + 1; while(*p == ' ') p++;
                      if(!((*p >= '0' && *p <= '9') || *p == '(' || *p == '.')){ g_cx = p; v /= 100; } }
    return v;
}
static long long cx_term(void){
    long long v = cx_factor();
    for(;;){
        cx_ws();
        char c = *g_cx;
        if(c == '*' || c == 'x' || c == (char)0xD7){ g_cx++; v = cx_mul(v, cx_factor()); }
        else if(c == '/' || c == (char)0xF7){ g_cx++; v = cx_div(v, cx_factor()); }
        else if(c == '%'){ g_cx++; long long r = cx_factor(); if(!r) g_cx_err = CX_WRONG; else v %= r; }
        else break;
    }
    return v;
}
static long long cx_expr(void){
    long long v = cx_term();
    for(;;){
        cx_ws();
        if(*g_cx == '+'){ g_cx++; v = cx_add(v, cx_term()); }
        else if(*g_cx == '-'){ g_cx++; v = cx_add(v, -cx_term()); }
        else break;
    }
    return v;
}
static int cx_eval(const char *s, long long *out){
    g_cx = s; g_cx_err = 0;
    long long v = cx_expr(); cx_ws();
    if(*g_cx && *g_cx != '=') g_cx_err = CX_WRONG;
    *out = v; return !g_cx_err;
}
static const char *cx_why(void){ return g_cx_err == CX_BIG ? "Too big" : "Error"; }
static int cx_said(const char *shown){ return shown[0] == 'E' || shown[0] == 'T'; }      /* one of those two */
/* v as text: "-1,234.5" (sep 1) or "-1234.5" */
static void cx_fmt(long long v, char *out, int sep){
    char ip[32], o[48]; int n = 0, k = 0;
    int neg = v < 0; if(neg) v = -v;
    if(v < CX_MAX - 5) v = (v + 5) / 10 * 10;   /* hide the last place's rounding noise */
    long long i = v / CX_S, f = v % CX_S;
    do { ip[n++] = (char)('0' + i % 10); i /= 10; } while(i);
    if(neg) o[k++] = '-';
    for(int j = n - 1; j >= 0; j--){ o[k++] = ip[j]; if(sep && j && j % 3 == 0) o[k++] = ','; }
    if(f){ o[k++] = '.'; char fd[7]; for(int j = 5; j >= 0; j--){ fd[j] = (char)('0' + f % 10); f /= 10; }
           int e = 6; while(e > 0 && fd[e - 1] == '0') e--; for(int j = 0; j < e; j++) o[k++] = fd[j]; }
    o[k] = 0; strcpy(out, o);
}

/* where the number at the end of a sum begins, or the brackets that end it; l: none */
static int cx_last(const char *e){
    int l = (int)strlen(e), s = l;
    if(l && e[l - 1] == ')'){
        int open = 0;
        for(s = l - 1; s >= 0; s--){ if(e[s] == ')') open++; if(e[s] == '(' && !--open) return s; }
        return l;
    }
    while(s && ((e[s - 1] >= '0' && e[s - 1] <= '9') || e[s - 1] == '.')) s--;
    return s;
}
static int cx_open(const char *e){ int n = 0; for(; *e; e++) n += *e == '(' ? 1 : *e == ')' ? -1 : 0; return n; }

/* a key a little lighter (or darker on a light key) */
static uint32_t cx_shade(uint32_t c, int a){
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    int up = (r * 3 + g * 6 + b) / 10 < 160;
    r += up ? a : -a; g += up ? a : -a; b += up ? a : -a;
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint32_t)(r << 16 | g << 8 | b);
}
/* v0.9.20: the Calculator has two halves, Calculate and Convert
   (shell/convert.c), which was an app of its own */
int g_calc_conv;
void calc_next(void){ g_calc_conv = 1; }
extern void convert_frame(int x, int y, int w, int h, pxui_in_t *in, uint32_t bg, uint32_t card, uint32_t tx, uint32_t mu, uint32_t acc);
static int calc_tabs(int x, int y, int fp, uint32_t bg, uint32_t track, uint32_t on, uint32_t tx, uint32_t mu, const pxui_in_t *in){
    static const char *const nm[2] = { "Calculate", "Convert" };
    int h = px_text_h(fp, 0) + 10, w = px_text_w(nm[0], fp, 1) + 24;
    px_round(x, y, w * 2 + 6, h + 6, (h + 6) / 2, track, bg);
    for(int i = 0; i < 2; i++){
        prect_t r = { x + 3 + i * w, y + 3, w, h };
        int cur = i == g_calc_conv;
        if(cur) px_round(r.x, r.y, r.w, r.h, h / 2, on, track);
        px_text(r.x + (w - px_text_w(nm[i], fp, cur)) / 2, r.y + 5, nm[i], fp, cur, cur ? tx : mu, cur ? on : track, w);
        if(in->released && pxui_hit(r, in)) g_calc_conv = i;
    }
    return h + 6;
}
int app_calc_px(void){
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    pxui_take_wheel(1);
    if(!pxui_begin()){ pxui_take_wheel(0); return 0; }
    pxui_end();
    calc_load_history();
    char expr[64] = "";       /* what is typed */
    char shown[48] = "0";     /* the big number */
    int fresh = 1;            /* the next digit starts a new sum */
    static const char *const keys[20] = { "AC", "+/-", "%", "\xF7", "7", "8", "9", "\xD7", "4", "5", "6", "-",
                                          "1", "2", "3", "+", "0", "", ".", "=" };
    /* v0.9.21.2: the row above them; hit 20 to 25 */
    static const char *const more[6] = { "(", ")", "root", "x\xB2", "x^y", "pi" };
    int pressed_k = -1; uint32_t pressed_t = 0;
    for(;;){
        if(!pxui_begin()) break;
        pxui_hover_hits();
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px;
        int dark = ((t->bg >> 16 & 255) * 3 + (t->bg >> 8 & 255) * 6 + (t->bg & 255)) / 10 < 128;
        uint32_t bg = dark ? 0x1c1c1e : 0xf2f2f7;
        uint32_t k_num = dark ? 0x3a3a3c : 0xffffff, k_fn = dark ? 0x636366 : 0xd1d1d6, k_op = 0xff9f0a;
        uint32_t tx = dark ? 0xffffff : 0x1c1c1e, mu = dark ? 0x98989f : 0x6e6e73;
        px_fill(0, 0, W, H, bg);
        if(g_calc_conv){
            int was = g_calc_conv;
            int th = calc_tabs(12, 10, fp, bg, k_num, dark ? 0x636366 : 0xffffff, tx, mu, &in);
            if(was == g_calc_conv && in.key != 0x1B && in.key != KEY_RESIZE)
                convert_frame(12, 10 + th + 12, W - 24, H - th - 32, &in, bg, dark ? 0x2c2c2e : 0xffffff, tx, mu, k_op);
            pxui_present();
            pxui_end();
            if(in.key == 0x1B){ chrome_take_close(); break; }
            if(in.key == KEY_RESIZE || was != g_calc_conv){ memset(&in, 0, sizeof in); in.key = -1; continue; }
            pxui_wait(&in);
            continue;
        }
        /* history on the right when the window is wide */
        int hw = W > fp * 40 ? W / 3 : 0;
        int cw = W - hw;
        if(hw){
            uint32_t hb = dark ? 0x232325 : 0xe8e8ed;
            px_fill(cw, 0, hw, H, hb);
            px_text(cw + 14, 12, "History", fp, 1, tx, hb, hw - 28);
            if(calc_hist_count){
                int lw = px_text_w("Clear", fp, 0); prect_t r = { cw + hw - lw - 26, 6, lw + 20, fp * 2 };
                int ov = pxui_hit(r, &in); uint32_t b = ov ? (dark ? 0x3a3a3c : 0xffffff) : hb;
                if(ov) px_round(r.x, r.y, r.w, r.h, r.h / 2, b, hb);
                px_text(r.x + 10, 12, "Clear", fp, 0, k_op, b, lw);
                if(ov && in.released){ calc_hist_count = 0; calc_save_history(); }
            }
            int y = 12 + fp * 2 + 8, lh = fp * 2 + 10;
            if(!calc_hist_count) px_text(cw + 14, y, "Sums show up here", fp - 1, 0, mu, hb, hw - 28);
            for(int i = calc_hist_count - 1; i >= 0 && y + lh < H; i--, y += lh){
                prect_t r = { cw + 6, y - 4, hw - 12, lh - 2 };
                int ov = pxui_hit(r, &in);
                uint32_t b = ov ? (dark ? 0x2c2c2e : 0xffffff) : hb;
                if(ov) px_round(r.x, r.y, r.w, r.h, 8, b, hb);
                char e[80]; strncpy(e, calc_hist[i], 79); e[79] = 0;
                char *eq = strstr(e, " = "); const char *res = "";
                if(eq){ *eq = 0; res = eq + 3; }
                px_text(cw + 14, y, e, fp - 1, 0, mu, b, hw - 28);
                px_text(cw + 14, y + fp + 2, res, fp, 1, tx, b, hw - 28);
                if(in.released && ov){ strncpy(expr, res, 63); expr[63] = 0; strncpy(shown, res, 47); shown[47] = 0; fresh = 0; }
            }
        }
        /* the display */
        int pad = 12, gap = cw / 40 + 6; if(gap > 14) gap = 14;
        int dh = H * 30 / 100; if(dh < fp * 5) dh = fp * 5;
        { int need = 10 + px_text_h(fp, 0) + 16 + 32 + fp + 14; if(dh < need) dh = need; }
        calc_tabs(12, 10, fp, bg, k_num, dark ? 0x636366 : 0xffffff, tx, mu, &in);
        if(g_calc_conv){ pxui_present(); pxui_end(); memset(&in, 0, sizeof in); in.key = -1; continue; }
        int big = 48; while(big > 20 && (px_text_w(shown, big, 1) > cw - pad * 3 || px_text_h(big, 1) > dh - fp * 2 - 10)) big = big == 48 ? 32 : big - 4;
        {
            char ex[64]; strcpy(ex, fresh ? "" : expr);
            int ew = px_text_w(ex, fp, 0);
            px_text(cw - pad * 2 - (ew < cw - pad * 4 ? ew : cw - pad * 4), dh - px_text_h(big, 1) - fp - 10, ex, fp, 0, mu, bg, cw - pad * 4);
            int sw = px_text_w(shown, big, 1);
            px_text(cw - pad * 2 - sw, dh - px_text_h(big, 1) - 4, shown, big, 1, tx, bg, cw - pad * 3);
        }
        /* the keys */
        int gx = pad, gy = dh + pad, gw = cw - pad * 2, gh = H - gy - pad, mh = px_text_h(fp, 1) + 12;
        int hit = -1;
        if(gh - mh - gap > fp * 11){                /* the small row, when the big keys keep enough room */
            int w = (gw - gap * 5) / 6;
            for(int i = 0; i < 6; i++){
                prect_t pr = { gx + i * (w + gap), gy, w, mh };
                int ov = pxui_hit(pr, &in), lit = (ov && in.down) || (pressed_k == 20 + i && get_ticks() - pressed_t < 12u);
                uint32_t col = cx_shade(bg, lit ? 70 : ov ? 40 : 18);
                px_round(pr.x, pr.y, w, mh, mh / 2, col, bg);
                px_text(pr.x + (w - px_text_w(more[i], fp, 1)) / 2, pr.y + (mh - px_text_h(fp, 1)) / 2, more[i], fp, 1, tx, col, w);
                if(in.released && ov) hit = 20 + i;
            }
            gy += mh + gap; gh -= mh + gap;
        }
        int bw = (gw - gap * 3) / 4, bh = (gh - gap * 4) / 5;
        for(int i = 0; i < 20; i++){
            if(i == 17) continue;
            int r = i / 4, c = i % 4;
            int x = gx + c * (bw + gap), y = gy + r * (bh + gap), w = bw;
            if(i == 16) w = bw * 2 + gap;
            prect_t pr = { x, y, w, bh };
            int ov = pxui_hit(pr, &in);
            uint32_t col = c == 3 ? k_op : (r == 0 ? k_fn : k_num);
            uint32_t fg = c == 3 ? 0xffffff : (r == 0 && !dark ? 0x1c1c1e : tx);
            int lit = (ov && in.down) || (i == pressed_k && get_ticks() - pressed_t < 12u);
            if(ov && !lit) col = cx_shade(col, 18);
            if(lit) col = cx_shade(col, 60);
            int rad = (bh < w ? bh : w) / 2; if(rad > 26) rad = (bh < w ? bh : w) / 4 + 6;
            px_round(x, y, w, bh, rad, col, bg);
            const char *lab = (i == 0 && expr[0] && !fresh) ? "C" : keys[i];
            int lp = bh / 2 > 24 ? 24 : (bh / 2 < 13 ? 13 : bh / 2);
            if(c == 3 || i == 19) lp = lp + 4 > 32 ? 32 : lp + 4;
            int lw = px_text_w(lab, lp, c == 3), lh = px_text_h(lp, c == 3);
            px_text(i == 16 ? x + rad - lw / 2 : x + (w - lw) / 2, y + (bh - lh) / 2, lab, lp, c == 3, fg, col, w);
            if(in.released && ov) hit = i;
        }
        pxui_present();
        pxui_end();

        int key = in.key, mods = keyboard_mods();
        if(key == 0x1B){ if(chrome_take_close()) break; if(!expr[0] || fresh) break; hit = 0; }
        if(key == KEY_RESIZE){ memset(&in, 0, sizeof in); continue; }
        /* keys of the keyboard to buttons */
        if(hit < 0 && key > 0){
            static const char map[] = "\0\0%/789*456-123+0\0.=";
            if((mods & KMOD_CTRL) && key == 3){ char c2[48]; strcpy(c2, shown); clip_set(c2, (int)strlen(c2)); }
            else if((mods & KMOD_CTRL) && key == 0x16){
                char p[64]; int n = clip_get(p, sizeof p); int k = 0;
                for(int i = 0; i < n && k < 62; i++){ char c = p[i]; if((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' || c == '(' || c == ')' || c == '^') expr[k++] = c; }
                expr[k] = 0; if(k){ strncpy(shown, expr, 47); shown[47] = 0; fresh = 0; }
            }
            else if(key == '\n' || key == '\r') hit = 19;
            else if(key == 'x' || key == 'X') hit = 7;
            else if(key == ',') hit = 18;
            else if(key == 'c' || key == 'C' || key == KEY_DEL) hit = 0;
            else if(key == '(' || key == ')') hit = key == '(' ? 20 : 21;
            else if(key == 'r' || key == 'R') hit = 22;
            else if(key == '^') hit = 24;
            else if(key == 'p' || key == 'P') hit = 25;
            else if(key == '\b' || key == 127){
                if(fresh){ expr[0] = 0; strcpy(shown, "0"); }
                else { int l = (int)strlen(expr); if(l) expr[--l] = 0;
                       const char *s = expr + l; while(s > expr && ((s[-1] >= '0' && s[-1] <= '9') || s[-1] == '.')) s--;
                       strcpy(shown, *s ? s : "0"); }
            }
            else for(int i = 0; i < 20; i++) if(map[i] && map[i] == key){ hit = i; break; }
        }
        if(hit >= 0){
            pressed_k = hit; pressed_t = get_ticks();
            int l = (int)strlen(expr);
            if(hit == 0){
                if(expr[0] && !fresh){ /* C: the number being typed */
                    while(l && ((expr[l - 1] >= '0' && expr[l - 1] <= '9') || expr[l - 1] == '.')) l--;
                    expr[l] = 0; strcpy(shown, "0");
                    if(!l) fresh = 1;
                } else { expr[0] = 0; strcpy(shown, "0"); fresh = 1; }
            } else if(hit == 19){
                long long v;
                if(expr[0] && !fresh){
                    if(cx_eval(expr, &v)){
                        char r1[48], r2[48]; cx_fmt(v, r1, 1); cx_fmt(v, r2, 0);
                        char e2[64]; strncpy(e2, expr, 50); e2[50] = 0;
                        if(calc_hist_count >= CALC_HIST){ for(int i = 0; i < CALC_HIST - 1; i++) strcpy(calc_hist[i], calc_hist[i + 1]); calc_hist_count = CALC_HIST - 1; }
                        strcpy(calc_hist[calc_hist_count], e2); strcat(calc_hist[calc_hist_count], " = "); strcat(calc_hist[calc_hist_count], r2);
                        calc_hist_count++; calc_save_history();
                        strcpy(shown, r1); strcpy(expr, r2); fresh = 1;
                    } else { strcpy(shown, cx_why()); expr[0] = 0; fresh = 1; }
                }
            } else if(hit == 1 || hit == 2 || hit == 22 || hit == 23){
                /* +/-, %, root and square: work on the number being typed, or the brackets that were closed */
                if(fresh){ if(cx_said(shown)) strcpy(expr, "0"); fresh = 0; if(!expr[0]) strcpy(expr, "0"); }
                l = (int)strlen(expr);
                int s = cx_last(expr);
                if(s != l){
                    long long v; char num[64]; strcpy(num, expr + s);
                    int ok = cx_eval(num, &v);
                    int neg_before = s > 0 && expr[s - 1] == '-' && (s == 1 || strchr("+-*/(^", expr[s - 2]));
                    if(neg_before){ v = -v; s--; }
                    if(ok){
                        if(hit == 1) v = -v; else if(hit == 2) v /= 100; else v = hit == 22 ? cx_sqrt(v) : cx_mul(v, v);
                        ok = !g_cx_err;
                    }
                    char r[48]; cx_fmt(v, r, 0);
                    if(!ok){ strcpy(shown, cx_why()); expr[0] = 0; fresh = 1; }
                    else if(s + (int)strlen(r) < 62){ expr[s] = 0; strcat(expr, r); cx_fmt(v, shown, 1); }
                }
            } else if(hit == 20 || hit == 21 || hit == 25){
                if(fresh && hit != 21){ expr[0] = 0; fresh = 0; }
                l = (int)strlen(expr);
                int s = cx_last(expr);
                if(hit == 21){ if(!fresh && cx_open(expr) > 0 && s != l && l < 62) strcat(expr, ")"); }
                else if(l < 52){
                    if(hit == 25 && s != l && expr[l - 1] != ')'){ expr[s] = 0; s = l = (int)strlen(expr); }       /* pi in the place of a number */
                    if(s != l) strcat(expr, "*");                               /* 2( is 2 times ( */
                    strcat(expr, hit == 20 ? "(" : "3.141593");
                    if(hit == 25) strcpy(shown, "3.141593");
                }
            } else {
                char c = hit == 3 ? '/' : hit == 7 ? '*' : hit == 11 ? '-' : hit == 15 ? '+' : hit == 24 ? '^' : keys[hit][0];
                int op = c == '/' || c == '*' || c == '-' || c == '+' || c == '^';
                if(fresh){
                    if(op && !cx_said(shown)){ fresh = 0; if(!expr[0]) strcpy(expr, "0"); }
                    else { expr[0] = 0; fresh = 0; }
                    l = (int)strlen(expr);
                }
                if(!op && l && expr[l - 1] == ')' && l < 61){ strcat(expr, "*"); l++; }
                if(op && l && strchr("+-*/^", expr[l - 1]) && !(c == '-' && expr[l - 1] != '-')) expr[--l] = 0;   /* change the operator */
                if(c == '.' ){ int s = l; while(s && expr[s - 1] >= '0' && expr[s - 1] <= '9') s--;
                               if(s && expr[s - 1] == '.') c = 0; else if(s == l && l < 62){ expr[l++] = '0'; expr[l] = 0; } }
                if(c && l < 62){ expr[l] = c; expr[l + 1] = 0; }
                if(!op){ int s = (int)strlen(expr); while(s && ((expr[s - 1] >= '0' && expr[s - 1] <= '9') || expr[s - 1] == '.')) s--;
                         long long v; char num[64]; strcpy(num, expr + s);
                         if(strchr(num, '.')){ strncpy(shown, num, 47); shown[47] = 0; }
                         else if(cx_eval(num, &v)) cx_fmt(v, shown, 1); }
            }
            memset(&in, 0, sizeof in);
            continue;
        }
        /* v0.9.21.1: a key pressed goes dark again by itself; that used to
           wait for the pointer to move */
        if(pressed_k >= 0 && get_ticks() - pressed_t < 12u) pxui_wait_max(&in, 130);
        else pxui_wait(&in);
    }
    pxui_take_wheel(0);
    return 1;
}
