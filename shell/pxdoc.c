/* ================================================================
   shell/pxdoc.c -- the User Guide, the Manual, Terms and Privacy in
   the 0.9.19 look (v0.9.19.5). See include/pxdoc.h. The words come from
   where they always did: shell/guide.c, shell/cmddb.c, shell/legal.c.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "wm.h"
#include "pxui.h"
#include "pxgx.h"
#include "pxstage.h"
#include "pxdoc.h"

extern int chrome_take_close(void);

static int line_len(const char *t){ int n = 0; while (t[n] && t[n] != '\n') n++; return n; }

int md_draw(const char *t, int x, int y, int w, int fp, uint32_t bg, int draw)
{
    const pxui_theme_t *th = pxui_theme();
    int y0 = y, lh = px_text_h(fp, 0) + 4, first = 1;
    static char para[2048];
    while (*t) {
        int n = line_len(t);
        if (!n) { y += lh / 2; t++; continue; }
        if (t[0] == '#') {
            const char *h = t + 1; int k = n - 1;
            while (k && *h == ' ') { h++; k--; }
            if (k > 200) k = 200;
            memcpy(para, h, (size_t)k); para[k] = 0;
            if (!first) y += lh / 3;
            if (draw) px_text(x, y, para, fp + 4, 1, th->text, bg, w);
            y += px_text_h(fp + 4, 1) + 6;
            t += n; if (*t) t++;
        } else if (t[0] == '>' && t[1] == ' ') {
            /* a run of commands: the names in one column */
            int col = 0; const char *p = t;
            while (p[0] == '>' && p[1] == ' ') {
                int c = 2; while (p[c] && p[c] != '\t' && p[c] != '\n') c++;
                if ((c - 2) * px_mono_w(fp) > col) col = (c - 2) * px_mono_w(fp);
                p += line_len(p); if (*p) p++;
            }
            int wide = col > w * 55 / 100;             /* then what it does goes under it */
            while (t[0] == '>' && t[1] == ' ') {
                int c = 2; while (t[c] && t[c] != '\t' && t[c] != '\n') c++;
                int nn = line_len(t), dn = t[c] == '\t' ? nn - c - 1 : 0;
                int cw = (c - 2) * px_mono_w(fp) + fp, mh = px_mono_h(fp) + 4;
                if (draw) {
                    px_round(x, y, cw < w ? cw : w, mh, 5, th->raised, bg);
                    int fit = (w - fp) / px_mono_w(fp);
                    px_mono(x + fp / 2, y + 2, t + 2, c - 2 < fit ? c - 2 : fit, fp, th->text, th->raised);
                }
                if (dn > 0) {
                    if (dn > 1023) dn = 1023;
                    memcpy(para, t + c + 1, (size_t)dn); para[dn] = 0;
                    int dx = wide ? fp : col + fp * 2, dy = wide ? y + mh + 2 : y + (mh - px_text_h(fp, 0)) / 2;
                    int dh = stage_wrap(x + dx, dy, w - dx, para, fp, th->muted, bg, draw);
                    int e = dy + dh > y + mh ? dy + dh : y + mh;
                    y = e + 5;
                } else y += mh + 5;
                t += nn; if (*t) t++;
            }
            y += 3;
        } else if (t[0] == '-' && t[1] == ' ') {
            int k = n - 2; if (k > 2000) k = 2000;
            memcpy(para, t + 2, (size_t)k); para[k] = 0;
            t += n; if (*t) t++;
            if (draw) px_round(x + fp / 2, y + px_text_h(fp, 0) / 2 - 1, 5, 5, 2, th->accent, bg);
            y += stage_wrap(x + fp + 8, y, w - fp - 8, para, fp, th->text, bg, draw) + 3;
        } else {
            int k = 0;
            while (n && t[0] != '#' && !(t[0] == '-' && t[1] == ' ') && !(t[0] == '>' && t[1] == ' ')) {
                if (k && k < 2046) para[k++] = ' ';
                for (int i = 0; i < n && k < 2046; i++) para[k++] = t[i];
                t += n; if (*t) t++;
                n = line_len(t);
            }
            para[k] = 0;
            y += stage_wrap(x, y, w, para, fp, th->text, bg, draw) + 3;
        }
        first = 0;
    }
    return y - y0;
}

