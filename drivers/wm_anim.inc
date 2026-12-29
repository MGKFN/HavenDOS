/* drivers/wm_anim.inc -- animations of the desktop
 *
 * Kyan, 27 Dec 2026: "now I'm missing animations in the OS". Windows, the
 * Start menu, the panels and menus used to be there or not be there.
 *
 * Included by drivers/wm_core.inc. HOW IT WORKS: nothing waits for an
 * animation. The window manager does what it always did, at once, in its RAM
 * copy of the screen (wm_mir): that is how things ARE, for clicks too. An
 * animation is only a way of SHOWING the copy. It keeps the pixels that were
 * there before, and while it lasts an_compose() mixes the two on the way to
 * the screen, as the pointer and the snap preview are mixed in. So an app
 * goes on drawing in a window that is still growing, and a click on it works.
 *
 *   AN_OPEN    a window, panel or menu appears: over the old pixels, its new
 *              ones grow or slide to their place and become solid
 *   AN_CLOSE   the same backwards, its old pixels over the new screen
 *   AN_MORPH   a window goes from one place and size to another (maximise,
 *              snap): the old picture turns into the new one on the way
 *
 * an_step() draws the next picture. It runs wherever something waits
 * (kernel/kpoll.c), after drawing (wm_show) and with the pointer; how far an
 * animation is follows from the clock, so a slow PC shows fewer pictures and
 * not a slower animation. A PC that would need more than AN_MAX_US for one
 * picture shows none. Off: Settings > Display, or Best performance there. */

#define AN_N 4
#define AN_MAX_US 25000u
enum { AN_OPEN, AN_CLOSE, AN_MORPH };
typedef struct { int x0, y0, x1, y1; } an_rect_t;
typedef struct {
    int       on, kind, slot;       /* slot: its window, or 0               */
    an_rect_t ext;                  /* what sv holds: the thing and its shadow */
    an_rect_t box;                  /* everything this can touch            */
    an_rect_t fr, old;              /* the thing itself, now and (AN_MORPH) before */
    an_rect_t from, to;             /* where its picture is, first and last */
    an_rect_t c;                    /* ... and at this moment               */
    int       r, floor;             /* round corners; it goes behind the taskbar below this row */
    an_rect_t osh;                  /* (AN_MORPH) before, with its shadow   */
    uint32_t  a, gone, come;        /* 0..256 now: how solid; the old shadow, the new one */
    uint32_t  t0, us;
    uint32_t *sv, sv_pg;            /* the pixels before                    */
} an_t;
static an_t     an_e[AN_N];
static int      an_busy;            /* how many are on                      */
static int      an_hush;            /* paint in the copy, show nothing yet  */
static int      an_hold;            /* vga_wm_anim_hold(): not now          */
static int      an_in;              /* drawing one                          */
static int      an_morph;           /* vga_wm_morph(): the next place is animated */
static uint32_t an_last, an_gap;    /* when the last picture was, and the rest after it */
static uint32_t an_ps;              /* measured: picoseconds a pixel        */

extern uint32_t kpoll_clock_us(void) __attribute__((weak));
extern int      cfg_animations(void) __attribute__((weak));
extern int      taskbar_slot_x(int slot, int *x0, int *x1) __attribute__((weak));
extern void     smp_run(void (*fn)(void *arg, int i), void *arg, int n) __attribute__((weak));
static void     fb_stream(uint32_t *dst, const uint32_t *src, size_t n);
static void     wm_show(int x0, int y0, int x1, int y1);

static int an_max(int a, int b){ return a > b ? a : b; }
static int an_min(int a, int b){ return a < b ? a : b; }
static an_rect_t an_join(an_rect_t a, an_rect_t b)
{
    return (an_rect_t){ an_min(a.x0, b.x0), an_min(a.y0, b.y0), an_max(a.x1, b.x1), an_max(a.y1, b.y1) };
}
static an_rect_t an_grow(an_rect_t a, int e){ return (an_rect_t){ a.x0 - e, a.y0 - e, a.x1 + e, a.y1 + e }; }
static an_rect_t an_clip(an_rect_t a)
{
    return (an_rect_t){ an_max(a.x0, 0), an_max(a.y0, 0), an_min(a.x1, (int)fbc_w), an_min(a.y1, (int)fbc_h) };
}
static int an_meet(an_rect_t a, an_rect_t b){ return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }
static int an_inside(an_rect_t a, an_rect_t b){ return a.x0 >= b.x0 && a.y0 >= b.y0 && a.x1 <= b.x1 && a.y1 <= b.y1; }
static int an_empty(an_rect_t a){ return a.x1 <= a.x0 || a.y1 <= a.y0; }

