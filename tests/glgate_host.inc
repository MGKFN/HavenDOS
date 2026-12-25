/* tests/glgate_host.inc -- both sides of 3D in ring 3 (ring3/glapp.c and
   shell/glgate.inc) in one program on a PC, with stand-ins for the kernel
   around them. For tests/test_gl.c -DGL_RING3 and tests/test_glgate.c. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ring3/glwire.h"
#include "../include/gl3d.h"

glw_state_t glw_test_state;
#undef GLSTATE_AT
#define GLSTATE_AT ((uintptr_t)&glw_test_state)

typedef struct { hv_glctx *gl[GLW_CTX]; } inst_t;
struct uproc { int x; };
static inst_t h_inst;
static struct uproc h_proc;
static jmp_buf h_bad; static int h_catch;
static const uint8_t *h_lo; static size_t h_len;             /* fuzzing: all that the "app" has */
static uint32_t *h_px; static int32_t h_w, h_h;               /* its window */
static void *h_mem[64];

static inst_t *me(void) { return &h_inst; }
static void user_bad(struct uproc *p, uintptr_t at)
{
    (void)p;
    if (h_catch) longjmp(h_bad, 1);
    printf("  the app would have been stopped (%p)\n", (void *)at); abort();
}
static void room(struct uproc *p, uintptr_t at, uintptr_t n, int write)
{
    (void)write;
    if (!h_lo) return;
    if (at >= GLSTATE_AT && n <= sizeof glw_test_state && at - GLSTATE_AT <= sizeof glw_test_state - n) return;
    if (at < (uintptr_t)h_lo || n > h_len || at - (uintptr_t)h_lo > h_len - n) user_bad(p, at);
}
static void in(struct uproc *p, void *k, uintptr_t at, uintptr_t n)        { room(p, at, n, 0); memcpy(k, (const void *)at, n); }
static void out(struct uproc *p, uintptr_t at, const void *k, uintptr_t n) { room(p, at, n, 1); memcpy((void *)at, k, n); }
static void *a_alloc(uint32_t n) { for (int i = 0; i < 24; i++) if (!h_mem[i]) return h_mem[i] = calloc(1, n); return 0; }
static void a_free(void *q) { for (int i = 0; q && i < 24; i++) if (h_mem[i] == q) { free(q); h_mem[i] = 0; } }
static uint32_t *a_canvas(int32_t *w, int32_t *h) { *w = h_w; *h = h_h; return h_px; }
static uintptr_t user_canvas(struct uproc *p, uint32_t *px, uint32_t n) { (void)p; (void)n; return (uintptr_t)px; }
static int gl_there(struct uproc *p, uintptr_t at, uintptr_t n) { (void)p; return !h_lo || (at >= (uintptr_t)h_lo && n <= h_len && at - (uintptr_t)h_lo <= h_len - n); }
static int h_full;
static int gl_room(uint32_t n) { (void)n; return !h_full; }
static uint32_t h_beats;                                      /* since the app started; a kernel looks at the clock */
static uint32_t boot_ms(void) { return 0; }
static void gl_long(void *p) { if (h_catch && ++h_beats > 2000) user_bad((struct uproc *)p, 0); }

#include "../shell/glgate.inc"

static uint32_t h_words[GLW_WORDS];
static gate3_t h_gate = { .on = 1, .w = h_words };
void glw_test_flush(void) { gl_drain(&h_proc, &h_gate); }
extern const haven_gl_t glapp_table;
