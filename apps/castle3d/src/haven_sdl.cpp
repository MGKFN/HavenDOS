/* haven_sdl.cpp -- SDL3/SDL.h of this folder, on HavenDOS.
 *
 * Copyright (C) 2026 Tech Haven Studios. GPL 2 or later: see COPYING.TXT. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include "SDL3/SDL.h"

HV_STACK(1024 * 1024);

/* ── pictures ── */
SDL_Surface *SDL_CreateSurface(int w, int h, SDL_PixelFormat f)
{
    SDL_Surface *s = (SDL_Surface *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->format = f; s->w = w; s->h = h;
    s->pitch = (w * SDL_BYTESPERPIXEL(f) + 3) & ~3;
    s->pixels = calloc((size_t)h, (size_t)s->pitch);
    if (!s->pixels) { free(s); return NULL; }
    return s;
}
static const Uint32 *g_px;                       /* the last picture */
void SDL_DestroySurface(SDL_Surface *s) { if (s) { if (g_px == s->pixels) g_px = NULL; free(s->pixels); free(s); } }
SDL_Palette *SDL_CreatePalette(int n)
{
    SDL_Palette *p = (SDL_Palette *)calloc(1, sizeof *p);
    if (p) p->ncolors = n;
    return p;
}
void SDL_DestroyPalette(SDL_Palette *p) { free(p); }
bool SDL_SetPaletteColors(SDL_Palette *p, const SDL_Color *c, int first, int n)
{
    if (!p || first < 0 || first + n > 256) return false;
    memcpy(p->colors + first, c, (size_t)n * sizeof *c);
    return true;
}
bool SDL_SetSurfacePalette(SDL_Surface *s, SDL_Palette *p)
{
    if (!s || !p) return false;
    memcpy(s->pal, p->colors, sizeof s->pal);
    return true;
}
bool SDL_FillSurfaceRect(SDL_Surface *s, const SDL_Rect *, Uint32 c)
{
    if (s->format == SDL_PIXELFORMAT_INDEX8) memset(s->pixels, (int)c, (size_t)s->h * (size_t)s->pitch);
    else for (int i = 0; i < s->h * s->pitch / 4; i++) ((Uint32 *)s->pixels)[i] = c;
    return true;
}
bool SDL_BlitSurface(SDL_Surface *s, const SDL_Rect *, SDL_Surface *d, const SDL_Rect *)
{
    int w = SDL_min(s->w, d->w), h = SDL_min(s->h, d->h);
    if (s->format == d->format) {
        for (int y = 0; y < h; y++)
            memcpy((Uint8 *)d->pixels + y * d->pitch, (Uint8 *)s->pixels + y * s->pitch, (size_t)(w * SDL_BYTESPERPIXEL(s->format)));
        return true;
    }
    if (s->format != SDL_PIXELFORMAT_INDEX8) return false;
    Uint32 pal[256];
    for (int i = 0; i < 256; i++) pal[i] = SDL_MapSurfaceRGB(d, s->pal[i].r, s->pal[i].g, s->pal[i].b);
    for (int y = 0; y < h; y++) {
        const Uint8 *a = (Uint8 *)s->pixels + y * s->pitch;
        Uint32 *b = (Uint32 *)((Uint8 *)d->pixels + y * d->pitch);
        for (int x = 0; x < w; x++) b[x] = pal[a[x]];
    }
    return true;
}
bool SDL_SaveBMP(SDL_Surface *, const char *) { return false; }     /* HavenDOS takes screenshots itself */

/* ── the window ── */
struct SDL_Window { int x; } g_win;
static hv_input g_in;
static int g_pw, g_ph, g_pitch, g_aw = 4, g_ah = 3;
static int g_cw, g_ch, g_closed;
static int g_x0, g_y0, g_dw, g_dh;               /* where the picture is in the window */
static Uint32 g_polled;
static void mix(void);

int haven_whole, haven_fps;                      /* haven_gfx.cpp: over the whole window; how fast */
int haven_title;                                 /* the title is shown: B starts the benchmark, G the settings */

/* The picture as large as fits, in the shape it had on a monitor of 1992 */
static void draw(void)
{
    static int xs[4096];
    int w, h;
    uint32_t *c = hv_canvas(&w, &h);
    g_cw = w; g_ch = h;
    if (!c || w > 4096) return;
    if (!g_px) { hv_clear(0); return; }
    int dw = w, dh = w * g_ah / g_aw;
    if (haven_whole) dh = h;
    else if (dh > h) { dh = h; dw = h * g_aw / g_ah; }
    int x0 = (w - dw) / 2, y0 = (h - dh) / 2, last = -1;
    if (dw <= 0 || dh <= 0) return;
    g_x0 = x0; g_y0 = y0; g_dw = dw; g_dh = dh;
    if (y0) { hv_fill(0, 0, w, y0, 0); hv_fill(0, y0 + dh, w, h - y0 - dh, 0); }
    if (x0) { hv_fill(0, 0, x0, h, 0); hv_fill(x0 + dw, 0, w - x0 - dw, h, 0); }
    for (int x = 0; x < dw; x++) xs[x] = x * g_pw / dw;
    for (int y = 0; y < dh; y++) {
        uint32_t *d = c + (y0 + y) * w + x0;
        int sy = y * g_ph / dh;
        if (sy == last) { memcpy(d, d - w, (size_t)dw * 4); continue; }
        const Uint32 *s = g_px + sy * g_pitch;
        if (dw == g_pw) memcpy(d, s, (size_t)dw * 4);
        else for (int x = 0; x < dw; x++) d[x] = s[xs[x]];
        last = sy;
    }
    if (haven_fps) hv_fps(x0 + 10, y0 + 10);
    if (haven_title) {
        hv_round(x0 + 12, y0 + dh - 40, 112, 28, 8, 0x181818);
        hv_text_center(x0 + 12, y0 + dh - 35, 112, "G  Graphics", 14, 0, 0xd8d8d8, 0x181818);
        hv_round(x0 + dw - 134, y0 + dh - 40, 122, 28, 8, 0x181818);
        hv_text_center(x0 + dw - 134, y0 + dh - 35, 122, "B  Benchmark", 14, 0, 0xd8d8d8, 0x181818);
    }
}
static void buttons(void);
static void poll(void)
{
    int w = g_cw, h = g_ch, nw, nh;
    if (!hv_poll(&g_in)) g_closed = 1;
    g_polled = hv_ms();
    buttons();
    if (g_closed) return;
    hv_canvas(&nw, &nh);
    if (nw != w || nh != h) draw();              /* the window has a new size */
}
SDL_Window *SDL_CreateWindow(const char *, int, int, Uint32) { poll(); return &g_win; }
bool SDL_SetWindowFullscreen(SDL_Window *, bool on) { hv_fullscreen(on); return true; }
bool SDL_GetWindowSize(SDL_Window *, int *w, int *h) { *w = g_cw; *h = g_ch; return true; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *, const char *) { return (SDL_Renderer *)&g_win; }
bool SDL_SetRenderLogicalPresentation(SDL_Renderer *, int w, int h, int) { g_aw = w; g_ah = h; return true; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *, SDL_PixelFormat, int, int w, int h) { g_pw = w; g_ph = h; return (SDL_Texture *)&g_win; }
bool SDL_UpdateTexture(SDL_Texture *, const SDL_Rect *, const void *px, int pitch) { g_px = (const Uint32 *)px; g_pitch = pitch / 4; return true; }
bool SDL_RenderPresent(SDL_Renderer *)
{
    mix();
    poll();
    if (g_closed) return false;
    draw();
    hv_sys->present();
    mix();
    return true;
}
bool SDL_ShowSimpleMessageBox(Uint32, const char *title, const char *msg, SDL_Window *)
{
    if (!hv_poll(&g_in)) return false;
    hv_message(title, msg);
    return true;
}
void SDL_Quit(void) { g_px = NULL; }
void SDL_free(void *p) { free(p); }

/* ── time ── */
Uint64 SDL_GetTicks(void) { return hv_ms(); }
void SDL_Delay(Sint32 ms)
{
    /* the engine may ask for a little less than nothing */
    for (Uint32 t0 = hv_ms(); ms > 0; ) {
        mix();
        Uint32 gone = hv_ms() - t0;
        if (gone >= (Uint32)ms) break;
        hv_sleep(SDL_min((Uint32)ms - gone, 20u));
    }
}

/* ── events ── */
#define QN 128
static SDL_Event g_q[QN];
static int g_qa, g_qn, g_down, g_right, g_front, g_relative;
static SDL_Keymod g_mod;

bool SDL_PushEvent(SDL_Event *e)
{
    if (g_qn == QN) return false;
    g_q[(g_qa + g_qn++) % QN] = *e;
    return true;
}
static void push(Uint32 type)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = type; e.window.windowID = 1;
    SDL_PushEvent(&e);
}
static void push_button(int b, int down)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = (Uint8)b;
    SDL_PushEvent(&e);
}
static void push_key(SDL_Keycode k)
{
    SDL_Event e;
    SDL_zero(e);
    e.key.key = k;
    e.type = SDL_EVENT_KEY_DOWN; SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP;   SDL_PushEvent(&e);
}
/* The pointer in the engine's 320 x 200; 0: it is somewhere else. *moved: since the last time */
int HavenPointer(int *x, int *y, int *moved)
{
    static int lx, ly;
    *moved = g_in.mx != lx || g_in.my != ly;
    lx = g_in.mx; ly = g_in.my;
    if (g_relative || !g_in.inside || !g_dw || !g_dh) return 0;
    *x = (lx - g_x0) * 320 / g_dw; *y = (ly - g_y0) * 200 / g_dh;
    return lx >= g_x0 && ly >= g_y0 && *x < 320 && *y < 200;
}
static void buttons(void)
{
    if (g_closed) return;
    static int pill;                             /* a click on "Graphics" or "Benchmark" is its key */
    int d = g_in.down && g_in.inside;
    if (haven_title && g_in.pressed && g_in.inside && g_dh) {
        int x = g_in.mx - g_x0, y = g_in.my - g_y0 - g_dh;
        if (y >= -40 && y < -12) pill = x >= 12 && x < 124 ? SDLK_G : x >= g_dw - 134 && x < g_dw - 12 ? SDLK_B : 0;
        if (pill) push_key((SDL_Keycode)pill);
    }
    if (pill) { d = 0; if (!g_in.down) pill = 0; }
    if (g_right) { push_button(SDL_BUTTON_RIGHT, 0); g_right = 0; }
    if (g_in.right && g_in.inside) { push_button(SDL_BUTTON_RIGHT, 1); g_right = 1; }
    if (d != g_down) { push_button(SDL_BUTTON_LEFT, d); g_down = d; }
    if (g_in.wheel) {
        SDL_Event e;
        SDL_zero(e);
        e.type = SDL_EVENT_MOUSE_WHEEL; e.wheel.y = g_in.wheel < 0 ? 1.0f : -1.0f;
        SDL_PushEvent(&e);
    }
}
static SDL_Keycode keycode(int c)
{
    static const char plain[] = "\0\0331234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
    switch (c) {
    case HV_SC_LCTRL: return SDLK_LCTRL;    case HV_SC_RCTRL: return SDLK_RCTRL;
    case HV_SC_LSHIFT: return SDLK_LSHIFT;  case HV_SC_RSHIFT: return SDLK_RSHIFT;
    case HV_SC_LALT: return SDLK_LALT;      case HV_SC_RALT: return SDLK_RALT;
    case HV_SC_HOME: return SDLK_HOME;      case HV_SC_END: return SDLK_END;
    case HV_SC_PGUP: return SDLK_PAGEUP;    case HV_SC_PGDN: return SDLK_PAGEDOWN;
    case HV_SC_UP: case 0x48: return SDLK_UP;        case HV_SC_DOWN: case 0x50: return SDLK_DOWN;
    case HV_SC_LEFT: case 0x4B: return SDLK_LEFT;    case HV_SC_RIGHT: case 0x4D: return SDLK_RIGHT;
    case HV_SC_INS: return SDLK_INSERT;     case HV_SC_DEL: return SDLK_DELETE;
    case 0x80 | HV_SC_ENTER: return SDLK_KP_ENTER;
    case 0x3A: return SDLK_CAPSLOCK;        case 0x45: return SDLK_PAUSE;
    case 0x46: return SDLK_SCROLLLOCK;      case 0x80 | 0x37: return SDLK_PRINTSCREEN;
    case 0x4A: return SDLK_MINUS;           case 0x4E: return SDLK_PLUS;
    case HV_SC_F12: return SDLK_F12;
    }
    if (c >= HV_SC_F1 && c < HV_SC_F1 + 10) return SDLK_F1 + (Uint32)(c - HV_SC_F1);
    return c < (int)sizeof plain - 1 ? (SDL_Keycode)(Uint8)plain[c] : 0;      /* F11 stays HavenDOS's: full screen */
}
/* The menus look now and then which keys are down, so a quick tap is held
   long enough to be seen. */
