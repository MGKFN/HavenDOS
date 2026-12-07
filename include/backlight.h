/* include/backlight.h -- v0.9.15: the laptop panel's brightness (drivers/backlight.c) */
#ifndef BACKLIGHT_H
#define BACKLIGHT_H

int         backlight_get(void);          /* 0-100, or -1 if not available */
int         backlight_set(int pct);       /* clamped to 5-100; returns the new level or -1 */
const char *backlight_why(void);          /* how it is driven, or why it is not available */

#endif
