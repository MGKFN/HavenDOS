/* haven_abi.h -- what HavenDOS and a native app agree on (v0.9.20).
 *
 * The kernel (shell/nativeapp.c) and every app built with the SDK include
 * this one file. An app is entered with a pointer to haven_abi_t: a table
 * of functions, called with the machine's ordinary C convention (cdecl on
 * 32-bit, System V on 64-bit).
 *
 * RULE: the table only ever GROWS. A field never moves, changes its type
 * or its meaning; new ones go at the end and raise HAVEN_ABI. An app built
 * for a newer table than the system's is refused before it runs, and says
 * so; an app built for an older one keeps working.
 *
 * Apps should not call this table themselves: haven.h is the nice side. */
#ifndef HAVEN_ABI_H
#define HAVEN_ABI_H

#include <stdint.h>

#define HAVEN_ABI 5

/* one frame's input */
typedef struct {
    int32_t key;                     /* a character, HV_KEY_..., or -1 */
    int32_t mx, my, inside;          /* the pointer, in the window */
    int32_t down, pressed, released; /* the left button: held, and its edges */
    int32_t dbl, right, wheel;
} haven_input_t;

typedef struct {
    uint32_t bg, panel, raised, field, text, muted, border, accent, on_accent, sel, sel_text, danger;
    int32_t  size, radius;           /* the text size, the corner radius */
} haven_theme_t;

typedef struct { int32_t year, month, day, hour, minute, second; } haven_date_t;

/* A single GET, with redirects returned to the caller for policy checks. */
#define HV_HTTP_MAX_BODY (2u * 1024u * 1024u)
typedef struct {
    int32_t status, length;
    char content_type[96], location[2048];
} haven_http_info_t;

