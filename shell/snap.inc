/* shell/snap.inc -- windows that snap, the way Windows does it (v0.9.20.2)
 *
 * Kyan, 23 Dec: "the window snapping is okay u need the windows like way".
 * Included by shell/chrome.c, which owns each window's state (ch_task_t):
 * a snapped window has t->snap set and its place in t->z, in thousandths
 * of the space above the taskbar.
 *
 *   drag to an edge    a pane of glass shows where it will land: a side is
 *                      half, a corner a quarter, the top the whole screen
 *   Windows + arrows   the same, without the mouse
 *   maximise button    held over, or Windows+Z: a panel of layouts
 *   the rest           after a snap, the windows still open are offered
 *                      for the space that is left
 *   the line between   dragging it makes one bigger and the other smaller
 *
 * Only the task in front runs, so a window behind it cannot lay itself
 * out again. It is given its place here (t->resync) and brought forward:
 * for good when it was picked, for a moment when its neighbour was
 * resized (visit_step). */

extern int  mouse_take_wm_clicks(int *x, int *y);
extern void mouse_repost_at(int edges, int x, int y);
extern int  keyboard_getchar(void);
extern int  keyboard_getchar_raw(void);

static ch_task_t *ct(int s)
{
    if(s <= 0 || s >= TASK_MAX || g_t[s].id != task_id(s) || !g_t[s].on || !vga_wm_is_open(s) || vga_wm_tab_hidden(s)) return 0;
    return &g_t[s];
}

/* a zone's rectangle on the screen, title bar included */
static void zone_px(const zone_t *z, int *x, int *y, int *w, int *h)
{
    int x0, y0, x1, y1; wm_work(&x0, &y0, &x1, &y1);
    int W = x1 - x0, H = y1 - y0;
    *x = x0 + W * z->x0 / 1000; *y = y0 + H * z->y0 / 1000;
    *w = x0 + W * z->x1 / 1000 - *x; *h = y0 + H * z->y1 / 1000 - *y;
}

