/* ================================================================
   shell/pxsetup.c -- the first start in the 0.9.19 look (v0.9.19.5):
   welcome, the terms, the account, the look, the packages, ready.

   The same questions as shell/setup.c, which stays for a screen without
   pixels and for the Classic look, and the same result: setup_save()
   there writes it. Here a step can also be gone back to.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "wm.h"
#include "theme.h"
#include "version.h"
#include "pxui.h"
#include "pxgx.h"
#include "pxstage.h"
#include "pxdoc.h"

extern int         add_user(const char *, const char *, int);
extern int         get_user_count(void);
extern const char *get_username(int i);
extern int         ui_theme_count(void);
extern const char *ui_theme_name(int);
extern void        ui_set_theme(int);
extern int         bpkg_install_builtin(const char *id);
extern int         bpkg_registry_count(void);
extern const char *bpkg_pkg_id(int i);
extern const char *bpkg_pkg_name(int i);
extern const char *bpkg_pkg_desc(int i);
extern int         wallpaper_builtin_apply(int n);
extern void        cfg_set_wall_img(const char *p);
extern void        cfg_set_wall_set(int v);
extern int         cfg_perf_mode(void);
extern void        setup_save(const char *uname);
extern int         legal_show_tos(void);
extern int         legal_show_privacy(void);
extern void        kpoll_sleep_ms(uint32_t ms);

#define NSTEP 7
static void fresh(pxui_in_t *in){ memset(in, 0, sizeof *in); in->key = -1; }

/* a document to accept: 1 accepted, 0 declined, -1 no stage */
int setup_doc_px(const char *title, const char *text, int step, int total)
{
    if (!vga_stage_on()) return -1;
    pxui_in_t in; fresh(&in);
    int scroll = 0, end = 0, drag = 0, r = -1;
    pxui_take_wheel(1);
    while (r < 0) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) break;
        prect_t c = stage_page(&s, "legal", title, end ? "You have read it all." : "Read it to the end to accept it.", step, total, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, tw = b.w - fp * 2 - 14;
        int hh = md_draw(text, 0, 0, tw, fp, t->field, 0) + fp * 2, maxs = hh > b.h ? hh - b.h : 0;
        if (in.wheel) scroll -= in.wheel * fp * 4;
        if (in.key == KEY_DOWN) scroll += fp * 2;
        if (in.key == KEY_UP) scroll -= fp * 2;
        if (in.key == KEY_PGDN || in.key == ' ') scroll += b.h - fp * 3;
        if (in.key == KEY_PGUP) scroll -= b.h - fp * 3;
        if (in.key == KEY_HOME) scroll = 0;
        if (in.key == KEY_END) scroll = maxs;
        px_round(b.x, b.y, b.w, b.h, 10, t->field, t->bg);
        int th = maxs ? b.h * b.h / hh : b.h; if (th < 30) th = 30;
        prect_t sb = { b.x + b.w - 16, b.y, 16, b.h };
        if (in.pressed && maxs && pxui_hit(sb, &in)) drag = 1;
        if (!in.down) drag = 0;
        if (drag) scroll = (in.my - b.y - th / 2) * maxs / (b.h - th > 0 ? b.h - th : 1);
        if (scroll > maxs) scroll = maxs;
        if (scroll < 0) scroll = 0;
        if (scroll >= maxs) end = 1;
        px_canvas_clip(b.x, b.y + 4, b.x + b.w, b.y + b.h - 4);
        md_draw(text, b.x + fp, b.y + fp - scroll, tw, fp, t->field, 1);
        px_canvas_clip(0, 0, s.W, s.H);
        if (maxs) px_round(b.x + b.w - 11, b.y + 4 + (b.h - 8 - th) * scroll / maxs, 6, th, 3, t->border, t->field);
        int k = stage_buttons(c, end ? "Accept" : "Read on", "Decline", 1, &in);
        if (k == 2) r = 0;
        if (k == 1) { if (end) r = 1; else { scroll += b.h - fp * 3; fresh(&in); stage_show(); continue; } }
        stage_show();
        if (r < 0) stage_wait(&in, 0);
    }
    pxui_take_wheel(0);
    return r < 0 ? 0 : r;
}

/* a field: the label above it, dots when secret, the frame in the accent
   when it has the keys */