/* ── one row of the picture ─────────────────────────────────────────── */
static inline uint32_t an_mix(uint32_t s, uint32_t d, uint32_t a)       /* a/256 of s */
{
    uint32_t b = 256u - a;
    return ((((s & 0xFF00FFu) * a + (d & 0xFF00FFu) * b) >> 8) & 0xFF00FFu)
         | ((((s & 0x00FF00u) * a + (d & 0x00FF00u) * b) >> 8) & 0x00FF00u);
}
static void an_fx(const an_t *e, uint32_t *row, int y, int x0, int x1)
{
    /* what it stands on */
    if (y >= e->ext.y0 && y < e->ext.y1) {
        const uint32_t *sv = e->sv + (size_t)(y - e->ext.y0) * (size_t)(e->ext.x1 - e->ext.x0);
        int a = an_max(x0, e->ext.x0), b = an_min(x1, e->ext.x1), in = y >= e->fr.y0 && y < e->fr.y1;
        int f0 = in ? e->fr.x0 : b, f1 = in ? e->fr.x1 : b;
        int was = e->kind == AN_MORPH && y >= e->old.y0 && y < e->old.y1;
        for (int x = a; x < b; x++) {
            uint32_t s = sv[x - e->ext.x0], *d = &row[x - x0];
            if (was && x >= e->old.x0 && x < e->old.x1) continue;        /* it left: what is there now */
            if (x >= f0 && x < f1) { if (e->kind != AN_CLOSE) *d = s; continue; }
            /* the shadow. It doesn't travel: the old one goes at once, the new one comes last */
            int left = e->kind == AN_CLOSE || (e->kind == AN_MORPH && y >= e->osh.y0 && y < e->osh.y1 && x >= e->osh.x0 && x < e->osh.x1);
            *d = an_mix(*d, s, left ? e->gone : e->come);
        }
    }
    /* and its picture */
    int cw = e->c.x1 - e->c.x0, ch = e->c.y1 - e->c.y0, fw = e->fr.x1 - e->fr.x0, fh = e->fr.y1 - e->fr.y0;
    if (y < e->c.y0 || y >= e->c.y1 || y >= e->floor || cw < 1 || ch < 1) return;
    int d = an_min(y - e->c.y0, e->c.y1 - 1 - y), in = e->r ? gh_inset(e->r, d) : 0;
    int a = an_max(x0, e->c.x0 + in), b = an_min(x1, e->c.x1 - in);
    if (a >= b) return;
    int sy = (int)((int64_t)(2 * (y - e->c.y0) + 1) * fh / (2 * ch));
    uint32_t du = ((uint32_t)fw << 16) / (uint32_t)cw, u = (uint32_t)(a - e->c.x0) * du + du / 2u;
    int ew = e->ext.x1 - e->ext.x0;
    if (e->kind == AN_CLOSE) {
        const uint32_t *s = e->sv + (size_t)(e->fr.y0 + sy - e->ext.y0) * (size_t)ew + (e->fr.x0 - e->ext.x0);
        for (int x = a; x < b; x++, u += du) row[x - x0] = an_mix(s[u >> 16], row[x - x0], e->a);
        return;
    }
    const uint32_t *s = wm_mir + (size_t)(e->fr.y0 + sy) * wm_mir_w + e->fr.x0;
    if (e->kind == AN_OPEN) {
        if (e->a >= 256u) for (int x = a; x < b; x++, u += du) row[x - x0] = s[u >> 16];
        else for (int x = a; x < b; x++, u += du) row[x - x0] = an_mix(s[u >> 16], row[x - x0], e->a);
        return;
    }
    int ow = e->old.x1 - e->old.x0, oy = (int)((int64_t)(2 * (y - e->c.y0) + 1) * (e->old.y1 - e->old.y0) / (2 * ch));
    uint32_t dv = ((uint32_t)ow << 16) / (uint32_t)cw, v = (uint32_t)(a - e->c.x0) * dv + dv / 2u;
    const uint32_t *o = e->sv + (size_t)(e->old.y0 + oy - e->ext.y0) * (size_t)ew + (e->old.x0 - e->ext.x0);
    if (e->a >= 256u) for (int x = a; x < b; x++, u += du) row[x - x0] = s[u >> 16];
    else for (int x = a; x < b; x++, u += du, v += dv) row[x - x0] = an_mix(s[u >> 16], o[v >> 16], e->a);
}
/* row[0] is pixel x0 of row y, as the copy has it. What goes away is on top
   of what comes: the Start menu fades over the window it opened. */
