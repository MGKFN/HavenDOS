/* shell/appgate.inc -- the App Library's apps in ring 3. Part of
   shell/nativeapp.c, whose a_...() functions do the work for both kinds.

   An app reaches the system through one thing: the table of functions it
   is started with (sdk/include/haven_abi.h). In ring 0 those are the
   kernel's own. In ring 3 the app gets a table in its own memory, of
   little functions that each do nothing but int 0x80 with their place in
   the table; gate() below is where that arrives. So an app's file is the
   same for both, and an app made before ring 3 runs in it as it is.

   THE RULES HERE
   - Nothing of the app's is used where it lies. Text, numbers and data are
     copied in, and what comes back is copied out, through its own page
     tables. An address it may not use ends the app (user_bad()), as it
     would have if the app had used it.
   - Every size is cut before memory is asked for.
   - A buffer comes from a_alloc(): if the app ends in the middle of a
     call, release() finds it.
   - The canvas is on only DURING a call. What px_...() draws in is one
     setting for the whole system, and between two calls another task may
     have its turn. draw() turns it on, the end of gate() turns it off.
   - The app draws in its window's own pixels, not in a copy: user_canvas()
     lends them, user_unshare() takes them back.

   3D has a gate of its own, shell/glgate.inc, and is the only thing that
   does not come here call by call. */

#define NR(f)   ((uint32_t)((__builtin_offsetof(haven_abi_t, f) - __builtin_offsetof(haven_abi_t, frame)) / sizeof(void *)))
#define NCALLS  ((uint32_t)((sizeof(haven_abi_t) - __builtin_offsetof(haven_abi_t, frame)) / sizeof(void *)))
#define TEXTCAP 1024
#define PIECE   (1u << 20)
#define DATAMAX (64u << 20)

static int32_t  I(struct uproc *p, int k) { return (int32_t)user_arg(p, k); }
static uint32_t U(struct uproc *p, int k) { return (uint32_t)user_arg(p, k); }

static void in(struct uproc *p, void *k, uintptr_t at, uintptr_t n)        { if (vmm_copy_in(user_space(p), k, at, n) != 0) user_bad(p, at); }
static void out(struct uproc *p, uintptr_t at, const void *k, uintptr_t n) { if (vmm_copy_out(user_space(p), at, k, n) != 0) user_bad(p, at); }
static void room(struct uproc *p, uintptr_t at, uintptr_t n, int write)    { if (!vmm_user_ok(user_space(p), at, n, write)) user_bad(p, at); }

/* A string; what does not fit is left off. */
static int text_at(struct uproc *p, uintptr_t at, char *b, int cap)
{
    int n = 0;
    while (n < cap - 1) {
        uintptr_t part = 4096u - ((at + (uintptr_t)n) & 4095u);
        if (part > (uintptr_t)(cap - 1 - n)) part = (uintptr_t)(cap - 1 - n);
        if (vmm_copy_in(user_space(p), b + n, at + (uintptr_t)n, part) != 0) return -1;
        for (uintptr_t i = 0; i < part; i++, n++) if (!b[n]) return n;
    }
    b[n] = 0;
    return n;
}
static const char *T(struct uproc *p, int k, char *b, int cap)
{
    uintptr_t at = user_arg(p, k);
    if (text_at(p, at, b, cap) < 0) user_bad(p, at);
    return b;
}
/* the same where the table allows none: 0 */
static const char *T0(struct uproc *p, int k, char *b, int cap) { return user_arg(p, k) ? T(p, k, b, cap) : 0; }

