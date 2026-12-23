/* SDL.h -- the part of SDL 3 that this engine uses, on HavenDOS.
 *
 * Copyright (C) 2026 Tech Haven Studios. GPL 2 or later: see COPYING.TXT.
 * Written for this port; nothing here comes from SDL itself. The names and
 * the numbers are SDL's, so that the engine's files stay as they are. */
#ifndef CASTLE3D_SDL_H
#define CASTLE3D_SDL_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t Uint8;   typedef int8_t Sint8;
typedef uint16_t Uint16; typedef int16_t Sint16;
typedef uint32_t Uint32; typedef int32_t Sint32;
typedef uint64_t Uint64;
#define SDLCALL
#define SDL_MAX_SINT16 32767
#define SDL_MIN_SINT16 (-32768)
#define SDL_min(a, b) ((a) < (b) ? (a) : (b))
#define SDL_clamp(x, a, b) ((x) < (a) ? (a) : (x) > (b) ? (b) : (x))
#define SDL_zero(x) memset(&(x), 0, sizeof(x))

/* ── start and stop ── */
#define SDL_INIT_AUDIO    0x10u
#define SDL_INIT_VIDEO    0x20u
#define SDL_INIT_JOYSTICK 0x200u
static inline bool SDL_Init(Uint32) { return true; }
void        SDL_Quit(void);
static inline const char *SDL_GetError(void) { return "out of memory"; }
void        SDL_free(void *p);
#define SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES ""
static inline bool SDL_SetHint(const char *, const char *) { return true; }
#define SDL_MESSAGEBOX_ERROR 0x10u
struct SDL_Window;
bool        SDL_ShowSimpleMessageBox(Uint32, const char *title, const char *msg, SDL_Window *);

/* ── time ── */
Uint64      SDL_GetTicks(void);
void        SDL_Delay(Sint32 ms);                /* the sound goes on */

/* ── pictures: 8 bits with a palette, or 0x00RRGGBB ── */
typedef int SDL_PixelFormat;
#define SDL_PIXELFORMAT_INDEX8   8
#define SDL_PIXELFORMAT_XRGB8888 32
#define SDL_BITSPERPIXEL(f)  (f)
#define SDL_BYTESPERPIXEL(f) ((f) / 8)
struct SDL_Color   { Uint8 r, g, b, a; };
struct SDL_Palette { int ncolors; SDL_Color colors[256]; };
struct SDL_Surface { SDL_PixelFormat format; int w, h, pitch; void *pixels; SDL_Color pal[256]; };
struct SDL_Rect    { int x, y, w, h; };
struct SDL_FRect   { float x, y, w, h; };
SDL_Surface *SDL_CreateSurface(int w, int h, SDL_PixelFormat f);
void         SDL_DestroySurface(SDL_Surface *s);
SDL_Palette *SDL_CreatePalette(int n);
void         SDL_DestroyPalette(SDL_Palette *p);
bool         SDL_SetPaletteColors(SDL_Palette *p, const SDL_Color *c, int first, int n);
bool         SDL_SetSurfacePalette(SDL_Surface *s, SDL_Palette *p);
bool         SDL_FillSurfaceRect(SDL_Surface *s, const SDL_Rect *r, Uint32 c);       /* r: always 0 */
bool         SDL_BlitSurface(SDL_Surface *s, const SDL_Rect *, SDL_Surface *d, const SDL_Rect *);
static inline Uint32 SDL_MapSurfaceRGB(SDL_Surface *, Uint8 r, Uint8 g, Uint8 b) { return (Uint32)r << 16 | (Uint32)g << 8 | b; }
static inline bool SDL_LockSurface(SDL_Surface *) { return true; }
static inline void SDL_UnlockSurface(SDL_Surface *) { }
#define SDL_MUSTLOCK(s) 0
bool         SDL_SaveBMP(SDL_Surface *s, const char *file);