static void an_compose(uint32_t *row, int y, int x0, int x1)
{
    for (int late = 0; late < 2; late++)
        for (int i = 0; i < AN_N; i++) {
            const an_t *e = &an_e[i];
            if (!e->on || (e->kind == AN_CLOSE) != late) continue;
            if (y < e->box.y0 || y >= e->box.y1 || x1 <= e->box.x0 || x0 >= e->box.x1) continue;
            an_fx(e, row, y, x0, x1);
        }
}
static int an_over(int x0, int y0, int x1, int y1)
{
    an_rect_t q = { x0, y0, x1, y1 };
    if (an_busy) for (int i = 0; i < AN_N; i++) if (an_e[i].on && an_meet(an_e[i].box, q)) return 1;
    return 0;
}

/* ── one picture, on every core there is ────────────────────────────── */
typedef struct { an_rect_t b; int p0, p1; } an_job_t;
static void an_rows(void *arg, int n)
{
    const an_job_t *j = (const an_job_t *)arg;
    uint32_t buf[512];
    int y = j->b.y0 + n * 16, ye = an_min(y + 16, j->b.y1);
    for (; y < ye; y++) {
        if (y >= j->p0 && y < j->p1) continue;                 /* the pointer is there: wm_show() */
        uint32_t *dst = fbc_addr + (uint32_t)y * fbc_pitch;
        const uint32_t *src = wm_mir + (size_t)y * wm_mir_w;
        for (int x = j->b.x0, xe; x < j->b.x1; x = xe) {
            xe = an_min((x & ~511) + 512, j->b.x1);
            memcpy32(buf, src + x, (size_t)(xe - x));
            an_compose(buf, y, x, xe);
            if (wm_night) fb_row(dst + x, buf, (size_t)(xe - x)); else fb_stream(dst + x, buf, (size_t)(xe - x));
        }
    }
}
static void an_draw(an_rect_t b)
{
    b = an_clip(b);
    if (an_empty(b)) return;
    if (!smp_run || wm_gh.on) { wm_show(b.x0, b.y0, b.x1, b.y1); return; }
    an_job_t j = { b, 0, 0 };
    if (fbc_ptr_on && fbc_ptr_x < b.x1 && fbc_ptr_x + PTR_W * fbc_ptr_s > b.x0) {
        j.p0 = an_max(fbc_ptr_y, b.y0); j.p1 = an_min(fbc_ptr_y + PTR_H * fbc_ptr_s, b.y1);
    }
    smp_run(an_rows, &j, (b.y1 - b.y0 + 15) / 16);
    if (j.p0 < j.p1) wm_show(b.x0, j.p0, b.x1, j.p1);
}

/* ── the clock ──────────────────────────────────────────────────────── */
static void an_free(an_t *e)
{
    if (!e->on) return;
    e->on = 0; an_busy--;
    pmm_free_big(e->sv, e->sv_pg);
    e->sv = 0;
}
static void an_end(an_t *e)                     /* over now: the screen as it is */
{
    if (!e->on) return;
    an_rect_t b = e->box;
    int in = an_in;
    an_free(e);
    an_in = 1; an_draw(b); an_in = in;
}
/* all of them, and nothing is drawn: a whole repaint comes, or the copy is gone */
static void an_kill(void){ for (int i = 0; i < AN_N; i++) an_free(&an_e[i]); an_hush = 0; }

