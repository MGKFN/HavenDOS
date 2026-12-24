/* shell/discord_ui.inc -- what the Discord app looks like. Included by
 * shell/discord.c, which has everything it shows. v0.9.20.4 (the drawing
 * of 0.9.15.1-0.9.15.4 was in there). */
#define C_BG     0x313338u
#define C_SIDE   0x2b2d31u
#define C_RAIL   0x1e1f22u
#define C_TEXT   0xdbdee1u
#define C_MUTED  0x949ba4u
#define C_HEAD   0xf2f3f5u
#define C_BLURP  0x5865f2u
#define C_SEL    0x404249u
#define C_FIELD  0x383a40u
#define C_RED    0xf23f43u
#define C_GREEN  0x23a55au
#define C_HOVER  0x2e3035u
#define C_LINK   0x00a8fcu

/* ── places to click: later ones are on top ── */
enum { HK_GUILD = 1, HK_CHAN, HK_FRIEND, HK_ME, HK_MSG, HK_LINK, HK_USER, HK_CHLINK, HK_SPOIL, HK_REACT, HK_ATT, HK_PIC, HK_JUMP, HK_THREAD,
       HK_BTN, HK_PMSG, HK_TROW, HK_CAT, HK_FREQ, HK_TOOL, HK_AC, HK_NONE, HK_VOICE };
enum { B_SEARCH, B_PINS, B_THREADS, B_PANX, B_NOW, B_ADD, B_EMOJI, B_NOREPLY, B_NOATT, B_FIELD, B_FIND };
typedef struct { prect_t r; int kind, idx; const char *arg; int len; } hit_t;
#define NHITS 1600
static hit_t g_hits[NHITS];
static int g_clx0b, g_cly0b, g_clx1b, g_cly1b;      /* places outside this are cut to it */
static void hit_clip(int x0, int y0, int x1, int y1) { g_clx0b = x0; g_cly0b = y0; g_clx1b = x1; g_cly1b = y1; }
static void hit_arg(int x, int y, int w, int h, int kind, int idx, const char *arg, int len)
{
    int x1 = x + w, y1 = y + h;
    if (x < g_clx0b) x = g_clx0b;
    if (y < g_cly0b) y = g_cly0b;
    if (x1 > g_clx1b) x1 = g_clx1b;
    if (y1 > g_cly1b) y1 = g_cly1b;
    if (x1 <= x || y1 <= y || g_nhits >= NHITS) return;
    g_hits[g_nhits++] = (hit_t){ { x, y, x1 - x, y1 - y }, kind, idx, arg, len };
}
static void hit(int x, int y, int w, int h, int kind, int idx) { hit_arg(x, y, w, h, kind, idx, 0, 0); }

/* ── the text's side of things (include/dctext.h) ── */
static int g_hmsg, g_hpan;                          /* the message whose text is drawn; 1: in the panel */
static int host_name(int k, const char *id, char *o, int cap)
{
    if (k == '@') { const char *n = name_get(dc_id(id)); if (!n) return 0; cpy(o, n, cap); return 1; }
    if (k == '#') { dchan_t *c = chan_of(id); if (c) { cpy(o, c->name, cap); return 1; }
                    for (int i = 0; i < g_nth; i++) if (!strcmp(g_th[i].id, id)) { cpy(o, g_th[i].name, cap); return 1; }
                    return 0; }
    for (int i = 0; i < g_nro; i++) if (g_ro[i].id == dc_id(id)) { cpy(o, g_ro[i].name, cap); return 1; }
    return 0;
}
static void emoji_url(char *u, int cap, const char *id, int big) { klog_snprintf(u, cap, "%s/emojis/%s.png?size=%d", g_cdn, id, big ? 64 : 32); }
static void host_emoji(const char *id, const char *nm, int x, int y, int sz)
{
    char u[160]; (void)nm;
    emoji_url(u, sizeof u, id, sz > 32);
    if (!img_draw(img_get(u), x, y, sz, sz, 0)) px_round(x + 2, y + 2, sz - 4, sz - 4, 4, C_SEL, C_BG);
}
static void host_hit(int x, int y, int w, int h, int kind, const char *arg, int len)
{
    if (kind == '|') hit(x, y, w, h, HK_SPOIL, g_hpan ? -1 - g_hmsg : g_hmsg);
    else if (kind == '@') { uint64_t v = dc_id(arg); for (int i = 0; i < g_nnam; i++) if (g_nam[i].id == v) { hit(x, y, w, h, HK_USER, i); break; } }
    else if (kind == '#') { dchan_t *c = chan_of(arg); if (c) hit(x, y, w, h, HK_CHLINK, (int)(c - g_c)); }
    else hit_arg(x, y, w, h, HK_LINK, 0, arg, len);
}
static rt_host_t g_host;
static const rt_host_t *host(uint32_t bg, uint32_t fg, int y0, int y1)
{
    g_host.name = host_name; g_host.emoji = host_emoji; g_host.hit = host_hit;
    g_host.bg = bg; g_host.fg = fg; g_host.open = 0; g_host.tz = tz(); g_host.now = 0; g_host.tail = 0;
    g_host.x0 = 0; g_host.x1 = pxui_w(); g_host.y0 = y0; g_host.y1 = y1;
    return &g_host;
}
static int dc_line(const char *raw, char *o, int cap)
{
    rt_host_t h; memset(&h, 0, sizeof h); h.name = host_name; h.tz = tz();
    return dc_plain(&h, raw, o, cap, DCT_LINE);
}

static void initials(const char *name, char *o)
{
    int n = 0;
    for (const char *p = name; *p && n < 3; p++)
        if ((p == name || p[-1] == ' ') && *p != ' ') o[n++] = *p;
    if (!n) o[n++] = '?';
    o[n] = 0;
}
enum { PAN_NONE, PAN_PINS, PAN_SEARCH, PAN_THREADS };
static int  g_pan, g_pan_off, g_pan_max, g_pan_focus;
static int  g_jump;                                  /* bring g_hot into view */
static int g_hover_tip = -1;
static const char *g_tip; static int g_tipx, g_tipy;
/* v0.9.15.4: the server rail and the channel list scroll (wheel over
   them), in pixels; the most they can, worked out while drawing */
static int g_rail_off, g_side_off, g_rail_max, g_side_max;
static int g_rail_w, g_side_w, g_pan_x;             /* where the columns end, for the wheel */

static uint32_t name_colour(const char *id)
{
    static const uint32_t c[] = { 0x5865f2u, 0x3ba55cu, 0xfaa61au, 0xed4245u, 0xeb459fu, 0x747f8du };
    uint32_t h = 0; for (const char *p = id; *p; p++) h = h * 31u + (uint8_t)*p;
    return c[h % 6];
}
/* an avatar: the picture when it is here, a coloured circle with initials
   until then (or when there is none) */
static void avatar(int x, int y, int sz, const char *uid, const char *hash, const char *name, uint32_t bg)
{
    char u[200];
    dimg_t *e = 0;
    if (y > g_cly1 || y + sz < g_cly0) return;
    if (hash && hash[0] && uid[0]) {
        klog_snprintf(u, sizeof u, "%s/avatars/%s/%s.png?size=%d", g_cdn, uid, hash, sz > 64 ? 128 : 64);
        e = img_get(u);
    }
    if (img_draw(e, x, y, sz, sz, sz / 2)) return;
    uint32_t c = name_colour(uid);
    px_round(x, y, sz, sz, sz / 2, c, bg);
    char ini[4]; initials(name, ini); ini[sz < 30 ? 1 : 2] = 0;
    int fp = sz * 2 / 5; if (fp < 9) fp = 9;
    px_text(x + (sz - px_text_w(ini, fp, 1)) / 2, y + (sz - px_text_h(fp, 1)) / 2, ini, fp, 1, 0xffffffu, c, 0);
}
static const char *status_word(const char *st)
{
    return !strcmp(st, "idle") ? "Idle" : !strcmp(st, "dnd") ? "Do Not Disturb" : !strcmp(st, "invisible") ? "Invisible" : "Online";
}
static uint32_t status_colour(const char *st)
{
    return !strcmp(st, "idle") ? 0xf0b232u : !strcmp(st, "dnd") ? C_RED : !strcmp(st, "invisible") ? 0x80848eu : C_GREEN;
}
static uint32_t pres_colour(char c) { return c == 'o' ? C_GREEN : c == 'i' ? 0xf0b232u : c == 'd' ? C_RED : 0x80848eu; }
static void pill(int x, int y, int n, int fp, uint32_t under, int *w)      /* a red count, its right edge at x */
{
    char nb[8]; klog_snprintf(nb, sizeof nb, "%d", n > 99 ? 99 : n);
    int s = fp * 4 / 5, bw = px_text_w(nb, s, 1) + fp * 2 / 3, bh = fp + fp / 4;
    if (bw < bh) bw = bh;
    px_round(x - bw, y, bw, bh, bh / 2, C_RED, under);
    px_text(x - bw + (bw - px_text_w(nb, s, 1)) / 2, y + (bh - px_text_h(s, 1)) / 2, nb, s, 1, 0xffffffu, C_RED, 0);
    if (w) *w = bw;
}
static void hhmm(const dc_date_t *d, char *o, int cap) { klog_snprintf(o, cap, "%d%d:%d%d", d->h / 10, d->h % 10, d->mi / 10, d->mi % 10); }
static void clock_text(uint32_t t, char *o, int cap)              /* "14:05", or with the day when it is not today's */
{
    dc_date_t d, n; dc_date(t, tz(), &d); dc_date(now_utc(), tz(), &n);
    if (d.y == n.y && d.mo == n.mo && d.d == n.d) hhmm(&d, o, cap);
    else if (d.y == n.y) { char h[8]; hhmm(&d, h, sizeof h); klog_snprintf(o, cap, "%d %s %s", d.d, dc_months[d.mo - 1], h); }
    else klog_snprintf(o, cap, "%d %s %d", d.d, dc_months[d.mo - 1], d.y);
}
static void size_text(uint32_t v, char *o, int cap)
{
    if (v >= 1024u * 1024u) klog_snprintf(o, cap, "%u.%u MB", v / (1024u * 1024u), v % (1024u * 1024u) / 104858u);
    else if (v >= 1024u) klog_snprintf(o, cap, "%u KB", (v + 512u) / 1024u);
    else klog_snprintf(o, cap, "%u B", v);
}