typedef struct {
    uint32_t abi;                    /* HAVEN_ABI of the system */
    uint32_t size;                   /* sizeof(haven_abi_t) of the system */

    /* the window */
    int32_t   (*frame)(haven_input_t *in, int32_t wait);  /* 0: the window was closed. wait 2 and up (table 2): at most that many ms */
    uint32_t *(*canvas)(int32_t *w, int32_t *h);          /* 0x00RRGGBB, w * h, after frame() */
    void      (*present)(void);
    void      (*fullscreen)(int32_t on);
    int32_t   (*key_event)(int32_t *code, int32_t *down); /* 1 while there are any */
    void      (*mouse_motion)(int32_t *dx, int32_t *dy);  /* since the last call */

    /* drawing, on the canvas */
    void    (*theme)(haven_theme_t *t);
    void    (*fill)(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c);
    void    (*round)(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c);
    void    (*text)(int32_t x, int32_t y, const char *s, int32_t size, int32_t bold, uint32_t fg, uint32_t bg, int32_t maxw);
    int32_t (*text_w)(const char *s, int32_t size, int32_t bold);
    int32_t (*text_h)(int32_t size);

    /* controls: 1 when used this frame */
    int32_t (*button)(int32_t x, int32_t y, int32_t w, int32_t h, const char *label, int32_t primary, int32_t enabled);
    int32_t (*toggle)(int32_t x, int32_t y, int32_t w, int32_t h, const char *label, int32_t *on);
    int32_t (*checkbox)(int32_t x, int32_t y, int32_t w, int32_t h, const char *label, int32_t *on);
    int32_t (*textfield)(int32_t x, int32_t y, int32_t w, int32_t h, char *buf, int32_t cap, int32_t *focus, const char *hint);
    int32_t (*list)(int32_t x, int32_t y, int32_t w, int32_t h, const char *const *items, int32_t n, int32_t *sel, int32_t *top, int32_t focused);
    void    (*progress)(int32_t x, int32_t y, int32_t w, int32_t h, int32_t percent);
    int32_t (*menu)(int32_t x, int32_t y, const char *const *items, int32_t n);
    int32_t (*dialog)(const char *title, const char *msg, const char *const *buttons, int32_t n);
    void    (*toast)(const char *msg, int32_t kind);      /* 0 info, 1 success, 2 warning, 3 error */

    /* memory: whole blocks, given back when the app ends */
    void   *(*mem_alloc)(uint32_t bytes);
    void    (*mem_free)(void *p);

    /* time */
    uint32_t (*ms)(void);
    void     (*sleep)(uint32_t ms);
    void     (*date)(haven_date_t *d);
    uint32_t (*entropy)(void);

    /* files: the app's own folder (what it was installed with, read only)
       and its DATA folder (what it saved). read looks in DATA first. */
    int32_t (*file_size)(const char *name);                         /* -1: none */
    int32_t (*file_read)(const char *name, void *buf, uint32_t cap);
    int32_t (*file_write)(const char *name, const void *buf, uint32_t n);
    int32_t (*file_remove)(const char *name);
    int32_t (*file_list)(int32_t i, char *name, int32_t cap);       /* DATA's i-th; 0 past the end */
    /* the file the app was opened with (a file type it registered) */
    int32_t (*opened_name)(char *name, int32_t cap);                /* 0: none */
    int32_t (*opened_read)(void *buf, uint32_t cap);                /* its size with buf 0 */

    /* the clipboard */
    int32_t (*copy)(const char *s, int32_t n);
    int32_t (*paste)(char *buf, int32_t cap);

    /* sound: one stream of 16-bit samples, stereo pairs */
    int32_t (*audio_open)(int32_t rate);                            /* 0: no sound card */
    int32_t (*audio_write)(const int16_t *lr, int32_t frames);      /* frames taken */
    int32_t (*audio_queued)(void);                                  /* frames still waiting */
    void    (*audio_close)(void);

    /* the internet, if app.json asks for it: the body's length or < 0 */
    int32_t (*http_get)(const char *url, void *buf, uint32_t cap);

    void    (*log)(const char *line);                               /* dmesg */
    void    (*exit)(int32_t code) __attribute__((noreturn));        /* also by returning */

    /* ── table 2: HavenDOS 0.9.20.2 ── */
    void    (*pointer)(int32_t shape);                              /* HV_PTR_... over the app's content */
    /* 3D: a haven_gl_t (haven_gl.h), or 0 when the system's is older than version */
    const void *(*gl)(uint32_t version);
    int32_t (*mods)(void);                                          /* HV_MOD_... with this key, or held now */
    void    (*title)(const char *text);                             /* the window's title: a document's name */
    /* A document anywhere on the computer or a USB stick. The system asks
       for it in a window of its own, and only the paths picked there (and
       the one the app was opened with) work in the path_ calls. */
    int32_t (*pick_file)(int32_t save, const char *title, const char *exts, char *path, int32_t cap);
    int32_t (*path_size)(const char *path);
    int32_t (*path_read)(const char *path, void *buf, uint32_t cap);
    int32_t (*path_write)(const char *path, const void *buf, uint32_t n);
    int32_t (*opened_path)(char *path, int32_t cap);                /* 1: a document to open now */

    /* ── table 3: HavenDOS 0.9.20.4 ── */
    int32_t (*buttons)(void);                                       /* HV_BTN_... held down over the app's content */

    /* -- table 4: HavenDOS 0.9.21 -- */
    int32_t (*path_read_at)(const char *path, uint32_t off, void *buf, uint32_t n);     /* a piece of a document: what came, -1 */
    int32_t (*is_fullscreen)(void);
    /* Table 5: no automatic redirects. Negative on failure or incomplete body. */
    int32_t (*http_once)(const char *url, void *buf, uint32_t cap, haven_http_info_t *info);
} haven_abi_t;

/* pointer(): the arrow comes back by itself on the title bar, over menus and
   dialogs, and when the app ends */