/* ── the window ── */
struct SDL_Renderer; struct SDL_Texture;
#define SDL_WINDOW_FULLSCREEN         0x1u
#define SDL_WINDOW_RESIZABLE          0x20u
#define SDL_WINDOW_HIGH_PIXEL_DENSITY 0x2000u
#define SDL_LOGICAL_PRESENTATION_LETTERBOX 2
#define SDL_TEXTUREACCESS_STREAMING 1
#define SDL_SCALEMODE_NEAREST 0
SDL_Window   *SDL_CreateWindow(const char *title, int w, int h, Uint32 flags);
static inline void SDL_DestroyWindow(SDL_Window *) { }
static inline bool SDL_SetWindowMinimumSize(SDL_Window *, int, int) { return true; }
static inline bool SDL_SetWindowSize(SDL_Window *, int, int) { return true; }
static inline bool SDL_SyncWindow(SDL_Window *) { return true; }
bool          SDL_SetWindowFullscreen(SDL_Window *, bool on);
bool          SDL_GetWindowSize(SDL_Window *, int *w, int *h);
static inline Uint32 SDL_GetWindowID(SDL_Window *) { return 1; }
static inline SDL_PixelFormat SDL_GetWindowPixelFormat(SDL_Window *) { return SDL_PIXELFORMAT_XRGB8888; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *, const char *);
static inline void SDL_DestroyRenderer(SDL_Renderer *) { }
static inline bool SDL_SetRenderVSync(SDL_Renderer *, int) { return true; }
bool          SDL_SetRenderLogicalPresentation(SDL_Renderer *, int w, int h, int);
SDL_Texture  *SDL_CreateTexture(SDL_Renderer *, SDL_PixelFormat, int, int w, int h);
static inline void SDL_DestroyTexture(SDL_Texture *) { }
static inline bool SDL_SetTextureScaleMode(SDL_Texture *, int) { return true; }
bool          SDL_UpdateTexture(SDL_Texture *, const SDL_Rect *, const void *px, int pitch);
static inline bool SDL_RenderClear(SDL_Renderer *) { return true; }
static inline bool SDL_RenderTexture(SDL_Renderer *, SDL_Texture *, const SDL_FRect *, const SDL_FRect *) { return true; }
bool          SDL_RenderPresent(SDL_Renderer *);

/* ── keys: a letter is itself, others are the USB number with bit 30 ── */
typedef Uint32 SDL_Keycode;
typedef Uint16 SDL_Keymod;
#define SDLK_SC(n) (0x40000000u | (n))
enum : Uint32 {
    SDLK_BACKSPACE = 8, SDLK_TAB = 9, SDLK_RETURN = 13, SDLK_ESCAPE = 27, SDLK_SPACE = 32,
    SDLK_EXCLAIM = '!', SDLK_DBLAPOSTROPHE = '"', SDLK_HASH = '#', SDLK_DOLLAR = '$', SDLK_AMPERSAND = '&',
    SDLK_APOSTROPHE = '\'', SDLK_LEFTPAREN = '(', SDLK_RIGHTPAREN = ')', SDLK_ASTERISK = '*', SDLK_PLUS = '+',
    SDLK_COMMA = ',', SDLK_MINUS = '-', SDLK_PERIOD = '.', SDLK_SLASH = '/',
    SDLK_0 = '0', SDLK_1, SDLK_2, SDLK_3, SDLK_4, SDLK_5, SDLK_6, SDLK_7, SDLK_8, SDLK_9,
    SDLK_COLON = ':', SDLK_SEMICOLON = ';', SDLK_LESS = '<', SDLK_EQUALS = '=', SDLK_GREATER = '>',
    SDLK_QUESTION = '?', SDLK_AT = '@', SDLK_LEFTBRACKET = '[', SDLK_BACKSLASH = '\\', SDLK_RIGHTBRACKET = ']',
    SDLK_A = 'a', SDLK_B, SDLK_C, SDLK_D, SDLK_E, SDLK_F, SDLK_G, SDLK_H, SDLK_I, SDLK_J, SDLK_K, SDLK_L, SDLK_M,
    SDLK_N, SDLK_O, SDLK_P, SDLK_Q, SDLK_R, SDLK_S, SDLK_T, SDLK_U, SDLK_V, SDLK_W, SDLK_X, SDLK_Y, SDLK_Z,
    SDLK_DELETE = 127,
    SDLK_CAPSLOCK = SDLK_SC(57), SDLK_F1 = SDLK_SC(58), SDLK_F2, SDLK_F3, SDLK_F4, SDLK_F5, SDLK_F6, SDLK_F7,
    SDLK_F8, SDLK_F9, SDLK_F10, SDLK_F11, SDLK_F12, SDLK_PRINTSCREEN, SDLK_SCROLLLOCK, SDLK_PAUSE, SDLK_INSERT,
    SDLK_HOME, SDLK_PAGEUP, SDLK_END = SDLK_SC(77), SDLK_PAGEDOWN, SDLK_RIGHT, SDLK_LEFT, SDLK_DOWN, SDLK_UP,
    SDLK_NUMLOCKCLEAR, SDLK_KP_ENTER = SDLK_SC(88), SDLK_KP_2 = SDLK_SC(90), SDLK_KP_4 = SDLK_SC(92),
    SDLK_KP_5 = SDLK_SC(93), SDLK_KP_6 = SDLK_SC(94), SDLK_KP_8 = SDLK_SC(96),
    SDLK_F13 = SDLK_SC(104), SDLK_F14, SDLK_F15, SDLK_F16, SDLK_F17, SDLK_F18, SDLK_F19,
    SDLK_LCTRL = SDLK_SC(224), SDLK_LSHIFT, SDLK_LALT, SDLK_LGUI, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RALT, SDLK_RGUI
};
#define SDL_KMOD_SHIFT 0x0003
#define SDL_KMOD_LALT  0x0100
#define SDL_KMOD_RALT  0x0200
#define SDL_KMOD_LGUI  0x0400
#define SDL_KMOD_RGUI  0x0800
#define SDL_KMOD_NUM   0x1000
#define SDL_KMOD_CAPS  0x2000
SDL_Keymod SDL_GetModState(void);
#define SDL_SCANCODE_RETURN   40
#define SDL_SCANCODE_KP_ENTER 88