/* A list of strings, of which at most `most` are taken. */
static int texts(struct uproc *p, int k, int n, const char **v, char *b, int each, int most)
{
    uintptr_t at = user_arg(p, k), s;
    if (n > most) n = most;
    for (int i = 0; i < n; i++) {
        in(p, &s, at + (uintptr_t)i * sizeof s, sizeof s);
        if (text_at(p, s, b + i * each, each) < 0) user_bad(p, s);
        v[i] = b + i * each;
    }
    return n < 0 ? 0 : n;
}
typedef struct { struct uproc *p; uintptr_t at; char b[256]; } lines_t;
static const char *line_at(void *ctx, int k)
{
    lines_t *l = (lines_t *)ctx; uintptr_t s;
    in(l->p, &s, l->at + (uintptr_t)k * sizeof s, sizeof s);
    if (text_at(l->p, s, l->b, sizeof l->b) < 0) user_bad(l->p, s);
    return l->b;
}

/* The canvas on, for this call. The window may be gone since the last one:
   then nothing is drawn, and the next frame() tells the app. */
static void draw(inst_t *m) { if (m->open && !px_canvas_active() && !pxui_begin()) m->open = 0; }

/* Reading: `size` is what there is. The kernel's readers put a 0 behind
   the data where there is room, and so it goes on. */
enum { FROM_OWN, FROM_OPENED, FROM_PATH, FROM_PY, FROM_SYS };
static int32_t py_read(const char *name, void *k, uint32_t cap);
static int32_t g_read(struct uproc *p, int from, const char *name, uintptr_t buf, uint32_t cap, int32_t size)
{
    if (size < 0) return -1;
    if (cap > (uint32_t)size + 1u) cap = (uint32_t)size + 1u;
    if (!cap) return 0;
    room(p, buf, cap, 1);
    char *k = (char *)a_alloc(cap);
    if (!k) return -1;
    int32_t r = from == FROM_OWN ? a_fread(name, k, cap) : from == FROM_OPENED ? a_oread(k, cap) : from == FROM_PY ? py_read(name, k, cap) : from == FROM_SYS ? vfs_read(name, k, cap) : a_pread(name, k, cap);
    if (r > (int32_t)cap) r = (int32_t)cap;
    if (r >= 0) out(p, buf, k, (uint32_t)r < cap ? (uint32_t)r + 1u : cap);
    a_free(k);
    return r;
}
static int32_t g_read_at(struct uproc *p, const char *path, uint32_t off, uintptr_t buf, uint32_t n)
{
    room(p, buf, n, 1);
    uint32_t done = 0;
    char *k = n ? (char *)a_alloc(n < PIECE ? n : PIECE) : 0;
    if (n && !k) return -1;
    while (done < n) {
        uint32_t part = n - done < PIECE ? n - done : PIECE;
        int32_t r = a_preadat(path, off + done, k, part);
        if (r < 0) { a_free(k); return done ? (int32_t)done : -1; }
        out(p, buf + done, k, (uint32_t)r);
        done += (uint32_t)r;
        if ((uint32_t)r < part) break;
    }
    a_free(k);
    return (int32_t)done;
}
/* The app's data, for a call that takes it. 0: no memory. */
static char *g_data(struct uproc *p, uintptr_t buf, uint32_t n)
{
    room(p, buf, n, 0);
    char *k = (char *)a_alloc(n + 1u);
    if (k) in(p, k, buf, n);
    return k;
}

/* ── 3D ───────────────────────────────────────────────────────────── */

/* What it may not take: the rest of the system needs it. */
static int gl_room(uint32_t n) { return pmm_low_free_blocks() > n / 4096u + 2048u; }
static int gl_there(struct uproc *p, uintptr_t at, uintptr_t n) { return vmm_user_ok(user_space(p), at, n, 1); }
static void gl_long(void *arg);
#include "glgate.inc"
#include "../ring3/pywire.h"
#include "../ring3/syswire.h"
#include "../include/wm.h"
static gate3_t g_g3[NINST];
#define G3(m) (&g_g3[(m) - g_i])
_Static_assert(NGL == GLW_CTX && SYS_APP + NCALLS < GLW_SYS, "ring3/glwire.h");
_Static_assert(GLAPP_AT == USER_START + (1u << 20) && GLSTATE_AT == USER_START + (2u << 20), "ring3/glwire.h");

