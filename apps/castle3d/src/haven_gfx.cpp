/* haven_gfx.cpp -- the graphics settings of Castle 3D (G on the title and in
   the game): the panel is the SDK's (hv_setting in haven.h).

   Copyright (C) 2026 Tech Haven Studios. GPL 2, like the engine around it. */
#include "wl_def.h"
#include "wl_shade.h"
#include <haven.h>

void DrawPlayScreen (void);
extern int haven_shading;                       /* wl_shade.cpp */
extern int haven_whole, haven_fps;              /* haven_sdl.cpp */

enum { G_SIZE, G_SHADE, G_SHAPE, G_FPS, G_N };
static const char *const size_[] = { "320 x 200", "640 x 400", "960 x 600", "1280 x 800" },
                  *const shape_[] = { "4:3, as in 1992", "Whole window" }, *const off_on[] = { "Off", "On" };
static hv_setting gfx[G_N] = {
    { "Resolution", size_, 4, 0, { 0, 1, 2, 3 } },
    { "Darker far away", off_on, 2, 0, { 0, 0, 1, 1 } },
    { "Picture", shape_, 2, 0, { -1, -1, -1, -1 } },
    { "Show fps", off_on, 2, 0, { -1, -1, -1, -1 } },
};

static void take (void)
{
    haven_shading = gfx[G_SHADE].now;
    haven_whole = gfx[G_SHAPE].now;
    haven_fps = gfx[G_FPS].now;
}
/* before the first picture */
void HavenGraphicsLoad (void)
{
    hv_graphics_load (gfx, G_N, HV_MEDIUM);
    take ();
    screenWidth = 320 * (gfx[G_SIZE].now + 1);
    screenHeight = 200 * (gfx[G_SIZE].now + 1);
}
const char *HavenGraphicsName (void) { return hv_graphics_name (gfx, G_N); }

/* Asks, and draws everything anew that the engine does not draw each time */
void HavenGraphics (boolean playing)
{
    int r = hv_graphics ("Castle 3D", gfx, G_N);
    if (r < 0) Quit (NULL);
    unsigned w = 320 * (gfx[G_SIZE].now + 1);
    take ();
    if (w != screenWidth) VL_SetResolution (w, w * 5 / 8);
    if (playing)
    {
        DrawPlayScreen ();
        lasttimecount = GetTimeCount ();
    }
    else
    {
        VL_FillPalette (0, 0, 0);
        screenfaded = true;
    }
    IN_ClearKeysDown ();
}