static int field(stage_t *s, int x, int y, int w, const char *label, char *buf, int cap, int secret,
                 int id, int *focus, const pxui_in_t *in)
{
    const pxui_theme_t *t = pxui_theme();
    int fp = s->fp, h = px_text_h(fp, 0) + 16;
    px_text(x, y, label, fp, 0, t->muted, t->bg, w);
    y += px_text_h(fp, 0) + 4;
    prect_t r = { x, y, w, h };
    if (in->pressed && pxui_hit(r, in)) *focus = id;
    int on = *focus == id, n = (int)strlen(buf);
    if (on) {
        if (in->key == '\b' || in->key == 127) { if (n) buf[--n] = 0; }
        else if (in->key >= 32 && in->key < 127 && n < cap - 1 &&
                 (secret || (in->key != '/' && in->key != '\\' && in->key != ':' && in->key != ' '))) {
            buf[n++] = (char)in->key; buf[n] = 0;
        }
    }
    px_round(r.x - 1, r.y - 1, r.w + 2, r.h + 2, 10, on ? t->accent : t->border, t->bg);
    px_round(r.x, r.y, r.w, r.h, 9, t->field, on ? t->accent : t->border);
    int cx = x + 12;
    if (secret) for (int i = 0; i < n; i++, cx += fp / 2 + 4) px_round(cx, y + (h - fp / 2) / 2, fp / 2, fp / 2, fp / 4, t->text, t->field);
    else cx += px_text(cx, y + 8, buf, fp, 0, t->text, t->field, w - 24);
    if (on) px_fill(cx + 1, y + 7, 2, h - 14, t->accent);
    return y + h + fp * 3 / 4;
}

/* the account: name (15 at most), pass and admin filled in. min_pass 0: a
   password may be left out. 1 made, 0 back. The caller has the stage. */
int px_account_form(char *name, char *pass, int *admin, int min_pass, int step, int n)
{
    pxui_in_t in; fresh(&in);
    char again[16] = "";
    const char *err = 0;
    int focus = 0, r = -1;
    while (r < 0) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 0;
        prect_t c = stage_page(&s, "_user", "Create your account", "This is who you sign in as.", step, n, &b);
        const pxui_theme_t *t = pxui_theme();
        int y = b.y, w = b.w * 6 / 10, fp = s.fp, k = in.key;
        int enter = k == '\n' || k == '\r';
        if (k == '\t' || k == KEY_DOWN) { focus = (focus + 1) % 4; in.key = -1; }
        if (k == KEY_UP) { focus = (focus + 3) % 4; in.key = -1; }
        if (enter && focus < 3 && !(focus == 1 && !pass[0] && !min_pass)) { focus++; enter = 0; in.key = -1; }
        if (k >= 32 && k < 127) err = 0;
        y = field(&s, b.x, y, w, "Name", name, 16, 0, 0, &focus, &in);
        y = field(&s, b.x, y, w, min_pass ? "Password" : "Password (leave it empty for none)", pass, 16, 1, 1, &focus, &in);
        y = field(&s, b.x, y, w, "Password again", again, 16, 1, 2, &focus, &in);
        prect_t tg = { b.x, y, w, px_text_h(fp, 0) + 12 };
        if (focus == 3) px_round(tg.x - 6, tg.y - 2, tg.w + 12, tg.h + 4, 8, t->raised, t->bg);
        if (focus == 3 && in.key == ' ') *admin = !*admin;
        if (pxui_toggle(tg, "Administrator", admin, &in)) focus = 3;
        stage_avatar(b.x + w + (b.w - w) / 2, b.y + fp * 7, fp * 4 > 56 ? 56 : fp * 4, name);
        stage_ctext(b.x + w + (b.w - w) / 2, b.y + fp * 12, name[0] ? name : "Your name", fp + 4, 1, name[0] ? t->text : t->muted, t->bg, b.w - w - fp);
        if (err) px_text(b.x, b.y + b.h - px_text_h(fp, 1), err, fp, 1, t->hc ? t->text : 0xff453au, t->bg, b.w);
        int go = stage_buttons(c, "Continue", "Back", 1, &in);
        stage_show();
        if (go == 2) { r = 0; break; }
        if (go == 1 || enter) {
            err = 0;
            int pl = (int)strlen(pass);
            if (strlen(name) < 3) { err = "The name needs at least 3 characters."; focus = 0; }
            for (int i = 0; !err && i < get_user_count(); i++) if (!strcmp(get_username(i), name)) { err = "That name is taken already."; focus = 0; }
            if (!err && pl < min_pass) { err = "The password needs at least 3 characters."; focus = 1; }
            if (!err && strcmp(pass, again)) { err = "The passwords are not the same."; focus = 2; again[0] = 0; }
            if (!err) { r = 1; break; }
            fresh(&in);
            continue;
        }
        stage_wait(&in, 0);
    }
    memset(again, 0, sizeof again);
    return r;
}