static void an_at(an_t *e, uint32_t now)
{
    uint32_t t = now - e->t0 >= e->us ? 256u : (uint32_t)((uint64_t)(now - e->t0) * 256u / e->us), n = 256u - t;
    uint32_t p = 256u - ((n * n * n) >> 16);                    /* quick at first, then settling */
    e->gone = p >= 64u ? 256u : p * 4u;
    e->come = p <= 192u ? 0 : (p - 192u) * 4u;
    e->a = e->kind == AN_OPEN ? an_min(256, (int)(p * 5u / 4u)) : e->kind == AN_CLOSE ? n : an_min(256, (int)(t * 3u));
#define AN_LERP(f) e->c.f = e->from.f + (e->to.f - e->from.f) * (int)p / 256
    AN_LERP(x0); AN_LERP(y0); AN_LERP(x1); AN_LERP(y1);
#undef AN_LERP
}
static void an_run(int now_too)
{
    if (!an_busy || an_in || an_hush) return;
    if (!TO_MIR || !wm_is_on || wm_nL < 1 || wm_L[0].type != LT_DESK) { an_kill(); return; }
    uint32_t now = kpoll_clock_us(), px = 0;
    if (!now_too && now - an_last < an_gap) return;
    an_in = 1;
    an_rect_t done[AN_N]; int nd = 0;
    for (int i = 0; i < AN_N; i++) {
        an_t *e = &an_e[i];
        if (!e->on) continue;
        if (now - e->t0 >= e->us) { done[nd++] = e->box; an_free(e); }
        else an_at(e, now);
    }
    for (int i = 0; i < nd; i++) an_draw(done[i]);
    for (int i = 0; i < AN_N; i++) if (an_e[i].on) {
        an_draw(an_e[i].box);
        px += (uint32_t)(an_e[i].box.x1 - an_e[i].box.x0) * (uint32_t)(an_e[i].box.y1 - an_e[i].box.y0);
    }
    an_last = kpoll_clock_us();
    uint32_t took = an_last - now;
    /* never more than half of the processor's time */
    an_gap = took * 2u > 7000u ? took : 7000u - took;
    if (px > 10000u) { uint32_t ps = (uint32_t)((uint64_t)took * 1000000u / px); an_ps = an_ps ? (an_ps * 3u + ps) / 4u : ps; }
    an_in = 0;
}
void vga_wm_anim_step(void){ if (an_busy) an_run(0); }
int  vga_wm_anim_busy(void){ return an_busy; }
void vga_wm_anim_hold(int on){ an_hold += on ? 1 : -1; if (an_hold < 0) an_hold = 0; }
void vga_wm_morph(int on){ an_morph = on; }

/* ── beginning one ──────────────────────────────────────────────────── */
static int an_ok(void)
{
    return cfg_animations && kpoll_clock_us && wm_is_on && TO_MIR && !wm_lite && !an_hold && !an_hush && !wm_quiet
        && fbc_w <= 4096u && wm_nL > 0 && wm_L[0].type == LT_DESK && cfg_animations();
}
/* Before the change: keep the pixels of `ext`. Then paint (nothing of it is
   shown), and an_go(). 0: no animation, change it the plain way. */
static an_t *an_begin(int kind, int slot, an_rect_t fr, an_rect_t ext, an_rect_t box)
{
    an_t *e = 0;
    ext = an_clip(ext); box = an_clip(an_join(box, ext));
    if (an_empty(ext) || an_empty(fr) || !an_inside(fr, ext)) return 0;
    uint32_t px = (uint32_t)(box.x1 - box.x0) * (uint32_t)(box.y1 - box.y0);
    if ((uint64_t)px * an_ps / 1000000u > AN_MAX_US) { an_ps -= an_ps / 8u; return 0; }     /* too slow here; try again later */
    /* one thing at a time in one place, except what is fading away over it */
    for (int i = 0; i < AN_N; i++)
        if (an_e[i].on && ((slot && an_e[i].slot == slot) || (an_e[i].kind != AN_CLOSE && an_meet(an_e[i].box, box)))) an_end(&an_e[i]);
    for (int i = 0; i < AN_N && !e; i++) if (!an_e[i].on) e = &an_e[i];
    if (!e) return 0;
    int w = ext.x1 - ext.x0, h = ext.y1 - ext.y0;
    memset(e, 0, sizeof *e);
    e->sv_pg = ((uint32_t)w * (uint32_t)h * 4u + 4095u) / 4096u;
    e->sv = (uint32_t *)pmm_alloc_big(e->sv_pg);
    if (!e->sv) return 0;
    for (int y = 0; y < h; y++)
        memcpy32(e->sv + (size_t)y * (size_t)w, wm_mir + (size_t)(ext.y0 + y) * wm_mir_w + ext.x0, (size_t)w);
    e->kind = kind; e->slot = slot; e->fr = e->old = e->from = e->to = fr; e->ext = ext; e->box = box;
    e->floor = (int)fbc_h;
    an_hush = 1;
    return e;
}
static void an_go(an_t *e, uint32_t ms)
{
    an_hush = 0;
    e->on = 1; an_busy++;
    /* the first picture already shows something: the click was heard */
    e->us = ms * 1000u; e->t0 = kpoll_clock_us() - e->us / 6u;
    an_run(1);
}