/* ── small drawings for buttons, s x s ── */
enum { IC_FIND, IC_PIN, IC_THREAD, IC_X, IC_PLUS, IC_SMILE, IC_REPLY, IC_MORE, IC_SPEAK, IC_PEN, IC_FILE };
static void icon(int k, int x, int y, int s, uint32_t c, uint32_t bg)
{
    int t = s > 18 ? 2 : 1, m = s / 2;
    switch (k) {
    case IC_FIND: px_round(x, y, s * 3 / 4, s * 3 / 4, s * 3 / 8, c, bg); px_round(x + 2, y + 2, s * 3 / 4 - 4, s * 3 / 4 - 4, s * 3 / 8 - 2, bg, c); px_line(x + s * 2 / 3, y + s * 2 / 3, x + s - 2, y + s - 2, t + 1, c, bg); break;
    case IC_PIN: px_round(x + m - s / 4, y, s / 2, s * 3 / 8, 2, c, bg); px_fill(x + m - s * 3 / 8, y + s * 3 / 8, s * 3 / 4, 2, c); px_fill(x + m - 1, y + s * 3 / 8, 2, s * 5 / 8 - 1, c); break;
    case IC_THREAD: px_round(x, y, s, s * 3 / 4, 4, c, bg); px_round(x + 2, y + 2, s - 4, s * 3 / 4 - 4, 3, bg, c); px_fill(x + s / 4, y + s / 4, s / 2, 2, c); px_fill(x + s / 4, y + s / 4 + 4, s / 3, 2, c); px_line(x + s / 4, y + s * 3 / 4, x + s / 4, y + s - 1, t, c, bg); break;
    case IC_X: px_line(x + 2, y + 2, x + s - 3, y + s - 3, t, c, bg); px_line(x + s - 3, y + 2, x + 2, y + s - 3, t, c, bg); break;
    case IC_PLUS: px_round(x, y, s, s, m, c, bg); px_fill(x + s / 4, y + m - 1, s - s / 2, 2, bg); px_fill(x + m - 1, y + s / 4, 2, s - s / 2, bg); break;
    case IC_SMILE: px_round(x, y, s, s, m, c, bg); px_round(x + 2, y + 2, s - 4, s - 4, m - 2, bg, c); px_fill(x + s / 3 - 1, y + s / 3, 2, 3, c); px_fill(x + s * 2 / 3 - 1, y + s / 3, 2, 3, c);
                   px_line(x + s / 4 + 1, y + s * 5 / 8, x + m - 1, y + s * 3 / 4, t, c, bg); px_line(x + m, y + s * 3 / 4, x + s * 3 / 4 - 1, y + s * 5 / 8, t, c, bg); break;
    case IC_REPLY: px_line(x + 1, y + m, x + s / 3 + 1, y + s / 5, t, c, bg); px_line(x + 1, y + m, x + s / 3 + 1, y + s * 4 / 5, t, c, bg); px_line(x + 1, y + m, x + s - 3, y + m, t, c, bg); px_line(x + s - 3, y + m, x + s - 3, y + s * 4 / 5, t, c, bg); break;
    case IC_MORE: for (int i = 0; i < 3; i++) px_round(x + s / 8 + i * s * 3 / 8 - 1, y + m - 2, 4, 4, 2, c, bg); break;
    case IC_SPEAK: px_fill(x + 1, y + s / 3, s / 4, s / 3 + 1, c); for (int i = 0; i < s / 4; i++) px_fill(x + 1 + s / 4 + i, y + s / 3 - i, 1, s / 3 + 1 + 2 * i, c); px_line(x + s * 2 / 3, y + s / 3, x + s * 2 / 3, y + s * 2 / 3, t, c, bg); px_line(x + s * 5 / 6, y + s / 5, x + s * 5 / 6, y + s * 4 / 5, t, c, bg); break;
    case IC_PEN: px_line(x + 2, y + s - 3, x + s - 3, y + 2, t + 1, c, bg); px_fill(x + 1, y + s - 2, s - 2, 1, c); break;
    case IC_FILE: px_round(x + s / 6, y, s * 2 / 3, s, 2, c, bg); for (int i = 0; i < 3; i++) px_fill(x + s / 3, y + s / 4 + i * s / 5, s / 3, 1, bg); break;
    }
}
static int g_inx, g_iny, g_inok;                    /* the pointer, while drawing */
static int over(int x, int y, int w, int h) { return g_inok && g_inx >= x && g_iny >= y && g_inx < x + w && g_iny < y + h; }
static void tool(int k, int x, int y, int s, uint32_t bg, int kind, int idx, const char *tip, int on)
{
    int p = s / 4 + 1, hot = over(x - p, y - p, s + 2 * p, s + 2 * p);
    if (hot) { px_round(x - p, y - p, s + 2 * p, s + 2 * p, 4, C_SEL, bg); g_tip = tip; g_tipx = x - p; g_tipy = y - p; }
    icon(k, x, y, s, hot || on ? C_HEAD : 0xb5bac1u, hot ? C_SEL : bg);
    hit(x - p, y - p, s + 2 * p, s + 2 * p, kind, idx);
}

/* ── a message ─────────────────────────────────────────────────────── */
#define PIC_W 400
#define PIC_H 300
/* through Discord's media proxy: any picture, as a PNG of the size asked for */
static void pic_url(const datt_t *a, int w, int h, char *o, int cap)
{
    if (a->pic == 2) { cpy(o, a->url, cap); return; }
    klog_snprintf(o, cap, "%s%sformat=png&width=%d&height=%d", a->url, strchr(a->url, '?') ? "&" : "?", w, h);
}
static void pic_fit(const datt_t *a, int mw, int mh, int *w, int *h)
{
    *w = a->w; *h = a->h;
    if (*w > mw) { *h = *h * mw / *w; *w = mw; }
    if (*h > mh) { *w = *w * mh / *h; *h = mh; }
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}
static int pic_draw(const datt_t *a, int mi, int ai, int x, int y, int tw, int fp, uint32_t bg, int draw)
{
    char u[640]; int w, h, pw, ph;
    pic_fit(a, PIC_W, PIC_H, &w, &h);
    pw = w; ph = h;
    if (pw > tw) { ph = ph * tw / pw; pw = tw; }
    if (draw && y + ph > g_cly0 && y < g_cly1) {
        pic_url(a, w, h, u, sizeof u);
        dimg_t *e = img_get(u);
        if (!img_draw(e, x, y, pw, ph, 6)) {
            px_round(x, y, pw, ph, 6, C_SIDE, bg);
            if (pw > fp * 8) px_text(x + fp / 2, y + ph / 2 - fp / 2, e && e->st == IM_FAIL ? "[the picture would not load]" : "Loading the picture...", fp * 4 / 5, 0, C_MUTED, C_SIDE, pw - fp);
        }
        hit(x, y, pw, ph, HK_PIC, mi * 32 + ai);
    }
    return ph + fp / 4;
}
/* the message at (x,y), w wide: its height. head: with the avatar and the
   name. pan: in the side panel (index mi there), smaller and without the
   things to click but the message itself. */
