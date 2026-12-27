/* Bench_HavenDOS.h -- see Bench_HavenDOS.c */
#ifndef CC_BENCH_HAVENDOS_H
#define CC_BENCH_HAVENDOS_H
#include "../Core.h"

/* The world of last time: kept when the window closes, opened at the start */
#define HAVEN_LAST_WORLD "maps/last.cw"
cc_result Haven_KeepWorld(void);                /* Platform_HavenDOS.c */

extern int Haven_Bench;                         /* 1 while it runs: the world is not the person's */
void Haven_BenchStart(void);                    /* the button in Graphics options */
void Haven_LeaveFrame(void);                    /* Window_HavenDOS.c */
void Haven_EnterFrame(void);
void Haven_BenchStop(void);                     /* Esc */
const char* Haven_QualityName(void);            /* Window_HavenDOS.c: Low ... Ultra, or Custom */
void Haven_BenchTick(void);                     /* before every picture */
#endif