/* the layer of window `slot` with nothing over its frame, or -1 */
static int an_layer(int slot)
{
    for (int i = 1; i < wm_nL; i++) {
        if (wm_L[i].type != LT_WIN || wm_L[i].slot != slot) continue;
        for (int j = i + 1; j < wm_nL; j++) {
            const wm_layer_t *a = &wm_L[i], *b = &wm_L[j];
            if (b->type != LT_BAR && a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1) return -1;
        }
        return i;
    }
    return -1;
}
static int an_win_ok(int slot)
{
    const wm_win_t *w = &wm_w[slot];
    return an_ok() && !w->hid && !w->full && w->mode != WM_FULL && w->pw > 0 && w->ph > 0;
}
static an_rect_t an_frame(const wm_win_t *w)
{
    an_rect_t f; win_frame(w, &f.x0, &f.y0, &f.x1, &f.y1);
    return an_clip(f);
}
static int an_bar_top(void){ return wm_bar_fn ? (int)fbc_h - vga_wm_bar_h() : (int)fbc_h; }
static an_rect_t an_small(an_rect_t f, int pm)               /* pm thousandths off, around its middle */
{
    int dx = (f.x1 - f.x0) * pm / 2000, dy = (f.y1 - f.y0) * pm / 2000;
    return (an_rect_t){ f.x0 + dx, f.y0 + dy, f.x1 - dx, f.y1 - dy };
}
/* where a window goes when it is minimised: its button on the taskbar */
static an_rect_t an_button(int slot, an_rect_t f)
{
    int a = 0, b = 0, y = an_bar_top(), w = (f.x1 - f.x0) / 4, h = (f.y1 - f.y0) / 4;
    if (!taskbar_slot_x || !taskbar_slot_x(slot, &a, &b)) { a = f.x0; b = f.x1; }
    a = (a + b) / 2;
    return (an_rect_t){ a - w / 2, y - h / 3, a - w / 2 + w, y - h / 3 + h };
}

/* ── the window manager's own changes ───────────────────────────────── */
/* a window appears or goes; to_bar: from or to its button */
static an_t *an_win(int kind, int slot, int to_bar, int top)
{
    if (!an_win_ok(slot)) return 0;
    const wm_win_t *w = &wm_w[slot];
    an_rect_t f = an_frame(w), far = !top ? f : to_bar ? an_button(slot, f) : an_small(f, kind == AN_OPEN ? 80 : 60);
    an_t *e = an_begin(kind, slot, f, an_grow(f, w->mode == WM_FLOAT ? wm_shade_ext() : 0), an_join(f, far));
    if (!e) return 0;
    e->r = w->mode == WM_FLOAT ? wm_radius() : 0;
    e->floor = an_max(an_bar_top(), f.y1);
    if (to_bar) e->floor = an_bar_top();
    if (kind == AN_OPEN) e->from = far; else e->to = far;
    return e;
}
/* a panel or a menu. One that stands on the taskbar comes up from behind it. */
static an_t *an_panel(int kind, int x, int y, int w, int h, int r)
{
    if (!an_ok() || w >= (int)fbc_w || h >= (int)fbc_h) return 0;
    int bar = an_bar_top(), th = vga_wm_title_h(), up = y + h > bar - th && y + h <= bar;
    an_rect_t f = an_clip((an_rect_t){ x, y, x + w, y + h }), far = f;
    int dy = up ? th * 3 / 2 : -th / 4;
    far.y0 += dy; far.y1 += dy;
    an_t *e = an_begin(kind, 0, f, an_grow(f, wm_shade_ext()), an_join(f, far));
    if (!e) return 0;
    e->r = r;
    if (up) e->floor = bar;
    if (kind == AN_OPEN) e->from = far; else e->to = far;
    return e;
}
/* The window was given another place while it was on its way. A little less
   of itself (its app drew a header of its own) and it goes on; else it is there. */
static void an_moved(int slot)
{
    const wm_win_t *w = &wm_w[slot];
    for (int i = 0; an_busy && i < AN_N; i++) {
        an_t *e = &an_e[i];
        if (!e->on || e->slot != slot) continue;
        an_rect_t f = an_frame(w);
        if (e->kind == AN_OPEN && w->mode == WM_FLOAT && !an_empty(f) && an_inside(an_clip(an_grow(f, wm_shade_ext())), e->ext)) {
            e->from.x0 += f.x0 - e->fr.x0; e->from.y0 += f.y0 - e->fr.y0; e->from.x1 += f.x1 - e->fr.x1; e->from.y1 += f.y1 - e->fr.y1;
            e->fr = e->to = f;
            an_at(e, an_last);
        } else an_end(e);
    }
}
