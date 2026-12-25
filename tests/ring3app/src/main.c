/* An app that uses every call of the table once and checks the answer, and
   then does what an app must not, one thing a key. The same file runs in
   ring 0 and in ring 3: the answers have to be the same.
   harness/ring3apps_0922.py reads the lines it logs. */
#include <haven.h>
#include <haven_gl.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

HV_STACK(256 * 1024);
static int bad, all;
#define T(x) do { all++; if (!(x)) { bad++; hv_log("BAD line %d: %s", __LINE__, #x); } } while (0)

static void checks(void)
{
    hv_input in; int w = 0, h = 0;
    T(hv_poll(&in) == 1);
    uint32_t *c = hv_canvas(&w, &h);
    T(c && w > 100 && h > 100 && hv_width() == w && hv_height() == h);
    if (!c) return;

    /* the canvas is the one the kernel draws in */
    hv_theme t = hv_get_theme();
    T(t.size >= 10 && t.text != t.bg);
    hv_clear(0x102030);
    T(c[0] == 0x102030 && c[w * h - 1] == 0x102030);
    hv_fill(10, 10, 20, 20, 0xABCDEF);
    T(c[10 * w + 10] == 0xABCDEF && c[29 * w + 29] == 0xABCDEF && c[30 * w + 30] == 0x102030);
    c[5] = 0x55; T(c[5] == 0x55);
    hv_text(40, 10, "WWWW", 20, 1, 0xFFFFFF, 0x102030);
    int lit = 0; for (int y = 10; y < 40; y++) for (int x = 40; x < 100; x++) lit += c[y * w + x] == 0xFFFFFF;
    T(lit > 20);
    hv_round(100, 100, 50, 50, 8, 0x112233); T(c[125 * w + 125] == 0x112233);
    T(hv_text_w("mmmm", 16, 0) > hv_text_w("ii", 16, 0) && hv_text_h(16) >= 10);
    static char lng[5000]; memset(lng, 'x', sizeof lng - 1);
    hv_text_max(0, 200, lng, 16, 0, 0xFFFFFF, 0, 100);              /* longer than the kernel takes */

    /* controls: nobody clicks, nothing changes */
    int on = 1, chk = 0, focus = 0, sel = 700, top = 0;
    char field[64] = "typed before"; static const char *items[1000]; static char names[1000][8];
    for (int i = 0; i < 1000; i++) { snprintf(names[i], 8, "n%d", i); items[i] = names[i]; }
    T(!hv_button(10, 60, 80, 24, "Button", 0) && !hv_toggle(10, 90, 120, 24, "Toggle", &on) && on == 1);
    T(!hv_checkbox(10, 120, 120, 24, "Check", &chk) && chk == 0);
    T(!hv_textfield(10, 150, 120, 28, field, sizeof field, &focus, "hint") && !strcmp(field, "typed before") && !focus);
    T(!hv_list(150, 60, 120, 150, items, 1000, &sel, &top) && sel == 700 && top > 600 && top <= 700);     /* it scrolls there */
    hv_progress(10, 180, 100, 10, 50);

    /* memory: big, zero, separate, and used again after it was freed */
    char *a = hv_sys->mem_alloc(20 << 20), *b = hv_sys->mem_alloc(5000);
    T(a && b && a != b && !a[0] && !a[(20 << 20) - 1]);
    if (a && b) { memset(a, 1, 20 << 20); T(!b[0] && !b[4999]); }
    hv_sys->mem_free(a);
    a = hv_sys->mem_alloc(1 << 20); T(a && !a[0] && !a[(1 << 20) - 1]);
    hv_sys->mem_free(a); hv_sys->mem_free(b);
    T(!hv_sys->mem_alloc(0) && !hv_sys->mem_alloc(0xFFFFFFFFu));
    char *m = malloc(3000000); T(m != 0); free(m);

    /* time */
    uint32_t t0 = hv_ms(); hv_sleep(120); uint32_t t1 = hv_ms() - t0;
    T(t1 >= 100 && t1 < 3000);
    hv_date d = hv_now(); T(d.year > 2020 && d.month >= 1 && d.month <= 12);
    T(hv_sys->entropy() != hv_sys->entropy());
    /* the FPU survives a call and other tasks */
    volatile double f = 1.0; for (int i = 0; i < 40; i++) { f = f * 1.5 + 0.25; if (i % 10 == 0) hv_sleep(1); }
    double g = 1.0; for (int i = 0; i < 40; i++) g = g * 1.5 + 0.25;
    T(f == g);

    /* files */
    static char data[70001], back[70010];
    for (int i = 0; i < (int)sizeof data; i++) data[i] = (char)(i * 7);
    T(hv_write("big.bin", data, sizeof data) == (int)sizeof data && hv_file_size("big.bin") == (int)sizeof data);
    T(hv_read("big.bin", back, sizeof back) == (int)sizeof data && !memcmp(data, back, sizeof data) && !back[sizeof data]);
    T(hv_write("two.txt", "hello", 5) == 5);
    char name[64]; int seen = 0;
    for (int i = 0; hv_sys->file_list(i, name, sizeof name); i++) seen += !strcasecmp(name, "big.bin") || !strcasecmp(name, "two.txt");
    T(seen == 2);
    T(hv_delete("two.txt") == 0 && hv_file_size("two.txt") == -1 && hv_read("two.txt", back, 10) == -1);
    T(hv_write("../x", "no", 2) == -1 && hv_file_size("../APP.INF") == -1);
    T(!hv_opened(name, sizeof name) && hv_opened_size() == -1);
    char path[200] = ""; T(!hv_opened_path(path, sizeof path));
    T(hv_path_size("/APPS/SOURCE") == -1 && hv_path_read("/etc/passwd", back, 10) == -1 && hv_path_write("/x", "a", 1) == -1 && hv_path_read_at("/x", 0, back, 10) == -1);

    /* the clipboard */
    T(hv_copy("clip text", 9) == 9 && hv_paste(back, sizeof back) == 9 && !strcmp(back, "clip text"));
    T(hv_paste(back, 5) == 4 && !strcmp(back, "clip"));

    /* input, sound, the window, the internet it did not ask for */
    int code = 0, down = 0, dx = 9, dy = 9;
    T(!hv_key_event(&code, &down)); hv_mouse_motion(&dx, &dy); T(dx == 0 && dy == 0);
    T(hv_buttons() == 0 && hv_mods() == 0); hv_pointer(HV_PTR_TEXT); hv_pointer(HV_PTR_ARROW);
    static int16_t snd[4000];
    if (hv_audio_open(22050)) { T(hv_audio_write(snd, 2000) == 2000 && hv_audio_queued() > 0); hv_audio_close(); hv_log("sound was tried"); }
    hv_title("Ring 3 test: checked"); T(!hv_is_fullscreen());
    T(hv_http_get("http://10.0.2.2/", back, 100) == -1);
}

