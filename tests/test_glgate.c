/* tests/test_glgate.c -- 3D in ring 3 (shell/glgate.inc) and an app that
   means harm, or is broken: calls with nonsense in them, by the hundred
   thousand. Built with the compiler's checks for memory and arithmetic, so
   that a read or a write outside what the kernel copied stops the test.
   What an app may do and what must come out is in tests/test_gl.c.

     test_glgate [rounds] [first seed]                                     */
#include "glgate_host.inc"
#include "smp_host.inc"

static long blocks, pages;
void *kmalloc(size_t n) { blocks++; return malloc(n); }
void kfree(void *p) { blocks--; free(p); }
void *pmm_alloc_contig(uint32_t n) { if (n > 4096) return 0; pages += n; return malloc((size_t)n * 4096); }
void pmm_free_contig(void *p, uint32_t n) { pages -= n; free(p); }

static uint32_t seed;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static uint32_t below(uint32_t n) { return rnd() % n; }

#define MEM (1u << 16)
static uint8_t *mem;                              /* the app's memory: checked at both ends */

static uint32_t odd(void)
{
    static const uint32_t v[] = {
        0, 1, 2, 3, 4, 7, 8, 16, 64, 255, 256, 4096, 4097, 65535, 65536, 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFFu, 0xFFFFFFFEu, 0x7F800000, 0x7FC00000, 0x3F800000, 0xBF800000u, 0x43000000,
        GL_ARRAY_BUFFER, GL_ELEMENT_ARRAY_BUFFER, GL_VERTEX_ARRAY, GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_TEXTURE_COORD_ARRAY,
        GL_FLOAT, GL_DOUBLE, GL_UNSIGNED_BYTE, GL_UNSIGNED_SHORT, GL_UNSIGNED_INT, GL_SHORT, GL_BYTE, GL_INT, GL_UNSIGNED_SHORT_5_6_5, GL_UNSIGNED_INT_8_8_8_8,
        GL_TEXTURE_2D, GL_RGBA, GL_RGB, GL_BGRA, GL_ALPHA, GL_LUMINANCE, GL_DEPTH_COMPONENT, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_BLEND, GL_FOG, GL_LIGHTING, GL_LIGHT0, GL_CULL_FACE,
        GL_SCISSOR_TEST, GL_ALPHA_TEST, GL_NORMALIZE, GL_COLOR_MATERIAL, GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_POLYGON_OFFSET_FILL, GL_MODELVIEW, GL_PROJECTION, GL_TEXTURE,
        GL_AMBIENT, GL_DIFFUSE, GL_SPECULAR, GL_POSITION, GL_SHININESS, GL_SPOT_CUTOFF, GL_FRONT, GL_BACK, GL_FRONT_AND_BACK, GL_LINE, GL_FILL, GL_POINT, GL_FLAT, GL_SMOOTH,
        GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_LINEAR, GL_NEAREST, GL_LINEAR_MIPMAP_LINEAR, GL_REPEAT, GL_CLAMP, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_GENERATE_MIPMAP,
        GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS, GL_UNPACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_ALIGNMENT, GL_COMPILE, GL_COMPILE_AND_EXECUTE,
        GL_COLOR_BUFFER_BIT, GL_DEPTH_BUFFER_BIT, GL_STENCIL_BUFFER_BIT, 0x4500, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_COLOR, GL_LESS, GL_LEQUAL, GL_ALWAYS, GL_GREATER, GL_REPLACE, GL_INCR,
    };
    uint32_t k = below(8);
    if (k < 5) return v[below(sizeof v / 4)];
    if (k == 5) return rnd();
    if (k == 6) { union { float f; uint32_t u; } x; x.f = (float)((int)below(2000) - 1000) / 100.0f; return x.u; }
    return below(40);
}
static uint32_t in_mem(void) { return (uint32_t)((uintptr_t)mem + (below(4) ? below(256) * 16 : below(MEM + 64))); }
static uint32_t in_hi(void)  { return (uint32_t)((uint64_t)(uintptr_t)mem >> 32); }

