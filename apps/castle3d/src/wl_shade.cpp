/* wl_shade.cpp -- darker the further away: walls, robots, floor and ceiling.
   The engine's places for it are Wolf4SDL's (USE_SHADING); this is what they
   ask. Shade 0 is the colour itself, and all there is while the setting is off.

   Copyright (C) 2026 Tech Haven Studios. GPL 2, like the engine around it. */
#include "wl_def.h"
#include "wl_shade.h"

uint8_t shadetable[SHADE_COUNT][256];
int     haven_shading;

static byte nearest (int r, int g, int b)
{
    int best = 0, least = 1 << 30;
    for (int i = 0; i < 256; i++)
    {
        int dr = gamepal[i].r - r, dg = gamepal[i].g - g, db = gamepal[i].b - b;
        int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < least) { least = d; best = i; }
    }
    return (byte) best;
}

void InitLevelShadeTable (void)
{
    static int made;
    if (made) return;
    made = 1;
    for (int c = 0; c < 256; c++)
        for (int s = 0; s < SHADE_COUNT; s++)
        {
            int k = SHADE_COUNT + 8 - s, n = SHADE_COUNT + 8;           /* never quite black */
            shadetable[s][c] = s ? nearest (gamepal[c].r * k / n, gamepal[c].g * k / n, gamepal[c].b * k / n) : (byte) c;
        }
}

/* scale: how tall a wall is there, eight for every pixel */
int GetShade (int scale)
{
    if (!haven_shading) return 0;
    int s = SHADE_COUNT - (scale >> 1) / (((viewwidth * 3) >> 8) + 1 + LSHADE_NORMAL);
    return s < 0 ? 0 : s > SHADE_COUNT - 1 ? SHADE_COUNT - 1 : s;
}