/* 3D: in ring 3 the calls are written down and done together (ring3/glwire.h) */
static uint32_t px(const uint32_t *c, int w, int x, int y) { return c[y * w + x] & 0xFFFFFF; }
static void flat2d(int w, int h)
{
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, w, h, 0, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}
static void checks3d(void)
{
    hv_input in; int w = 0, h = 0;
    T(hv_poll(&in) == 1 && hv_gl_begin());
    uint32_t *c = hv_canvas(&w, &h);
    if (!c) return;
    flat2d(w, h);
    T(strstr((const char *)glGetString(GL_VERSION), "1.5") && glGetError() == GL_NO_ERROR);
    glClearColor(0, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColor3ub(255, 0, 0); glRecti(20, 20, 120, 120); hv_gl_end();
    T(px(c, w, 5, 5) == 0x0000FF && px(c, w, 70, 70) == 0xFF0000 && px(c, w, 121, 70) == 0x0000FF);
    /* the kernel's own drawing goes over it, not under it */
    hv_gl_begin(); glColor3ub(0, 255, 0); glRecti(20, 20, 120, 120); hv_fill(40, 40, 20, 20, 0xABCDEF); hv_gl_end();
    T(px(c, w, 50, 50) == 0xABCDEF && px(c, w, 30, 30) == 0x00FF00);
    /* corners in the app's memory, mixed with their colours; changed right after */
    static struct { float x, y; unsigned char c[4]; } v[40000]; static unsigned short ix[60000];
    for (int i = 0; i < 40000; i++) { v[i].x = (float)(150 + (i % 4 == 1 || i % 4 == 2 ? 50 : 0)); v[i].y = (float)(20 + (i % 4 >= 2 ? 50 : 0)); v[i].c[0] = 255; v[i].c[1] = 255; v[i].c[2] = 0; v[i].c[3] = 255; }
    for (int i = 0; i < 10000; i++) { static const int q[6] = { 0, 1, 2, 0, 2, 3 }; for (int k = 0; k < 6; k++) ix[i * 6 + k] = (unsigned short)(i * 4 + q[k]); }
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof v[0], &v[0].x); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof v[0], v[0].c);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, ix); glDrawElements(GL_TRIANGLES, 600, GL_UNSIGNED_SHORT, ix + 59400);
    glDrawArrays(GL_QUADS, 0, 40000);
    v[0].c[0] = 0; for (int i = 0; i < 40000; i++) v[i].x = 0;
    hv_gl_end(); T(px(c, w, 170, 40) == 0xFFFF00 && px(c, w, 5, 40) == 0x0000FF);
    glDisableClientState(GL_COLOR_ARRAY);
    /* the same from a buffer, and what does not fit in it */
    static const float tri[8] = { 220, 20, 270, 20, 270, 70, 220, 70 };
    GLuint b[2], ids[100]; glGenBuffers(2, b); glBindBuffer(GL_ARRAY_BUFFER, b[0]); glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    glVertexPointer(2, GL_FLOAT, 0, 0); glColor3ub(0, 255, 255); glDrawArrays(GL_QUADS, 0, 4); glDrawArrays(GL_QUADS, 4, 4000);
    hv_gl_end(); T(px(c, w, 240, 40) == 0x00FFFF && glGetError() == GL_NO_ERROR);
    glBufferSubData(GL_ARRAY_BUFFER, 30, 8, tri); T(glGetError() == GL_INVALID_VALUE);
    glDeleteBuffers(2, b); glDisableClientState(GL_VERTEX_ARRAY);
    /* a texture that is too big to go along with the calls, and back out */
    static uint32_t tex[256 * 256], back[64 * 64]; GLuint t;
    for (int i = 0; i < 65536; i++) tex[i] = 0xFF000000u | (uint32_t)(i & 255) << 16 | (uint32_t)(i >> 8);
    glGenTextures(1, &t); glGenTextures(100, ids); T(t && ids[99] == ids[0] + 99);
    glBindTexture(GL_TEXTURE_2D, t); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_BGRA, GL_UNSIGNED_BYTE, tex); memset(tex, 0, sizeof tex);
    glEnable(GL_TEXTURE_2D); glColor3f(1, 1, 1);
    glBegin(GL_QUADS); glTexCoord2f(0, 0); glVertex2i(0, 0); glTexCoord2f(1, 0); glVertex2i(256, 0); glTexCoord2f(1, 1); glVertex2i(256, 256); glTexCoord2f(0, 1); glVertex2i(0, 256); glEnd();
    glDisable(GL_TEXTURE_2D);
    glReadPixels(0, h - 64, 64, 64, GL_BGRA, GL_UNSIGNED_BYTE, back);
    hv_gl_end(); T(px(c, w, 200, 100) == (200 << 16 | 100) && (back[10 * 64 + 20] & 0xFFFFFF) == (20 << 16 | (63 - 10)));
    /* a picture of the app's own size, stretched over the window; settings; a list */
    float m[16]; glLineWidth(3); glGetFloatv(GL_LINE_WIDTH, m); T(m[0] == 3);
    GLuint l = glGenLists(1); glNewList(l, GL_COMPILE); glRecti(0, 0, 50, 40); glEndList(); T(glIsList(l) && !glIsList(l + 5));
    hv_gl_resolution(100, 80); T(hv_gl_begin()); flat2d(100, 80); glClear(GL_COLOR_BUFFER_BIT); glColor3ub(255, 0, 255); glCallList(l); hv_gl_end();
    T(px(c, w, w / 4, h / 4) == 0xFF00FF && px(c, w, w * 3 / 4, h / 4) == 0x0000FF);
    hv_gl_resolution(0, 0); T(hv_gl_begin() && glGetError() == GL_NO_ERROR);
}
/* 100 boxes of 100 corners, one call for each: how fast the calls are */
static void speed3d(void)
{
    hv_input in; int w, h, n = 0; uint32_t t0 = hv_ms();
    while (n < 20 && hv_poll(&in)) {
        if (!hv_gl_begin()) break;
        hv_canvas(&w, &h); flat2d(w, h);
        for (int i = 0; i < 200; i++) { glBegin(GL_TRIANGLES); for (int k = 0; k < 99; k++) { glColor3ub((GLubyte)k, 9, 9); glVertex2f((float)(300 + k % 3), (float)(300 + (k & 1))); } glEnd(); }
        hv_gl_end(); n++;
    }
    hv_log("3D: 800000 calls took %u ms", (unsigned)(hv_ms() - t0));
}
/* what an app must not do with it */
static void bad3d(int how)
{
    const haven_gl_t *G = (const haven_gl_t *)hv_sys->gl(1); hv_glctx *c = G->create();
    uint32_t *state = (uint32_t *)(((uintptr_t)G & ~(uintptr_t)0xFFFFF) + 0x100000);         /* where the calls lie */
    int w, h; uint32_t *p = hv_canvas(&w, &h);
    G->target(c, p, w, h, w);
    if (how == 1) { hv_log("3D from the kernel's memory"); G->EnableClientState(c, GL_VERTEX_ARRAY); G->ArrayPointer(c, GL_VERTEX_ARRAY, 3, GL_FLOAT, 0, (void *)0x100000); G->DrawArrays(c, GL_TRIANGLES, 0, 30000); G->GetError(c); }
    if (how == 2) { hv_log("a texture from the kernel's memory"); G->TexImage2D(c, GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0x100000); G->GetError(c); }
    if (how == 3) { hv_log("nonsense for 3D calls"); for (int i = 0; i < 60000; i++) state[1000 + i] = (uint32_t)i * 2654435761u; state[0] = 60000; G->GetError(c); }
    if (how == 4) {
        hv_log("3D without end");
        for (int i = 1; i <= 30; i++) { G->NewList(c, (GLuint)i, GL_COMPILE); if (i > 1) { G->CallList(c, (GLuint)i - 1); G->CallList(c, (GLuint)i - 1); } else G->Color4f(c, 1, 1, 1, 1); G->EndList(c); }
        G->CallList(c, 30); G->GetError(c);
    }
    hv_log("it went through");
}