static int msg_draw(dmsg_t *m, int mi, int x, int y, int w, int fp, int head, int pan, uint32_t bg, int draw)
{
    int lh = fp + fp / 2, y0 = y, az = pan ? fp * 2 : fp * 2 + fp / 2;
    int tx = x + (pan ? fp / 2 + az + fp / 2 : fp + az + fp), tw = w - (tx - x) - (pan ? fp / 2 : fp * 2), sm = fp * 4 / 5;
    char t[60];
    y += head ? fp / 2 : 1;
    if (sys_text(m->type)) {
        if (draw) {
            px_text(tx - fp - fp / 2, y + (lh - px_text_h(fp, 0)) / 2, m->type == 7 ? "->" : "*", fp, 1, m->type == 7 ? C_GREEN : C_MUTED, bg, 0);
            int a = px_text(tx, y + (lh - px_text_h(fp, 1)) / 2, m->author, fp, 1, C_HEAD, bg, tw / 2);
            char l[120] = ""; if (m->raw) dc_line(m->raw, l, sizeof l);
            if (m->type == 18 || m->type == 4) { const char *s = sys_text(m->type); klog_snprintf(t, sizeof t, "%s: ", s); if (strcmp(s, l)) { char q[180]; klog_snprintf(q, sizeof q, "%s%s", t, l); cpy(l, q, sizeof l); } }
            a += px_text(tx + a + fp / 3, y + (lh - px_text_h(fp, 0)) / 2, l, fp, 0, C_MUTED, bg, tw - a - fp * 5) + fp / 3;
            clock_text(m->t, t, sizeof t);
            px_text(tx + a + fp / 2, y + (lh - px_text_h(sm, 0)) / 2 + 1, t, sm, 0, C_MUTED, bg, 0);
        }
        return y + lh + (head ? fp / 4 : 1) - y0;
    }
    if (m->reply) {
        if (draw) {
            int ry = y + (lh - px_text_h(sm, 0)) / 2;
            px_fill(x + (pan ? fp / 2 : fp) + az / 2, y + lh / 2, tx - x - (pan ? fp / 2 : fp) - az / 2 - fp / 3, 2, 0x4e5058u);
            px_fill(x + (pan ? fp / 2 : fp) + az / 2, y + lh / 2, 2, lh / 2, 0x4e5058u);
            int a = m->rauth[0] ? px_text(tx, ry, m->rauth, sm, 1, 0xb5bac1u, bg, tw / 3) + sm / 2 : 0;
            px_text(tx + a, ry, m->rtext, sm, 0, over(tx, y, tw, lh) && !pan ? C_HEAD : C_MUTED, bg, tw - a);
            if (m->rid[0] && !pan) hit(tx, y, tw, lh, HK_JUMP, mi);
        }
        y += lh;
    }
    if (head) {
        if (draw) {
            avatar(x + (pan ? fp / 2 : fp), y + 2, az, m->aid, m->av, m->author, bg);
            int a = px_text(tx, y, m->author, fp, 1, m->mine ? 0x8b95f6u : 0xe8a87cu, bg, tw / 2);
            if (!pan) { hit(x + fp, y + 2, az, az, HK_USER, -1 - mi); hit(tx, y, a, lh, HK_USER, -1 - mi); }
            if (m->bot) { int bw = px_text_w("BOT", sm - 2, 1) + 8; px_round(tx + a + fp / 2, y + 1, bw, px_text_h(sm - 2, 1) + 4, 3, C_BLURP, bg); px_text(tx + a + fp / 2 + 4, y + 3, "BOT", sm - 2, 1, 0xffffffu, C_BLURP, 0); a += fp / 2 + bw; }
            clock_text(m->t, t, sizeof t);
            a += fp / 2 + px_text(tx + a + fp / 2, y + (px_text_h(fp, 1) - px_text_h(sm, 0)) * 3 / 4, t, sm, 0, C_MUTED, bg, 0);
            if (g_pan == PAN_SEARCH && pan && m->ch[0] && !at_home()) { dchan_t *c = chan_of(m->ch); if (c) { klog_snprintf(t, sizeof t, "#%s", c->name); px_text(tx + a + fp / 2, y + 2, t, sm, 0, C_LINK, bg, tw - a - fp); } }
            if (m->pinned && !pan) icon(IC_PIN, tx + a + fp / 2, y + 2, sm, C_MUTED, bg);
        }
        y += lh;
    } else if (draw && !pan && over(x, y0, w, m->mh)) {      /* the time of a following one, when pointed at */
        dc_date_t d; dc_date(m->t, tz(), &d); hhmm(&d, t, sizeof t);
        px_text(x + fp, y + (lh - px_text_h(sm, 0)) / 2, t, sm - 1, 0, C_MUTED, bg, 0);
    }
    if (m->forwarded) { if (draw) px_text(tx, y, "Forwarded", sm, 0, C_MUTED, bg, tw); y += lh; if (draw) px_round(tx, y, 3, fp, 1, 0x4e5058u, bg); }
    g_hmsg = mi; g_hpan = pan;
    const rt_host_t *hc = host(bg, C_TEXT, g_cly0, g_cly1); rt_host_t *h = (rt_host_t *)hc;
    h->open = m->open;
    if (pan) h->hit = 0;
    if (m->raw) { h->tail = m->edited ? "(edited)" : 0; h->now = now_utc(); y += rt_text(h, m->raw, (int)strlen(m->raw), tx, y, tw, fp, draw); h->tail = 0; }
    if (m->poll) {
        int ph = rt_text(h, m->poll, (int)strlen(m->poll), tx + fp / 2, y + fp / 2, tw - fp, fp, 0);
        if (draw) { px_round(tx, y + 2, tw, ph + fp - 4, 6, C_SIDE, bg); h->bg = C_SIDE; rt_text(h, m->poll, (int)strlen(m->poll), tx + fp / 2, y + fp / 2, tw - fp, fp, 1); h->bg = bg; }
        y += ph + fp + 2;
    }
    if (pan && m->nat) { if (draw) { klog_snprintf(t, sizeof t, m->nat == 1 ? "%d file or picture" : "%d files or pictures", m->nat); px_text(tx, y, t, sm, 0, C_MUTED, bg, tw); } y += lh; }
    else for (int i = 0; i < m->nat; i++) {
        datt_t *a = &m->at[i];
        if (a->pic) { if (a->pic == 2) { datt_t s = *a; s.w = s.h = 160; y += pic_draw(&s, mi, i, tx, y + 2, tw, fp, bg, draw) + 2; } else y += pic_draw(a, mi, i, tx, y + 2, tw, fp, bg, draw) + 2; continue; }
        int bw = tw < fp * 26 ? tw : fp * 26, bh = fp * 3;
        if (draw) {
            int hot = over(tx, y + 2, bw, bh); uint32_t c = hot ? 0x35373cu : C_SIDE;
            px_round(tx, y + 2, bw, bh, 6, c, bg);
            icon(IC_FILE, tx + fp / 2, y + 2 + bh / 2 - fp * 3 / 4, fp * 3 / 2, 0xb5bac1u, c);
            px_text(tx + fp * 5 / 2, y + 2 + bh / 2 - px_text_h(fp, 0) - 1, a->name[0] ? a->name : "a file", fp, 0, C_LINK, c, bw - fp * 8);
            size_text(a->size, t, sizeof t); if (a->size) px_text(tx + fp * 5 / 2, y + 2 + bh / 2 + 2, t, sm, 0, C_MUTED, c, 0);
            if (a->src) { px_text(tx + bw - fp / 2 - px_text_w("Save", fp, 1), y + 2 + (bh - px_text_h(fp, 1)) / 2, "Save", fp, 1, C_HEAD, c, 0); hit(tx, y + 2, bw, bh, HK_ATT, mi * 32 + i); }
        }
        y += bh + 4;
    }
    if (!pan) for (int i = 0; i < m->nem; i++) {
        dembed_t *e = &m->em[i];
        if (!e->title && !e->desc && !e->site[0]) { if (e->pic.pic) y += pic_draw(&e->pic, mi, 16 + i, tx, y + 2, tw, fp, bg, draw) + 2; continue; }
        int bw = tw < fp * 32 ? tw : fp * 32, ix = tx + fp * 3 / 4, iw = bw - fp * 3 / 2;
        for (int pass = draw ? 0 : 1; pass < 2; pass++) {     /* first how high, then the box, then what is in it */
            static int bh; int d = draw && pass == 1, yy = y + 2 + fp / 2;
            h->bg = C_SIDE;
            if (d) { px_round(tx, y + 2, bw, bh, 5, C_SIDE, bg); px_round(tx, y + 2, 8, bh, 3, e->col, bg); px_fill(tx + 4, y + 2, 4, bh, C_SIDE); }
            if (e->site[0]) { if (d) px_text(ix, yy, e->site, sm, 0, C_MUTED, C_SIDE, iw); yy += sm + sm / 2; }
            if (e->title) { h->fg = e->url ? C_LINK : C_HEAD; int th = rt_text(h, e->title, (int)strlen(e->title), ix, yy, iw, fp, d); if (d && e->url) hit_arg(ix, yy, iw, th, HK_LINK, 0, e->url, (int)strlen(e->url)); yy += th; h->fg = C_TEXT; }
            if (e->desc) yy += rt_text(h, e->desc, (int)strlen(e->desc), ix, yy, iw, sm + 1, d);
            if (e->pic.pic) yy += pic_draw(&e->pic, mi, 16 + i, ix, yy + 2, iw, fp, C_SIDE, d) + 2;
            bh = yy + fp / 2 - (y + 2);
            if (pass == 1) y += bh + 4;
        }
        h->bg = bg;
    }
    if (m->nre && !pan) {
        int rx = tx, rh = lh + 4, es = fp + fp / 4;
        y += 3;
        for (int i = 0; i < m->nre; i++) {
            dreact_t *r = &m->re[i]; klog_snprintf(t, sizeof t, "%d", r->n);
            int e = -1, el = 0; if (!r->id[0]) e = emo_match(r->name, &el);
            int rw = es + px_text_w(t, sm, 1) + fp * 3 / 2;
            if (rx + rw > tx + tw && rx > tx) { rx = tx; y += rh + 4; }
            if (draw) {
                uint32_t c = r->me ? 0x373a53u : C_SIDE; int hot = over(rx, y, rw, rh);
                px_round(rx, y, rw, rh, 8, r->me ? C_BLURP : hot ? 0x4e5058u : c, bg);
                px_round(rx + 1, y + 1, rw - 2, rh - 2, 7, c, r->me ? C_BLURP : c);
                if (r->id[0]) host_emoji(r->id, r->name, rx + fp / 2, y + (rh - es) / 2, es);
                else if (e >= 0) emo_draw(e, rx + fp / 2, y + (rh - es) / 2, es, g_clx0, g_cly0, g_clx1, g_cly1);
                px_text(rx + fp / 2 + es + fp / 3, y + (rh - px_text_h(sm, 1)) / 2, t, sm, 1, r->me ? 0xc9cdfbu : 0xb5bac1u, c, 0);
                hit(rx, y, rw, rh, HK_REACT, mi * 32 + i);
            }
            rx += rw + 4;
        }
        if (draw) tool(IC_SMILE, rx + fp / 2, y + (rh - fp) / 2, fp, bg, HK_TOOL, mi * 4, "Add a reaction", 0);
        y += rh + 2;
    }
    if (m->tid[0] && !pan) {
        if (draw) {
            int bw = tw < fp * 26 ? tw : fp * 26;
            px_round(tx, y + 2, bw, lh + fp / 2, 6, over(tx, y + 2, bw, lh + fp / 2) ? 0x35373cu : C_SIDE, bg);
            uint32_t c = over(tx, y + 2, bw, lh + fp / 2) ? 0x35373cu : C_SIDE;
            icon(IC_THREAD, tx + fp / 2, y + 2 + (lh + fp / 2 - fp) / 2, fp, C_MUTED, c);
            klog_snprintf(t, sizeof t, m->tcount == 1 ? "%d message" : "%d messages", m->tcount);
            int cw = px_text_w(t, sm, 0);
            px_text(tx + fp * 2, y + 2 + (lh + fp / 2 - px_text_h(fp, 1)) / 2, m->tname, fp, 1, C_HEAD, c, bw - cw - fp * 4);
            px_text(tx + bw - cw - fp, y + 2 + (lh + fp / 2 - px_text_h(sm, 0)) / 2, t, sm, 0, C_LINK, c, 0);
            hit(tx, y + 2, bw, lh + fp / 2, HK_THREAD, mi);
        }
        y += lh + fp / 2 + 4;
    }
    if (y - y0 < fp) y = y0 + fp;
    return y + 1 - y0;
}

/* ── the field: several lines, and a caret that goes anywhere ──────── */
static char g_in[4100];
static int  g_cur;                                  /* the caret, in bytes */
#define EDL 60
static int g_els[EDL], g_ele[EDL], g_eln, g_elw;
static int shown_w(const char *s, int n, int fp) { char b[400]; int k = 0; for (int i = 0; i < n; ) { uint32_t c; i += dc_u8(s + i, &c); k = dc_cp(b, k, sizeof b, c, 0); } b[k] = 0; return px_text_w(b, fp, 0); }
static void ed_lines(int w, int fp)
{
    int i = 0, n = (int)strlen(g_in);
    g_eln = 0; g_elw = w;
    for (;;) {
        int s = i, brk = -1, x = 0;
        while (i < n && g_in[i] != '\n') {
            uint32_t c; int l = dc_u8(g_in + i, &c), cw = shown_w(g_in + i, l, fp);
            if (x + cw > w && i > s) break;
            x += cw; i += l;
            if (c == ' ') brk = i;
        }
        if (i < n && g_in[i] != '\n' && brk > s) i = brk;
        g_els[g_eln] = s; g_ele[g_eln++] = i;
        if (g_eln >= EDL) return;
        if (i >= n) return;
        if (g_in[i] == '\n') i++;
    }
}
static int ed_line(void) { int l = 0; while (l + 1 < g_eln && g_els[l + 1] <= g_cur) l++; return l; }
static void ed_put(const char *s, int n)
{
    int l = (int)strlen(g_in);
    if (l + n > 4000) n = 4000 - l;
    if (n <= 0) return;
    memmove(g_in + g_cur + n, g_in + g_cur, (size_t)(l - g_cur + 1));
    memcpy(g_in + g_cur, s, (size_t)n); g_cur += n;
}
static void ed_del(int a, int b) { memmove(g_in + a, g_in + b, strlen(g_in + b) + 1); g_cur = a; }
static int ed_back(int i) { if (i > 0) do i--; while (i > 0 && ((uint8_t)g_in[i] & 0xC0) == 0x80); return i; }
static int ed_fwd(int i) { if (g_in[i]) do i++; while (((uint8_t)g_in[i] & 0xC0) == 0x80); return i; }

/* the list above the field while @, # or : is being typed */
typedef struct { char text[52], ins[52]; int emo; char cid[24]; uint64_t id; } ac_t;
static ac_t g_ac[7]; static int g_nac, g_acsel, g_acfrom, g_acoff;      /* g_acoff: Esc put it away */
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int begins(const char *s, const char *p, int n) { for (int i = 0; i < n; i++) if (low(s[i]) != low(p[i]) || !s[i]) return 0; return 1; }
static void ac_add(const char *text, const char *ins, int e, const char *cid, uint64_t id)
{
    if (g_nac >= 7) return;
    ac_t *a = &g_ac[g_nac++]; cpy(a->text, text, sizeof a->text); cpy(a->ins, ins, sizeof a->ins); a->emo = e; cpy(a->cid, cid, sizeof a->cid); a->id = id;
}
static void ac_find(void)
{
    static char was[60]; char t[80];
    int s = g_cur, n;
    while (s > 0 && g_in[s - 1] != ' ' && g_in[s - 1] != '\n' && g_cur - s < 34) s--;
    if (s > 0 && g_in[s - 1] != ' ' && g_in[s - 1] != '\n') s = g_cur;
    n = g_cur - s;
    const char *q = g_in + s;
    if (n > 59) n = 59;
    if ((int)strlen(was) != n || strncmp(was, q, (size_t)n)) { memcpy(was, q, (size_t)n); was[n] = 0; g_acsel = 0; g_acoff = 0; }
    g_nac = 0; g_acfrom = s;
    if (g_acoff || n < 1 || (q[0] != '@' && q[0] != '#' && q[0] != ':') || (q[0] == ':' && n < 3) || (q[0] == '#' && at_home())) return;
    const char *p = q + 1; int k = n - 1;
    if (q[0] == '@') {
        /* who wrote here last, first; then the others */
        for (int i = g_nm - 1; i >= 0 && g_nac < 7; i--) {
            int have = 0; for (int j = 0; j < g_nac; j++) if (g_ac[j].id == dc_id(g_m[i].aid)) have = 1;
            if (!have && !g_m[i].mine && begins(g_m[i].author, p, k)) { klog_snprintf(t, sizeof t, "@%s ", g_m[i].author); ac_add(g_m[i].author, t, -1, "", dc_id(g_m[i].aid)); }
        }
        for (int i = 0; i < g_nnam && k && g_nac < 7; i++) {
            int have = 0; for (int j = 0; j < g_nac; j++) if (g_ac[j].id == g_nam[i].id) have = 1;
            if (!have && begins(g_nam[i].name, p, k)) { klog_snprintf(t, sizeof t, "@%s ", g_nam[i].name); ac_add(g_nam[i].name, t, -1, "", g_nam[i].id); }
        }
    } else if (q[0] == '#') {
        for (int i = 0; i < g_nc && g_nac < 7; i++) if (g_c[i].type != CH_CAT && begins(g_c[i].name, p, k)) { klog_snprintf(t, sizeof t, "#%s ", g_c[i].name); ac_add(t, t, -1, "", 0); }
    } else {
        for (int i = 0; i < g_nge && g_nac < 3; i++) if (begins(g_ge[i].name, p, k)) { klog_snprintf(t, sizeof t, ":%s: ", g_ge[i].name); ac_add(t, t, -1, g_ge[i].id, 0); }
        for (int pass = 2; pass >= 1; pass--)
            for (int i = 0; i < emo_count() && g_nac < 7; i++) if (emo_like(i, p, k) == pass) {
                /* the name that was being typed: "th" is :thumbsup:, not :+1: */
                char nm[48]; emo_name(i, nm, sizeof nm);
                for (const char *l = emo_names(i); *l; ) { int j = 0; while (l[j] && l[j] != ',') j++; if (j >= k && j < (int)sizeof nm && begins(l, p, k)) { memcpy(nm, l, (size_t)j); nm[j] = 0; break; } l += j; if (*l) l++; }
                klog_snprintf(t, sizeof t, ":%s: ", nm); ac_add(t, t, i, "", 0);
            }
    }
    if (g_acsel >= g_nac) g_acsel = 0;
}
static void ac_take(int i)
{
    if (i < 0 || i >= g_nac) return;
    char u[140]; int n = u8_of(g_ac[i].ins, u, sizeof u);
    if (g_ac[i].id) {                               /* two people with one name: this one */
        for (int j = 0; j < g_nnam; j++) if (g_nam[j].id == g_ac[i].id) { dname_t t = g_nam[j]; memmove(&g_nam[1], &g_nam[0], sizeof t * (size_t)j); g_nam[0] = t; break; }
        name_put(g_ac[i].id, g_ac[i].text);
    }
    ed_del(g_acfrom, g_cur); ed_put(u, n);
    g_nac = 0;
}