__asm__(".section .rodata\n.balign 16\nglapp_bin:\n"
#ifdef __x86_64__
        ".incbin \"build64/glapp.bin\"\n"
#else
        ".incbin \"ring3/build/glapp.bin\"\n"
#endif
        "glapp_end:\n.previous\n");
extern const uint8_t glapp_bin[], glapp_end[];

/* The app's table of 3D functions; 0: none. */
static uintptr_t gl_start(struct uproc *p, uint32_t version)
{
    gate3_t *g = G3(me());
    uint32_t n = (uint32_t)(glapp_end - glapp_bin);
    haven_gl_t t;
    if (version > HV_GL_VERSION) return 0;
    if (g->on) return GLAPP_AT;
    memcpy(&t, glapp_bin, sizeof t);
    if (t.size != sizeof t || (uintptr_t)t.show - GLAPP_AT >= n) { a_log("3D: ring3/glapp.c was built wrong"); return 0; }
    if (!gl_room(sizeof(glw_state_t)) || !(g->w = (uint32_t *)a_alloc(GLW_WORDS * 4u))) return 0;
    if (user_put(p, GLAPP_AT, glapp_bin, n) != 0 || user_put(p, GLSTATE_AT, 0, sizeof(glw_state_t)) != 0) { a_free(g->w); g->w = 0; return 0; }
    g->on = 1;
    return GLAPP_AT;
}
/* kernel/gl.c, in the middle of a call's drawing. After three seconds the
   rest of the system gets its turn now and then, or the X of the app's
   window could not even be clicked. The window may then be another size,
   and there is no going on in the old pixels. */
static void gl_long(void *arg)
{
    struct uproc *p = (struct uproc *)arg;
    gate3_t *g = G3(me());
    uint32_t t = boot_ms();
    if (t - g->t0 < 3000u || t - g->turn < 50u) return;
    kpoll_turn();
    g->turn = boot_ms();
    if (gl_moved(g)) user_stop(p);
    user_check(p);
}
/* The calls that can neither see a picture nor change one. */
static int gl_quiet(uint32_t nr)
{
    return nr == NR(ms) || nr == NR(key_event) || nr == NR(mods) || nr == NR(buttons) || nr == NR(mouse_motion) || nr == NR(pointer) || nr == NR(date) ||
           nr == NR(entropy) || nr == NR(audio_write) || nr == NR(audio_queued) || nr == NR(mem_alloc) || nr == NR(mem_free) || nr == NR(gl) || nr == NR(log);
}

/* ── the Python interpreter's own calls (ring3/pywire.h) ──────────── */

/* A name in the app's folder: what haven_resolve() lets a Python app have.
   "DATA/..." is what it saved. */
