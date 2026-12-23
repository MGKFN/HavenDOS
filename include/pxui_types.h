/* include/pxui_types.h -- the records of shell/pxui.c, for everything that
 * hands one to it. The Python module `haven` (third_party/micropython/port/
 * modhaven.c) is built with its own include path and had them written out a
 * second time. v0.9.20.2 gave pxui_in_t one more field here and not there:
 * pxui_poll() then cleared four bytes past the end, and on 64-bit every
 * Python app stopped with a page fault as it opened. One copy, so they
 * cannot drift apart again; nothing but stdint.h may be needed here. */
#pragma once
#include <stdint.h>

typedef struct { int x, y, w, h; } prect_t;

typedef struct {
    uint32_t bg, panel, raised, field, text, muted, border, accent, on_accent, sel, sel_text, danger;
    int      hc;                    /* High Contrast: thicker outlines */
    int      px, rad;               /* the text size, the corner radius */
} pxui_theme_t;

/* This frame's input: a key (or -1), the pointer inside the canvas, and
   the left button's edges. Filled by pxui_poll(). */
typedef struct {
    int key;
    int mx, my, in;                 /* in: the pointer is over this window's content */
    int down, pressed, released;    /* held; went down this frame; came up */
    int dbl;                        /* the press was a double click */
    int focus_next;                 /* Tab: the app moves focus */
    int wheel;                      /* v0.9.13: notches, + away from the user (pxui_take_wheel) */
    int right;                      /* v0.9.13: the right button went down this frame */
    int bg;                         /* v0.9.20.2: a background job has news (pxui_watch_jobs) */
} pxui_in_t;