/* Any words at all, in the shape of calls. */
static void raw(void)
{
    glw_state_t *s = &glw_test_state;
    uint32_t n = 0, most = 200 + below(3000);
    while (n < most) {
        uint32_t nr = below(GLW_SHOW + 2), k = below(24), at = n++;
        if (nr == GLW_CONTEXT || nr == GLW_CREATE || nr == GLW_DESTROY) if (below(8)) nr = GLW_DRAW;
        for (uint32_t i = 0; i < k; i++) s->w[n + i] = odd();
        if (nr == GLW_CONTEXT) { k = 1; s->w[n] = 1 + below(5) / 4; }
        if ((nr == GLW_TARGET || nr == GLW_SHOW) && below(8)) { k = 5; s->w[n] = in_mem(); s->w[n + 1] = in_hi(); s->w[n + 2] = 1 + below(40); s->w[n + 3] = 1 + below(40); s->w[n + 4] = 40; }
        if (nr == GLW_ReadPixels) { k = 8; s->w[n + 6] = in_mem(); s->w[n + 7] = in_hi(); }
        if (nr == GLW_BufferData || nr == GLW_BufferSubData || nr == GLW_TexImage2D || nr == GLW_TexSubImage2D) {
            uint32_t b = nr == GLW_BufferData ? 3 : nr == GLW_BufferSubData ? 2 : 8;
            uint32_t size = below(3) ? below(2000) : odd();
            s->w[n + b] = below(4); s->w[n + b + 1] = size; s->w[n + b + 2] = in_mem(); s->w[n + b + 3] = in_hi();
            if (nr == GLW_BufferData) { s->w[n] = below(2) ? GL_ARRAY_BUFFER : GL_ELEMENT_ARRAY_BUFFER; if (below(8)) s->w[n + 2] = size; }
            if (b == 8) { s->w[n] = GL_TEXTURE_2D; s->w[n + 1] = below(4); if (nr == GLW_TexImage2D) { s->w[n + 3] = below(70); s->w[n + 4] = below(70); s->w[n + 5] = 0; } }
            k = b + 4;
            if (s->w[n + b] == GLW_HERE && size < 4000) { for (uint32_t i = 0; i < (size + 3) / 4; i++) s->w[n + k + i] = odd(); k += (size + 3) / 4; }
        }
        if (nr == GLW_DRAW && below(16)) {
            uint32_t *w = &s->w[n], arrays = 0, how = below(4), corners = below(3) ? below(40) : odd() % 5000;
            w[0] = how; w[1] = below(10); w[2] = below(4) ? below(8) : odd(); w[3] = corners;
            w[4] = below(3) == 0 ? GL_UNSIGNED_BYTE : below(2) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT; w[5] = below(4) ? below(64) : odd();
            w[6] = how == GLW_ELEMENTS_BUF ? 0 : below(4) ? 1 + below(15) : 0; w[7] = below(4) ? 0 : odd(); w[8] = w[6] ? 1 + below(4) : 0;
            k = 9;
            for (int a = 0; a < 4; a++) if (w[6] >> a & 1) {
                w[k] = 1 + below(4); w[k + 1] = below(2) ? GL_FLOAT : below(2) ? GL_UNSIGNED_BYTE : GL_DOUBLE; w[k + 2] = below(6) ? 4 + below(40) : odd() & 0x7FFFFFFF;
                w[k + 3] = below(w[8]); w[k + 4] = below(6) ? below(16) : odd(); k += 5; arrays++;
            }
            for (uint32_t b = 0; b < w[8] + (how == GLW_ELEMENTS); b++) {
                w[k] = below(16) ? GLW_THERE : below(4); w[k + 1] = below(16) ? 2000 + below(6000) : odd(); w[k + 2] = in_mem(); w[k + 3] = in_hi(); k += 4;
            }
        }
        if (!below(64)) k = below(8);                          /* cut short */
        s->w[at] = nr | k << 16;
        n += k;
    }
    s->n = below(500) ? n : odd();
}