static int page_welcome(void)
{
    pxui_in_t in; fresh(&in);
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 1;
        prect_t c = stage_page(&s, "install", "Welcome to HavenDOS", "Version " HAVENDOS_VER ", by TechHaven Studios", 0, NSTEP, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, y = b.y + fp;
        y += stage_wrap(b.x, y, b.w, "A few questions and your PC is ready. This is only asked once, and you can change every answer later in Settings.", fp + 2, t->text, t->bg, 1) + fp * 2;
        static const char *const ic[3] = { "_user", "themes", "bpkg" };
        static const char *const nm[3] = { "Your account", "The look", "Extra packages" };
        static const char *const ds[3] = { "A name and a password", "Dark, light or a colour of your own", "Small programs that come with HavenDOS" };
        int is = px_icon_size(fp * 3);
        for (int i = 0; i < 3; i++) {
            px_icon(b.x, y, wm_icon_find(ic[i]), is, t->bg);
            px_text(b.x + is + fp, y + is / 2 - px_text_h(fp + 1, 1), nm[i], fp + 1, 1, t->text, t->bg, 0);
            px_text(b.x + is + fp, y + is / 2, ds[i], fp, 0, t->muted, t->bg, b.w - is - fp);
            y += is + fp;
        }
        int k = stage_buttons(c, "Start", 0, 1, &in);
        stage_show();
        if (k == 1) return 1;
        stage_wait(&in, 0);
    }
}

static int theme_light(int i)
{
    const char *n = ui_theme_name(i);
    return !strcmp(n, "Studio Light") || !strcmp(n, "Paper");
}
/* the desktop in small, in the colours of now */
static void mini_desktop(int x, int y, int w, int h)
{
    const pxui_theme_t *t = pxui_theme();
    int W = vga_screen_w(), H = vga_screen_h();
    const uint32_t *wl = vga_wall_pixels();
    px_round(x - 2, y - 2, w + 4, h + 4, 8, t->border, t->bg);
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++)
        px_fill(x + xx, y + yy, 1, 1, wl ? wl[(yy * H / h) * W + xx * W / w] : gx_mix(t->bg, t->accent, 70 * yy / h));
    int bh = h / 11, wx = x + w / 5, wy = y + h / 6, ww = w * 3 / 5, wh = h * 6 / 11;
    px_fill(x, y + h - bh, w, bh, t->panel);
    px_round(x + 5, y + h - bh + 3, bh - 6, bh - 6, 3, t->accent, t->panel);
    uint32_t tc = wm_rgb(WMC_TITLE);
    px_round(wx, wy, ww, wh, 6, tc, WM_BG_HERE);
    px_fill(wx, wy + wh / 7, ww, wh - wh / 7 - 6, t->bg);
    px_round(wx, wy + wh - 12, ww, 12, 6, t->bg, WM_BG_HERE);
    px_text(wx + 8, wy + 1, "Files", 12, 1, 0xffffffu, tc, 0);
    for (int i = 0; i < 4; i++) {
        px_round(wx + 10, wy + wh / 7 + 10 + i * 18, 11, 11, 3, i == 1 ? t->accent : t->raised, t->bg);
        px_round(wx + 28, wy + wh / 7 + 13 + i * 18, ww / 3 + (i * 23) % 40, 5, 2, t->muted, t->bg);
    }
}
static int page_look(void)
{
    static int sel = -1, top;
    static const char *nm[40];
    pxui_in_t in; fresh(&in);
    int n = ui_theme_count(), light = -1, was;
    if (n > 40) n = 40;
    for (int i = 0; i < n; i++) nm[i] = ui_theme_name(i);
    if (sel < 0) { sel = 0; for (int i = 0; i < n; i++) if (!strcmp(nm[i], "Studio")) sel = i; }
    for (;;) {
        ui_load_preview(sel);
        if (theme_light(sel) != light) {
            if (light >= 0 || theme_light(sel)) { if (!cfg_perf_mode()) wallpaper_builtin_apply(theme_light(sel) ? 9 : 6); }
            light = theme_light(sel);
        }
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 1;
        prect_t c = stage_page(&s, "themes", "Choose the look", "The whole screen shows it. Up and Down to try them.", 4, NSTEP, &b);
        int fp = s.fp, lw = b.w * 38 / 100;
        prect_t l = { b.x, b.y, lw, b.h };
        was = sel;
        pxui_in_t li = in; if (li.key == '\n' || li.key == '\r') li.key = -1;
        pxui_list(l, nm, n, &sel, &top, 1, &li);
        int pw = b.w - lw - fp * 2, ph = pw * s.H / s.W; if (ph > b.h - fp * 3) { ph = b.h - fp * 3; pw = ph * s.W / s.H; }
        mini_desktop(b.x + lw + fp * 2, b.y + 2, pw, ph);
        stage_ctext(b.x + lw + fp * 2 + pw / 2, b.y + ph + fp, nm[sel], fp + 2, 1, pxui_theme()->text, pxui_theme()->bg, pw);
        int k = stage_buttons(c, "Continue", "Back", 1, &in);
        stage_show();
        if (k) {
            if (k == 1) {
                ui_set_theme(sel);
                cfg_set_wall_img(light ? "builtin:9" : "builtin:6");
                cfg_set_wall_set(1);
            }
            return k == 1;
        }
        if (was != sel) { fresh(&in); continue; }
        stage_wait(&in, 0);
    }
}

