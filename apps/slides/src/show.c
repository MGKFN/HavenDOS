/* show.c -- the presentation, over the whole screen. */
#include "deck.h"
#include "../../writer/src/ui.h"
#include "show.h"
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t *px; int w, h, of; uint32_t rev; } pic_t;      /* a slide as the screen shows it */
static void make(pic_t *p, deck_t *d, int k)
{
    if (p->px && p->w == V.w && p->h == V.h && p->of == k && p->rev == d->s[k]->rev) return;
    if (!p->px || p->w != V.w || p->h != V.h) { free(p->px); p->px = malloc((size_t)V.w * (size_t)V.h * 4); p->w = V.w; p->h = V.h; }
    p->of = -1;
    if (!p->px) return;
    memset(p->px, 0, (size_t)V.w * (size_t)V.h * 4);
    out_t o; memset(&o, 0, sizeof o);
    o.v = (view_t){ p->px, V.w, V.h, 0, 0, V.w, V.h };
    o.z = (double)V.w / d->w;
    if (d->h * o.z > V.h) o.z = (double)V.h / d->h;
    paint_slide(&o, d, d->s[k], k + 1, (V.w - d->w * o.z) / 2, (V.h - d->h * o.z) / 2, -2);
    p->of = k; p->rev = d->s[k]->rev;
}
static int next_of(deck_t *d, int k, int dir) { for (k += dir; k >= 0 && k < d->n; k += dir) if (!d->s[k]->hidden) return k; return -1; }
static void plain(uint32_t c) { for (int i = 0; i < V.w * V.h; i++) V.px[i] = c; }
static void row(int y, int x, const uint32_t *from, int fx, int n)
{
    if (x < 0) { fx -= x; n += x; x = 0; }
    if (x + n > V.w) n = V.w - x;
    if (n > 0) memcpy(V.px + (size_t)y * (size_t)V.w + x, from + (size_t)y * (size_t)V.w + fx, (size_t)n * 4);
}
static void mixed(const pic_t *a, const pic_t *b, int t, double p)     /* between two slides: p from 0 to 1 */
{
    int n = V.w * V.h, at;
    if (!a->px || !b->px || a->w != V.w || a->h != V.h) return;
    p = p * p * (3 - 2 * p);
    if (t == TR_FADE) {
        uint32_t k = (uint32_t)(p * 256);
        for (int i = 0; i < n; i++) { uint32_t u = a->px[i], v = b->px[i]; V.px[i] = (((u & 0xFF00FF) * (256 - k) + (v & 0xFF00FF) * k) >> 8 & 0xFF00FF) | (((u & 0xFF00) * (256 - k) + (v & 0xFF00) * k) >> 8 & 0xFF00); }
        return;
    }
    at = V.w - (int)(p * V.w);
    for (int y = 0; y < V.h; y++) {
        if (t == TR_PUSH) row(y, at - V.w, a->px, 0, V.w); else row(y, 0, a->px, 0, V.w);
        if (t == TR_WIPE) row(y, at, b->px, at, V.w - at); else row(y, at, b->px, 0, V.w - at);
    }
}
int show_run(deck_t *d, int from)
{
    pic_t p[2];
    int cur = from, was = -1, on = 0, blank = 0, end = 0, num = 0, mx = -1, my = -1, open = 1, fresh = 1;
    uint32_t began = 0, moved = hv_ms();
    memset(p, 0, sizeof p); p[0].of = p[1].of = -1;
    if (d->s[cur]->hidden) { int k = next_of(d, cur, 1); cur = k >= 0 ? k : cur; }
    hv_fullscreen(1);
    while (1) {
        int moving = began != 0;
        if (!ui_frame(moving ? 2 : 250)) { open = 0; break; }
        int go = 0, k = U.key;
        if (fresh) { fresh = 0; k = -1; U.pressed = U.right = 0; }              /* the key or the click that began it */
        if (U.mx != mx || U.my != my) { if (mx >= 0) moved = hv_ms(); mx = U.mx; my = U.my; }
        hv_pointer(hv_ms() - moved < 2500 && moved ? HV_PTR_ARROW : HV_PTR_HIDDEN);
        if (k == 27) break;
        if (k >= '0' && k <= '9') { num = num * 10 + k - '0'; if (num > 9999) num = 0; }
        else if ((k == 10 || k == 13) && num) { if (num <= d->n) { was = cur; on ^= 1; cur = num - 1; end = 0; began = hv_ms(); if (was == cur) began = 0; } num = 0; blank = 0; k = -1; }
        else if (k >= 0) num = 0;
        if (k == 'b' || k == 'B' || k == '.') blank = blank == 1 ? 0 : 1;
        else if (k == 'w' || k == 'W' || k == ',') blank = blank == 2 ? 0 : 2;
        else if (k == ' ' || k == 10 || k == 13 || k == HV_KEY_RIGHT || k == HV_KEY_DOWN || k == HV_KEY_PGDN || k == 'n' || k == 'N' || U.pressed || U.wheel < 0) go = 1;
        else if (k == 8 || k == HV_KEY_LEFT || k == HV_KEY_UP || k == HV_KEY_PGUP || k == 'p' || k == 'P' || U.right || U.wheel > 0) go = -1;
        else if (k == HV_KEY_HOME || k == HV_KEY_END) { int t = k == HV_KEY_HOME ? next_of(d, -1, 1) : next_of(d, d->n, -1); if (t >= 0 && t != cur) { was = cur; on ^= 1; cur = t; began = hv_ms(); } end = blank = 0; }
        if (go && blank) { blank = 0; go = 0; }
        if (go) {
            if (end) { if (go > 0) break; end = 0; }
            else {
                int t = next_of(d, cur, go);
                if (t < 0) { if (go > 0) end = 1; }
                else { was = cur; on ^= 1; cur = t; began = hv_ms(); if (go < 0) began = 0; }
            }
        }
        make(&p[on], d, cur);
        if (began && was >= 0) make(&p[!on], d, was);
        int tr = d->s[cur]->trans;
        if (tr == TR_OTHER) tr = TR_FADE;                 /* one that Slides doesn't know */
        double at = began ? (hv_ms() - began) / (tr == TR_FADE ? 450.0 : 550.0) : 1;
        if (tr == TR_NONE || at >= 1 || end) { began = 0; at = 1; }
        if (blank) plain(blank == 1 ? 0 : 0xFFFFFF);
        else if (end) {
            plain(0);
            hv_text_center(0, V.h / 3, V.w, "That was the last slide.", T.size + 6, 0, 0xB9C2D4, 0);
            hv_text_center(0, V.h / 3 + SZ(34), V.w, "Click or press Esc to go back.", 0, 0, 0x7A8496, 0);
        } else if (at < 1) mixed(&p[!on], &p[on], tr, at);
        else if (p[on].px && p[on].of >= 0) memcpy(V.px, p[on].px, (size_t)V.w * (size_t)V.h * 4);
        else plain(0);
        if (!began && !end) {                              /* the next one is ready before it is asked for */
            int t = next_of(d, cur, 1);
            if (t >= 0 && p[!on].of != t) make(&p[!on], d, t);
        }
        d->cur = cur;
    }
    free(p[0].px); free(p[1].px);
    hv_pointer(HV_PTR_ARROW);
    hv_fullscreen(0);
    return open;
}