/* ── the side panel ── */
static char g_find[100], g_pan_note[80];
static void draw_threads(int x, int y, int w, int bottom, int fp, uint32_t bg)
{
    int lh = fp + fp / 2, sm = fp * 4 / 5;
    for (int i = 0; i < g_nth; i++) {
        int h = lh * 2 + fp / 2, yy = y; y += h + fp / 3;
        if (yy + h < g_cly0 || yy > bottom) continue;
        int hot = over(x, yy, w, h); uint32_t c = hot ? 0x35373cu : C_SIDE == bg ? 0x232428u : C_SIDE;
        px_round(x, yy, w, h, 6, c, bg);
        px_text(x + fp / 2, yy + fp / 3, g_th[i].name, fp, 1, C_HEAD, c, w - fp);
        char t[90], a[40]; clock_text(dc_id_unix(g_th[i].last), a, sizeof a);
        klog_snprintf(t, sizeof t, g_th[i].n == 1 ? "%d message, last %s%s" : "%d messages, last %s%s", g_th[i].n, a, g_th[i].locked ? " (closed)" : "");
        px_text(x + fp / 2, yy + fp / 3 + lh, t, sm, 0, C_MUTED, c, w - fp);
        if (unread_of(g_th[i].id)) px_round(x + 2, yy + h / 2 - 4, 4, 8, 2, C_HEAD, c);
        hit(x, yy, w, h, HK_TROW, i);
    }
}
static void draw_panel(int x, int W, int H, int fp)
{
    int w = W - x, lh = fp + fp / 2, sm = fp * 4 / 5, y = fp * 3 + 1;
    static const char *const nm[] = { "", "Pinned messages", "Search", "Threads" };
    px_fill(x, 0, w, H, C_SIDE); px_fill(x, 0, 1, H, C_RAIL);
    hit(x, 0, w, H, HK_NONE, 0);
    px_text(x + fp, fp, nm[g_pan], fp, 1, C_HEAD, C_SIDE, w - fp * 4);
    tool(IC_X, W - fp * 2, fp, fp, C_SIDE, HK_BTN, B_PANX, "Close", 0);
    px_fill(x, fp * 3, w, 1, C_RAIL);
    if (g_pan == PAN_SEARCH) {
        prect_t f = { x + fp / 2, y + fp / 2, w - fp, lh + fp / 2 };
        px_round(f.x, f.y, f.w, f.h, 6, C_RAIL, C_SIDE);
        const char *s = g_find; while (*s && px_text_w(s, fp, 0) > f.w - fp * 2) s++;
        int ty = f.y + (f.h - px_text_h(fp, 0)) / 2;
        int tw = g_find[0] ? px_text(f.x + fp / 2, ty, s, fp, 0, C_TEXT, C_RAIL, 0) : (px_text(f.x + fp / 2, ty, at_home() ? "Search this chat" : "Search this server", fp, 0, C_MUTED, C_RAIL, f.w - fp), 0);
        if (g_pan_focus) px_fill(f.x + fp / 2 + tw, ty, 2, px_text_h(fp, 0), C_TEXT);
        hit(f.x, f.y, f.w, f.h, HK_BTN, B_FIND);
        y += f.h + fp;
    }
    if (g_pan_note[0]) { px_text(x + fp, y + fp / 4, g_pan_note, sm, 0, C_MUTED, C_SIDE, w - fp * 2); y += lh; }
    dc_clip(x + 1, y, W, H); hit_clip(x, y, W, H);
    int yy = y + fp / 3 - g_pan_off, y1 = yy;
    if (g_pan == PAN_THREADS) { draw_threads(x + fp / 2, yy, w - fp, H, fp, C_SIDE); yy += g_nth * ((fp + fp / 2) * 2 + fp / 2 + fp / 3); }
    else for (int i = 0; i < g_npm; i++) {
        dmsg_t *m = &g_pm[i];
        if (m->mw != w) { m->mh = msg_draw(m, i, x + fp / 2, 0, w - fp, fp, 1, 1, C_SIDE, 0); m->mw = w; }
        if (yy + m->mh > y && yy < H) {
            uint32_t c = over(x, yy, w, m->mh) ? 0x35373cu : 0x232428u;
            px_round(x + fp / 2, yy, w - fp, m->mh + fp / 4, 6, c, C_SIDE);
            msg_draw(m, i, x + fp / 2, yy, w - fp, fp, 1, 1, c, 1);
            hit(x + fp / 2, yy, w - fp, m->mh + fp / 4, HK_PMSG, i);
        }
        yy += m->mh + fp / 4 + fp / 3;
    }
    g_pan_max = yy - y1 > H - y ? yy - y1 - (H - y) + fp : 0;
    if (g_pan_off > g_pan_max) g_pan_off = g_pan_max;
    dc_clip(0, 0, W, H); hit_clip(0, 0, W, H);
}

static uint64_t g_coll[40]; static int g_ncoll;      /* categories folded away */
static int folded(const char *id) { uint64_t v = dc_id(id); for (int i = 0; i < g_ncoll; i++) if (g_coll[i] == v) return 1; return 0; }
static void fold(const char *id)
{
    uint64_t v = dc_id(id);
    for (int i = 0; i < g_ncoll; i++) if (g_coll[i] == v) { g_coll[i] = g_coll[--g_ncoll]; return; }
    if (g_ncoll < 40) g_coll[g_ncoll++] = v;
}

static int g_top_near;                              /* the oldest message is in view: load more */
static int g_msg_top, g_msg_bot;

/* the servers -- scrolls */
static void draw_rail(int rail, int H, int fp)
{
    px_fill(0, 0, rail, H, C_RAIL);
    int home = at_home(), s = rail - fp;
    {
        int total = fp / 2 + (g_ng + g_user) * (s + fp / 2) + (g_user ? fp / 2 : 0);
        g_rail_max = total > H ? total - H + fp / 2 : 0;
        if (g_rail_off > g_rail_max) g_rail_off = g_rail_max;
        if (g_rail_off < 0) g_rail_off = 0;
    }
    dc_clip(0, 0, rail, H);
    for (int i = g_user ? -1 : 0; i < g_ng; i++) {
        int x = fp / 2, y = fp / 2 + (i + g_user) * (s + fp / 2) + (g_user && i >= 0 ? fp / 2 : 0) - g_rail_off;
        if (y + s + fp < 0 || y > H) continue;
        int on = i < 0 ? home : !strcmp(g_g[i].id, g_gsel);
        int hov = over(x, y, s, s);
        if (i < 0) px_fill(x + s / 4, y + s + fp / 2, s / 2, 2, C_SEL);
        /* v0.9.15.4: the server's own icon, a circle that rounds into a
           squircle when chosen or pointed at, as in Discord */
        int rad = on || hov ? s / 3 : s / 2;
        dimg_t *ic = 0;
        if (i >= 0 && g_g[i].icon[0]) {
            char u[200]; klog_snprintf(u, sizeof u, "%s/icons/%s/%s.png?size=64", g_cdn, g_g[i].id, g_g[i].icon);
            ic = img_get(u);
        }
        if (!img_draw(ic, x, y, s, s, rad)) {
            char ini[4];
            if (i < 0) strcpy(ini, "DM"); else initials(g_g[i].name, ini);
            uint32_t bc = on || (hov && i < 0) ? C_BLURP : C_SEL;
            px_round(x, y, s, s, rad, bc, C_RAIL);
            px_text(x + (s - px_text_w(ini, fp, 1)) / 2, y + (s - px_text_h(fp, 1)) / 2, ini, fp, 1, C_HEAD, bc, 0);
        }
        /* v0.9.15.3: something new there -- a pip; mentions -- a count */
        int u = guild_unread(i < 0 ? HOME : g_g[i].id) + (i < 0 && g_nrq ? g_nrq + 1 : 0);
        if (on) px_round(0, y + s / 4, 4, s / 2, 2, C_HEAD, C_RAIL);
        else if (u) px_round(0, y + s / 2 - 4, 4, 8, 2, C_HEAD, C_RAIL);
        else if (hov) px_round(0, y + s / 2 - 5, 4, 10, 2, C_HEAD, C_RAIL);
        if (u > 1) pill(x + s + 3, y + s - fp - fp / 4 + 2, u - 1, fp, C_RAIL, 0);
        if (hov && i >= 0) g_hover_tip = i;
        hit(x, y, s, s, HK_GUILD, i);
    }
    dc_clip(0, 0, pxui_w(), H);
}