static __attribute__((noinline)) int deep(int n) { volatile char b[4096]; b[0] = (char)n; return n > 1000000 ? 0 : deep(n + 1) + b[0]; }

int main(void)
{
    checks(); checks3d();
    uint32_t t = hv_ms(); for (int i = 0; i < 20000; i++) hv_text_h(16);
    hv_log("20000 calls took %u ms", (unsigned)(hv_ms() - t));
    speed3d();
    hv_log("checked: %d of %d good", all - bad, all);
    hv_input in; int w, h, n = 0, key = 0, k = 0;
    while (hv_poll(&in)) {
        uint32_t *c = hv_canvas(&w, &h);
        if (!c) continue;
        if (in.key > 0) key = in.key;
        for (int i = 0; i < w * h; i++) c[i] = (uint32_t)((i % w) ^ (n + i / w)) & 0xFF;       /* all of it, all the time */
        hv_textf(10, 10, 20, 1, 0xFFFFFF, 0, "%d x %d, frame %d, key %d", w, h, ++n, key);
        if (n % 40 == 0) hv_log("alive, frame %d, %d x %d", n, w, h);
        switch (in.key) {
        case 'r': hv_log("reading the kernel"); n = *(volatile int *)0x100000; hv_log("read %d", n); break;
        case 'w': hv_log("writing the kernel"); *(volatile int *)0x100000 = 1; hv_log("wrote"); break;
        case 'n': hv_log("reading address 0"); n = *(volatile int *)0; hv_log("read %d", n); break;
        case 'p': hv_log("handing over the kernel's address"); n = hv_write("leak.bin", (void *)0x100000, 64); hv_log("it wrote %d", n); break;
        case 'q': hv_log("asking for an answer in the kernel"); hv_read("big.bin", (void *)0x100000, 64); hv_log("it read"); break;
        case 'i': hv_log("cli"); __asm__ volatile("cli"); hv_log("cli done"); break;
        case 't': hv_log("changing the table"); *(volatile uint32_t *)hv_sys = 99; hv_log("changed"); break;
        case 's': hv_log("a stack without end"); deep(0); hv_log("it ended"); break;
        case 'h': hv_log("hanging"); for (;;) __asm__ volatile("");
        case 'm': while (malloc(40 << 20)) k++; hv_log("memory: %d pieces of 40 MB", k); break;
        case '1': case '2': case '3': case '4': bad3d(in.key - '0'); break;
        case 'x': hv_log("leaving"); return 7;
        }
    }
    hv_log("the window was closed");
    return 0;
}