#define PK_MAX 10
static int pk_sel[PK_MAX], pk_set;
static int page_packages(void)
{
    int n = bpkg_registry_count(), cur = 0;
    if (n > PK_MAX) n = PK_MAX;
    if (!pk_set) { pk_set = 1; for (int i = 0; i < n; i++) pk_sel[i] = i < 4; }
    pxui_in_t in; fresh(&in);
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return 1;
        int cnt = 0; for (int i = 0; i < n; i++) cnt += pk_sel[i];
        prect_t c = stage_page(&s, "bpkg", "Extra packages", "Tick what you want. They are on this PC already; nothing is downloaded.", 5, NSTEP, &b);
        const pxui_theme_t *t = pxui_theme();
        int fp = s.fp, rh = b.h / n; if (rh > fp * 3) rh = fp * 3;
        for (int i = 0; i < n; i++) {
            prect_t r = { b.x, b.y + i * rh, b.w, rh - 3 };
            int hot = pxui_hit(r, &in);
            uint32_t bg = i == cur || hot ? t->raised : t->bg;
            if (bg != t->bg) px_round(r.x, r.y, r.w, r.h, 8, bg, t->bg);
            int bs = fp + 4, bx = r.x + 10, by = r.y + (r.h - bs) / 2;
            px_round(bx, by, bs, bs, 5, pk_sel[i] ? t->accent : t->border, bg);
            if (!pk_sel[i]) px_round(bx + 1, by + 1, bs - 2, bs - 2, 4, t->field, t->border);
            else {
                px_line(bx + bs / 4, by + bs / 2, bx + bs * 5 / 12, by + bs * 3 / 4 - 1, 1, t->on_accent, t->accent);
                px_line(bx + bs * 5 / 12, by + bs * 3 / 4 - 1, bx + bs * 3 / 4, by + bs / 4, 1, t->on_accent, t->accent);
            }
            int ty = r.y + (r.h - px_text_h(fp, 0)) / 2, nx = bx + bs + 12;
            px_text(nx, ty, bpkg_pkg_name(i), fp, 1, t->text, bg, fp * 13);
            px_text(nx + fp * 13 + 8, ty, bpkg_pkg_desc(i), fp, 0, t->muted, bg, r.x + r.w - nx - fp * 13 - 16);
            if (hot && in.released) { pk_sel[i] = !pk_sel[i]; cur = i; in.released = 0; fresh(&in); i = n; }
        }
        int k = stage_buttons(c, cnt ? "Install" : "Skip", "Back", 1, &in);
        stage_show();
        if (k) return k == 1;
        stage_wait(&in, 0);
        if (in.key == KEY_UP && cur) cur--;
        if (in.key == KEY_DOWN && cur < n - 1) cur++;
        if (in.key == ' ') pk_sel[cur] = !pk_sel[cur];
        if (in.key == 'a' || in.key == 'A') for (int i = 0; i < n; i++) pk_sel[i] = 1;
        if (in.key == 'n' || in.key == 'N') for (int i = 0; i < n; i++) pk_sel[i] = 0;
    }
}