/* the channels -- scrolls, between the name and the profile panel */
static void draw_side(int rail, int side, int H, int fp)
{
    int home = at_home(), lh = fp + fp / 2, sm = fp * 4 / 5;
    px_fill(rail, 0, side, H, C_SIDE);
    dguild_t *g = guild_of(g_gsel);
    px_text(rail + fp, fp, home ? "Direct Messages" : g ? g->name : "", fp, 1, C_HEAD, C_SIDE, side - 2 * fp);
    px_fill(rail, fp * 3, side, 1, C_RAIL);
    int ph = fp * 3 + fp / 2;                        /* the profile panel */
    int ltop = fp * 3 + 1, lbot = H - ph, rh = home ? fp * 2 + fp / 2 : lh;
    dc_clip(rail, ltop, rail + side, lbot); hit_clip(rail, ltop, rail + side, lbot);
    int y = ltop + fp / 2 - g_side_off, hide = 0, rx = rail + fp / 2, rw = side - fp;
    #define HEADING(txt) do { y += fp / 2; if (y + lh > ltop && y < lbot) px_text(rx, y + (lh - px_text_h(sm, 1)) / 2, txt, sm, 1, C_MUTED, C_SIDE, rw); y += lh; } while (0)
    if (home && g_nrq) {
        HEADING("WANT TO BE FRIENDS");
        for (int i = 0; i < g_nrq; i++, y += rh + 2) {
            uint32_t bg = over(rx, y, rw, rh) ? 0x35373cu : C_SIDE;
            if (bg != C_SIDE) px_round(rx, y, rw, rh, 4, bg, C_SIDE);
            avatar(rx + 2, y + 2, rh - 4, g_rq_in[i].id, g_rq_in[i].av, g_rq_in[i].name, bg);
            px_text(rx + rh + fp / 3, y + (rh - px_text_h(fp, 1)) / 2, g_rq_in[i].name, fp, 1, C_HEAD, bg, rw - rh - fp);
            hit(rx, y, rw, rh, HK_FREQ, i);
        }
        HEADING("CHATS");
    }
    for (int i = 0; i < g_nc; i++) {
        dchan_t *c = &g_c[i];
        if (c->type == CH_CAT) {
            hide = folded(c->id);
            char up[64]; cpy(up, c->name, sizeof up);
            for (char *p = up; *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
            y += fp / 2;
            if (y + lh > ltop && y < lbot) {
                uint32_t fg = over(rx, y, rw, lh) ? C_HEAD : C_MUTED; int ax = rail + fp / 3, ay = y + lh / 2;
                if (hide) { px_line(ax, ay - 3, ax + 3, ay, 1, fg, C_SIDE); px_line(ax + 3, ay, ax, ay + 3, 1, fg, C_SIDE); }
                else      { px_line(ax - 1, ay - 1, ax + 2, ay + 2, 1, fg, C_SIDE); px_line(ax + 2, ay + 2, ax + 5, ay - 1, 1, fg, C_SIDE); }
                px_text(rx + fp / 3, y + (lh - px_text_h(sm, 1)) / 2, up, sm, 1, fg, C_SIDE, side - fp);
                hit(rail, y, side, lh, HK_CAT, i);
            }
            y += lh;
            continue;
        }
        int on = !strcmp(c->id, g_csel) || !strcmp(c->id, g_cpar);
        dunread_t *un = on ? 0 : unread_of(c->id);
        if (hide && !on && !un) continue;
        int mu = muted(c->id);
        if (y + rh > ltop && y < lbot) {
            int hov = over(rx, y, rw, rh);
            uint32_t bg = on ? C_SEL : hov ? 0x35373cu : C_SIDE;
            uint32_t fg = on || un ? C_HEAD : mu ? 0x5c6069u : C_MUTED;
            if (on || hov) px_round(rx, y, rw, rh, 4, bg, C_SIDE);
            if (un) px_round(rail, y + rh / 2 - 4, 4, 8, 2, C_HEAD, C_SIDE);
            int tx, pw = 0;
            if (home) {
                int az = rh - 6; tx = rx + az + fp * 3 / 4;
                if (c->type == CH_DM) {
                    avatar(rx + 3, y + 3, az, c->uid, c->av, c->name, bg);
                    int dz = az / 3 + 1;
                    px_round(rx + 3 + az - dz, y + 3 + az - dz, dz + 2, dz + 2, (dz + 2) / 2, bg, bg);
                    px_round(rx + 4 + az - dz, y + 4 + az - dz, dz, dz, dz / 2, pres_colour(pres_of(c->uid)), bg);
                } else avatar(rx + 3, y + 3, az, c->id, "", c->name, bg);
            } else {
                tx = rx + fp / 2 + px_text_w("# ", fp, 0);
                if (is_voice(c->type)) icon(IC_SPEAK, rx + fp / 3, y + (rh - fp) / 2 + 1, fp - 2, C_MUTED, bg);
                else if (is_forum(c->type)) icon(IC_THREAD, rx + fp / 3, y + (rh - fp) / 2 + 2, fp - 3, C_MUTED, bg);
                else px_text(rx + fp / 2, y + (rh - px_text_h(fp, 0)) / 2, c->type == CH_NEWS ? "!" : "#", fp, 0, C_MUTED, bg, 0);
            }
            if (un && un->ment) { pill(rx + rw - fp / 3, y + (rh - fp - fp / 4) / 2, un->ment, fp, bg, &pw); pw += fp / 2; }
            px_text(tx, y + (rh - px_text_h(fp, 0)) / 2, c->name, fp, on || un, fg, bg, rx + rw - tx - pw - fp / 3);
            hit(rx, y, rw, rh, HK_CHAN, i);
        }
        y += rh + 2;
        if (on && g_cpar[0]) {                       /* the thread that is open, under its channel */
            if (y + lh > ltop && y < lbot) { px_round(rx + fp, y, rw - fp, lh, 4, C_SEL, C_SIDE); icon(IC_THREAD, rx + fp * 4 / 3, y + (lh - fp) / 2 + 2, fp - 4, C_MUTED, C_SEL); px_text(rx + fp * 5 / 2, y + (lh - px_text_h(fp, 0)) / 2, g_cname, fp, 1, C_HEAD, C_SEL, rw - fp * 3); }
            y += lh + 2;
        }
        if (is_voice(c->type)) for (int k = 0; k < g_nvs; k++) if (g_vs[k].ch == dc_id(c->id)) {
            if (y + lh > ltop && y < lbot) {
                const char *n = g_vs[k].name[0] ? g_vs[k].name : name_get(g_vs[k].uid); char id[24]; klog_snprintf(id, sizeof id, "%u", (uint32_t)(g_vs[k].uid >> 22));
                avatar(rx + fp * 3 / 2, y + 2, lh - 4, id, "", n ? n : "?", C_SIDE);
                px_text(rx + fp * 3 / 2 + lh + 2, y + (lh - px_text_h(sm, 0)) / 2, n ? n : "Someone", sm + 1, 0, C_MUTED, C_SIDE, rw - lh - fp * 2);
            }
            y += lh;
        }
    }
    if (home && g_nf) {
        HEADING("FRIENDS");
        /* the ones who are there first */
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < g_nf; i++) {
                char pc = pres_of(g_f[i].id);
                if ((pc != 0) != (pass == 0)) continue;
                if (y + rh > ltop && y < lbot) {
                    uint32_t bg = over(rx, y, rw, rh) ? 0x35373cu : C_SIDE; int az = rh - 6, dz = az / 3 + 1;
                    if (bg != C_SIDE) px_round(rx, y, rw, rh, 4, bg, C_SIDE);
                    avatar(rx + 3, y + 3, az, g_f[i].id, g_f[i].av, g_f[i].name, bg);
                    px_round(rx + 3 + az - dz, y + 3 + az - dz, dz + 2, dz + 2, (dz + 2) / 2, bg, bg);
                    px_round(rx + 4 + az - dz, y + 4 + az - dz, dz, dz, dz / 2, pres_colour(pc), bg);
                    px_text(rx + az + fp * 3 / 4, y + (rh - px_text_h(fp, 0)) / 2, g_f[i].name, fp, 0, C_MUTED, bg, rw - az - fp);
                    hit(rx, y, rw, rh, HK_FRIEND, i);
                }
                y += rh + 2;
            }
    }
    #undef HEADING
    {
        int total = y + g_side_off - ltop + fp / 2, room = lbot - ltop;
        g_side_max = total > room ? total - room : 0;
        if (g_side_off > g_side_max) g_side_off = g_side_max;
        if (g_side_max) {                            /* a thin bar when it scrolls */
            int bh = room * room / total; if (bh < fp) bh = fp;
            px_round(rail + side - 6, ltop + (room - bh) * g_side_off / g_side_max, 4, bh, 2, 0x1a1b1eu, C_SIDE);
        }
    }
    dc_clip(0, 0, pxui_w(), H); hit_clip(0, 0, pxui_w(), H);

    /* v0.9.15.4: you -- avatar, name, status; a click opens the menu */
    int py = lbot, hov = over(rail, py, side, ph);
    px_fill(rail, py, side, ph, 0x232428u);
    uint32_t bgc = hov ? C_HOVER : 0x232428u;
    if (hov) px_round(rail + fp / 3, py + fp / 3, side - fp * 2 / 3, ph - fp * 2 / 3, 6, bgc, 0x232428u);
    int az = fp * 2 + fp / 4, ax = rail + fp / 2 + 2, ay = py + (ph - az) / 2;
    avatar(ax, ay, az, g_me, g_me_av, g_me_name[0] ? g_me_name : "?", bgc);
    int dz = az / 3 + 2;
    px_round(ax + az - dz + 2, ay + az - dz + 2, dz + 2, dz + 2, (dz + 2) / 2, bgc, bgc);
    px_round(ax + az - dz + 3, ay + az - dz + 3, dz, dz, dz / 2, status_colour(g_my_status), bgc);
    int tx = ax + az + fp * 2 / 3, tw = rail + side - tx - fp * 2;
    px_text(tx, py + ph / 2 - px_text_h(fp, 1) - 1, g_me_name[0] ? g_me_name : "Signed in", fp, 1, C_HEAD, bgc, tw);
    px_text(tx, py + ph / 2 + 2, hov && g_me_user[0] ? g_me_user : g_custom[0] ? g_custom : status_word(g_my_status), sm, 0, C_MUTED, bgc, tw);
    for (int d = 0; d < 3; d++) px_round(rail + side - fp - fp / 2 + d * 6 - 2, py + ph / 2 - 2, 4, 4, 2, C_MUTED, bgc);
    hit(rail, py, side, ph, HK_ME, 0);
}

static int same_day(uint32_t a, uint32_t b) { return (a + (uint32_t)(tz() * 60)) / 86400u == (b + (uint32_t)(tz() * 60)) / 86400u; }
static int can(uint64_t p) { return g_cpar[0] || g_cperm == ~0ull || (g_cperm & p); }

