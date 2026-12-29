/* drivers/px_shapes.inc -- round corners and lines, for two readers: the
   kernel (drivers/wm_core.inc) and the built-in apps that run in ring 3
   (ring3/builtin.c), which draw in their window themselves. Each has its own
   wm_px() (one pixel, clipped), mix() and bg_at() before this. */
/* A filled rectangle with round corners, the curve's edge pixels mixed
   with bg by how much of each the curve covers (4x4 samples). */
void px_round(int x, int y, int w, int h, int r, uint32_t c, uint32_t bg)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) {
            /* the middle of the corner this pixel is in. It can be below 0 (a card
               scrolled off the top), so no number of it can mean "in no corner" */
            int cx = xx < x + r ? x + r : x + w - r - 1, cy = yy < y + r ? y + r : y + h - r - 1;
            if ((xx >= x + r && xx < x + w - r) || (yy >= y + r && yy < y + h - r)) { wm_px(xx, yy, bg_at(c, xx, yy)); continue; }
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    int dx = (xx - cx) * 8 + sx * 2 - 3, dy = (yy - cy) * 8 + sy * 2 - 3;
                    if (dx * dx + dy * dy <= (r * 8 + 4) * (r * 8 + 4)) in++;
                }
            if (in == 16) wm_px(xx, yy, bg_at(c, xx, yy));
            else if (in) wm_px(xx, yy, mix(bg_at(c, xx, yy), bg_at(bg, xx, yy), (uint32_t)in * 255u / 16u));
        }
}
/* A line from (x0,y0) to (x1,y1), `t` pixels thick, edges mixed into bg. */
void px_line(int x0, int y0, int x1, int y1, int t, uint32_t c, uint32_t bg)
{
    int minx = (x0 < x1 ? x0 : x1) - t, maxx = (x0 > x1 ? x0 : x1) + t;
    int miny = (y0 < y1 ? y0 : y1) - t, maxy = (y0 > y1 ? y0 : y1) + t;
    long dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = miny; y <= maxy; y++)
        for (int x = minx; x <= maxx; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    long qx = (long)(x - x0) * 4 + sx, qy = (long)(y - y0) * 4 + sy;   /* quarter px */
                    long tq = len2 ? (qx * dx + qy * dy) : 0;
                    long ex, ey;
                    if (tq <= 0 || !len2) { ex = qx; ey = qy; }
                    else if (tq >= len2 * 4) { ex = qx - dx * 4; ey = qy - dy * 4; }
                    else { ex = qx - dx * tq / len2; ey = qy - dy * tq / len2; }
                    if (ex * ex + ey * ey <= (long)t * t * 4) in++;
                }
            if (in) wm_px(x, y, in == 16 ? c : mix(c, bg_at(bg, x, y), (uint32_t)in * 255u / 16u));
        }
}