/* The app's side with odd numbers: what a broken app does. */
static void calls(hv_glctx *c)
{
    const haven_gl_t *G = &glapp_table;
    const glw_ctx_t *x = &glw_test_state.ctx[(uintptr_t)c - 1];
    for (int i = 0; i < 300; i++) {
        void *q = mem + below(64) * 16;                        /* always with 60 KB behind it */
        uint32_t *u = (uint32_t *)(void *)(mem + below(MEM / 4) * 4);
        *u = odd();
        switch (below(14)) {
        case 0: G->ArrayPointer(c, GL_VERTEX_ARRAY + below(5), (GLint)below(5), below(2) ? GL_FLOAT : odd(), (GLsizei)below(40), !x->bind || below(8) ? q : (void *)(uintptr_t)below(99)); break;
        case 1: G->EnableClientState(c, below(2) ? GL_VERTEX_ARRAY : odd()); break;
        case 2: G->DisableClientState(c, odd()); break;
        case 3: G->DrawArrays(c, below(11), (GLint)below(20), (GLsizei)below(200)); break;
        case 4: { uint16_t *v = (uint16_t *)q; for (int k = 0; k < 90; k++) v[k] = (uint16_t)below(300); G->DrawElements(c, below(11), (GLsizei)below(90), GL_UNSIGNED_SHORT, !x->ibind || below(8) ? q : (void *)(uintptr_t)below(99)); break; }
        case 5: G->BindBuffer(c, below(2) ? GL_ARRAY_BUFFER : GL_ELEMENT_ARRAY_BUFFER, below(5)); break;
        case 6: G->BufferData(c, below(2) ? GL_ARRAY_BUFFER : GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)below(40000), below(8) ? q : 0, GL_STATIC_DRAW); break;
        case 7: { GLuint ids[70]; G->GenBuffers(c, 70, ids); G->DeleteBuffers(c, (GLsizei)below(70), below(2) ? ids : (GLuint *)q); break; }
        case 8: G->PixelStorei(c, GL_UNPACK_ROW_LENGTH, (GLint)below(100)); G->PixelStorei(c, GL_UNPACK_ALIGNMENT, 1 << below(5)); break;
        case 9: G->TexImage2D(c, GL_TEXTURE_2D, (GLint)below(3), GL_RGBA, (GLsizei)below(60), (GLsizei)below(60), 0, below(2) ? GL_RGBA : odd(), below(2) ? GL_UNSIGNED_BYTE : odd(), below(8) ? q : 0); break;
        case 10: G->Enable(c, odd()); G->Disable(c, odd()); break;
        case 11: G->Begin(c, below(10)); for (int k = 0; k < 9; k++) { float f[4]; for (int j = 0; j < 4; j++) f[j] = (float)below(400) / 100 - 2; G->TexCoord2f(c, f[1], f[2]); G->Vertex4f(c, f[0], f[1], f[2], f[3]); } if (below(8)) G->End(c); break;
        case 12: G->NewList(c, below(4), GL_COMPILE + below(2)); G->DrawArrays(c, GL_TRIANGLES, 0, 30); if (below(8)) G->EndList(c); G->CallList(c, below(4)); break;
        case 13: G->ReadPixels(c, (GLint)below(60) - 10, (GLint)below(60) - 10, (GLsizei)below(30), (GLsizei)below(30), GL_RGBA, GL_UNSIGNED_BYTE, q); G->GetError(c); break;
        }
    }
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 3000, stopped = 0, bad = 0;
    uint32_t first = argc > 2 ? (uint32_t)atoi(argv[2]) : 1;
    static uint32_t win[32 * 24 + 32];
    uint8_t *all = malloc(MEM);
    mem = all; h_lo = mem; h_len = MEM; h_px = win; h_w = 32; h_h = 24; h_catch = 1;
    for (int i = 0; i < rounds; i++) {
        volatile int k = i, way;
        seed = (first + (uint32_t)i) * 2654435761u | 1;
        h_full = !below(20);
        way = (int)below(4); h_beats = 0; t_cores = 1 + (int)below(2) * 3;
        for (uint32_t j = 0; j < MEM / 4; j++) ((uint32_t *)(void *)mem)[j] = odd();
        if (!setjmp(h_bad)) {
            const haven_gl_t *G = &glapp_table;
            hv_glctx *c = G->create();
            if (c) {
                if (below(2)) { h_lo = 0; G->target(c, win, 32, 24, 32); h_lo = mem; } else G->target(c, (uint32_t *)(void *)mem, 30, 20, 31);
                if (way == 0) calls(c);
                else for (int j = 0; j < 4; j++) { raw(); glw_test_flush(); gl_finish(&h_proc, &h_gate); if (!below(8)) h_w = 32 - (int)below(2); }
                glw_test_flush();
            }
        } else stopped++;
        /* the app is over: what shell/nativeapp.c's release() does */
        h_w = 32;
        for (int j = 0; j < GLW_CTX; j++) if (h_inst.gl[j]) { gl3d_table()->destroy(h_inst.gl[j]); h_inst.gl[j] = 0; }
        for (int j = 0; j < 24; j++) if (h_mem[j]) { free(h_mem[j]); h_mem[j] = 0; }
        memset(&h_gate, 0, sizeof h_gate); h_gate.on = 1; h_gate.w = h_words;
        memset(&glw_test_state, 0, 4096);
        if (blocks || pages) { printf("  round %d leaves %ld blocks, %ld pages\n", k, blocks, pages); bad++; blocks = pages = 0; }
        for (int j = 0; j < 32; j++) if (win[32 * 24 + j]) { printf("  round %d wrote past the window\n", k); bad++; win[32 * 24 + j] = 0; }
    }
    free(all);
    printf("  %d rounds of nonsense, %d of them stopped the app\n", rounds, stopped);
    printf("%d/2 passed\n", 2 - (bad != 0) - (stopped < rounds / 20));
    return bad || stopped < rounds / 20;
}