static void draw_field(int x, int w, int H, int fp, int *top_y)
{
    int lh = fp + fp / 2, home = at_home(), sm = fp * 4 / 5;
    int ix = x + fp + fp * 5 / 2, iw = w - fp * 2 - fp * 5;
    ed_lines(iw, fp);
    int rows = g_eln > 8 ? 8 : g_eln, cl = ed_line(), first = cl >= rows ? cl - rows + 1 : 0;
    int fh = rows * lh + fp, fy = H - fh - fp, y = fy;
    int shut = !can(DCP_SEND) && !home;
    /* above it: what is answered or changed, the file that goes along */
    int bar = (g_replyto[0] || g_editing[0] ? 1 : 0) + (g_attach[0] ? 1 : 0), bh = lh + fp / 2;
    y -= bar * bh;
    int by = y;
    if (bar) px_round(x + fp, y, w - fp * 2, bar * bh + 10, 8, C_SIDE, C_BG);
    if (g_editing[0] || g_replyto[0]) {
        dmsg_t *m = msg_of(g_editing[0] ? g_editing : g_replyto); char t[100];
        if (g_editing[0]) strcpy(t, "Changing your message. Enter saves, Esc leaves it");
        else klog_snprintf(t, sizeof t, "Replying to %s", m ? m->author : "a message");
        px_text(x + fp * 2, by + (bh - px_text_h(fp, 0)) / 2, t, fp, 0, C_TEXT, C_SIDE, w - fp * 6);
        tool(IC_X, x + w - fp * 3, by + (bh - fp) / 2, fp, C_SIDE, HK_BTN, B_NOREPLY, "Cancel", 0);
        by += bh;
    }
    if (g_attach[0]) {
        char t[120]; klog_snprintf(t, sizeof t, "%s", base_of(g_attach));
        icon(IC_FILE, x + fp * 2, by + (bh - fp) / 2, fp, 0xb5bac1u, C_SIDE);
        px_text(x + fp * 2 + fp * 3 / 2, by + (bh - px_text_h(fp, 0)) / 2, t, fp, 1, C_HEAD, C_SIDE, w - fp * 8);
        tool(IC_X, x + w - fp * 3, by + (bh - fp) / 2, fp, C_SIDE, HK_BTN, B_NOATT, "Don't send this file", 0);
    }
    px_round(x + fp, fy, w - fp * 2, fh, 8, C_FIELD, C_BG);
    if (shut) px_text(x + fp * 2, fy + (fh - px_text_h(fp, 0)) / 2, "You can't write in this channel.", fp, 0, C_MUTED, C_FIELD, w - fp * 4);
    else {
        hit(x + fp, fy, w - fp * 2, fh, HK_BTN, B_FIELD);
        if (!g_editing[0]) tool(IC_PLUS, x + fp * 2 - fp / 4, fy + fh - fp / 2 - lh + (lh - fp) / 2 - 1, fp + 2, C_FIELD, HK_BTN, B_ADD, "Send a file", 0);
        tool(IC_SMILE, x + w - fp * 5 / 2 - fp / 4, fy + fh - fp / 2 - lh + (lh - fp) / 2 - 1, fp + 2, C_FIELD, HK_BTN, B_EMOJI, "Emoji", 0);
        int ty = fy + fp / 2, th = px_text_h(fp, 0);
        if (!g_in[0]) {
            char h[110]; klog_snprintf(h, sizeof h, "Message %s%s", home && g_ctype == CH_DM ? "@" : g_cpar[0] || home ? "" : "#", g_cname);
            px_text(ix, ty + (lh - th) / 2, h, fp, 0, C_MUTED, C_FIELD, iw);
        }
        for (int i = first; i < first + rows; i++, ty += lh) {
            char b[500]; int k = 0;
            for (int j = g_els[i]; j < g_ele[i]; ) { uint32_t c; j += dc_u8(g_in + j, &c); k = dc_cp(b, k, sizeof b, c, 0); }
            b[k] = 0;
            px_text(ix, ty + (lh - th) / 2, b, fp, 0, C_TEXT, C_FIELD, 0);
            if (i == cl && !g_pan_focus) px_fill(ix + shown_w(g_in + g_els[i], g_cur - g_els[i], fp), ty + (lh - th) / 2, 2, th, C_TEXT);
        }
        int left = 2000 - (int)strlen(g_in);
        if (left < 200) { char t[16]; klog_snprintf(t, sizeof t, "%d", left); px_text(x + w - fp * 2 - px_text_w(t, sm, 1), fy + fh + 1, t, sm, 1, left < 0 ? C_RED : C_MUTED, C_BG, 0); }
    }
    /* the list for @, # and : */
    if (!shut && !g_pan_focus) ac_find(); else g_nac = 0;
    *top_y = y;
}
static void draw_ac(int x, int w, int top, int fp)
{
    int lh = fp + fp * 3 / 4, h = g_nac * lh + fp / 2, y = top - h - 4;
    if (!g_nac) return;
    px_round(x + fp, y, w - fp * 2, h, 6, C_RAIL, C_BG);
    for (int i = 0; i < g_nac; i++) {
        int yy = y + fp / 4 + i * lh; uint32_t bg = i == g_acsel ? C_SEL : C_RAIL;
        if (i == g_acsel) px_round(x + fp + 4, yy, w - fp * 2 - 8, lh, 4, bg, C_RAIL);
        int tx = x + fp * 2;
        if (g_ac[i].emo >= 0) { emo_draw(g_ac[i].emo, tx, yy + (lh - fp - 4) / 2, fp + 4, 0, 0, pxui_w(), pxui_h()); tx += fp * 2; }
        else if (g_ac[i].cid[0]) { host_emoji(g_ac[i].cid, "", tx, yy + (lh - fp - 4) / 2, fp + 4); tx += fp * 2; }
        px_text(tx, yy + (lh - px_text_h(fp, 0)) / 2, g_ac[i].text, fp, 0, C_TEXT, bg, w - fp * 5);
        hit(x + fp, yy, w - fp * 2, lh, HK_AC, i);
    }
}

static void draw_all(const pxui_in_t *in)
{
    int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px(), lh = fp + fp / 2, sm = fp * 9 / 10;
    int rail = fp * 4, side = fp * 15;
    if (W < rail + side + fp * 20) side = fp * 10;
    g_rail_w = rail; g_side_w = rail + side;
    g_inok = in && in->in; g_inx = in ? in->mx : 0; g_iny = in ? in->my : 0;
    g_nhits = 0; g_tip = 0;
    g_img_frame++;
    dc_clip(0, 0, W, H); hit_clip(0, 0, W, H);
    px_fill(0, 0, W, H, C_BG);
    draw_rail(rail, H, fp);
    draw_side(rail, side, H, fp);

    int home = at_home(), forum = is_forum(g_ctype);
    int mx = rail + side, mr = W;
    if (g_pan) { mr = W - fp * 21; if (mr - mx < fp * 24) mr = mx; }
    g_pan_x = g_pan ? mr : W;
    int mw = mr - mx;
    if (g_pan) draw_panel(mr, W, H, fp);
    if (mw < fp * 8) goto done;

    /* the header */
    {
        int x = mx + fp, right = mr - fp * 2, bs = fp + 2;
        #define TB(ic, b, tip, on) do { tool(ic, right - bs + fp / 2, fp - 1, bs, C_BG, HK_BTN, b, tip, on); right -= bs + fp; } while (0)
        if (g_csel[0]) {
            if (!home || g_ctype == CH_DM || g_ctype == CH_GROUP) TB(IC_FIND, B_SEARCH, "Search", g_pan == PAN_SEARCH);
            if (!forum) TB(IC_PIN, B_PINS, "Pinned messages", g_pan == PAN_PINS);
            if (!home && !forum && !is_voice(g_ctype)) TB(IC_THREAD, B_THREADS, "Threads", g_pan == PAN_THREADS);
        }
        #undef TB
        if (gw_live()) { px_round(right - fp, fp + 4, 8, 8, 4, C_GREEN, C_BG); if (over(right - fp - 4, fp, 16, 16)) { g_tip = "Live: messages arrive by themselves"; g_tipx = right - fp * 12; g_tipy = fp; } right -= fp * 3 / 2; }
        else { const char *t = g_gw_note[0] ? g_gw_note : "Going live..."; int tw = px_text_w(t, sm, 0); if (tw < mw / 3) { px_text(right - tw, fp + 2, t, sm, 0, C_MUTED, C_BG, 0); right -= tw + fp; } }
        if (g_cpar[0]) { dchan_t *p = chan_of(g_cpar); char t[80]; klog_snprintf(t, sizeof t, "#%s  >  ", p ? p->name : ""); x += px_text(x, fp, t, fp + 1, 0, C_MUTED, C_BG, mw / 3); }
        else if (is_voice(g_ctype)) { icon(IC_SPEAK, x, fp + 1, fp, C_MUTED, C_BG); x += fp * 3 / 2; }
        else x += px_text(x, fp, home ? (g_ctype == CH_GROUP ? "" : "@ ") : "# ", fp + 2, 1, C_MUTED, C_BG, 0);
        int room = right - x;
        if (room > fp * 3) {
            x += px_text(x, fp, g_cname, fp + 2, 1, C_HEAD, C_BG, g_status[0] ? room / 2 : room);
            if (g_status[0]) {                       /* red is for what went wrong, not for "Sending..." */
                int n = (int)strlen(g_status), going = g_status[n - 1] == '.' && n > 2 && g_status[n - 2] == '.';
                px_text(x + fp, fp + 2, g_status, sm, 0, going ? C_MUTED : C_RED, C_BG, right - x - fp);
            }
            else {
                dchan_t *c = chan_of(g_csel); char l[200];
                if (is_voice(g_ctype)) cpy(l, "This channel's chat. HavenDOS can't join voice yet", sizeof l);
                else if (c && c->topic) dc_line(c->topic, l, sizeof l);
                else l[0] = 0;
                if (l[0] && right - x > fp * 6) { px_fill(x + fp, fp, 1, fp + 4, C_SEL); px_text(x + fp * 2, fp + 2, l, sm, 0, C_MUTED, C_BG, right - x - fp * 3); }
            }
        }
    }
    px_fill(mx, fp * 3, mw, 1, C_RAIL);
    int top = fp * 3 + 1, ftop = H;
    if (forum) {
        dc_clip(mx, top, mr, H); hit_clip(mx, top, mr, H);
        if (!g_nth) px_text(mx + fp, top + fp, "No open posts here.", fp, 0, C_MUTED, C_BG, 0);
        draw_threads(mx + fp, top + fp / 2 - g_scroll, mw - fp * 2, H, fp, C_BG);
        int all = g_nth * (lh * 2 + fp / 2 + fp / 3) + fp;
        if (g_scroll > all - (H - top)) g_scroll = all > H - top ? all - (H - top) : 0;
        dc_clip(0, 0, W, H); hit_clip(0, 0, W, H);
        g_msg_top = top; g_msg_bot = H; g_top_near = 0; g_nac = 0;
        goto done;
    }
    draw_field(mx, mw, H, fp, &ftop);

    /* the messages, from the newest up; g_scroll pixels above the bottom */
    int typing = g_typ_until && !strcmp(g_typ_ch, g_csel);
    int bottom = ftop - lh, y;
    int total = 0;
    for (int i = 0; i < g_nm; i++) {
        dmsg_t *m = &g_m[i], *p = i ? &g_m[i - 1] : 0;
        int head = !p || strcmp(p->aid, m->aid) || m->reply || m->t - p->t > 420u || !same_day(p->t, m->t) || sys_text(p->type) || sys_text(m->type) || m->forwarded;
        int key = mw * 2 + head;
        if (m->mw != key) { m->mh = msg_draw(m, i, mx, 0, mw, fp, head, 0, C_BG, 0); m->mw = key; }
        total += m->mh + (!p || !same_day(p->t, m->t) ? lh + fp / 2 : 0);
    }
    int room = bottom - top, most = total > room ? total - room + fp : 0;
    /* new ones below while older ones are read: what is read stays put */
    static char last_ch[24], last_id[24];
    if (g_scroll > fp && g_nm && !strcmp(last_ch, g_csel) && strcmp(last_id, g_m[g_nm - 1].id))
        for (int i = g_nm - 1, add = 0; i >= 0; add += g_m[i].mh, i--) if (!strcmp(g_m[i].id, last_id)) { g_scroll += add; break; }
    cpy(last_ch, g_csel, sizeof last_ch); cpy(last_id, g_nm ? g_m[g_nm - 1].id : "", sizeof last_id);
    if (g_jump) {
        int up = 0; g_jump = 0;
        for (int i = g_nm - 1; i >= 0; i--) {
            if (!strcmp(g_m[i].id, g_hot)) { g_scroll = up - (room - g_m[i].mh) / 2; break; }
            up += g_m[i].mh + (!i || !same_day(g_m[i - 1].t, g_m[i].t) ? lh + fp / 2 : 0);
        }
    }
    if (g_scroll > most) g_scroll = most;
    if (g_scroll < 0) g_scroll = 0;
    g_top_near = g_nm && g_more && g_scroll > most - room / 2;
    g_msg_top = top; g_msg_bot = bottom;
    dc_clip(mx, top, mr, bottom); hit_clip(mx, top, mr, bottom);
    y = bottom + g_scroll;
    int ht = -1, hty = 0;                           /* the message pointed at, for its buttons */
    for (int i = g_nm - 1; i >= 0 && y > top; i--) {
        dmsg_t *m = &g_m[i], *p = i ? &g_m[i - 1] : 0;
        y -= m->mh;
        if (y < bottom) {
            int hov = over(mx, y < top ? top : y, mw, (y + m->mh > bottom ? bottom : y + m->mh) - (y < top ? top : y));
            int lit = !strcmp(m->id, g_hot) && g_hot_until;
            uint32_t bg = lit ? 0x3c3f58u : m->pinged ? (hov ? 0x45403bu : 0x444037u) : hov ? C_HOVER : C_BG;
            if (bg != C_BG) px_fill(mx, y, mw, m->mh, bg);
            if (m->pinged && !lit) px_fill(mx, y, 3, m->mh, 0xf0b232u);
            hit(mx, y, mw, m->mh, HK_MSG, i);
            msg_draw(m, i, mx, y, mw, fp, m->mw & 1, 0, bg, 1);
            if (hov) { ht = i; hty = y; }
        }
        if (!p || !same_day(p->t, m->t)) {
            y -= lh + fp / 2;
            if (y < bottom && y + lh > top) {
                char t[60]; dc_date_t d; dc_date(m->t, tz(), &d);
                klog_snprintf(t, sizeof t, "%s %d %s %d", dc_days[d.wd], d.d, dc_months[d.mo - 1], d.y);
                int s2 = fp * 4 / 5, tw = px_text_w(t, s2, 1), yy = y + lh / 2 + fp / 4;
                px_fill(mx + fp, yy, mw - fp * 2, 1, 0x3f4147u);
                px_fill(mx + (mw - tw) / 2 - fp / 2, yy - 1, tw + fp, 3, C_BG);
                px_text(mx + (mw - tw) / 2, yy - px_text_h(s2, 1) / 2, t, s2, 1, C_MUTED, C_BG, 0);
            }
        }
    }
    if (ht >= 0 && !g_nac) {                        /* react, reply, change, more */
        dmsg_t *m = &g_m[ht]; int n = sys_text(m->type) ? 1 : 3, bs = fp, st = bs + fp * 3 / 4, bw = n * st + fp / 2, bx = mr - fp - bw, by = hty - fp / 2;
        if (by < top + 2) by = top + 2;
        px_round(bx - 1, by - 1, bw + 2, bs + fp * 3 / 4 + 2, 5, C_RAIL, C_BG); px_round(bx, by, bw, bs + fp * 3 / 4, 5, C_BG, C_RAIL);
        int tx = bx + fp / 2, ty = by + fp * 3 / 8;
        if (n == 3) { tool(IC_SMILE, tx, ty, bs, C_BG, HK_TOOL, ht * 4, "Add a reaction", 0); tx += st;
                      tool(m->mine ? IC_PEN : IC_REPLY, tx, ty, bs, C_BG, HK_TOOL, ht * 4 + 1, m->mine ? "Change" : "Reply", 0); tx += st; }
        tool(IC_MORE, tx, ty, bs, C_BG, HK_TOOL, ht * 4 + 2, "More", 0);
    }
    dc_clip(0, 0, W, H); hit_clip(0, 0, W, H);
    if (most) {                                      /* where in the messages */
        int bh = room * room / (total + 1); if (bh < fp) bh = fp;
        px_round(mr - 7, top + (room - bh) * (most - g_scroll) / most, 5, bh, 2, 0x1a1b1eu, C_BG);
    }
    if (!g_nm) px_text(mx + fp, top + fp, g_csel[0] ? "No messages here yet." : home ? "Pick a friend to talk to." : "", fp, 0, C_MUTED, C_BG, 0);
    /* v0.9.15.3: who is typing, in the gap above the field */
    if (typing) { char tl[80]; klog_snprintf(tl, sizeof tl, "%s is typing...", g_typ_name); px_text(mx + fp, bottom + (lh - px_text_h(fp * 4 / 5, 1)) / 2, tl, fp * 4 / 5, 1, C_TEXT, C_BG, mw - fp * 2); }
    if (g_detached || g_scroll > room * 2) {
        const char *t = g_detached ? "You are reading older messages. Go to the newest" : "Go to the newest"; int tw = px_text_w(t, fp, 1) + fp * 2, x = mx + (mw - tw) / 2, yy = bottom - lh - fp;
        px_round(x, yy, tw, lh + fp / 3, 8, C_BLURP, C_BG); px_text(x + fp, yy + (lh + fp / 3 - px_text_h(fp, 1)) / 2, t, fp, 1, 0xffffffu, C_BLURP, 0);
        hit(x, yy, tw, lh + fp / 3, HK_BTN, B_NOW);
    }
    draw_ac(mx, mw, ftop, fp);
done:
    /* a server's name beside its icon while pointed at */
    if (g_hover_tip >= 0 && g_hover_tip < g_ng) {
        int i = g_hover_tip, s = rail - fp;
        int yy = fp / 2 + (i + g_user) * (s + fp / 2) + (g_user ? fp / 2 : 0) - g_rail_off;
        pxui_tooltip(rail + 4, yy + s / 2 - fp, g_g[i].name);
    }
    if (g_said_until) {
        int tw = px_text_w(g_said, fp, 0), room = W - fp * 6; if (tw > room) tw = room;
        int x = (W - tw) / 2 - fp, yy = H - fp * 8;
        px_round(x - 1, yy - 1, tw + fp * 2 + 2, lh + fp + 2, 9, C_SEL, C_BG); px_round(x, yy, tw + fp * 2, lh + fp, 8, 0x111214u, C_SEL);
        px_text(x + fp, yy + (lh + fp - px_text_h(fp, 0)) / 2, g_said, fp, 0, C_HEAD, 0x111214u, tw + 2);
    }
    if (g_tip) pxui_tooltip(g_tipx, g_tipy > fp * 3 ? g_tipy - fp * 2 : g_tipy + fp * 2, g_tip);
    g_hover_tip = -1;
}