static int zone_meet(const zone_t *a, const zone_t *b)
{
    return a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

/* a snapped window that can be seen: not minimised, maximised or behind */
static int snapped_seen(int s, int me_s)
{
    ch_task_t *t = ct(s);
    if(!t || s == me_s || !t->snap || t->maxed || t->solo || vga_wm_is_min(s)) return 0;
    int x, y, w, h; zone_px(&t->z, &x, &y, &w, &h);
    for(int i = 1; i < 6; i++){
        int hs = -1, part = 0;
        vga_wm_hit(x + w * i / 6, y + h * i / 6, &hs, &part);
        if(hs == s) return 1;
    }
    return 0;
}

/* Where the screen is split now: a new half meets the one that is there. */
static void split_now(int me_s, int *sx, int *sy)
{
    *sx = 500; *sy = 500;
    for(int s = 1; s < TASK_MAX; s++){
        if(!snapped_seen(s, me_s)) continue;
        const zone_t *z = &g_t[s].z;
        if(z->x0 == 0 && z->x1 < 1000) *sx = z->x1;
        else if(z->x1 == 1000 && z->x0 > 0) *sx = z->x0;
        if(z->y0 == 0 && z->y1 < 1000) *sy = z->y1;
        else if(z->y1 == 1000 && z->y0 > 0) *sy = z->y0;
    }
}

static zone_t zone_make(int side, int row, int sx, int sy)       /* side 1/2, row 0 full, 1 top, 2 bottom */
{
    zone_t z;
    z.x0 = (int16_t)(side == 2 ? sx : 0); z.x1 = (int16_t)(side == 1 ? sx : 1000);
    z.y0 = (int16_t)(row == 2 ? sy : 0);  z.y1 = (int16_t)(row == 1 ? sy : 1000);
    return z;
}

/* What Windows + an arrow does to a window in state (maxed, snap, z).
   Pure, for tests/test_window.c. */
#define SNK_NONE  0
#define SNK_ZONE  1        /* to *out          */
#define SNK_MAX   2
#define SNK_FLOAT 3        /* back to a window */
#define SNK_MIN   4
#define SNK_UNMAX 5
static int snap_next(int key, int maxed, int snap, const zone_t *z, int sx, int sy, zone_t *out)
{
    int side = !snap || maxed ? 0 : z->x0 == 0 && z->x1 < 1000 ? 1 : z->x1 == 1000 && z->x0 > 0 ? 2 : 3;
    int row  = !snap || maxed ? 0 : z->y0 == 0 && z->y1 < 1000 ? 1 : z->y1 == 1000 && z->y0 > 0 ? 2 : 0;
    if(side){                                    /* keep its own split */
        if(side == 1) sx = z->x1; else if(side == 2) sx = z->x0;
        if(row == 1) sy = z->y1; else if(row == 2) sy = z->y0;
    }
    switch(key){
    case KEY_SNAP_LEFT: case KEY_SNAP_RIGHT: {
        int to = key == KEY_SNAP_LEFT ? 1 : 2;
        if(side == to) to = 3 - to;              /* one screen: round to the other side */
        else if((side == 1 || side == 2) && !row) return SNK_FLOAT;
        *out = zone_make(to, row, sx, sy);
        return SNK_ZONE; }
    case KEY_SNAP_UP:
        if(maxed) return SNK_NONE;
        if(!side || side == 3 || row == 1) return SNK_MAX;
        *out = zone_make(side, row == 2 ? 0 : 1, sx, sy);
        return SNK_ZONE;
    case KEY_SNAP_DOWN:
        if(maxed) return SNK_UNMAX;
        if(!side || row == 2) return SNK_MIN;
        if(side == 3) return SNK_FLOAT;
        *out = zone_make(side, row == 1 ? 0 : 2, sx, sy);
        return SNK_ZONE;
    }
    return SNK_NONE;
}

/* ── the space that is left ─────────────────────────────────────────── */
static zone_t   g_as_z[3];             /* zones still to fill */
static int      g_as_n;
static uint32_t g_as_used;             /* windows already given a place */
static int      g_after;               /* what a window brought forward does: 1 a visit, 2 the next zone */
static int      g_vis_home;
static uint32_t g_vis_mask;

static int assist_list(int *out)
{
    int n = 0;
    for(int s = 1; s < TASK_MAX; s++){
        ch_task_t *t = ct(s);
        if(!t || s == task_current() || (g_as_used >> s & 1) || snapped_seen(s, 0)) continue;
        out[n++] = s;
    }
    for(int i = 1; i < n; i++){                          /* last used first */
        int v = out[i], j = i - 1;
        while(j >= 0 && task_front_seq(out[j]) < task_front_seq(v)){ out[j + 1] = out[j]; j--; }
        out[j + 1] = v;
    }
    return n;
}

static struct { int x, y, w, h, n, sel, cols, cw, ch, gap, top, px; const int *list; } A;
static void as_card(int i, int *x, int *y)
{
    *x = A.x + A.gap + (i % A.cols) * (A.cw + A.gap);
    *y = A.y + A.top + (i / A.cols) * (A.ch + A.gap);
}
static void as_paint(int x0, int y0, int x1, int y1)
{
    (void)x0; (void)y0; (void)x1; (void)y1;
    uint32_t panel = wm_rgb(WMC_PANEL), edge = wm_rgb(WMC_EDGE), text = wm_rgb(WMC_TEXT);
    int hd = A.px * 2 + 4, isz = px_icon_size(A.px + 6), r = vga_wm_lite() ? 0 : A.px / 2;
    px_fill(A.x, A.y, A.w, A.h, edge);
    px_fill(A.x + 1, A.y + 1, A.w - 2, A.h - 2, panel);
    px_text(A.x + A.gap, A.y + A.gap, "Put here as well", A.px + 1, 1, text, panel, A.w - 2 * A.gap);
    for(int i = 0; i < A.n; i++){
        int x, y, s = A.list[i]; as_card(i, &x, &y);
        uint32_t b = i == A.sel ? wm_rgb(WMC_ACCENT) : edge, c = wm_rgb(WMC_TITLE);
        int e = i == A.sel ? 2 : 1;
        px_round(x - e, y - e, A.cw + 2 * e, A.ch + 2 * e, r + e, b, panel);
        px_round(x, y, A.cw, A.ch, r, c, b);
        px_icon(x + 6, y + (hd - isz) / 2, vga_wm_icon_of(s), isz, c);
        px_text(x + 12 + isz, y + (hd - px_text_h(A.px, 0)) / 2, vga_wm_title_of(s), A.px, 0, text, c, A.cw - isz - 18);
        /* the window in small, its own shape kept */
        int pw, ph, bw = A.cw - 12, bh = A.ch - hd - 6;
        vga_wm_get(s, 0, 0, &pw, &ph);
        if(pw < 1 || ph < 1 || bw < 8 || bh < 8) continue;
        int tw = bw, tht = bw * ph / pw;
        if(tht > bh){ tht = bh; tw = bh * pw / ph; }
        vga_wm_thumb(s, x + (A.cw - tw) / 2, y + hd + (bh - tht) / 2, tw, tht, c);
    }
}
static int as_hit(int mx, int my)
{
    for(int i = 0; i < A.n; i++){
        int x, y; as_card(i, &x, &y);
        if(mx >= x && mx < x + A.cw && my >= y && my < y + A.ch) return i;
    }
    return -1;
}
static void as_layout(const zone_t *z, const int *list, int n)
{
    int x, y, w, h, m = 8;
    zone_px(z, &x, &y, &w, &h);
    A.x = x + m; A.y = y + m; A.w = w - 2 * m; A.h = h - 2 * m;
    A.list = list; A.n = n; A.sel = 0; A.px = vga_wm_font_px();
    A.gap = A.px + 2; A.top = A.gap * 2 + A.px + 6;
    for(A.cols = 1; ; A.cols++){
        int rows = (n + A.cols - 1) / A.cols;
        A.cw = (A.w - A.gap * (A.cols + 1)) / A.cols;
        if(A.cw > 340) A.cw = 340;
        A.ch = A.cw * 5 / 8 + A.px * 2 + 4;
        if(A.top + rows * (A.ch + A.gap) <= A.h) break;
        if(A.cols >= n || A.cols >= 6){
            A.ch = (A.h - A.top) / rows - A.gap;
            if(A.ch < A.px * 2 + 4) A.ch = A.px * 2 + 4;
            break;
        }
    }
}

static int panel_keys(int k, int n, int cols, int *sel)      /* arrows and Tab in a grid; 1 if it moved */
{
    int o = *sel;
    if(k == KEY_RIGHT || k == '\t') *sel = (o + 1) % n;
    else if(k == KEY_LEFT) *sel = (o + n - 1) % n;
    else if(k == KEY_DOWN && o + cols < n) *sel = o + cols;
    else if(k == KEY_UP && o - cols >= 0) *sel = o - cols;
    return *sel != o;
}

/* Offer the windows still open for the next empty zone. The one picked
   gets it, comes forward, and carries on with the zone after that. */
static void assist_run(void)
{
    int list[TASK_MAX];
    while(g_as_n > 0){
        zone_t z = g_as_z[0];
        g_as_n--; for(int i = 0; i < g_as_n; i++) g_as_z[i] = g_as_z[i + 1];
        int taken = 0;
        for(int s = 1; s < TASK_MAX; s++)
            if((s == task_current() || snapped_seen(s, 0)) && ct(s) && g_t[s].snap && zone_meet(&g_t[s].z, &z)) taken = 1;
        if(taken) continue;
        int n = assist_list(list), pick = -1, again = 0, lx = -1, ly = -1, cx, cy;
        if(!n) break;
        as_layout(&z, list, n);
        mouse_take_wm_clicks(0, 0);
        wm_busy(1);
        vga_wm_set_menu(A.x, A.y, A.w, A.h, as_paint);
        for(;;){
            int k = keyboard_getchar(), mx, my, old = A.sel;
            wm_pointer_update();
            mouse_get_px(&mx, &my);
            if(mx != lx || my != ly){
                int h = as_hit(mx, my);
                if(h >= 0 && lx >= 0) A.sel = h;
                lx = mx; ly = my;
            }
            int c = mouse_take_wm_clicks(&cx, &cy);
            if(c){
                pick = (c & 1) ? as_hit(cx, cy) : -1;
                if(pick < 0 && !(cx >= A.x && cx < A.x + A.w && cy >= A.y && cy < A.y + A.h)) again = c;
                break;
            }
            if(k == 0x1B || k == KEY_SUPER || KEY_IS_SNAP(k)){ if(KEY_IS_SNAP(k)) keyboard_inject(k); break; }
            if(k == '\n' || k == '\r'){ pick = A.sel; break; }
            panel_keys(k, n, A.cols, &A.sel);
            if(A.sel != old) vga_wm_repaint_rect(A.x, A.y, A.x + A.w, A.y + A.h);
            if(k == -1) kpoll_sleep_ms(10);
        }
        vga_wm_set_menu(0, 0, 0, 0, 0);
        wm_busy(0);
        if(pick < 0){ g_as_n = 0; if(again) mouse_repost_at(again, cx, cy); return; }
        {
            int s = list[pick]; ch_task_t *t = ct(s);
            if(!t) continue;
            t->z = z; t->snap = 1; t->maxed = 0; t->resync = 1;
            g_as_used |= 1u << s;
            g_after = 2;
            if(vga_wm_is_min(s)) vga_wm_minimize(s, 0);
            wm_bring(s);                          /* comes back when this window is in front again */
            return;
        }
    }
    g_as_n = 0;
}

/* Put the window in front into zone z, then offer the rest of the screen. */
static void snap_to(ch_task_t *t, zone_t z, const zone_t *rest, int nrest)
{
    zone_t auto_r[3];
    if(t->solo) wm_full_leave(t);
    t->z = z; t->snap = 1; t->maxed = 0;
    wm_sync_to(t); vga_wm_repaint_bar();
    if(!rest){
        int side = z.x0 == 0 ? 1 : 2, sx = side == 1 ? z.x1 : z.x0, sy = z.y0 ? z.y0 : z.y1;
        nrest = 0;
        if(z.y0 == 0 && z.y1 == 1000) auto_r[nrest++] = zone_make(3 - side, 0, sx, 500);
        else {
            auto_r[nrest++] = zone_make(side, z.y0 ? 1 : 2, sx, sy);
            auto_r[nrest++] = zone_make(3 - side, 1, sx, sy);
            auto_r[nrest++] = zone_make(3 - side, 2, sx, sy);
        }
        rest = auto_r;
    }
    g_as_n = 0; g_as_used = 0;
    for(int i = 0; i < nrest && i < 3; i++) g_as_z[g_as_n++] = rest[i];
    g_after = 2;                  /* the offer, once this window has drawn itself (snap_step) */
}

/* ── Windows + an arrow ─────────────────────────────────────────────── */
static int g_last_min;                  /* the window Windows+Down put away */
static void layouts_run(ch_task_t *t, int by_mouse);
static void snap_key(ch_task_t *t, int key)
{
    zone_t z; int sx, sy, s = task_current();
    if(!t || !t->on || s <= 0){
        if(key == KEY_SNAP_UP && ct(g_last_min) && vga_wm_is_min(g_last_min)){
            int m = g_last_min; g_last_min = 0;
            vga_wm_minimize(m, 0); wm_bring(m);
        }
        return;
    }
    if(t->solo) return;
    if(key == KEY_SNAP_MENU){ layouts_run(t, 0); return; }
    split_now(s, &sx, &sy);
    switch(snap_next(key, t->maxed, t->snap, &t->z, sx, sy, &z)){
    case SNK_ZONE:  snap_to(t, z, 0, 0); return;
    case SNK_MAX:   t->maxed = 1; break;
    case SNK_UNMAX: t->maxed = 0; break;
    case SNK_FLOAT: t->snap = 0; t->maxed = 0; break;
    case SNK_MIN:   g_last_min = s; vga_wm_minimize(s, 1); wm_bring(0); return;
    default: return;
    }
    wm_sync_to(t); vga_wm_repaint_bar();
}

/* ── the layouts panel ──────────────────────────────────────────────── */
typedef struct { int n; zone_t z[4]; } layout_t;
static const layout_t LAYOUTS[] = {
    { 2, { { 0, 0, 500, 1000 }, { 500, 0, 1000, 1000 } } },
    { 2, { { 0, 0, 620, 1000 }, { 620, 0, 1000, 1000 } } },
    { 3, { { 0, 0, 500, 1000 }, { 500, 0, 1000, 500 }, { 500, 500, 1000, 1000 } } },
    { 4, { { 0, 0, 500, 500 }, { 500, 0, 1000, 500 }, { 0, 500, 500, 1000 }, { 500, 500, 1000, 1000 } } },
    { 3, { { 0, 0, 333, 1000 }, { 333, 0, 667, 1000 }, { 667, 0, 1000, 1000 } } },     /* wide screens */
    { 3, { { 0, 0, 250, 1000 }, { 250, 0, 750, 1000 }, { 750, 0, 1000, 1000 } } },
};
static struct { int x, y, w, h, n, lw, lh, gap, sl, sz; } Y;
static void ly_zone(int l, int k, int *x, int *y, int *w, int *h)
{
    int bx = Y.x + Y.gap + (l % 2) * (Y.lw + Y.gap), by = Y.y + Y.gap + (l / 2) * (Y.lh + Y.gap);
    const zone_t *z = &LAYOUTS[l].z[k];
    *x = bx + Y.lw * z->x0 / 1000 + (z->x0 ? 2 : 0); *y = by + Y.lh * z->y0 / 1000 + (z->y0 ? 2 : 0);
    *w = bx + Y.lw * z->x1 / 1000 - *x - (z->x1 < 1000 ? 2 : 0);
    *h = by + Y.lh * z->y1 / 1000 - *y - (z->y1 < 1000 ? 2 : 0);
}
static void ly_paint(int x0, int y0, int x1, int y1)
{
    (void)x0; (void)y0; (void)x1; (void)y1;
    uint32_t panel = wm_rgb(WMC_PANEL), edge = wm_rgb(WMC_EDGE);
    px_fill(Y.x, Y.y, Y.w, Y.h, edge);
    px_fill(Y.x + 1, Y.y + 1, Y.w - 2, Y.h - 2, panel);
    for(int l = 0; l < Y.n; l++)
        for(int k = 0; k < LAYOUTS[l].n; k++){
            int x, y, w, h; ly_zone(l, k, &x, &y, &w, &h);
            int on = l == Y.sl && k == Y.sz;
            uint32_t rim = on ? wm_rgb(WMC_ACCENT) : wm_rgb(WMC_TEXT_OFF);
            px_round(x, y, w, h, 4, rim, panel);
            if(!on) px_round(x + 1, y + 1, w - 2, h - 2, 3, wm_rgb(WMC_TITLE), rim);
        }
}
static int ly_hit(int mx, int my, int *l, int *k)
{
    for(*l = 0; *l < Y.n; ++*l)
        for(*k = 0; *k < LAYOUTS[*l].n; ++*k){
            int x, y, w, h; ly_zone(*l, *k, &x, &y, &w, &h);
            if(mx >= x - 2 && mx < x + w + 2 && my >= y - 2 && my < y + h + 2) return 1;
        }
    return 0;
}
static void layouts_run(ch_task_t *t, int by_mouse)
{
    int s = task_current(), bx0, by0, bx1, by1, rx0, rx1, th = vga_wm_title_h();
    if(!vga_wm_btn_at(s, WMP_MAX, &bx0, &by0, &bx1, &by1)) return;
    vga_wm_reach(&rx0, &rx1);
    Y.n = rx1 - rx0 >= 1600 ? 6 : 4;
    Y.gap = th / 2; Y.lw = th * 4; Y.lh = th * 5 / 2;
    Y.w = 2 * Y.lw + 3 * Y.gap; Y.h = (Y.n / 2) * (Y.lh + Y.gap) + Y.gap;
    Y.x = (bx0 + bx1) / 2 - Y.w / 2; Y.y = by1 + 2;
    if(Y.x + Y.w > rx1) Y.x = rx1 - Y.w;
    if(Y.x < rx0) Y.x = rx0;
    if(Y.y + Y.h > vga_screen_h() - vga_wm_bar_h()) Y.y = by0 - Y.h - 2;
    if(Y.y < 0) Y.y = 0;
    Y.sl = by_mouse ? -1 : 0; Y.sz = 0;
    int pick = 0, again = 0, cx = 0, cy = 0, lx = -1, ly = -1, inside = 0;
    uint32_t left = 0;
    mouse_take_wm_clicks(0, 0);
    wm_busy(1);
    vga_wm_set_menu(Y.x, Y.y, Y.w, Y.h, ly_paint);
    for(;;){
        int k = keyboard_getchar(), mx, my, ol = Y.sl, oz = Y.sz, l, z;
        wm_pointer_update();
        mouse_get_px(&mx, &my);
        int in_p = mx >= Y.x && mx < Y.x + Y.w && my >= Y.y - 3 && my < Y.y + Y.h;
        int in_b = mx >= bx0 && mx < bx1 && my >= by0 && my < by1;
        if(mx != lx || my != ly){
            if(lx >= 0 || by_mouse){
                if(ly_hit(mx, my, &l, &z)){ Y.sl = l; Y.sz = z; }
                else if(by_mouse) Y.sl = -1;
            }
            lx = mx; ly = my;
        }
        if(in_p || in_b){ inside = 1; left = get_ticks(); }
        else if((by_mouse || inside) && get_ticks() - left > 30u) break;       /* the pointer went away */
        int c = mouse_take_wm_clicks(&cx, &cy);
        if(c){
            if((c & 1) && ly_hit(cx, cy, &l, &z)){ Y.sl = l; Y.sz = z; pick = 1; }
            else if(!(cx >= Y.x && cx < Y.x + Y.w && cy >= Y.y && cy < Y.y + Y.h)) again = c;
            else continue;
            break;
        }
        if(k == 0x1B || k == KEY_SUPER || KEY_IS_SNAP(k)){ if(KEY_IS_SNAP(k) && k != KEY_SNAP_MENU) keyboard_inject(k); break; }
        if((k == '\n' || k == '\r') && Y.sl >= 0){ pick = 1; break; }
        if(k == KEY_RIGHT || k == '\t' || k == KEY_DOWN){
            if(Y.sl < 0){ Y.sl = 0; Y.sz = 0; }
            else if(k != KEY_DOWN && Y.sz + 1 < LAYOUTS[Y.sl].n) Y.sz++;
            else { Y.sl = (Y.sl + 1) % Y.n; Y.sz = 0; }
        } else if(k == KEY_LEFT || k == KEY_UP){
            if(Y.sl < 0){ Y.sl = 0; Y.sz = 0; }
            else if(k == KEY_LEFT && Y.sz > 0) Y.sz--;
            else { Y.sl = (Y.sl + Y.n - 1) % Y.n; Y.sz = k == KEY_LEFT ? LAYOUTS[Y.sl].n - 1 : 0; }
        }
        if(Y.sl != ol || Y.sz != oz) vga_wm_repaint_rect(Y.x, Y.y, Y.x + Y.w, Y.y + Y.h);
        if(k == -1) kpoll_sleep_ms(10);
    }
    vga_wm_set_menu(0, 0, 0, 0, 0);
    wm_busy(0);
    vga_wm_buttons(s, 0, 0);
    if(again) mouse_repost_at(again, cx, cy);
    if(pick){
        zone_t rest[3]; int n = 0; const layout_t *L = &LAYOUTS[Y.sl];
        for(int k = 0; k < L->n; k++) if(k != Y.sz) rest[n++] = L->z[k];
        snap_to(t, L->z[Y.sz], rest, n);
    }
}

/* ── dragging a window by its title bar ─────────────────────────────── */
/* What the pointer at (x,y) means: 0 nothing, 1 *z, 2 the whole screen. */
static int drag_zone(int x, int y, int s, zone_t *z)
{
    int x0, y0, x1, y1, sx, sy, e = vga_wm_title_h() / 8 + 2;
    wm_work(&x0, &y0, &x1, &y1);
    int side = x <= x0 + e ? 1 : x >= x1 - 1 - e ? 2 : 0, H = y1 - y0;
    int cor = (x1 - x0) / 40;                   /* along the top, only the very corner */
    if(!side && y > y0 + e) return 0;
    if(!side){
        if(x < x0 + cor) side = 1;
        else if(x >= x1 - cor) side = 2;
        else return 2;
    }
    split_now(s, &sx, &sy);
    *z = zone_make(side, y < y0 + H / 5 ? 1 : y > y1 - H / 5 ? 2 : 0, sx, sy);
    return 1;
}

static void wm_drag(ch_task_t *t, int s, int px0, int py0)
{
    int wx, wy, ww, wh, x, y, nx, ny, lx, ly, to = 0, moved = 0;
    int sw = vga_screen_w(), sh = vga_screen_h(), th = vga_wm_title_h(), bh = vga_wm_bar_h();
    int g[4] = { 0, 0, 0, 0 }, q[4], ghost = 0;
    int ox = t->rx, oy = t->ry, was_max = t->maxed, was_snap = t->snap;
    zone_t z, zp; memset(&z, 0, sizeof z); memset(&zp, 0, sizeof zp);
    /* a click is not a drag: a maximised window stays until the pointer moves */
    while(mouse_buttons_raw() & 1){
        mouse_get_px(&x, &y);
        if(x - px0 > 4 || px0 - x > 4 || y - py0 > 4 || py0 - y > 4){ moved = 1; break; }
        wm_pointer_update();
        kpoll_sleep_ms(10);
    }
    if(!moved) return;
    t->click_t = 0;
    wm_unstick(t, s, px0);
    vga_wm_get(s, &wx, &wy, &ww, &wh);
    lx = wx; ly = wy;
    vga_pointer_kind(PTR_ARROW);
    while(mouse_buttons_raw() & 1){
        if(keyboard_getchar_raw() == 0x1B){              /* Esc: as it was */
            vga_wm_ghost(0, 0, 0, 0, 0);
            t->maxed = was_max; t->snap = was_snap; t->rx = ox; t->ry = oy;
            wm_sync_to(t); vga_wm_repaint_bar();
            while(mouse_buttons_raw() & 1){ wm_pointer_update(); kpoll_sleep_ms(10); }
            return;
        }
        mouse_get_px(&x, &y);
        nx = wx + (x - px0); ny = wy + (y - py0);
        /* the title bar stays reachable: on the screen, above the bar */
        if(ny < th) ny = th;
        if(ny > sh - bh - 4) ny = sh - bh - 4;
        if(nx > sw - 3 * th) nx = sw - 3 * th;
        if(nx + ww < 3 * th) nx = 3 * th - ww;
        if(nx != lx || ny != ly){ vga_wm_move(s, nx, ny); lx = nx; ly = ny; }
        /* the pane of glass, growing out of the pointer */
        { int now = drag_zone(x, y, s, &z);
          if(now != to || (now == 1 && memcmp(&z, &zp, sizeof z))){
              if(now && !ghost){ g[0] = x - 40; g[1] = y - 40; g[2] = 80; g[3] = 80; }
              to = now; zp = z;
              if(!to){ vga_wm_ghost(0, 0, 0, 0, 0); ghost = 0; }
              else ghost = vga_wm_lite() ? 1 : 6;
          } }
        if(ghost){
            zone_t all = { 0, 0, 1000, 1000 };
            zone_px(to == 2 ? &all : &zp, &q[0], &q[1], &q[2], &q[3]);
            q[0] += 6; q[1] += 6; q[2] -= 12; q[3] -= 12;
            if(memcmp(g, q, sizeof g)){
                for(int i = 0; i < 4; i++) g[i] = ghost == 1 ? q[i] : g[i] + (q[i] - g[i]) / 2;
                if(ghost > 1) ghost--;
                vga_wm_ghost(s, g[0], g[1], g[2], g[3]);
            }
        }
        wm_pointer_update();
        kpoll_sleep_ms(10);
    }
    vga_wm_ghost(0, 0, 0, 0, 0);
    t->moved = 1; t->wx = lx; t->wy = ly;
    if(!to){ t->rx = lx; t->ry = ly; return; }
    /* snapped: pulled off again, it is the window it was before */
    t->rx = ox; t->ry = oy;
    if(to == 2){ t->maxed = 1; wm_sync_to(t); vga_wm_repaint_bar(); return; }
    snap_to(t, zp, 0, 0);
}

/* ── the line between two snapped windows ───────────────────────────── */
static void visit_go(void)
{
    for(int s = 1; s < TASK_MAX; s++){
        if(!(g_vis_mask >> s & 1)) continue;
        g_vis_mask &= ~(1u << s);
        if(!ct(s) || vga_wm_is_min(s)) continue;
        g_after = 1;
        vga_wm_quiet(g_vis_home);      /* nothing of this shows: no title bar or button changes colour */
        wm_bring(s);
        return;
    }
    vga_wm_quiet(0);
    if(g_vis_home){ int h = g_vis_home; g_vis_home = 0; if(ct(h)) wm_bring(h); }
}
/* In the hook of the window in front, when it has nothing to read: its new
   place, and one turn of its own to draw itself there. */
static int snap_step(ch_task_t *t)
{
    if(!t || !t->on){ g_after = 0; vga_wm_quiet(0); return 0; }
    if(t->resync){ t->resync = 0; wm_sync_to(t); vga_wm_repaint_bar(); return 1; }
    if(!g_after) return 0;
    int what = g_after; g_after = 0;
    if(what == 1) visit_go();
    else assist_run();
    return 1;
}

static void wm_split_drag(ch_task_t *t, int s, int part, int px0, int py0)
{
    int x0, y0, x1, y1, x, y, mw, mh, th = vga_wm_title_h();
    zone_t o = t->z; uint32_t next = 0;
    wm_work(&x0, &y0, &x1, &y1);
    int W = x1 - x0, H = y1 - y0;
    int L = part == WMP_RS_W || part == WMP_RS_NW || part == WMP_RS_SW, R = part == WMP_RS_E || part == WMP_RS_NE || part == WMP_RS_SE;
    int T = part == WMP_RS_N || part == WMP_RS_NW || part == WMP_RS_NE, B = part == WMP_RS_S || part == WMP_RS_SW || part == WMP_RS_SE;
    wm_min_size(t, &mw, &mh);
    mw = mw * 1000 / W + 1; mh = (mh + th) * 1000 / H + 1;
    if(mw > 480) mw = 480;
    if(mh > 480) mh = 480;
    vga_pointer_kind(ptr_for(part));
    while(1){
        int down = mouse_buttons_raw() & 1;
        mouse_get_px(&x, &y);
        zone_t z = o;
        int dx = (x - px0) * 1000 / W, dy = (y - py0) * 1000 / H, v;
        /* room for this window, and as much for the one beside it */
        if(L){ v = o.x0 + dx; if(v > o.x1 - mw) v = o.x1 - mw; if(v < mw) v = mw; z.x0 = (int16_t)v; }
        if(R){ v = o.x1 + dx; if(v < o.x0 + mw) v = o.x0 + mw; if(v > 1000 - mw) v = 1000 - mw; z.x1 = (int16_t)v; }
        if(T){ v = o.y0 + dy; if(v > o.y1 - mh) v = o.y1 - mh; if(v < mh) v = mh; z.y0 = (int16_t)v; }
        if(B){ v = o.y1 + dy; if(v < o.y0 + mh) v = o.y0 + mh; if(v > 1000 - mh) v = 1000 - mh; z.y1 = (int16_t)v; }
        if(memcmp(&z, &t->z, sizeof z) && ((int32_t)(get_ticks() - next) >= 0 || !down)){
            t->z = z; wm_sync(t);
            next = get_ticks() + 4;
        }
        if(!down) break;
        wm_pointer_update();
        kpoll_sleep_ms(10);
    }
    vga_pointer_kind(PTR_ARROW);
    /* the windows that met it there follow */
    zone_t n = t->z;
    g_vis_mask = 0; g_vis_home = 0;
    for(int i = 1; i < TASK_MAX; i++){
        ch_task_t *u = ct(i);
        if(!u || i == s || !u->snap) continue;
        zone_t a = u->z;
        int cx = o.x0 != n.x0 ? o.x0 : o.x1 != n.x1 ? o.x1 : -1, tx = o.x0 != n.x0 ? n.x0 : n.x1;
        int cy = o.y0 != n.y0 ? o.y0 : o.y1 != n.y1 ? o.y1 : -1, ty = o.y0 != n.y0 ? n.y0 : n.y1;
        if(a.x0 == cx) a.x0 = (int16_t)tx;
        if(a.x1 == cx) a.x1 = (int16_t)tx;
        if(a.y0 == cy) a.y0 = (int16_t)ty;
        if(a.y1 == cy) a.y1 = (int16_t)ty;
        if(!memcmp(&a, &u->z, sizeof a)) continue;
        int seen = !vga_wm_is_min(i) && !u->maxed;
        u->z = a; u->resync = 1;
        if(seen) g_vis_mask |= 1u << i;
    }
    if(g_vis_mask){ g_vis_home = s; g_after = 1; }        /* after this window's own redraw */
}
