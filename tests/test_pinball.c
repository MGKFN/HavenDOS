/* tests/test_pinball.c -- v0.9.20: plays apps/pinball's table without a
   screen, with a player that flips when a ball is near. The balls must stay
   inside the walls, nothing may get stuck, and every game must end. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../apps/pinball/src/table.h"
int main(void)
{
    int bad = 0, seen[32] = { 0 }; long total = 0, top = 0; double secs = 0; float stuck = 0, worst = 0;
    const int GAMES = 60;
    for (int g = 0; g < GAMES; g++) {
        srand((unsigned)g + 1);
        table_new();
        float t = 0, pull = 0.4f + (g % 7) * 0.1f, hold[2] = { 0, 0 };
        for (; T.playing && t < 1800; t += 1 / 60.0f) {
            int wait = 0; float fast = 0;
            for (int i = 0; i < BALLS; i++) {
                ball_t *b = &T.ball[i];
                if (!b->on) continue;
                if (isnan(b->x) || b->x < 16 || b->x > 390 || b->y < 14) { bad++; printf("  FAIL  game %d: a ball at %.0f, %.0f\n", g, b->x, b->y); b->on = 0; T.playing = 0; }
                if (b->x > LANE_IN && b->y > 640) wait = 1;
                float v = fabsf(b->vx) + fabsf(b->vy) + (b->held > 0) * 99; if (v > fast) fast = v;
                for (int s = 0; s < 2; s++) {        /* over the flipper's outer half, and coming down */
                    float far = s ? 253 - b->x : b->x - 125;
                    if (far > 22 && far < 66 && b->y > 588 + far * 0.45f && b->y < 650 && hold[s] < -0.15f) hold[s] = 0.16f;
                }
            }
            T.pulling = wait && T.plunge < pull;
            for (int s = 0; s < 2; s++) { hold[s] -= 1 / 60.0f; table_flip(s, hold[s] > 0); }
            stuck = fast < 12 && !wait ? stuck + 1 / 60.0f : 0; if (stuck > worst) worst = stuck;
            table_run(1 / 60.0f);
            for (int e; (e = table_event(0, 0)) != 0;) seen[e]++;
        }
        if (T.playing) { bad++; printf("  FAIL  game %d never ended\n", g); }
        total += T.score; secs += t; if (T.score > top) top = T.score;
    }
    static const char *const names[] = { "", "bumper", "sling", "target", "bank", "lane", "lanes", "spin", "hole", "storm", "flip", "launch", "saved", "lost", "over", "tilt", "extra", "wall" };
    for (int e = 1; e <= EV_WALL; e++) printf("%s %.1f  ", names[e], (double)seen[e] / GAMES);
    for (int e = EV_BUMPER; e <= EV_OVER; e++) if (!seen[e]) { bad++; printf("\n  FAIL  never happened: %s", names[e]); }
    if (worst > 4) { bad++; printf("\n  FAIL  a ball lay still for %.1f s", worst); }
    printf("\n%.0f s a game, %ld points on average, best %ld; still at most %.1f s\n", secs / GAMES, total / GAMES, top, worst);
    printf("%d/%d passed\n", GAMES - (bad < GAMES ? bad : GAMES), GAMES);
    return bad != 0;
}