/* one frame on screen with "what" in the status, before something slow */
static void busy(const char *what)
{
    cpy(g_status, what, sizeof g_status);
    if (pxui_begin()) { draw_all(0); pxui_present(); pxui_end(); }
}
static void uploading(void)
{
    uint32_t n = http_body_sent, all = (uint32_t)g_attach_size;
    char t[80]; klog_snprintf(t, sizeof t, "Sending the file: %u %%", all ? (n > all ? all : n) / (all / 100u + 1u) : 0u);
    busy(t);
    gw_tick();                                       /* its heartbeat must go on */
}

/* ── choosing an emoji ─────────────────────────────────────────────────
 * 1: o has what to put in a message (":smile:"), id and name what a
 * reaction needs (id "" for the usual ones, name then the emoji itself). */
static void recent_put(const char *nm)
{
    char n[400]; cpy(n, nm, sizeof n); int l = (int)strlen(nm), k = 1;
    for (const char *p = g_recent; *p && k < 18; k++) {
        int j = 0; while (p[j] && p[j] != ',') j++;
        if (!(j == l && !strncmp(p, nm, (size_t)l)) && (int)strlen(n) + j < 380) { strcat(n, ","); strncat(n, p, (uint32_t)j); }
        p += j; if (*p == ',') p++;
    }
    cpy(g_recent, n, sizeof g_recent);
}
static int pick_emoji(int px, int py, char *o, int cap, char *id, char *name)
{
    static int16_t list[2400]; static const char *const cat[] = { "Used last", "This server", "Smileys", "People", "Nature", "Food", "Travel", "Activities", "Objects", "Symbols", "Flags" };
    static const char *const face[] = { "clock3", "house", "grinning", "wave", "dog", "hamburger", "car", "soccer", "bulb", "heart", "checkered_flag" };
    int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px(), es = fp * 3 / 2, cs = es + fp / 2, cols = 9, rows = 7;
    int w = cols * cs + fp * 2, h = fp * 3 + rows * cs + cs + fp * 2 + fp, x = px, y = py - h, off = 0, sel = -1, was = px_canvas_active();
    char q[40] = ""; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if (!was && !pxui_begin()) return 0;
    if (x + w > W) x = W - w - 4;
    if (x < 0) x = 0;
    if (y < 4) y = py + fp;
    if (y + h > H) y = H - h - 4;
    if (y < 0) y = 0;
    int r = 0, first = 1, start[12];
    while (!r) {
        /* the list: -1 a heading's rest of the row, 20000+k this server's, else the emoji */
        int n = 0, ql = (int)strlen(q); for (char *c = q; *c; c++) *c = low(*c);
        for (int c = 0; c < 11; c++) {
            int n0 = n; start[c] = n;
            if (ql && c == 0) continue;
            if (c == 0) for (const char *p = g_recent; *p; ) { int j = 0; while (p[j] && p[j] != ',') j++; int e = emo_by_name(p, j); if (e >= 0) list[n++] = (int16_t)e; p += j; if (*p == ',') p++; }
            else if (c == 1) { for (int i = 0; i < g_nge; i++) if (!ql || strstr(g_ge[i].name, q)) list[n++] = (int16_t)(20000 + i); }
            else if (ql) {                            /* the names that begin with it come first */
                if (c < 4) for (int i = 0; i < emo_count() && n < 2380; i++) if (emo_like(i, q, ql) == (c == 2 ? 2 : 1)) list[n++] = (int16_t)i;
            } else for (int i = 0; i < emo_count() && n < 2380; i++) if (emo_cat(i) == c - 2) list[n++] = (int16_t)i;
            if (!ql && n > n0) while (n % cols) list[n++] = -1;
        }
        int nrow = (n + cols - 1) / cols, gy = y + fp * 3 + fp / 2;
        if (off > nrow - rows) off = nrow - rows;
        if (off < 0) off = 0;
        if (sel >= n) sel = n - 1;
        dc_clip(0, 0, W, H);
        px_round(x - 1, y - 1, w + 2, h + 2, 8, 0x111214u, C_BG); px_round(x, y, w, h, 8, C_SIDE, 0x111214u);
        px_round(x + fp, y + fp / 2, w - fp * 2, fp * 2, 5, C_RAIL, C_SIDE);
        int tw = q[0] ? px_text(x + fp * 3 / 2, y + fp / 2 + (fp * 2 - px_text_h(fp, 0)) / 2, q, fp, 0, C_TEXT, C_RAIL, 0) : (px_text(x + fp * 3 / 2, y + fp / 2 + (fp * 2 - px_text_h(fp, 0)) / 2, "Find an emoji", fp, 0, C_MUTED, C_RAIL, 0), 0);
        px_fill(x + fp * 3 / 2 + tw, y + fp / 2 + (fp * 2 - px_text_h(fp, 0)) / 2, 2, px_text_h(fp, 0), C_TEXT);
        int hot = -1;
        for (int i = off * cols; i < n && i < (off + rows) * cols; i++) {
            int cx = x + fp + (i % cols) * cs, cy = gy + (i / cols - off) * cs;
            if (list[i] == -1) continue;
            if (in.in && in.mx >= cx && in.mx < cx + cs && in.my >= cy && in.my < cy + cs) hot = i;
            uint32_t bg = i == hot || (hot < 0 && i == sel) ? C_SEL : C_SIDE;
            if (bg != C_SIDE) px_round(cx, cy, cs, cs, 5, bg, C_SIDE);
            if (list[i] >= 20000) host_emoji(g_ge[list[i] - 20000].id, "", cx + fp / 4, cy + fp / 4, es);
            else emo_draw(list[i], cx + fp / 4, cy + fp / 4, es, 0, 0, W, H);
        }
        if (!n) px_text(x + fp, gy + fp, "No emoji by that name.", fp, 0, C_MUTED, C_SIDE, 0);
        /* which one it is */
        int now = hot >= 0 ? hot : sel; char nm[60] = "";
        if (now >= 0 && now < n && list[now] != -1) { char b[48]; if (list[now] >= 20000) cpy(b, g_ge[list[now] - 20000].name, sizeof b); else emo_name(list[now], b, sizeof b); klog_snprintf(nm, sizeof nm, ":%s:", b); }
        px_text(x + fp, y + h - fp - fp / 2, nm, fp * 4 / 5, 1, C_TEXT, C_SIDE, w - fp * 2);
        /* the groups */
        int tcs = (w - fp) / 11, ty = gy + rows * cs + fp / 4, tb = -1;
        px_fill(x, ty - 2, w, 1, C_RAIL);
        for (int c = 0; c < 11; c++) {
            int tx = x + fp / 2 + c * tcs; int have = !ql && (c < 10 ? start[c + 1] : n) > start[c];
            if (have && in.in && in.mx >= tx && in.mx < tx + tcs && in.my >= ty && in.my < ty + cs - 2) { tb = c; px_round(tx, ty, tcs, cs - 2, 5, C_SEL, C_SIDE); }
            if (have) emo_draw(emo_by_name(face[c], (int)strlen(face[c])), tx + (tcs - fp - 2) / 2, ty + (cs - fp - 4) / 2, fp + 2, 0, 0, W, H);
        }
        if (tb >= 0) px_text(x + fp, y + h - fp - fp / 2, cat[tb], fp * 4 / 5, 1, C_TEXT, C_SIDE, 0);
        /* where in the list */
        if (nrow > rows) { int bh = rows * cs * rows / nrow; if (bh < 10) bh = 10; px_round(x + w - fp / 2 - 2, gy + (rows * cs - bh) * off / (nrow - rows), 4, bh, 2, 0x111214u, C_SIDE); }
        pxui_present_rect((prect_t){ x - 1, y - 1, w + 2, h + 2 });
        uint32_t news = g_img_news; pxui_end();
        img_pump();
        do pxui_wait_max(&in, 60); while (in.key < 0 && !in.pressed && !in.released && !in.wheel && !in.in && news == g_img_news);
        pxui_begin();
        g_img_frame++;
        if (in.key == 27) break;
        if (in.wheel) off -= in.wheel;
        if (in.key == KEY_RIGHT) { do sel++; while (sel < n && list[sel] == -1); if (sel >= n) sel = n - 1; }
        if (in.key == KEY_LEFT) { if (sel > 0) do sel--; while (sel > 0 && list[sel] == -1); }
        if (in.key == KEY_DOWN) sel = sel < 0 ? 0 : sel + cols < n ? sel + cols : sel;
        if (in.key == KEY_UP && sel >= cols) sel -= cols;
        if (in.key == KEY_PGDN) off += rows;
        if (in.key == KEY_PGUP) off -= rows;
        if (in.key == KEY_DOWN || in.key == KEY_UP || in.key == KEY_LEFT || in.key == KEY_RIGHT) { if (sel >= 0 && sel / cols < off) off = sel / cols; if (sel / cols >= off + rows) off = sel / cols - rows + 1; }
        if (in.key == '\b' && ql) { q[ql - 1] = 0; off = 0; sel = -1; }
        if (in.key > 32 && in.key < 127 && ql < 30) { q[ql] = (char)in.key; q[ql + 1] = 0; off = 0; sel = 0; }
        if (in.pressed) {
            first = 0;
            if (in.mx < x || in.my < y || in.mx >= x + w || in.my >= y + h) break;
            if (tb >= 0) off = start[tb] / cols;
        }
        int take = -1;
        if (in.pressed && hot >= 0) take = hot;
        if ((in.key == '\n' || in.key == '\r') && n) take = sel >= 0 ? sel : 0;
        if (take >= 0 && list[take] != -1) {
            char b[48];
            if (list[take] >= 20000) { dcemo_t *e = &g_ge[list[take] - 20000]; cpy(id, e->id, 24); cpy(name, e->name, 44); cpy(b, e->name, sizeof b); }
            else { id[0] = 0; char u[44]; emo_utf8(list[take], u); cpy(name, u, 44); emo_name(list[take], b, sizeof b); recent_put(b); cfg_store(); }
            klog_snprintf(o, cap, ":%s: ", b);
            r = 1;
        }
    }
    (void)first;
    if (!was) pxui_end();
    return r;
}