#define TAP 70
static struct { SDL_Event e; Uint32 due; } g_late[8];
static Uint32 g_since[256];
static void let_go(SDL_Keycode k, bool now)
{
    for (int i = 0; i < 8; i++)
        if (g_late[i].due && (!k || g_late[i].e.key.key == k) && (now || (int32_t)(hv_ms() - g_late[i].due) >= 0)) { g_late[i].due = 0; SDL_PushEvent(&g_late[i].e); }
}
static void keys(void)
{
    int c, down;
    let_go(0, false);
    while (g_qn < QN - 16 && hv_key_event(&c, &down)) {
        SDL_Event e;
        SDL_zero(e);
        e.key.key = keycode(c);
        if (!e.key.key) continue;
        SDL_Keymod m = c == HV_SC_LSHIFT ? 1 : c == HV_SC_RSHIFT ? 2 : c == HV_SC_LALT ? SDL_KMOD_LALT : c == HV_SC_RALT ? SDL_KMOD_RALT : 0;
        g_mod = (SDL_Keymod)(down ? g_mod | m : g_mod & ~m);
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = e.key.key == SDLK_RETURN ? SDL_SCANCODE_RETURN : e.key.key == SDLK_KP_ENTER ? SDL_SCANCODE_KP_ENTER : 0;
        e.key.mod = g_mod;
        Uint32 now = hv_ms(), *since = &g_since[c & 255];
        if (down) { let_go(e.key.key, true); if (!*since) *since = now | 1; SDL_PushEvent(&e); continue; }
        int i = 8;
        if (now - *since < TAP) for (i = 0; i < 8 && g_late[i].due; i++) ;
        if (i < 8) { g_late[i].e = e; g_late[i].due = (*since + TAP) | 1; }
        else SDL_PushEvent(&e);
        *since = 0;
    }
}
SDL_Keymod SDL_GetModState(void) { return g_mod; }
bool SDL_PollEvent(SDL_Event *e)
{
    if (!g_front) { push(SDL_EVENT_WINDOW_RESTORED); push(SDL_EVENT_WINDOW_FOCUS_GAINED); g_front = 1; }
    if (!g_qn) {
        mix();
        if (!g_closed && hv_ms() - g_polled >= 15) poll();
        keys();
        if (g_closed == 1) { push(SDL_EVENT_QUIT); g_closed = 2; }
    }
    if (!g_qn) return false;
    *e = g_q[g_qa];
    g_qa = (g_qa + 1) % QN; g_qn--;
    return true;
}
bool SDL_WaitEvent(SDL_Event *e)
{
    /* Not for ever: the engine asks again, and buttons can change unseen */
    for (int i = 0; i < 4; i++) {
        if (SDL_PollEvent(e)) return true;
        SDL_Delay(8);
    }
    return false;
}
Uint32 SDL_GetRelativeMouseState(float *x, float *y)
{
    int dx = 0, dy = 0;
    if (g_relative) hv_mouse_motion(&dx, &dy);
    if (x) *x = (float)dx;
    if (y) *y = (float)dy;
    return (g_down ? SDL_BUTTON_MASK(SDL_BUTTON_LEFT) : 0) | (g_right ? SDL_BUTTON_MASK(SDL_BUTTON_RIGHT) : 0);
}
bool SDL_SetWindowRelativeMouseMode(SDL_Window *, bool on)
{
    g_relative = on;
    if (!on) hv_pointer(HV_PTR_ARROW);
    return true;
}

