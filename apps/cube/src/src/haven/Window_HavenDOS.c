/* Window_HavenDOS.c -- ClassiCube's window, keys, mouse and OpenGL context
   on HavenDOS.
   Copyright 2026 Tech Haven Studios | Licensed under BSD-3, as ClassiCube is

   A frame of an app is open from one hv_poll() to the next, so input is
   collected where the picture is shown (GLContext_SwapBuffers) and handed to
   the game when it asks (Window_ProcessEvents).

   DETAIL. The processor draws the 3D, so a large window is slow. The world
   can be drawn smaller and stretched; the GUI is always drawn at the
   window's own size, so text stays sharp. "Auto" looks for the most detail
   that keeps the game smooth. */
#include "../_WindowBase.h"
#include "../String_.h"
#include "../Funcs.h"
#include "../Bitmap.h"
#include "../Options.h"
#include "../Builder.h"
#include "../Entity.h"
#include "../Lighting.h"
#include "../MapRenderer.h"
#include "../Errors.h"
#include "../Game.h"
#include "../Gui.h"
#include "../Menus.h"
#include "../Graphics.h"
#include "../Utils.h"
#include "../Stream.h"
#include "../World.h"
#include "../Formats.h"
#include "Bench_HavenDOS.h"

#include <haven.h>
#include <string.h>

void Haven_Mix(void);                                   /* Audio_HavenDOS.c */
int  Haven_Opened(char* path);                          /* Platform_HavenDOS.c */

extern void glViewport(int x, int y, int w, int h);
extern void glScissor(int x, int y, int w, int h);
extern void glGenBuffers(int n, unsigned* buffers);
extern void glDeleteBuffers(int n, const unsigned* buffers);
extern void glBindBuffer(unsigned target, unsigned buffer);
extern void glBufferData(unsigned target, long size, const void* data, unsigned usage);
extern void glBufferSubData(unsigned target, long offset, long size, const void* data);

static hv_input input;
static cc_bool closed, fullscreen;
static int wheel, typed[16], numTyped;

/*########################################################################################################################*
*------------------------------------------------------------Detail-------------------------------------------------------*
*#########################################################################################################################*/
#define OPT_DETAIL "haven-detail"
enum { DETAIL_AUTO, DETAIL_FULL, DETAIL_HALF, DETAIL_LOW, DETAIL_COUNT };
static const char* const detailNames[DETAIL_COUNT] = { "Auto", "Full", "Half", "Low" };
static int detail;

/* the picture's width in quarters of the window's */
#define FULL_SIZE 4
static int size4 = FULL_SIZE;
static cc_bool drawingSmall;

/* Auto: every second, less detail below 24 pictures a second; more when
   the larger picture would still come out above 30 */
static void Detail_Tick(void) {
	static cc_uint32 since;
	static int frames;
	cc_uint32 now = hv_ms(), ms = now - since;

	frames++;
	if (detail != DETAIL_AUTO || Haven_Bench) {         /* a benchmark is no place for Auto */
		size4 = detail == DETAIL_HALF ? 2 : detail == DETAIL_LOW ? 1 : 4;
		return;
	}
	if (ms < 1000) return;
	/* a pause (a menu of the system, a map being made) says nothing */
	if (ms < 3000 && frames > 2) {
		int fps = frames * 1000 / (int)ms;
		if (fps < 24 && size4 > 1) size4--;
		else if (size4 < FULL_SIZE && fps * size4 * size4 / ((size4 + 1) * (size4 + 1)) > 30) size4++;
	}
	since = now; frames = 0;
}

static int  Detail_Get(void) { return detail; }
static void Detail_Set(int v) {
	cc_string str = String_FromReadonly(detailNames[v]);
	detail = v;
	if (v == DETAIL_AUTO) size4 = FULL_SIZE;
	Options_Set(OPT_DETAIL, &str);
}

/* One button for the settings that cost time. What is on is found by looking at
   them, so any of them can still be changed by itself: that is Custom. */
static const struct Quality { int detail, distance, smooth, lighting, shadows; } qualities[] = {
	{ DETAIL_HALF,  64, false, LIGHTING_MODE_CLASSIC, SHADOW_MODE_NONE },
	{ DETAIL_AUTO, 128, false, LIGHTING_MODE_CLASSIC, SHADOW_MODE_NONE },
	{ DETAIL_FULL, 256, true,  LIGHTING_MODE_CLASSIC, SHADOW_MODE_CIRCLE },
	{ DETAIL_FULL, 512, true,  LIGHTING_MODE_FANCY,   SHADOW_MODE_CIRCLE },
};
#define QUALITY_COUNT Array_Elems(qualities)
static const char* const qualityNames[QUALITY_COUNT + 1] = { "Low", "Medium", "High", "Ultra", "Custom" };