static int has(const char *s, const char *q)          /* q in s, any case */
{
    if (!q[0]) return 1;
    for (; *s; s++) {
        int i = 0;
        while (q[i] && s[i]) {
            char a = s[i], b = q[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
            i++;
        }
        if (!q[i]) return 1;
    }
    return 0;
}

#define RD_MAX 260
int px_reader(const char *title, const char *const *names, const uint8_t *head, int n,
              int start, const char *(*text)(int i), int search)
{
    if (!pxui_begin()) return 0;
    pxui_end();
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    static int16_t vis[RD_MAX];
    int sel = start >= 0 && start < n ? start : 0, ltop = 0, scroll = 0, shown = -1, reveal = 1, drag = 0;
    char q[32] = "";
    if (head && head[sel]) while (sel < n - 1 && head[sel]) sel++;
    pxui_take_wheel(1);
    for (;;) {
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, lh = px_text_h(fp, 0) + 10;
        int sw = W * 28 / 100; if (sw < fp * 12) sw = fp * 12; if (sw > fp * 20) sw = fp * 20;
        px_fill(0, 0, sw, H, t->panel);
        px_fill(sw, 0, W - sw, H, t->bg);
        int y = fp;
        px_text(fp, y, title, fp + 4, 1, t->text, t->panel, sw - fp * 2); y += px_text_h(fp + 4, 1) + 8;
        if (search) {
            int fh = lh + 2;
            px_round(fp - 4, y, sw - fp * 2 + 8, fh, fh / 2, t->field, t->panel);
            int tx = fp + fh / 2 - 6, w = px_text(tx, y + (fh - px_text_h(fp, 0)) / 2, q[0] ? q : "Type to search", fp, 0,
                                                 q[0] ? t->text : t->muted, t->field, sw - fp * 3);
            if (q[0]) px_fill(tx + w + 1, y + 6, 2, fh - 12, t->accent);
            y += fh + 8;
        }
        /* what matches; a heading only above something that does */
        int nv = 0, lasth = -1;
        for (int i = 0; i < n && nv < RD_MAX - 1; i++) {
            if (head && head[i]) { lasth = i; continue; }
            if (!has(names[i], q)) continue;
            if (lasth >= 0) { vis[nv++] = (int16_t)lasth; lasth = -1; }
            vis[nv++] = (int16_t)i;
        }
        int at = -1;
        for (int i = 0; i < nv; i++) if (vis[i] == sel) at = i;
        if (at < 0) for (int i = 0; i < nv; i++) if (!head || !head[vis[i]]) { at = i; sel = vis[i]; break; }
        int rows = (H - y - 8) / lh; if (rows < 1) rows = 1;
        if (reveal && at >= 0) { if (at < ltop + 1) ltop = at - 1; if (at >= ltop + rows) ltop = at - rows + 1; }
        reveal = 0;
        if (in.wheel && in.mx < sw) ltop -= in.wheel * 3;
        if (ltop > nv - rows) ltop = nv - rows;
        if (ltop < 0) ltop = 0;
        for (int r = 0; r < rows && ltop + r < nv; r++) {
            int i = vis[ltop + r], ry = y + r * lh;
            if (head && head[i]) { px_text(fp, ry + 8, names[i], fp - 1, 1, t->muted, t->panel, sw - fp * 2); continue; }
            prect_t b = { 6, ry, sw - 12, lh - 1 };
            int hot = pxui_hit(b, &in);
            uint32_t bg = i == sel ? t->accent : hot ? t->raised : t->panel;
            if (i == sel || hot) px_round(b.x, b.y, b.w, b.h, 7, bg, t->panel);
            px_text(fp, ry + 5, names[i], fp, 0, i == sel ? t->on_accent : t->text, bg, sw - fp * 2);
            if (hot && in.pressed && i != sel) { sel = i; in.pressed = 0; in.wheel = 0; }
        }
        if (!nv) px_text(fp, y + 6, "Nothing found", fp, 0, t->muted, t->panel, sw - fp * 2);
        /* the text */
        if (shown != sel) { shown = sel; scroll = 0; }
        const char *tx = nv ? text(sel) : "";
        int pad = fp * 2, tw = W - sw - pad * 2; if (tw > fp * 52) tw = fp * 52;
        int hh = md_draw(tx, 0, 0, tw, fp + 1, t->bg, 0) + pad * 2, maxs = hh > H ? hh - H : 0;
        if (in.wheel && in.mx >= sw) scroll -= in.wheel * lh * 2;
        if (scroll > maxs) scroll = maxs;
        if (scroll < 0) scroll = 0;
        prect_t sb = { W - 12, 2, 12, H - 4 };
        if (maxs) {
            if (in.pressed && pxui_hit(sb, &in)) drag = 1;
            if (!in.down) drag = 0;
            int th = (H - 4) * H / hh; if (th < 30) th = 30;
            if (drag) { scroll = (in.my - 2 - th / 2) * maxs / (H - 4 - th > 0 ? H - 4 - th : 1); if (scroll > maxs) scroll = maxs; if (scroll < 0) scroll = 0; }
            px_round(W - 9, 2 + (H - 4 - th) * scroll / maxs, 6, th, 3, drag ? t->muted : t->raised, t->bg);
        }
        px_canvas_clip(sw, 0, W - 12, H);
        md_draw(tx, sw + pad, pad - scroll, tw, fp + 1, t->bg, 1);
        px_canvas_clip(0, 0, W, H);
        pxui_present(); pxui_end();

        pxui_wait(&in);
        int k = in.key;
        if (k == 27) {
            if (chrome_take_close()) break;
            if (q[0]) { q[0] = 0; reveal = 1; continue; }
            break;
        }
        int ql = (int)strlen(q);
        if (k == KEY_DOWN || k == KEY_UP) {
            int d = k == KEY_DOWN ? 1 : -1, i = at + d;
            while (i >= 0 && i < nv && head && head[vis[i]]) i += d;
            if (i >= 0 && i < nv) sel = vis[i];
            reveal = 1;
        }
        else if (k == KEY_PGDN || (k == ' ' && !search)) scroll += H - lh * 2;
        else if (k == KEY_PGUP) scroll -= H - lh * 2;
        else if (k == KEY_HOME) scroll = 0;
        else if (k == KEY_END) scroll = maxs;
        else if (!search && (k == KEY_RIGHT || k == KEY_LEFT)) { int i = sel + (k == KEY_RIGHT ? 1 : -1); if (i >= 0 && i < n) sel = i; reveal = 1; }
        else if (search && k == '\b') { if (ql) q[ql - 1] = 0; reveal = 1; }
        else if (search && k >= 32 && k < 127 && ql < 30) { q[ql] = (char)k; q[ql + 1] = 0; reveal = 1; ltop = 0; }
    }
    pxui_take_wheel(0);
    return 1;
}
