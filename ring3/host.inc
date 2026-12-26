/* ring3/host.inc -- the kernel as a program in ring 3 sees it: what
   ring3/pyhost.c and ring3/builtin.c share. The functions have the kernel's
   own names, so the sources they are built with need no change; behind them
   is the table every native app gets (sdk/include/haven_abi.h). */

static const haven_abi_t *S;

static intptr_t sys(uintptr_t nr, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    intptr_t r;
#ifdef __x86_64__
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(nr), "D"(a), "S"(b), "d"(c), "c"(d) : "memory");
#else
    /* the arguments where a C function has them: gate() reads the stack */
    __asm__ volatile("pushl %5\n\tpushl %4\n\tpushl %3\n\tpushl %2\n\tcall 1f\n\tjmp 2f\n1:\tint $0x80\n\tret\n2:\taddl $16, %%esp"
                     : "=a"(r) : "0"(nr), "r"(a), "r"(b), "r"(c), "r"(d) : "memory", "cc");
#endif
    return r;
}
#define P(x) ((uintptr_t)(x))

static uint32_t    *g_cv;                /* the window's pixels, as they were when last asked for */
static int32_t      g_w, g_h;
static int          g_asked;
static pxui_theme_t g_theme;
static int          g_themed;

/* after anything that waits: the window can have another size now */
static void stale(void) { g_asked = 0; g_themed = 0; }
uint32_t *vga_wm_canvas(int *w, int *h)
{
    if (!g_asked) { g_cv = S->canvas(&g_w, &g_h); g_asked = 1; }
    if (w) *w = g_w;
    if (h) *h = g_h;
    return g_cv;
}
int  pxui_w(void) { vga_wm_canvas(0, 0); return g_w; }
int  pxui_h(void) { vga_wm_canvas(0, 0); return g_h; }

#ifndef RING3_APP                        /* the built-in apps have shell/pxui.c itself */
const pxui_theme_t *pxui_theme(void)
{
    if (!g_themed) {
        haven_theme_t t;
        S->theme(&t);
        g_theme.bg = t.bg; g_theme.panel = t.panel; g_theme.raised = t.raised; g_theme.field = t.field; g_theme.text = t.text; g_theme.muted = t.muted;
        g_theme.border = t.border; g_theme.accent = t.accent; g_theme.on_accent = t.on_accent; g_theme.sel = t.sel; g_theme.sel_text = t.sel_text; g_theme.danger = t.danger;
        g_theme.px = t.size; g_theme.rad = t.radius;
        g_themed = 1;
    }
    return &g_theme;
}

/* ── drawing and controls ────────────────────────────────────────── */

/* here, without the kernel: a game fills hundreds of these a picture */
void pxui_fill(prect_t r, uint32_t c)
{
    int w, h;
    uint32_t *cv = vga_wm_canvas(&w, &h);
    if (!cv || r.w <= 0 || r.h <= 0 || r.x >= w || r.y >= h) return;
    int x1 = r.w > w - r.x ? w : r.x + r.w, y1 = r.h > h - r.y ? h : r.y + r.h, x0 = r.x < 0 ? 0 : r.x;
    for (int y = r.y < 0 ? 0 : r.y; y < y1; y++) {
        uint32_t *d = cv + (size_t)y * (size_t)w;
        for (int x = x0; x < x1; x++) d[x] = c & 0xFFFFFFu;
    }
}
void pxui_text_px(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw) { if (maxw > 0) S->text(x, y, s, px, bold, fg, bg, maxw); }
/* the table takes 1023 characters at a time */
int  px_text_w(const char *s, int px, int bold)
{
    size_t n = strlen(s);
    int w = 0;
    while (n > 1000) {
        char b[1001];
        size_t k = 1000;
        while (k > 996 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;      /* not in the middle of a character */
        strncpy(b, s, k); b[k] = 0;
        w += S->text_w(b, px, bold);
        s += k; n -= k;
    }
    return w + S->text_w(s, px, bold);
}
int  px_text_h(int px, int bold) { (void)bold; return S->text_h(px); }
int  pxui_button(prect_t r, const char *l, int primary, int enabled, const pxui_in_t *in) { (void)in; return S->button(r.x, r.y, r.w, r.h, l, primary, enabled); }
int  pxui_toggle(prect_t r, const char *l, int *on, const pxui_in_t *in)   { (void)in; return S->toggle(r.x, r.y, r.w, r.h, l, (int32_t *)on); }
int  pxui_checkbox(prect_t r, const char *l, int *on, const pxui_in_t *in) { (void)in; return S->checkbox(r.x, r.y, r.w, r.h, l, (int32_t *)on); }
int  pxui_list(prect_t r, const char *const *items, int n, int *sel, int *top, int focused, const pxui_in_t *in) { (void)in; return S->list(r.x, r.y, r.w, r.h, items, n, (int32_t *)sel, (int32_t *)top, focused); }
int  pxui_textfield(prect_t r, char *buf, int cap, int *focus, const char *hint, const pxui_in_t *in) { (void)in; return S->textfield(r.x, r.y, r.w, r.h, buf, cap, (int32_t *)focus, hint); }
void pxui_progress(prect_t r, int pct) { S->progress(r.x, r.y, r.w, r.h, pct); }
int  pxui_menu(int x, int y, const char *const *items, int n) { int r = S->menu(x, y, items, n); stale(); return r; }
int  pxui_dialog(const char *title, const char *msg, const char *const *buttons, int n) { int r = S->dialog(title, msg, buttons, n); stale(); return r; }
#endif
void toast_info(const char *m)    { S->toast(m, 0); }
void toast_success(const char *m) { S->toast(m, 1); }
void toast_warning(const char *m) { S->toast(m, 2); }
void toast_error(const char *m)   { S->toast(m, 3); }
const haven_gl_t *gl3d_table(void)
{
    static const haven_gl_t *t;
    if (!t) t = (const haven_gl_t *)S->gl(HV_GL_VERSION);
    return t;
}

/* ── the clipboard ───────────────────────────────────────────────── */

int clip_set(const char *s, int n) { return S->copy(s, n); }
int clip_get(char *b, int cap)     { return S->paste(b, cap); }
int clip_len(void)                               /* the table has no way to ask: read it */
{
    int cap = 4096, n;
    for (;;) {
        char *b = (char *)S->mem_alloc((uint32_t)cap);
        if (!b) return 0;
        n = S->paste(b, cap);
        S->mem_free(b);
        if (n < cap - 1 || cap >= (1 << 22)) return n;
        cap *= 4;
    }
}

/* ── memory: big blocks only (the heap, files, pictures) ─────────── */

void *kmalloc(size_t n) { return n && n <= 0x40000000u ? S->mem_alloc((uint32_t)n) : 0; }
void  kfree(void *p)    { if (p) S->mem_free(p); }

/* ── time ────────────────────────────────────────────────────────── */

uint32_t boot_ms(void)              { return S->ms(); }
void     kpoll_sleep_ms(uint32_t n) { S->sleep(n); stale(); }
void rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s)  { haven_date_t d; S->date(&d); *h = (uint8_t)d.hour; *m = (uint8_t)d.minute; *s = (uint8_t)d.second; }
void rtc_get_date(uint8_t *d, uint8_t *m, uint16_t *y) { haven_date_t t; S->date(&t); *d = (uint8_t)t.day; *m = (uint8_t)t.month; *y = (uint16_t)t.year; }
