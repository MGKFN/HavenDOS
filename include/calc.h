/* include/calc.h -- the Calculator (shell/calc.c) */
#pragma once
#define CALC_HIST 12
extern char calc_hist[CALC_HIST][80];     /* "12 + 3 = 15", the newest last */
extern int  calc_hist_count;
extern int  g_calc_conv;                  /* 1: the Convert half is in front */
void calc_load_history(void);
void calc_push_history(const char *expr, int result);
void calc_next(void);                     /* it opens with Convert */
int  app_calc_px(void);                   /* 0: no window for pixels */
