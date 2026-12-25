/* include/pxui.h -- the pixel building blocks (shell/pxui.c), v0.9.10.
 *
 * Immediate mode: every frame the app draws its controls again and each
 * call says, from this frame's input, whether it was used. Drawn with the
 * px_* primitives into a canvas -- a pixel app's window (pxui_begin) or
 * any buffer -- in the theme's colours. */
#pragma once
#include "types.h"
#include "pxui_types.h"

const pxui_theme_t *pxui_theme(void);

/* v0.9.13: 1 -- this app reads the wheel itself (in->wheel) instead of
   getting it as arrow keys. Set by the app, cleared by pxui_end_app(). */
void pxui_take_wheel(int on);
/* v0.9.20.2: 1 -- pxui_wait() also returns (key -1, in->bg 1) when a
   background job says something, moves on or ends, at most four times a
   second. For this task's app; 0 before it closes. */
void pxui_watch_jobs(int on);

/* The current task's window as the canvas; 0 when there is none (not on
   the desktop, or no memory for its pixels). */
int  pxui_begin(void);
int  pxui_w(void);
int  pxui_h(void);
void pxui_present(void);                          /* the whole canvas to the screen */
void pxui_present_rect(prect_t r);
void pxui_end(void);
void pxui_poll(pxui_in_t *in);                    /* does not wait */
int  pxui_toast(int kind, const char *s);         /* v0.9.21: toast_push() in a pixel window; use that */
int  pxui_wait(pxui_in_t *in);                    /* waits for a key or a change of the pointer */

int  pxui_wait_max(pxui_in_t *in, uint32_t ms);   /* v0.9.20.2: ... or until ms have passed (0) */

int  pxui_hit(prect_t r, const pxui_in_t *in);
/* v0.9.21.1: said once in each frame, after pxui_begin(): nothing in this
   window follows the pointer except through pxui_hit() (the controls below
   use it too). Moves that change none of its answers then do not bring
   pxui_wait() back. Not for an app that reads in->mx or in->my to draw. */
void pxui_hover_hits(void);
int  pxui_hover_news(const pxui_in_t *in);        /* the same question, for a loop with pxui_poll() */

/* drawing */
void pxui_fill(prect_t r, uint32_t c);
void pxui_panel(prect_t r, uint32_t c);           /* rounded */
void pxui_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int maxw);
void pxui_text_px(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw);
int  pxui_text_w(const char *s);
int  pxui_line_h(void);

/* controls -- each returns 1 when it was used this frame */
int  pxui_button(prect_t r, const char *label, int primary, int enabled, const pxui_in_t *in);
int  pxui_icon_button(prect_t r, const char *icon, const char *tip, const pxui_in_t *in);
int  pxui_toggle(prect_t r, const char *label, int *on, const pxui_in_t *in);
int  pxui_checkbox(prect_t r, const char *label, int *on, const pxui_in_t *in);
/* a list with a scrollbar: *sel, *top kept by the app; 1 when an item is
   opened (double click, Enter), and the selection follows clicks and the
   arrow keys when `focused` */
int  pxui_list(prect_t r, const char *const *items, int n, int *sel, int *top, int focused, const pxui_in_t *in);
/* the same, asking for a line when it draws it: only those that show */
int  pxui_list_get(prect_t r, const char *(*get)(void *ctx, int k), void *ctx, int n, int *sel, int *top, int focused, const pxui_in_t *in);
void pxui_scrollbar(prect_t r, int total, int shown, int *top, const pxui_in_t *in);
/* a one-line field; keys edit it while *focus; 1 on Enter */
int  pxui_textfield(prect_t r, char *buf, int cap, int *focus, const char *hint, const pxui_in_t *in);
void pxui_progress(prect_t r, int pct);
void pxui_tooltip(int x, int y, const char *text);
/* modal: a menu at (x,y), the index chosen or -1; a dialog, the button */
int  pxui_menu(int x, int y, const char *const *items, int n);
int  pxui_dialog(const char *title, const char *msg, const char *const *buttons, int n);
/* v0.9.19: a line of text in a box (buf holds the starting text); 1 = OK */
int  pxui_prompt_any(const char *title, const char *msg, char *buf, int cap, int secret);   /* "" is an answer */
int  pxui_prompt(const char *title, const char *msg, char *buf, int cap, int secret);