static int Quality_Get(void) {
	int i;
	for (i = 0; i < QUALITY_COUNT; i++) {
		const struct Quality* q = &qualities[i];
		if (q->detail == detail && q->distance == Game_UserViewDistance && q->smooth == !!Builder_SmoothLighting
			&& q->lighting == Lighting_Mode && q->shadows == Entities.ShadowsMode) return i;
	}
	return QUALITY_COUNT;
}
const char* Haven_QualityName(void) { return qualityNames[Quality_Get()]; }

static void Quality_Set(int v) {
	const struct Quality* q = &qualities[v];
	cc_string str;

	Detail_Set(q->detail);
	Game_UserSetViewDistance(q->distance);

	str = String_FromReadonly(ShadowMode_Names[q->shadows]);
	Entities.ShadowsMode = q->shadows;
	Options_Set(OPT_ENTITY_SHADOW, &str);

	Builder_SmoothLighting = q->smooth;
	Options_SetBool(OPT_SMOOTH_LIGHTING, q->smooth);
	if (!Lighting_ModeLockedByServer) {
		str = String_FromReadonly(LightingMode_Names[q->lighting]);
		Options_Set(OPT_LIGHTING_MODE, &str);
		Lighting_ModeSetByServer = false;
		Lighting_SetMode(q->lighting, false);
	}
	Builder_ApplyActive();
	MapRenderer_Refresh();
}

static const char* const benchNames[1] = { "Start" };
static int  Bench_Get(void) { return 0; }
static void Bench_Set(int v) { Haven_BenchStart(); }

cc_bool Gfx_GetUIOptions(struct MenuOptionsScreen* s) {
	MenuOptionsScreen_AddEnum(s, "Quality", qualityNames, QUALITY_COUNT, Quality_Get, Quality_Set,
		"&eLow, Medium, High or Ultra: sets the detail, the view distance,\n" \
		"&ethe lighting and the shadows in one go.\n" \
		"&eCustom: you chose them one by one.");
	MenuOptionsScreen_AddEnum(s, "Detail", detailNames, DETAIL_COUNT, Detail_Get, Detail_Set,
		"&eHow finely the world is drawn. Your processor draws it,\n" \
		"&eso a large window is smoother with less.\n" \
		"&eAuto: as much as stays smooth.");
	MenuOptionsScreen_AddEnum(s, "Benchmark", benchNames, 1, Bench_Get, Bench_Set,
		"&eHow fast is this PC? The same flight over the same world,\n" \
		"&ein full screen, with the quality chosen here. It takes half a minute.\n" \
		"&eYour own world is saved first and comes back afterwards.");
	return false;
}

static void BeginWorld(void) {
	int w = Window_Main.Width, h = Window_Main.Height;
	drawingSmall = size4 < FULL_SIZE && w >= 320;

	if (drawingSmall) {
		w = w * size4 / FULL_SIZE; h = h * size4 / FULL_SIZE;
		hv_gl_resolution(w, h);
	} else {
		hv_gl_resolution(0, 0);
	}
	hv_gl_begin();
	glViewport(0, 0, w, h);
	glScissor(0, 0, w, h);
}

/* Called by Gfx_Begin2D: from here on in the window's own pixels */
void Haven_BeginGui(void) {
	if (!drawingSmall || closed) return;
	drawingSmall = false;
	hv_gl_end();
	hv_gl_resolution(0, 0);
	hv_gl_begin();
	glViewport(0, 0, Window_Main.Width, Window_Main.Height);
	glScissor(0, 0, Window_Main.Width, Window_Main.Height);
}


/*########################################################################################################################*
*-------------------------------------------------------OpenGL context----------------------------------------------------*
*#########################################################################################################################*/
static cc_bool vsync = true;

static void ReadSize(void) {
	int w, h;
	hv_canvas(&w, &h);
	Window_Main.Width  = w;
	Window_Main.Height = h;
}

/* Shows what was drawn, and starts the next picture */
static void NextFrame(void) {
	if (closed) return;
	hv_gl_end();
	/* hv_tick: 60 a second; hv_poll: as many as it can */
	if (!(vsync ? hv_tick(&input) : hv_poll(&input))) { closed = true; return; }

	if (input.key >= 0 && numTyped < Array_Elems(typed)) typed[numTyped++] = input.key;
	wheel -= input.wheel;
	ReadSize();
	Detail_Tick();
	BeginWorld();
}

