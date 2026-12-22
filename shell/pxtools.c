/* ================================================================
   shell/pxtools.c -- the last windows in the 0.9.19 look (v0.9.19.5):
   the note Install HavenDOS shows where it cannot install, and what else
   is below. Each returns 0 with no window for pixels, and the caller runs
   its text version. (The Package Manager, ASCII Art and Hacker Mode that
   were here are gone since v0.9.20: they are in the App Library.)
   ================================================================ */
#include "types.h"
#include "string.h"
extern void *kmalloc(size_t n);
extern void  kfree(void *p);
#include "keys.h"
#include "wm.h"
#include "pxui.h"
#include "pxgx.h"
#include "pxstage.h"
#include "pxdoc.h"
#include "pxcon.h"
#include "klog.h"

extern uint32_t    boot_ms(void);
extern void        kpoll_sleep_ms(uint32_t ms);
extern int         chrome_take_close(void);
extern void        toast_info(const char *);
extern int         clip_set(const char *text, int len);
extern int         clip_get(char *out, int max);

static void fresh(pxui_in_t *in){ memset(in, 0, sizeof *in); in->key = -1; }

/* ── a note in a window, with one button ── */
int px_notice(const char *icon, const char *title, const char *text, const char *button)
{
    if (!pxui_begin()) return 0;
    pxui_end();
    pxui_in_t in; fresh(&in);
    for (;;) {
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, w = fp * 46, bh = pxui_line_h() + 16;
        if (w > W - fp * 4) w = W - fp * 4;
        px_fill(0, 0, W, H, t->bg);
        int s = px_icon_size(fp * 5), k = wm_icon_find(icon), x = (W - w) / 2;
        int h = md_draw(text, 0, 0, w, fp + 1, t->bg, 0), y = (H - (s + fp * 5 + h + bh + fp * 2)) / 2;
        if (y < fp) y = fp;
        if (k >= 0) px_icon((W - s) / 2, y, k, s, t->bg);
        y += s + fp;
        stage_ctext(W / 2, y, title, 24, 1, t->text, t->bg, W - fp * 2); y += px_text_h(24, 1) + fp;
        md_draw(text, x, y, w, fp + 1, t->bg, 1); y += h + fp * 2;
        int bw = pxui_text_w(button) + fp * 4;
        prect_t b = { (W - bw) / 2, y + bh > H - 6 ? H - 6 - bh : y, bw, bh };
        int go = pxui_button(b, button, 1, 1, &in);
        pxui_present(); pxui_end();
        if (go) break;
        pxui_wait(&in);
        if (in.key == '\n' || in.key == '\r' || in.key == 27) { if (in.key == 27) chrome_take_close(); break; }
    }
    return 1;
}
