/* ring3/syswire.h -- what a built-in app in ring 3 (ring3/builtin.c) asks for
   besides the table every native app has. int 0x80 with one of these in eax;
   sys_gate() in shell/appgate.inc answers, and only to a built-in app: any
   other gets -1. */
#ifndef SYSWIRE_H
#define SYSWIRE_H
#include <stdint.h>
#include "../include/fmpath.h"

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
#define SYW_STAT      0x232u         /* (path) -> 0 nothing, 1 a file, 2 a folder */
#define SYW_LIST      0x233u         /* (folder, buf, cap): one syw_entry_t after the other -> how many bytes there are */
#define SYW_DELETE    0x234u         /* (path) */
#define SYW_MKDIR     0x235u         /* (path) */
#define SYW_HTTP      0x236u         /* (url, buf, cap, pyw_http_t *): as PYW_HTTP. MAY_NET */
#define SYW_WALL      0x237u         /* (syw_wall_t *, pixels): the desktop's picture. MAY_WALL */
#define SYW_LOG       0x238u         /* (from, syw_line_t *, how many) -> how many it gave. MAY_LOG */
#define SYW_SIGNINS   0x239u         /* (buf, cap): the sign-ins as text. MAY_LOG and an administrator */
#define SYW_FONT      0x23Au         /* (buf, SYW_FONT_SIZE): the letters code is drawn with */
#define SYW_OPEN      0x23Bu         /* (syw_open_t *) -> 1: a file it is asked to open */
#define SYW_CWD       0x23Cu         /* (name, buf[128]): make_path() */
#define SYW_PIN       0x23Du         /* (path): desktop_pin_file() */
#define SYW_PLAYER    0x23Eu         /* (syw_player_t *): what plays. MAY_MUSIC */
#define SYW_SONG      0x23Fu         /* (path, now): to the queue, or a queue of one that starts. MAY_MUSIC */
#define SYW_END       0x240u
#define SYW_FONT_SIZE (256u * 32u * 64u / 2u)
#define SYW_FILE_MAX  65536u         /* what it may write; with MAY_FOLDERS 64 MB */
#define SYW_NO_WINDOW 77             /* what it ends with when it could not draw: the kernel runs its text version */

enum {
    SYC_POINTER_SHOW, SYC_WHEEL, SYC_ARG, SYC_CTRL_C, SYC_SOUND, SYC_CLASSIC,                      /* any of them */
    SYC_POLICY, SYC_TONE, SYC_TIMER_BEGIN, SYC_TIMER_END, SYC_TIMER_ON, SYC_TIMER_LEFT,        /* MAY_ALARMS */
    SYC_ALARMS, SYC_ALARM_GET, SYC_ALARM_PUT, SYC_ALARM_REMOVE, SYC_ALARM_DAYS, SYC_ALARM_NEXT, SYC_ALARM_SILENCE,
    SYC_USB, SYC_FAT16,                                                                    /* MAY_FOLDERS */
    SYC_WALL_NOW, SYC_WALL_NONE,                                                           /* MAY_WALL */
    SYC_LOG_COUNT, SYC_LOG_DROPPED, SYC_ADMIN,                                             /* MAY_LOG */
    SYC_PLAY, SYC_TOGGLE, SYC_STOP, SYC_NEXT, SYC_PREV, SYC_SEEK, SYC_SHUFFLE, SYC_REPEAT, SYC_CLEAR, SYC_VOLUME, SYC_MUTE, SYC_KEEP_VOLUME,
    SYC_RADIO_COUNT, SYC_RADIO_GET, SYC_RADIO_FIND, SYC_RADIO_PLAY, SYC_RADIO_FAV          /* MAY_MUSIC */
};

/* clip: where the app draws now, as px_canvas_clip() has it */
typedef struct { int32_t x, y, px, bold, maxw; uint32_t fg, bg; int32_t clip[4]; } syw_text_t;
typedef struct { int32_t h; uint8_t adv[256]; } syw_face_t;
typedef struct { uint32_t size; uint8_t dir, len; char name[]; } syw_entry_t;             /* name[len + 1], and the next at a multiple of 4 */
#define SYW_ENTRY(len) ((6u + (uint32_t)(len) + 1u + 3u) & ~3u)
typedef struct { int32_t w, h, has, lite; char path[FM_PATH]; } syw_wall_t;
typedef struct { uint32_t ms; int32_t level; char text[96]; } syw_line_t;
typedef struct {
    int32_t state, index, count, shuffle, repeat, radio, sound, muted, volume, cd;
    uint32_t changes, pos, len;
    char title[128], artist[96], album[96], format[64], error[128], radio_error[128], station[64], path[FM_PATH];
} syw_player_t;
typedef struct { int32_t kbps, fav; char name[64], info[64]; } syw_station_t;
typedef struct { int32_t hex; char path[FM_PATH]; } syw_open_t;
#endif