/* Around something else that takes the window for a while */
void Haven_LeaveFrame(void) { if (!closed) hv_gl_end(); }
void Haven_EnterFrame(void) {
	if (closed) return;
	ReadSize();
	BeginWorld();
}

void GLContext_Create(void) { BeginWorld(); }
void GLContext_Update(void) { }
cc_bool GLContext_TryRestore(void) { return true; }
void GLContext_Free(void) { }
void GLContext_SetVSync(cc_bool on) { vsync = on; }
void GLContext_GetApiInfo(cc_string* info) { }

cc_bool GLContext_SwapBuffers(void) {
	NextFrame();
	Haven_Mix();
	return true;
}

void* GLContext_GetAddress(const char* function) {
	static const struct { const char* name; void* func; } funcs[] = {
		{ "glGenBuffers", (void*)glGenBuffers }, { "glDeleteBuffers", (void*)glDeleteBuffers },
		{ "glBindBuffer", (void*)glBindBuffer }, { "glBufferData",    (void*)glBufferData },
		{ "glBufferSubData", (void*)glBufferSubData },
	};
	int i;
	for (i = 0; i < Array_Elems(funcs); i++) {
		if (!strcmp(function, funcs[i].name)) return funcs[i].func;
	}
	return NULL;
}


/*########################################################################################################################*
*--------------------------------------------------------Keys and mouse---------------------------------------------------*
*#########################################################################################################################*/
/* set 1 scan codes, HV_SC_... */
static const cc_uint8 key_map[] = {
/* 0x00 */ 0, CCKEY_ESCAPE, CCKEY_1, CCKEY_2, CCKEY_3, CCKEY_4, CCKEY_5, CCKEY_6,
/* 0x08 */ CCKEY_7, CCKEY_8, CCKEY_9, CCKEY_0, CCKEY_MINUS, CCKEY_EQUALS, CCKEY_BACKSPACE, CCKEY_TAB,
/* 0x10 */ CCKEY_Q, CCKEY_W, CCKEY_E, CCKEY_R, CCKEY_T, CCKEY_Y, CCKEY_U, CCKEY_I,
/* 0x18 */ CCKEY_O, CCKEY_P, CCKEY_LBRACKET, CCKEY_RBRACKET, CCKEY_ENTER, CCKEY_LCTRL, CCKEY_A, CCKEY_S,
/* 0x20 */ CCKEY_D, CCKEY_F, CCKEY_G, CCKEY_H, CCKEY_J, CCKEY_K, CCKEY_L, CCKEY_SEMICOLON,
/* 0x28 */ CCKEY_QUOTE, CCKEY_TILDE, CCKEY_LSHIFT, CCKEY_BACKSLASH, CCKEY_Z, CCKEY_X, CCKEY_C, CCKEY_V,
/* 0x30 */ CCKEY_B, CCKEY_N, CCKEY_M, CCKEY_COMMA, CCKEY_PERIOD, CCKEY_SLASH, CCKEY_RSHIFT, CCKEY_KP_MULTIPLY,
/* 0x38 */ CCKEY_LALT, CCKEY_SPACE, CCKEY_CAPSLOCK, CCKEY_F1, CCKEY_F2, CCKEY_F3, CCKEY_F4, CCKEY_F5,
/* 0x40 */ CCKEY_F6, CCKEY_F7, CCKEY_F8, CCKEY_F9, CCKEY_F10, CCKEY_NUMLOCK, CCKEY_SCROLLLOCK, CCKEY_KP7,
/* 0x48 */ CCKEY_KP8, CCKEY_KP9, CCKEY_KP_MINUS, CCKEY_KP4, CCKEY_KP5, CCKEY_KP6, CCKEY_KP_PLUS, CCKEY_KP1,
/* 0x50 */ CCKEY_KP2, CCKEY_KP3, CCKEY_KP0, CCKEY_KP_DECIMAL, 0, 0, CCKEY_BACKSLASH, 0,   /* F11 is HavenDOS's own full screen */
/* 0x58 */ CCKEY_F12,
};