/* ── sound ── */
struct SDL_AudioStream { SDL_AudioStreamCallback cb; void *udata; int rate, on, busy, deaf; Uint32 upto; };
static SDL_AudioStream g_au;

/* Keeps about 90 ms ready. Called from everything that waits or draws.
   Without a sound card the engine still counts on it: what it makes is then
   thrown away at the pace of the clock. */
static int queued(void)
{
    if (!g_au.deaf) return hv_audio_queued();
    int ms = (int)(g_au.upto - hv_ms());
    return ms > 0 ? ms * g_au.rate / 1000 : 0;
}
static void mix(void)
{
    if (!g_au.on || g_au.busy) return;
    g_au.busy = 1;
    int want = g_au.rate / 11, have = queued();
    if (have < want) g_au.cb(g_au.udata, &g_au, (want - have) * 4, (want - have) * 4);
    if (g_au.deaf) g_au.upto = hv_ms() + 1000 / 11;
    g_au.busy = 0;
}
SDL_AudioStream *SDL_OpenAudioDeviceStream(int, const SDL_AudioSpec *spec, SDL_AudioStreamCallback cb, void *udata)
{
    g_au.deaf = !hv_audio_open(spec->freq);
    g_au.cb = cb; g_au.udata = udata; g_au.rate = spec->freq;
    return &g_au;
}
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *s) { s->on = 1; return true; }
void SDL_DestroyAudioStream(SDL_AudioStream *s) { s->on = 0; if (!s->deaf) hv_audio_close(); }
bool SDL_PutAudioStreamData(SDL_AudioStream *, const void *buf, int len) { if (!g_au.deaf) hv_audio_write((const int16_t *)buf, len / 4); return true; }
bool SDL_ConvertAudioSamples(const SDL_AudioSpec *from, const Uint8 *src, int n, const SDL_AudioSpec *to, Uint8 **dst, int *len)
{
    int out = (int)((int64_t)n * to->freq / from->freq);
    Sint16 *d = (Sint16 *)malloc((size_t)(out + 1) * 4);
    if (!d) return false;
    for (int i = 0; i < out; i++) {
        Uint32 p = (Uint32)((uint64_t)(Uint32)i * (Uint32)from->freq * 256 / (Uint32)to->freq);
        int a = src[p >> 8] - 128, b = (int)(p >> 8) + 1 < n ? src[(p >> 8) + 1] - 128 : a, f = (int)(p & 255);
        d[2 * i] = d[2 * i + 1] = (Sint16)(a * (256 - f) + b * f);
    }
    *dst = (Uint8 *)d; *len = out * 4;
    return true;
}
