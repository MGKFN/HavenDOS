/* ring3/syswire.h -- what a built-in app in ring 3 (ring3/builtin.c) asks for
   besides the table every native app has. int 0x80 with one of these in eax;
   sys_gate() in shell/appgate.inc answers, and only to a built-in app: any
   other gets -1. */
#ifndef SYSWIRE_H
#define SYSWIRE_H
#include <stdint.h>

#define SYW_SYS       0x220u
#define SYW_START     0x220u         /* (char id[16]): which app to be */
#define SYW_BEGIN     0x221u         /* () -> 1: the window can be drawn in */
#define SYW_INPUT     0x222u         /* (pxui_in_t *, ms): pxui_poll() with -1, pxui_wait() with 0, else pxui_wait_max() */
#define SYW_CLOSE     0x223u         /* () -> chrome_take_close() */
#define SYW_TEXT      0x224u         /* (text, syw_text_t *) -> px_text() */
#define SYW_ICON      0x225u         /* (syw_text_t *): px_icon(); px is its size, bold its number */
#define SYW_ICON_FIND 0x226u         /* (name) */
#define SYW_ICON_SIZE 0x227u         /* (pixels) */
#define SYW_USER      0x228u         /* (char name[40]) */
#define SYW_READ      0x229u         /* (path, buf, cap): only the files the app is listed with (shell/ring3apps.c) */
#define SYW_WRITE     0x22Au         /* (path, buf, bytes) */
#define SYW_FRONT     0x22Bu         /* () -> 1: this window has the keyboard */
#define SYW_THEME     0x22Cu         /* (pxui_theme_t *) */
#define SYW_MONO      0x22Du         /* (text, syw_text_t *) -> px_mono(); maxw is how many characters */
#define SYW_KEEP      0x22Eu         /* (at, bytes, save): the KEEP variables, include/ring3app.h */
#define SYW_CALL      0x22Fu         /* (SYC_..., a, struct): a kernel function that takes and gives numbers */
#define SYW_SIZE      0x230u         /* (path): vfs_file_size() */
#define SYW_FACE      0x231u         /* (syw_face_t *, px, bold): to measure text without asking each time */
#define SYW_END       0x232u
#define SYW_FILE_MAX  65536u
#define SYW_NO_WINDOW 77             /* what it ends with when it could not draw: the kernel runs its text version */

enum {
    SYC_POINTER_SHOW, SYC_WHEEL, SYC_ARG,                                                  /* any of them */
    SYC_POLICY, SYC_TONE, SYC_SOUND, SYC_TIMER_BEGIN, SYC_TIMER_END, SYC_TIMER_ON, SYC_TIMER_LEFT,        /* MAY_ALARMS */
    SYC_ALARMS, SYC_ALARM_GET, SYC_ALARM_PUT, SYC_ALARM_REMOVE, SYC_ALARM_DAYS, SYC_ALARM_NEXT, SYC_ALARM_SILENCE
};

/* clip: where the app draws now, as px_canvas_clip() has it */
typedef struct { int32_t x, y, px, bold, maxw; uint32_t fg, bg; int32_t clip[4]; } syw_text_t;
typedef struct { int32_t h; uint8_t adv[256]; } syw_face_t;
#endif