static int MapKey(int code) {
	switch (code) {
	case HV_SC_UP:    return CCKEY_UP;     case HV_SC_DOWN:  return CCKEY_DOWN;
	case HV_SC_LEFT:  return CCKEY_LEFT;   case HV_SC_RIGHT: return CCKEY_RIGHT;
	case HV_SC_HOME:  return CCKEY_HOME;   case HV_SC_END:   return CCKEY_END;
	case HV_SC_PGUP:  return CCKEY_PAGEUP; case HV_SC_PGDN:  return CCKEY_PAGEDOWN;
	case HV_SC_INS:   return CCKEY_INSERT; case HV_SC_DEL:   return CCKEY_DELETE;
	case HV_SC_RCTRL: return CCKEY_RCTRL;  case HV_SC_RALT:  return CCKEY_RALT;
	case 0x80 | HV_SC_ENTER: return CCKEY_KP_ENTER;
	case 0x80 | HV_SC_SLASH: return CCKEY_KP_DIVIDE;
	}
	return code < Array_Elems(key_map) ? key_map[code] : 0;
}

static void ProcessKeys(void) {
	int code, down, key, i;
	while (hv_key_event(&code, &down)) {
		if (Haven_Bench) { if (down && code == HV_SC_ESC) Haven_BenchStop(); continue; }
		key = MapKey(code);
		if (key) Input_Set(key, down);
	}
	/* characters come after the key that made them, so the T that opens the
	   chat is not typed into it: the game skips that one itself */
	for (i = 0; i < numTyped && !Haven_Bench; i++) {
		if (typed[i] >= 32 && typed[i] < 256 && typed[i] != 127) Event_RaiseInt(&InputEvents.Press, typed[i]);
	}
	numTyped = 0;
}

static void ProcessMouse(void) {
	int buttons = hv_buttons(), dx, dy;
	if (Haven_Bench) { wheel = 0; return; }
	/* a click that came and went between two pictures */
	if (input.pressed) buttons |= HV_BTN_LEFT;
	if (input.right)   buttons |= HV_BTN_RIGHT;

	if (!Input.RawMode) Pointer_SetPosition(0, input.mx, input.my);
	Input_SetNonRepeatable(CCMOUSE_L, (buttons & HV_BTN_LEFT)   != 0);
	Input_SetNonRepeatable(CCMOUSE_R, (buttons & HV_BTN_RIGHT)  != 0);
	Input_SetNonRepeatable(CCMOUSE_M, (buttons & HV_BTN_MIDDLE) != 0);

	if (wheel) { Mouse_ScrollVWheel((float)wheel); wheel = 0; }
	if (!Input.RawMode) return;

	hv_mouse_motion(&dx, &dy);
	if (dx || dy) Event_RaiseRawMove(&PointerEvents.RawMoved, (float)dx, (float)dy);
}

/* A world opened in File Manager while the game runs */
static void OpenWorld(void) {
	char path[HV_PATH_MAX + 1];
	cc_string str;
	if (!World.Loaded || !Haven_Opened(path)) return;
	str = String_FromReadonly(path);
	Map_LoadFrom(&str);
}

void Window_ProcessEvents(float delta) {
	static int width, height;
	if (closed) {
		if (!Window_Main.Exists) return;
		Window_Main.Exists = false;
		Event_RaiseVoid(&WindowEvents.Closing);
		return;
	}
	if (Window_Main.Width != width || Window_Main.Height != height) {
		width = Window_Main.Width; height = Window_Main.Height;
		Event_RaiseVoid(&WindowEvents.Resized);
	}
	OpenWorld();
	ProcessKeys();
	ProcessMouse();
	input.pressed = input.right = 0;
}

void Cursor_SetPosition(int x, int y) { }
static void Cursor_GetRawPos(int* x, int* y) { *x = input.mx; *y = input.my; }
static void Cursor_DoSetVisible(cc_bool visible) { if (visible) hv_pointer(HV_PTR_ARROW); }

/* hv_mouse_motion hides the arrow and keeps it; HV_PTR_ARROW gives it back */
void Window_EnableRawMouse(void) {
	int dx, dy;
	Input.RawMode = true;
	hv_mouse_motion(&dx, &dy);
	Cursor_SetVisible(false);
}
void Window_UpdateRawMouse(void) { }
void Window_DisableRawMouse(void) {
	Input.RawMode = false;
	Cursor_SetVisible(true);
}


/*########################################################################################################################*
*-----------------------------------------------------------Window--------------------------------------------------------*
*#########################################################################################################################*/
void Window_PreInit(void) { DisplayInfo.CursorVisible = true; }

void Window_Init(void) {
	Input.Sources = INPUT_SOURCE_NORMAL;
	if (!hv_poll(&input)) closed = true;
	ReadSize();

	DisplayInfo.Width  = Window_Main.Width;
	DisplayInfo.Height = Window_Main.Height;
	DisplayInfo.Depth  = 32;
	DisplayInfo.ScaleX = 1.0f;
	DisplayInfo.ScaleY = 1.0f;
	detail = Options_GetEnum(OPT_DETAIL, DETAIL_AUTO, detailNames, DETAIL_COUNT);
}
void Window_Free(void) { }