/* ── a person ── */
static void show_person(uint64_t uid, const char *name0, const char *av0)
{
    char id[24], path[120], nm[40], user[40] = "", av[40], pron[40] = ""; char *bio = 0; int mutual = -1, bot = 0;
    { int k = 24; uint64_t v = uid; char d[24]; d[--k] = 0; do { d[--k] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v); cpy(id, d + k, sizeof id); }
    cpy(nm, name0 ? name0 : "Someone", sizeof nm); cpy(av, av0 ? av0 : "", sizeof av);
    klog_snprintf(path, sizeof path, g_user ? "/users/%s/profile?with_mutual_guilds=true" : "/users/%s", id);
    int st = api("GET", path, 0);
    if (st == 200) {
        const char *u = field(g_buf, "user"), *p = field(g_buf, "user_profile"), *v;
        if (!u || *u != '{') u = g_buf;
        user_name(u, nm, sizeof nm); fstr(u, "username", user, sizeof user); fstr(u, "avatar", av, sizeof av); bot = fbool(u, "bot");
        if (p && *p == '{') { bio = dup_str(field(p, "bio")); fstr(p, "pronouns", pron, sizeof pron); }
        if (!bio) bio = dup_str(field(u, "bio"));
        if ((v = field(g_buf, "mutual_guilds")) != 0 && *(v = ws(v)) == '[') { mutual = 0; for (v = ws(v + 1); *v == '{'; ) { mutual++; v = ws(skip_val(v)); if (*v == ',') v = ws(v + 1); } }
    }
    int was = px_canvas_active(), r = 0; if (!was && !pxui_begin()) { kfree(bio); return; }
    int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px(), lh = fp + fp / 2, w = fp * 24, x = (W - w) / 2;
    const rt_host_t *hc = host(0x232428u, C_TEXT, 0, H); rt_host_t *ho = (rt_host_t *)hc;
    ho->hit = 0;
    int bh = bio ? rt_text(ho, bio, (int)strlen(bio), 0, 0, w - fp * 3, fp, 0) : 0, room = H - fp * 18;
    if (bh > room) bh = room;
    int h = fp * 6 + lh * 5 + (bio ? bh + lh + fp : 0) + fp * 4, y = (H - h) / 2; if (y < 2) y = 2;
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    int mine = uid == dc_id(g_me), first = 1;
    while (!r) {
        dc_clip(0, 0, W, H);
        px_round(x - 1, y - 1, w + 2, h + 2, 10, 0x111214u, C_BG); px_round(x, y, w, h, 10, 0x232428u, 0x111214u);
        px_round(x, y, w, fp * 5, 10, name_colour(id), 0x111214u); px_fill(x, y + fp * 4, w, fp + 1, name_colour(id));
        int az = fp * 5, ax = x + fp * 3 / 2, ay = y + fp * 5 / 2;
        px_round(ax - 4, ay - 4, az + 8, az + 8, (az + 8) / 2, 0x232428u, 0x232428u);
        avatar(ax, ay, az, id, av, nm, 0x232428u);
        if (pres_of(id) || mine) { int dz = fp * 5 / 4; px_round(ax + az - dz - 1, ay + az - dz - 1, dz + 4, dz + 4, dz / 2 + 2, 0x232428u, 0x232428u); px_round(ax + az - dz + 1, ay + az - dz + 1, dz, dz, dz / 2, mine ? status_colour(g_my_status) : pres_colour(pres_of(id)), 0x232428u); }
        int yy = ay + az + fp / 2, tx = x + fp * 3 / 2, tw = w - fp * 3; char t[120];
        px_text(tx, yy, nm, fp * 5 / 4, 1, C_HEAD, 0x232428u, tw); yy += lh + fp / 4;
        klog_snprintf(t, sizeof t, "%s%s%s%s", user, pron[0] ? "  -  " : "", pron, bot ? "  -  a bot" : "");
        px_text(tx, yy, t, fp, 0, C_TEXT, 0x232428u, tw); yy += lh;
        if (bio) {
            yy += fp / 2; px_text(tx, yy, "ABOUT ME", fp * 4 / 5, 1, C_MUTED, 0x232428u, 0); yy += lh;
            ho = (rt_host_t *)host(0x232428u, C_TEXT, yy, yy + bh); ho->hit = 0; dc_clip(tx, yy, tx + tw, yy + bh);
            rt_text(ho, bio, (int)strlen(bio), tx, yy, tw, fp, 1); dc_clip(0, 0, W, H); yy += bh + fp / 2;
        }
        dc_date_t d; dc_date(dc_id_unix(uid), tz(), &d);
        klog_snprintf(t, sizeof t, "On Discord since %d %s %d", d.d, dc_months[d.mo - 1], d.y); px_text(tx, yy, t, fp, 0, C_MUTED, 0x232428u, tw); yy += lh;
        if (mutual > 0) { klog_snprintf(t, sizeof t, mutual == 1 ? "%d server in common" : "%d servers in common", mutual); px_text(tx, yy, t, fp, 0, C_MUTED, 0x232428u, tw); }
        int bw = fp * 8, by = y + h - fp * 3; prect_t b1 = { x + w - fp - bw, by, bw, fp * 2 + fp / 4 }, b2 = { x + w - fp * 2 - bw * 2, by, bw, fp * 2 + fp / 4 };
        if (pxui_button(b1, "Close", 0, 1, first ? 0 : &in)) r = 1;
        if (g_user && !mine && !bot && pxui_button(b2, "Message", 1, 1, first ? 0 : &in)) r = 2;
        pxui_present_rect((prect_t){ x - 1, y - 1, w + 2, h + 2 });
        if (r) break;
        uint32_t news = g_img_news; pxui_end(); img_pump();
        do pxui_wait_max(&in, 60); while (in.key < 0 && !in.pressed && !in.released && !in.in && news == g_img_news);
        pxui_begin(); g_img_frame++;
        if (in.pressed) { first = 0; if (in.mx < x || in.my < y || in.mx >= x + w || in.my >= y + h) r = 1; }
        if (in.key == 27 || in.key == '\n' || in.key == '\r') r = 1;
    }
    if (!was) pxui_end();
    kfree(bio);
    if (r == 2) { busy("Opening the chat..."); if (open_dm(id) == 0) { open_chan(g_csel, 0, 0); cfg_store(); g_side_off = 0; } }
}

/* ── a picture, as large as the window ── */
static void show_picture(const datt_t *a0)
{
    datt_t a = *a0; char u[640]; int w, h, r = 0;
    a.url = dup(a0->url); a.src = a0->src ? dup(a0->src) : 0;        /* the message may go meanwhile */
    if (!a.url || !pxui_begin()) { att_free(&a); return; }
    int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px();
    pic_fit(&a, W - fp * 2 > 1280 ? 1280 : W - fp * 2, H - fp * 6 > 1000 ? 1000 : H - fp * 6, &w, &h);
    pic_url(&a, w, h, u, sizeof u);
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    int first = 1;
    while (!r) {
        dc_clip(0, 0, W, H); px_fill(0, 0, W, H, 0x111214u);
        dimg_t *e = img_get(u);
        int x = (W - w) / 2, y = (H - fp * 4 - h) / 2;
        if (!img_draw(e, x, y, w, h, 0)) { const char *t = e && e->st == IM_FAIL ? "The picture would not load" : "Loading the picture..."; px_text((W - px_text_w(t, fp, 0)) / 2, H / 2 - fp * 3, t, fp, 0, C_MUTED, 0x111214u, 0); }
        prect_t b1 = { W / 2 + fp / 2, H - fp * 3 - fp / 2, fp * 8, fp * 5 / 2 }, b2 = { W / 2 - fp / 2 - fp * 8, H - fp * 3 - fp / 2, fp * 8, fp * 5 / 2 };
        if (pxui_button(b1, "Close", 0, 1, first ? 0 : &in)) r = 1;
        if (pxui_button(b2, "Save", 1, 1, first ? 0 : &in)) r = 2;
        pxui_present();
        if (r) break;
        uint32_t news = g_img_news; pxui_end(); img_pump();
        do pxui_wait_max(&in, 60); while (in.key < 0 && !in.pressed && !in.released && !in.in && news == g_img_news);
        pxui_begin(); g_img_frame++;
        if (in.pressed) { first = 0; if (in.my < H - fp * 4) r = 1; }
        if (in.key == 27 || in.key == '\n' || in.key == '\r') r = 1;
    }
    if (r == 2) { draw_all(0); save_file(&a); }
    pxui_end();
    att_free(&a);
}