#define HV_PTR_ARROW  0
#define HV_PTR_HIDDEN 1
#define HV_PTR_TEXT   2
#define HV_PTR_EW     3              /* resize: sideways, up and down, both diagonals */
#define HV_PTR_NS     4
#define HV_PTR_NWSE   5
#define HV_PTR_NESW   6

/* buttons() */
#define HV_BTN_LEFT   1
#define HV_BTN_RIGHT  2
#define HV_BTN_MIDDLE 4

/* the app's entry point (lib/crt0.c): the ELF's e_entry */
typedef int32_t (*haven_entry_t)(const haven_abi_t *abi);

/* An app says which table it was built for in a note the loader reads
   before running anything: section .haven, "HVAP" and the number. */
typedef struct { char magic[4]; uint32_t abi, stack, reserved; } haven_note_t;

/* keys of haven_input_t.key that are not characters */
#define HV_KEY_ESC   27
#define HV_KEY_ENTER 10
#define HV_KEY_TAB   9
#define HV_KEY_BACK  8
#define HV_KEY_F1    0x13B           /* F1..F10 are 0x13B..0x144 */
#define HV_KEY_HOME  0x147
#define HV_KEY_UP    0x148
#define HV_KEY_PGUP  0x149
#define HV_KEY_LEFT  0x14B
#define HV_KEY_RIGHT 0x14D
#define HV_KEY_END   0x14F
#define HV_KEY_DOWN  0x150
#define HV_KEY_PGDN  0x151
#define HV_KEY_INS   0x152
#define HV_KEY_DEL   0x153

/* mods() */
#define HV_MOD_SHIFT 1
#define HV_MOD_CTRL  2
#define HV_MOD_ALT   4

/* key_event codes: the key on the keyboard, not the character. Set 1 scan
   codes; keys with an E0 prefix have 0x80 added. */
#define HV_SC_ESC    0x01
#define HV_SC_1      0x02            /* 1..9, 0 are 0x02..0x0B */
#define HV_SC_MINUS  0x0C
#define HV_SC_EQUALS 0x0D
#define HV_SC_BACK   0x0E
#define HV_SC_TAB    0x0F
#define HV_SC_Q      0x10
#define HV_SC_W      0x11
#define HV_SC_E      0x12
#define HV_SC_R      0x13
#define HV_SC_Y      0x15
#define HV_SC_P      0x19
#define HV_SC_ENTER  0x1C
#define HV_SC_LCTRL  0x1D
#define HV_SC_A      0x1E
#define HV_SC_S      0x1F
#define HV_SC_D      0x20
#define HV_SC_LSHIFT 0x2A
#define HV_SC_Z      0x2C
#define HV_SC_X      0x2D
#define HV_SC_N      0x31
#define HV_SC_M      0x32
#define HV_SC_COMMA  0x33
#define HV_SC_PERIOD 0x34
#define HV_SC_SLASH  0x35
#define HV_SC_RSHIFT 0x36
#define HV_SC_LALT   0x38
#define HV_SC_SPACE  0x39
#define HV_SC_F1     0x3B            /* F1..F10 are 0x3B..0x44 */
#define HV_SC_F11    0x57
#define HV_SC_F12    0x58
#define HV_SC_RCTRL  (0x80 | 0x1D)
#define HV_SC_RALT   (0x80 | 0x38)
#define HV_SC_HOME   (0x80 | 0x47)
#define HV_SC_UP     (0x80 | 0x48)
#define HV_SC_PGUP   (0x80 | 0x49)
#define HV_SC_LEFT   (0x80 | 0x4B)
#define HV_SC_RIGHT  (0x80 | 0x4D)
#define HV_SC_END    (0x80 | 0x4F)
#define HV_SC_DOWN   (0x80 | 0x50)
#define HV_SC_PGDN   (0x80 | 0x51)
#define HV_SC_INS    (0x80 | 0x52)
#define HV_SC_DEL    (0x80 | 0x53)

#endif
