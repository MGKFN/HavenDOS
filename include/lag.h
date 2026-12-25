#pragma once
#include "types.h"

/* ════════════════════════════════════════════════════════════════════
   include/lag.h -- how long the desktop did not answer while something
   ran in the background, and who kept it.

   Kyan, 25 Dec: "still some lag while updating and downloading apps".
   Tasks take turns (include/task.h), so the pointer and the keys wait
   for whoever has the turn. The window in front looks at them each time
   it reads the keyboard; the time between two of those looks, while a
   job goes, is what a hand on the mouse feels. This counts them, and for
   the long ones asks the timer tick where the processor was.

   `perf lag` prints it. The addresses are for the kernel's ELF.
   ════════════════════════════════════════════════════════════════════ */
#define LAG_BINS 7              /* up to 8, 16, 33, 50, 100, 250 ms, more */
#define LAG_SPOTS 256
#define LAG_SEEN  512
typedef struct {
    uint32_t looks;             /* how often the front looked at its keys */
    uint32_t bin[LAG_BINS];
    uint32_t worst_us, worst_job_us;        /* the longest wait, and the part a job had */
    uint32_t jobs_us, total_us;             /* a job had the processor / all of it */
    uint32_t slice_worst_us;                /* a job's longest turn */
    struct { uint32_t ip, n; } spot[LAG_SPOTS];     /* where, in waits over 33 ms;
                                                       the lowest bit: a job had the processor */
} lag_t;
extern lag_t g_lag;

void lag_switch(int from_job, int to_job);  /* kernel/task.c: at every switch */
void lag_look(void);                        /* the front reads its keys */
void lag_tick(uintptr_t ip);                /* the timer interrupt, 1000 a second */
void lag_reset(void);
