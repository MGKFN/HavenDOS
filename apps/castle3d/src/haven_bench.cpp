/* haven_bench.cpp -- the benchmark of Castle 3D (B on the title): stands on
   six spots of the first floor, further and further from the start, and
   turns around once on each. Nothing else moves, so that every PC draws the
   same thing.

   Copyright (C) 2026 Tech Haven Studios. GPL 2, like the engine around it. */
#include "wl_def.h"
#include "wl_shade.h"
#include <haven.h>

#define SPOTS   6
#define TURN_MS 2500

void DrawPlayScreen (void);

/* The free tiles in the order one reaches them from the start */
static int ways(short *order)
{
    static const int dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    static byte seen[MAPSIZE][MAPSIZE];
    int n = 1;
    memset(seen, 0, sizeof seen);
    order[0] = (short)(player->tilex * MAPSIZE + player->tiley);
    seen[player->tilex][player->tiley] = 1;
    for (int i = 0; i < n; i++)
        for (int d = 0; d < 4; d++) {
            int x = order[i] / MAPSIZE + dx[d], y = order[i] % MAPSIZE + dy[d];
            if (x < 0 || y < 0 || x >= MAPSIZE || y >= MAPSIZE || seen[x][y]) continue;
            if (tilemap[x][y] && !(tilemap[x][y] & 0x80)) continue;           /* a wall; a door is a way */
            seen[x][y] = 1;
            order[n++] = (short)(x * MAPSIZE + y);
        }
    return n;
}

/* 0: Esc */
static int run(hv_bench *b, const short *spot)
{
    /* the first half second does not count: the window becomes the full screen */
    Uint32 start = hv_ms();
    int counting = 0;
    LastScan = 0;
    for (;;) {
        Uint32 t = hv_ms() - start;
        if (!counting && t >= 500) { hv_bench_part(b, "Castle"); counting = 1; start = hv_ms(); t = 0; }
        if (counting && t >= SPOTS * TURN_MS) return 1;
        int s = counting ? (int)(t / TURN_MS) : 0;
        player->tilex = (byte)(spot[s] / MAPSIZE);
        player->tiley = (byte)(spot[s] % MAPSIZE);
        player->x = ((int32_t)player->tilex << TILESHIFT) + TILEGLOBAL / 2;
        player->y = ((int32_t)player->tiley << TILESHIFT) + TILEGLOBAL / 2;
        player->angle = (short)((t % TURN_MS) * ANGLES / TURN_MS);
        ThreeDRefresh ();
        hv_bench_frame(b);
        b->w = (int)screenWidth; b->h = (int)screenHeight;      /* what is drawn, not the window */
        hv_sleep(0);
        IN_ProcessEvents ();
        if (LastScan == SDLK_ESCAPE) return 0;
    }
}

void HavenBenchmark (void)
{
    static short order[MAPSIZE * MAPSIZE];
    static hv_bench b;
    short spot[SPOTS];
    int size = viewsize, again = 0;

    VW_FadeOut ();
    NewViewSize (20);
    NewGame (gd_easy, 0);
    startgame = false;
    SETFONTCOLOR (0, 15);
    DrawPlayScreen ();
    SetupGameLevel ();
    StartMusic ();
    fizzlein = false;

    int n = ways(order);
    for (int i = 0, last = 0; i < SPOTS; i++) {
        for (int k = i * (n - 1) / (SPOTS - 1); k >= 0; k--)                /* not in a doorway */
            if (!tilemap[order[k] / MAPSIZE][order[k] % MAPSIZE]) { last = k; break; }
        spot[i] = order[last];
    }
    InitLevelShadeTable ();
    ThreeDRefresh ();
    VW_FadeIn ();
    do {
        hv_bench_begin(&b);
        b.quality = HavenGraphicsName ();
        if (!run(&b, spot)) { hv_bench_stop(&b); break; }
        again = hv_bench_result(&b, "Castle 3D");
    } while (again == 1);
    LastScan = 0;
    if (again < 0) Quit (NULL);

    StopMusic ();
    VW_FadeOut ();
    ClearMemory ();
    NewViewSize (size);
}