static void DoCreateWindow(void) {
	Window_Main.Exists   = true;
	Window_Main.Focused  = true;
	Window_Main.UIScaleX = DEFAULT_UI_SCALE_X;
	Window_Main.UIScaleY = DEFAULT_UI_SCALE_Y;
}
void Window_Create2D(int width, int height) { DoCreateWindow(); }
void Window_Create3D(int width, int height) { DoCreateWindow(); }
void Window_Destroy(void) { }
void Window_Show(void) { }
void Window_SetSize(int width, int height) { }
void Window_SetTitle(const cc_string* title) { }
int  Window_IsObscured(void) { return 0; }
void Window_RequestClose(void) { closed = true; }

int Window_GetWindowState(void) { return fullscreen ? WINDOW_STATE_FULLSCREEN : WINDOW_STATE_NORMAL; }
cc_result Window_EnterFullscreen(void) { fullscreen = true;  hv_fullscreen(1); return 0; }
cc_result Window_ExitFullscreen(void)  { fullscreen = false; hv_fullscreen(0); return 0; }

void Clipboard_GetText(cc_string* value) {
	char text[1024];
	int len = hv_paste(text, sizeof(text));
	if (len > 0) String_AppendUtf8(value, text, min(len, (int)sizeof(text)));
}
void Clipboard_SetText(const cc_string* value) {
	char text[NATIVE_STR_LEN];
	int len = String_EncodeUtf8(text, value);
	hv_copy(text, len);
}

void Gamepads_PreInit(void) { }
void Gamepads_Init(void) { }
void Gamepads_Process(float delta) { }

/* HavenDOS's own windows come on top of the picture so far. After them the
   canvas is a new one, as after hv_poll. */
static void AfterDialog(void) {
	Input_Clear();
	if (closed) return;
	if (!hv_poll(&input)) { closed = true; return; }
	input.pressed = input.right = 0;
	ReadSize();
	BeginWorld();
}

static void ShowDialogCore(const char* title, const char* msg) {
	Platform_LogConst(msg);
	if (closed) return;
	hv_message(title, msg);
	AfterDialog();
}

static void ListTypes(char* dst, int cap, const char* const* filters) {
	int i, len = 0;
	for (i = 0; filters[i]; i++) {
		int n = String_Length(filters[i]) - 1;              /* without the dot */
		if (len + n + 2 > cap) break;
		if (len) dst[len++] = ' ';
		memcpy(dst + len, filters[i] + 1, n);
		len += n;
	}
	dst[len] = '\0';
}

static cc_result PickFile(int save, const char* title, const char* const* filters, char* path, FileDialogCallback callback) {
	char types[64];
	cc_string str;
	int ok;
	ListTypes(types, sizeof(types), filters);
	/* a document's path begins with '/' inside the game: see SizeOf */
	ok = save ? hv_pick_save(title, types, path + 1, HV_PATH_MAX) : hv_pick_open(title, types, path + 1, HV_PATH_MAX);
	path[0] = '/';
	AfterDialog();
	if (!ok) return 0;

	str = String_FromReadonly(path);
	callback(&str);
	return 0;
}

cc_result Window_OpenFileDialog(const struct OpenFileDialogArgs* args) {
	char path[HV_PATH_MAX + 1] = "";
	return PickFile(0, args->description, args->filters, path, args->Callback);
}
cc_result Window_SaveFileDialog(const struct SaveFileDialogArgs* args) {
	char path[HV_PATH_MAX + 1];
	cc_string name;
	name.buffer = path + 1; name.length = 0; name.capacity = HV_PATH_MAX - 1;
	String_Copy(&name, &args->defaultName);
	if (!name.length) String_AppendConst(&name, "My world");
	name.buffer[name.length] = '\0';
	return PickFile(1, "Save your world", args->filters, path, args->Callback);
}

/* 2D windows are the launcher's, which is not here */
void Window_AllocFramebuffer(struct Bitmap* bmp, int width, int height) { }
void Window_DrawFramebuffer(Rect2D r, struct Bitmap* bmp) { }
void Window_FreeFramebuffer(struct Bitmap* bmp) { }

void OnscreenKeyboard_Open(struct OpenKeyboardArgs* args) { }
void OnscreenKeyboard_SetText(const cc_string* text) { }
void OnscreenKeyboard_Close(void) { }