/* the end: what was chosen is done here, then the button */
static void page_ready(const char *name, int admin, int haspw)
{
    int n = bpkg_registry_count(), all = 0, did = 0;
    if (n > PK_MAX) n = PK_MAX;
    for (int i = 0; i < n; i++) all += pk_sel[i];
    pxui_in_t in; fresh(&in);
    for (int i = 0; i <= n; i++) {
        if (i < n && !pk_sel[i]) continue;
        for (;;) {
            stage_t s; prect_t b;
            if (!stage_frame(&s)) return;
            int fin = i == n;
            prect_t c = stage_page(&s, fin ? "_user" : "bpkg", fin ? "HavenDOS is ready" : "Installing packages",
                                   fin ? "Have fun with it." : bpkg_pkg_name(i), 6, NSTEP, &b);
            const pxui_theme_t *t = pxui_theme();
            int fp = s.fp, y = b.y + fp;
            if (!fin) {
                prect_t p = { b.x, b.y + b.h / 2 - 5, b.w, 10 };
                pxui_progress(p, all ? did * 100 / all : 100);
                stage_show();
                break;
            }
            const char *ln[4][2] = { { "Account", name }, { "Role", admin ? "Administrator" : "Standard user" },
                                     { "Look", ui_theme_name(ui_current_theme()) }, { "Sign in", haspw ? "Your password at every start" : "No password" } };
            for (int k = 0; k < 4; k++) {
                px_text(b.x, y, ln[k][0], fp + 1, 0, t->muted, t->bg, 0);
                px_text(b.x + fp * 9, y, ln[k][1], fp + 1, 1, t->text, t->bg, b.w - fp * 9);
                y += fp * 2 + 6;
            }
            y += fp;
            stage_wrap(b.x, y, b.w, "All of this can be changed in Settings. The built-in accounts admin, bootos and guest are hidden from the sign-in screen; you find them in Settings, under Accounts.",
                       fp, t->muted, t->bg, 1);
            int k = stage_buttons(c, "Start HavenDOS", 0, 1, &in);
            stage_show();
            if (k == 1) return;
            stage_wait(&in, 0);
        }
        if (i < n) { bpkg_install_builtin(bpkg_pkg_id(i)); did++; kpoll_sleep_ms(120); }
    }
}

/* declined: say it, and offer them again */
static void page_declined(void)
{
    pxui_in_t in; fresh(&in);
    for (;;) {
        stage_t s; prect_t b;
        if (!stage_frame(&s)) return;
        prect_t c = stage_page(&s, "legal", "You declined", "HavenDOS can only be used with both accepted.", 1, NSTEP, &b);
        const pxui_theme_t *t = pxui_theme();
        stage_wrap(b.x, b.y + s.fp, b.w, "You can read the Terms of Service and the Privacy Policy again, or switch the PC off with its power button. Nothing has been set up yet.",
                   s.fp + 1, t->text, t->bg, 1);
        int k = stage_buttons(c, "Read them again", 0, 1, &in);
        stage_show();
        if (k == 1) return;
        stage_wait(&in, 0);
    }
}

/* 0: no pixels here, the text wizard runs */
int setup_px(void)
{
    if (!stage_open()) return 0;
    static char name[16], pass[16];
    int admin = 1, step = 0;
    name[0] = pass[0] = 0;
    while (step < 6) {
        int ok = 1;
        switch (step) {
        case 0: page_welcome(); break;
        case 1: case 2:
            ok = step == 1 ? legal_show_tos() : legal_show_privacy();
            if (!ok) { page_declined(); step = 0; ok = 1; }
            break;
        case 3: ok = px_account_form(name, pass, &admin, 0, 3, NSTEP); break;
        case 4: ok = page_look(); break;
        case 5: ok = page_packages(); break;
        }
        step += ok ? 1 : -1;
    }
    add_user(name, pass, admin);
    int haspw = pass[0] != 0;
    memset(pass, 0, sizeof pass);
    page_ready(name, admin, haspw);
    setup_save(name);
    stage_close();
    return 1;
}