/* ── events ── */
#define SDL_EVENT_QUIT                0x100
#define SDL_EVENT_WINDOW_FIRST        0x202
#define SDL_EVENT_WINDOW_RESIZED      0x206
#define SDL_EVENT_WINDOW_MINIMIZED    0x209
#define SDL_EVENT_WINDOW_MAXIMIZED    0x20A
#define SDL_EVENT_WINDOW_RESTORED     0x20B
#define SDL_EVENT_WINDOW_FOCUS_GAINED 0x20E
#define SDL_EVENT_WINDOW_FOCUS_LOST   0x20F
#define SDL_EVENT_WINDOW_LAST         0x21A
#define SDL_EVENT_KEY_DOWN            0x300
#define SDL_EVENT_KEY_UP              0x301
#define SDL_EVENT_MOUSE_BUTTON_DOWN   0x401
#define SDL_EVENT_MOUSE_BUTTON_UP     0x402
#define SDL_EVENT_MOUSE_WHEEL         0x403
struct SDL_KeyboardEvent { SDL_Keycode key; Uint16 scancode; SDL_Keymod mod; };
struct SDL_Event {
    Uint32 type;
    SDL_KeyboardEvent key;
    struct { Uint8 button; } button;
    struct { float x, y; } wheel;
    struct { Uint32 windowID; } window;
};
bool   SDL_PollEvent(SDL_Event *e);
bool   SDL_WaitEvent(SDL_Event *e);
bool   SDL_PushEvent(SDL_Event *e);
#define SDL_BUTTON_LEFT   1
#define SDL_BUTTON_MIDDLE 2
#define SDL_BUTTON_RIGHT  3
#define SDL_BUTTON_MASK(b) (1u << ((b) - 1))
Uint32 SDL_GetRelativeMouseState(float *x, float *y);
bool   SDL_SetWindowRelativeMouseMode(SDL_Window *, bool on);
static inline void SDL_WarpMouseInWindow(SDL_Window *, float, float) { }

/* ── joysticks: none ── */
struct SDL_Joystick; typedef Uint32 SDL_JoystickID;
#define SDL_HAT_UP 1
#define SDL_HAT_RIGHT 2
#define SDL_HAT_DOWN 4
#define SDL_HAT_LEFT 8
static inline SDL_JoystickID *SDL_GetJoysticks(int *n) { *n = 0; return NULL; }
static inline SDL_Joystick *SDL_OpenJoystick(SDL_JoystickID) { return NULL; }
static inline void  SDL_CloseJoystick(SDL_Joystick *) { }
static inline void  SDL_UpdateJoysticks(void) { }
static inline void  SDL_SetJoystickEventsEnabled(bool) { }
static inline Sint16 SDL_GetJoystickAxis(SDL_Joystick *, int) { return 0; }
static inline Uint8 SDL_GetJoystickHat(SDL_Joystick *, int) { return 0; }
static inline bool  SDL_GetJoystickButton(SDL_Joystick *, int) { return false; }
static inline int   SDL_GetNumJoystickButtons(SDL_Joystick *) { return 0; }
static inline int   SDL_GetNumJoystickHats(SDL_Joystick *) { return 0; }

/* ── sound: the callback runs from the event loop and from SDL_Delay, so
      nothing can happen at the same time and a mutex has nothing to do ── */
struct SDL_Mutex { int unused; };
static inline SDL_Mutex *SDL_CreateMutex(void) { static SDL_Mutex m; return &m; }
static inline void SDL_DestroyMutex(SDL_Mutex *) { }
static inline void SDL_LockMutex(SDL_Mutex *) { }
static inline void SDL_UnlockMutex(SDL_Mutex *) { }
struct SDL_AudioStream;
struct SDL_AudioSpec { int format, channels, freq; };
#define SDL_AUDIO_U8  8
#define SDL_AUDIO_S16 16
#define SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK 0
typedef void (*SDL_AudioStreamCallback)(void *udata, SDL_AudioStream *s, int more, int total);
SDL_AudioStream *SDL_OpenAudioDeviceStream(int, const SDL_AudioSpec *spec, SDL_AudioStreamCallback cb, void *udata);
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *s);
void SDL_DestroyAudioStream(SDL_AudioStream *s);
bool SDL_PutAudioStreamData(SDL_AudioStream *s, const void *buf, int len);
/* 8-bit mono to 16-bit stereo, the one thing asked of it */
bool SDL_ConvertAudioSamples(const SDL_AudioSpec *from, const Uint8 *src, int n, const SDL_AudioSpec *to, Uint8 **dst, int *len);
#endif