static int py_path(char *full, const char *name)
{
    if (!haven_name_ok(name, 1)) return 0;
    strcpy(full, me()->root); strcat(full, "/"); strcat(full, name);
    return 1;
}
static int32_t py_read(const char *name, void *k, uint32_t cap)
{
    char f[96];
    return py_path(f, name) && vfs_exists(f) && !vfs_is_dir(f) ? vfs_read(f, (char *)k, cap) : -1;
}
static int32_t py_http(struct uproc *p, inst_t *m)
{
    pyw_http_t h;
    char url[2048];
    uint32_t cap = U(p, 2);
    uintptr_t at = user_arg(p, 1);
    memset(&h, 0, sizeof h);
    T(p, 0, url, sizeof url);
    if (!m->net || !cap || cap > DATAMAX || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return -1;
    room(p, at, cap, 1);
    http_resp_t r; memset(&r, 0, sizeof r);
    r.body = (uint8_t *)a_alloc(cap); r.body_max = (int)cap; r.follow_redirect = 1;
    if (!r.body) return -1;
    h.rc = http_get(url, &r);
    h.status = r.status; h.len = r.body_len < 0 ? 0 : r.body_len > (int)cap ? (int)cap : r.body_len;
    if (h.rc < 0) strncpy(h.why, http_strerror(h.rc), sizeof h.why - 1);
    else out(p, at, r.body, (uint32_t)h.len);
    a_free(r.body);
    out(p, user_arg(p, 3), &h, sizeof h);
    return 0;
}
static int32_t py_gate(struct uproc *p, inst_t *m, uint32_t nr)
{
    char a[256], f[96];
    switch (nr) {
    case PYW_START: {
        pyw_start_t s; memset(&s, 0, sizeof s);
        strncpy(s.main, m->pymain, sizeof s.main - 1); s.net = m->net;
        out(p, user_arg(p, 0), &s, sizeof s);
        return 0; }
    case PYW_STAT:
        T(p, 0, a, 64);
        return !py_path(f, a) || !vfs_exists(f) ? 0 : vfs_is_dir(f) ? 2 : 1;
    case PYW_READ:
        T(p, 0, a, 64);
        return g_read(p, FROM_PY, a, user_arg(p, 1), U(p, 2), py_path(f, a) ? size_at(f) : -1);
    case PYW_OUT:
        for (uint32_t at = 0, n = U(p, 1); at < n && at < 65536u; at += sizeof a) {
            uint32_t part = n - at < sizeof a ? n - at : (uint32_t)sizeof a;
            in(p, a, user_arg(p, 0) + at, part);
            if (m->pyout) m->pyout(a, (int)part);
        }
        return 0;
    case PYW_WHEEL: pxui_take_wheel(I(p, 0) != 0); return 0;
    case PYW_HTTP:  return py_http(p, m);
    }
    return -1;
}

/* ── a built-in app's own calls (ring3/syswire.h) ─────────────────── */

/* HOME/<who is signed in>/<one of its files>, and nothing else. Makes the
   folder. */
static int sys_path(inst_t *m, const char *path, int make)
{
    extern const char *current_username(void);
    const char *u = current_username(), *f = m->files;
    char want[96];
    if (!u || !u[0]) u = "guest";
    strcpy(want, "HOME/"); strncat(want, u, 38);
    if (make && !vfs_is_dir(want)) vfs_mkdir(want);
    strcat(want, "/");
    int n = (int)strlen(want);
    while (*f) {
        int k = n;
        while (*f && *f != ' ' && k < (int)sizeof want - 1) want[k++] = *f++;
        want[k] = 0;
        if (!strcmp(want, path)) return 1;
        while (*f && *f != ' ') f++;
        while (*f == ' ') f++;
    }
    klog(KLOG_WARN, "app %s: may not use %s", m->id, path);
    return 0;
}
static int32_t sys_gate(struct uproc *p, inst_t *m, uint32_t nr)
{
    char a[TEXTCAP];
    syw_text_t t;
    int32_t r = 0;
    switch (nr) {
    case SYW_START: memset(a, 0, 16); strncpy(a, m->id, 15); out(p, user_arg(p, 0), a, 16); break;
    case SYW_BEGIN: r = m->open = pxui_begin(); m->shown = 0; break;
    case SYW_INPUT: {
        int32_t ms = I(p, 1);
        room(p, user_arg(p, 0), sizeof m->in, 1);
        m->open = 0;
        r = 1;
        if (ms < 0) { cpu_speed_games(); pxui_poll(&m->in); }
        else r = ms ? pxui_wait_max(&m->in, (uint32_t)ms) : pxui_wait(&m->in);
        m->kmods = m->in.key >= 0 ? keyboard_key_mods() : -1;
        user_seen(p);
        out(p, user_arg(p, 0), &m->in, sizeof m->in);
        break; }
    case SYW_CLOSE: r = chrome_take_close && chrome_take_close(); break;
    case SYW_TEXT:
        T(p, 0, a, sizeof a); in(p, &t, user_arg(p, 1), sizeof t);
        draw(m);
        if (m->open) r = px_text(t.x, t.y, a, px_or(t.px), t.bold, t.fg & 0xFFFFFFu, t.bg & 0xFFFFFFu, t.maxw);
        break;
    case SYW_ICON:
        in(p, &t, user_arg(p, 0), sizeof t);
        draw(m);
        if (m->open) px_icon(t.x, t.y, t.bold, t.px < 1 ? 1 : t.px > 128 ? 128 : t.px, t.bg & 0xFFFFFFu);
        break;
    case SYW_ICON_FIND: r = wm_icon_find(T(p, 0, a, 64)); break;
    case SYW_ICON_SIZE: r = px_icon_size(I(p, 0)); break;
    case SYW_USER: {
        extern const char *current_username(void);
        const char *u = current_username();
        memset(a, 0, 40); if (u) strncpy(a, u, 39);
        out(p, user_arg(p, 0), a, 40);
        break; }
    case SYW_READ:
        T(p, 0, a, 128);
        r = sys_path(m, a, 0) ? g_read(p, FROM_SYS, a, user_arg(p, 1), U(p, 2), size_at(a)) : -1;
        break;
    case SYW_WRITE: {
        uint32_t n = U(p, 2);
        T(p, 0, a, 128);
        char *k = n <= SYW_FILE_MAX && sys_path(m, a, 1) ? g_data(p, user_arg(p, 1), n) : 0;
        r = k ? vfs_write(a, k, n) : -1;
        a_free(k);
        break; }
    case SYW_FRONT: r = task_is_front(); break;
    default: r = -1;
    }
    if (px_canvas_active()) pxui_end();
    return r;
}

static uintptr_t gate(struct uproc *p, uint32_t nr)
{
    inst_t *m = me();
    if (nr == GLW_SYS - SYS_APP) { gl_drain(p, G3(m)); return 0; }
    if (m->pymain && nr >= PYW_SYS - SYS_APP && nr < PYW_END - SYS_APP) return (uintptr_t)(intptr_t)py_gate(p, m, nr + SYS_APP);
    if (m->files && nr >= SYW_SYS - SYS_APP && nr < SYW_END - SYS_APP) return (uintptr_t)(intptr_t)sys_gate(p, m, nr + SYS_APP);
    if (G3(m)->on && !gl_quiet(nr)) { gl_drain(p, G3(m)); gl_finish(p, G3(m)); }
    char a[TEXTCAP], b[TEXTCAP];
    int32_t x = 0, y = 0, r = 0;
    uintptr_t at, big = 0; int wide = 0;             /* an address as the answer */

    switch (nr) {
    /* the window */
    case NR(frame): {
        haven_input_t i;
        int32_t wait = I(p, 1);
        at = user_arg(p, 0);
        if (at) room(p, at, sizeof i, 1);
        draw(m);
        r = a_frame(&i, wait);
        user_seen(p);
        if (at) out(p, at, &i, sizeof i);
        break; }
    case NR(canvas): {
        uint32_t *c = a_canvas(&x, &y);
        wide = 1;
        if (c && !(big = user_canvas(p, c, (uint32_t)x * (uint32_t)y * 4u))) x = y = 0;
        if ((at = user_arg(p, 0))) out(p, at, &x, 4);
        if ((at = user_arg(p, 1))) out(p, at, &y, 4);
        break; }
    case NR(present):    draw(m); a_present(); break;
    case NR(fullscreen): a_fullscreen(I(p, 0)); break;
    case NR(is_fullscreen): r = a_is_full(); break;
    case NR(key_event):
        room(p, user_arg(p, 0), 4, 1); room(p, user_arg(p, 1), 4, 1);
        if ((r = a_key_event(&x, &y))) { out(p, user_arg(p, 0), &x, 4); out(p, user_arg(p, 1), &y, 4); }
        break;
    case NR(mouse_motion): a_motion(&x, &y); out(p, user_arg(p, 0), &x, 4); out(p, user_arg(p, 1), &y, 4); break;
    case NR(pointer):    a_pointer(I(p, 0)); break;
    case NR(buttons):    r = a_buttons(); break;
    case NR(mods):       r = a_mods(); break;
    case NR(title):      a_title(T0(p, 0, a, sizeof m->title)); break;

    /* drawing */
    case NR(theme): { haven_theme_t t; a_theme(&t); out(p, user_arg(p, 0), &t, sizeof t); break; }
    case NR(fill):  draw(m); a_fill(I(p, 0), I(p, 1), I(p, 2), I(p, 3), U(p, 4)); break;
    case NR(round): draw(m); a_round(I(p, 0), I(p, 1), I(p, 2), I(p, 3), I(p, 4), U(p, 5)); break;
    case NR(text):
        T(p, 2, a, sizeof a);
        draw(m); a_text(I(p, 0), I(p, 1), a, I(p, 3), I(p, 4), U(p, 5), U(p, 6), I(p, 7));
        break;
    case NR(text_w): r = a_text_w(T(p, 0, a, sizeof a), I(p, 1), I(p, 2)); break;
    case NR(text_h): r = a_text_h(I(p, 0)); break;

    /* controls */
    case NR(button):
        T(p, 4, a, sizeof a);
        draw(m); r = a_button(I(p, 0), I(p, 1), I(p, 2), I(p, 3), a, I(p, 5), I(p, 6));
        break;
    case NR(toggle): case NR(checkbox):
        T(p, 4, a, sizeof a);
        in(p, &x, at = user_arg(p, 5), 4);
        draw(m);
        r = (nr == NR(toggle) ? a_toggle : a_checkbox)(I(p, 0), I(p, 1), I(p, 2), I(p, 3), a, &x);
        out(p, at, &x, 4);
        break;
    case NR(textfield): {
        char t[4096];
        int32_t cap = I(p, 5);
        if (cap < 1) break;
        T(p, 4, t, cap < (int32_t)sizeof t ? cap : (int32_t)sizeof t);
        in(p, &x, at = user_arg(p, 6), 4);
        const char *hint = T0(p, 7, a, sizeof a);
        draw(m);
        r = a_textfield(I(p, 0), I(p, 1), I(p, 2), I(p, 3), t, cap < (int32_t)sizeof t ? cap : (int32_t)sizeof t, &x, hint);
        out(p, user_arg(p, 4), t, strlen(t) + 1u);
        out(p, at, &x, 4);
        break; }
    case NR(list): {
        lines_t l; l.p = p; l.at = user_arg(p, 4);
        int32_t n = I(p, 5);
        in(p, &x, user_arg(p, 6), 4); in(p, &y, user_arg(p, 7), 4);
        draw(m);
        if (m->open) r = pxui_list_get(R(I(p, 0), I(p, 1), I(p, 2), I(p, 3)), line_at, &l, n < 0 ? 0 : n, (int *)&x, (int *)&y, I(p, 8), &m->in);
        out(p, user_arg(p, 6), &x, 4); out(p, user_arg(p, 7), &y, 4);
        break; }
    case NR(progress): draw(m); a_progress(I(p, 0), I(p, 1), I(p, 2), I(p, 3), I(p, 4)); break;
    case NR(menu): {
        const char *v[48]; char s[48 * 96];
        int n = texts(p, 2, I(p, 3), v, s, 96, 48);
        draw(m); r = a_menu(I(p, 0), I(p, 1), v, n);
        user_seen(p);
        break; }
    case NR(dialog): {
        const char *v[8]; char s[8 * 64];
        int n = texts(p, 2, I(p, 3), v, s, 64, 8);
        T(p, 0, a, 128); T(p, 1, b, sizeof b);
        draw(m); r = a_dialog(a, b, v, n);
        user_seen(p);
        break; }
    case NR(toast): T(p, 0, a, sizeof a); a_toast(a, I(p, 1)); break;

    /* memory and time */
    case NR(mem_alloc): wide = 1; big = user_mem_alloc(p, U(p, 0)); break;
    case NR(mem_free):  user_mem_free(p, user_arg(p, 0)); break;
    case NR(ms):        r = (int32_t)a_ms(); break;
    case NR(sleep): {
        uint32_t t0 = boot_ms(), ms = U(p, 0), gone = 0;
        do { a_sleep(ms - gone < 50u ? ms - gone : 50u); user_check(p); } while ((gone = boot_ms() - t0) < ms);
        break; }
    case NR(date):      { haven_date_t d; a_date(&d); out(p, user_arg(p, 0), &d, sizeof d); break; }
    case NR(entropy):   r = (int32_t)a_entropy(); break;

    /* files */
    case NR(file_size):   r = a_fsize(T(p, 0, a, 128)); break;
    case NR(file_read):   T(p, 0, a, 128); r = g_read(p, FROM_OWN, a, user_arg(p, 1), U(p, 2), a_fsize(a)); break;
    case NR(file_remove): r = a_fremove(T(p, 0, a, 128)); break;
    case NR(file_write): case NR(path_write): {
        uint32_t n = U(p, 2);
        T(p, 0, a, PATHCAP);
        char *k = n <= DATAMAX ? g_data(p, user_arg(p, 1), n) : 0;
        r = k ? (nr == NR(file_write) ? a_fwrite : a_pwrite)(a, k, n) : -1;
        a_free(k);
        break; }
    case NR(file_list): case NR(opened_name): case NR(opened_path): {
        int i = nr == NR(file_list) ? 1 : 0;
        int32_t cap = I(p, i + 1);
        at = user_arg(p, i);
        if (!at || cap < 2) break;
        if (cap > PATHCAP) cap = PATHCAP;
        r = i ? a_flist(I(p, 0), a, cap) : nr == NR(opened_name) ? a_oname(a, cap) : a_opath(a, cap);
        if (r) out(p, at, a, strlen(a) + 1u);
        break; }
    case NR(opened_read): r = a_oread(0, 0); if ((at = user_arg(p, 0))) r = g_read(p, FROM_OPENED, 0, at, U(p, 1), r); break;
    case NR(pick_file): {
        int32_t cap = I(p, 4);
        at = user_arg(p, 3);
        if (!at || cap < 8) break;
        if (cap > PATHCAP) cap = PATHCAP;
        char path[PATHCAP]; T(p, 3, path, cap);
        const char *title = T0(p, 1, a, 128), *exts = T0(p, 2, b, 256);
        draw(m); r = a_pick(I(p, 0), title, exts, path, cap);
        user_seen(p);
        if (r) out(p, at, path, strlen(path) + 1u);
        break; }
    case NR(path_size):    r = a_psize(T(p, 0, a, PATHCAP + 1)); break;
    case NR(path_read):    T(p, 0, a, PATHCAP + 1); r = g_read(p, FROM_PATH, a, user_arg(p, 1), U(p, 2), a_psize(a)); break;
    case NR(path_read_at): T(p, 0, a, PATHCAP + 1); r = g_read_at(p, a, U(p, 1), user_arg(p, 2), U(p, 3)); break;

    /* the clipboard, sound, the internet */
    case NR(copy): {
        int32_t n = I(p, 1);
        char *k = g_data(p, user_arg(p, 0), n < 0 ? 0 : n > CLIP_MAX ? CLIP_MAX : (uint32_t)n);
        if (k) r = a_copy(k, n < 0 ? 0 : n > CLIP_MAX ? CLIP_MAX : n);
        a_free(k);
        break; }
    case NR(paste): {
        int32_t cap = I(p, 1);
        if (cap < 1) break;
        if (cap > CLIP_MAX + 1) cap = CLIP_MAX + 1;
        char *k = (char *)a_alloc((uint32_t)cap);
        if (!k) break;
        r = a_paste(k, cap);
        out(p, user_arg(p, 0), k, (uint32_t)r + 1u);
        a_free(k);
        break; }
    case NR(audio_open):   r = a_aopen(I(p, 0)); break;
    case NR(audio_queued): r = a_aqueued(); break;
    case NR(audio_close):  a_aclose(); break;
    case NR(audio_write): {
        int16_t s[1024];
        int32_t n = I(p, 1);
        at = user_arg(p, 0);
        while (r < n) {
            int32_t part = n - r < 512 ? n - r : 512, took;
            in(p, s, at + (uintptr_t)r * 4u, (uintptr_t)part * 4u);
            took = a_awrite(s, part);
            r += took;
            if (took < part) break;
        }
        break; }
    case NR(http_get): {
        uint32_t cap = U(p, 2);
        if (cap > DATAMAX) cap = DATAMAX;
        char url[2048]; T(p, 0, url, sizeof url);
        r = -1;
        if (!cap) break;
        room(p, at = user_arg(p, 1), cap, 1);
        char *k = (char *)a_alloc(cap);
        if (!k) break;
        r = a_http(url, k, cap);
        if (r > (int32_t)cap) r = (int32_t)cap;
        if (r >= 0) out(p, at, k, (uint32_t)r < cap ? (uint32_t)r + 1u : cap);
        a_free(k);
        break; }

    case NR(log):  a_log(T(p, 0, a, 256)); break;
    case NR(gl):   wide = 1; big = gl_start(p, U(p, 0)); break;
    case NR(exit): m->code = I(p, 0); user_end(p, m->code);
    default:       r = -1; break;
    }
    if (px_canvas_active()) pxui_end();
    return wide ? big : (uintptr_t)(intptr_t)r;
}

/* The app has not asked for a frame in three seconds: nobody there to take
   the keys or the X of its window. So this takes them. 1: the X. */
static int gate_hung(struct uproc *p)
{
    (void)p;
    return keyboard_getchar() == 0x1B && chrome_take_close && chrome_take_close();
}

/* The page at USER_START: the table, a stub for each call, and the first
   instructions, which call the app's entry point and exit when it returns. */
static void put(uint8_t **o, const void *v, uint32_t n) { memcpy(*o, v, n); *o += n; }
static uint32_t start_page(uint8_t *page, uint32_t cap, const appimg_t *img, uint32_t *entry)
{
    haven_abi_t *t = (haven_abi_t *)page;
    uint8_t *o = page + sizeof *t;
    uintptr_t table = USER_START, app = (uintptr_t)img->entry, *f = (uintptr_t *)(void *)(page + __builtin_offsetof(haven_abi_t, frame));
    uint32_t nr;
    if (sizeof *t + NCALLS * 8u + 48u > cap) return 0;
    t->abi = HAVEN_ABI; t->size = sizeof *t;
    for (nr = 0; nr < NCALLS; nr++) {
        uint32_t v = SYS_APP + nr;
        uintptr_t at = USER_START + (uintptr_t)(o - page);
        memcpy(&f[nr], &at, sizeof at);
        put(&o, "\xB8", 1); put(&o, &v, 4);          /* mov  eax, nr */
        put(&o, "\xCD\x80\xC3", 3);                  /* int  0x80 ; ret */
    }
    *entry = (uint32_t)(o - page);
    nr = SYS_APP + NR(exit);
#ifdef __x86_64__
    put(&o, "\x50\x48\xBF", 3); put(&o, &table, 8);  /* push rax (16-byte steps) ; mov rdi, table */
    put(&o, "\x48\xB8", 2); put(&o, &app, 8);        /* mov  rax, the entry point */
    put(&o, "\xFF\xD0\x89\xC7", 4);                  /* call rax ; mov edi, eax */
#else
    put(&o, "\x83\xEC\x08\x68", 4); put(&o, &table, 4);  /* sub  esp, 8 ; push table */
    put(&o, "\xB8", 1); put(&o, &app, 4);            /* mov  eax, the entry point */
    put(&o, "\xFF\xD0\x50\x50", 4);                  /* call eax ; push eax ; push eax */
#endif
    put(&o, "\xB8", 1); put(&o, &nr, 4); put(&o, "\xCD\x80\x0F\x0B", 4);     /* exit(eax) */
    return (uint32_t)(o - page);
}
