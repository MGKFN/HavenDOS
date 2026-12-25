/* Bench_HavenDOS.c -- ClassiCube's benchmark on HavenDOS (Options >
   Graphics options > Benchmark): the same flight over the same made-up world on every PC.
   Copyright 2026 Tech Haven Studios | Licensed under BSD-3, as ClassiCube is

   The person's own world is kept first, as when the game closes, and opened
   again afterwards. If it cannot be kept, there is no benchmark. */
#include "../String_.h"
#include "../Funcs.h"
#include "../Entity.h"
#include "../ExtMath.h"
#include "../Formats.h"
#include "../Game.h"
#include "../Generator.h"
#include "../Graphics.h"
#include "../Gui.h"
#include "../Options.h"
#include "../Window.h"
#include "../World.h"
#include "Bench_HavenDOS.h"

#include <haven.h>

#define SEED      1977
#define WIDTH     128
#define HEIGHT    64
#define DISTANCE  128        /* how far one sees */
#define SETTLE_MS 5000       /* the world is built up around the player first */
#define FLY_MS    16000

int Haven_Bench;
static enum { B_OFF, B_ASKED, B_SETTLE, B_FLY } state;
static hv_bench bench;
static cc_uint32 since;
static cc_bool hadHideGui, stopped;
static int hadDistance;

void Haven_BenchStart(void) { if (state == B_OFF) state = B_ASKED; }
void Haven_BenchStop(void) { stopped = true; }

static void NewWorld(void) {
	struct Screen* s;
	/* the menu the button was in, and whatever is below it */
	while ((s = Gui.InputGrab)) Gui_Remove(s);
	Gen_Start(&NotchyGen, SEED, WIDTH, HEIGHT, WIDTH);
	hv_bench_begin(&bench);
	since = 0; state = B_SETTLE; stopped = false;
}

static void Begin(void) {
	state = B_OFF;
	if (!World.Loaded) return;
	if (Haven_KeepWorld()) return;          /* it has said so itself */

	Haven_Bench = true;
	hadHideGui  = Game_HideGui;
	hadDistance = Game_ViewDistance;
	Gfx_SetVSync(false);
	Game_SetMinFrameTime(0);
	NewWorld();
}

static void End(void) {
	static const cc_string last = String_FromConst(HAVEN_LAST_WORLD);
	Haven_Bench  = false; state = B_OFF;
	Game_HideGui = hadHideGui;
	Game_SetViewDistance(hadDistance);
	Game_SetFpsLimit(Game_FpsLimit);
	Map_LoadFrom(&last);
}

/* Once around the middle of the world, looking a little down and inwards */
static void Fly(float t) {
	struct Entity* e = &Entities.CurPlayer->Base;
	float a = t * 0.30f, r = WIDTH * 0.36f;
	Vec3 pos;
	pos.x = WIDTH / 2 + Math_SinF(a) * r;
	pos.z = WIDTH / 2 - Math_CosF(a) * r;
	pos.y = HEIGHT / 2 + 12.0f + 4.0f * Math_SinF(t * 0.7f);

	e->Position = pos; e->prev.pos = pos; e->next.pos = pos;
	Vec3_Set(e->Velocity, 0,0,0);
	e->Yaw   = e->prev.yaw   = e->next.yaw   = a * MATH_RAD2DEG + 150.0f;
	e->Pitch = e->prev.pitch = e->next.pitch = 18.0f;
}

void Haven_BenchTick(void) {
	cc_uint32 now = hv_ms();
	int again;
	if (state == B_OFF) return;
	if (state == B_ASKED) { Begin(); return; }
	if (stopped) { hv_bench_stop(&bench); End(); return; }
	if (!World.Loaded) return;                              /* still being made */

	if (!since) {
		since = now;
		Game_HideGui = true;
		Game_SetViewDistance(DISTANCE);
	}
	if (state == B_SETTLE) {
		Fly(0);
		if (now - since < SETTLE_MS) return;
		hv_bench_part(&bench, "Flight");
		state = B_FLY; since = now;
		return;
	}

	hv_bench_frame(&bench);
	if (now - since < FLY_MS) { Fly((now - since) / 1000.0f); return; }
	Haven_LeaveFrame();
	again = hv_bench_result(&bench, "ClassiCube");
	Haven_EnterFrame();
	if (again == 1) NewWorld();
	else if (again == 0) End();
	else Window_RequestClose();
}
