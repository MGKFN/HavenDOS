/* kernel/lag.c -- include/lag.h says what this measures. */
#include "../include/types.h"
#include "../include/lag.h"
#include "../include/bgjob.h"
#include "../include/string.h"

extern uint32_t kpoll_clock_us(void);

lag_t g_lag;
static uint32_t g_look, g_turn, g_job_us;       /* last look; this turn's start; jobs' time since the look */
static int      g_on, g_in_job;
static volatile uint32_t g_nseen;               /* the tick writes, lag_look() empties */
static uint32_t g_seen[LAG_SEEN];

void lag_switch(int from_job, int to_job)
{
    uint32_t now = kpoll_clock_us();
    if (from_job) {
        uint32_t d = now - g_turn;
        g_job_us += d;
        if (d > g_lag.slice_worst_us) g_lag.slice_worst_us = d;
    }
    g_in_job = to_job;
    g_turn = now;
}

void lag_tick(uintptr_t ip)
{
    uint32_t n = g_nseen;
    if (g_on && n < LAG_SEEN) { g_seen[n] = ((uint32_t)ip & ~15u) | (uint32_t)g_in_job; g_nseen = n + 1; }
}

static void keep(uint32_t ip)
{
    for (uint32_t k = 0, h = ((ip >> 4) + (ip & 1u)) * 2654435761u >> 24; k < 16; k++) {
        uint32_t i = (h + k) % LAG_SPOTS;
        if (g_lag.spot[i].n && g_lag.spot[i].ip != ip) continue;
        g_lag.spot[i].ip = ip; g_lag.spot[i].n++;
        return;
    }
}

void lag_look(void)
{
    static const uint32_t top[LAG_BINS - 1] = { 8000, 16000, 33000, 50000, 100000, 250000 };
    uint32_t now = kpoll_clock_us(), d = now - g_look;
    if (g_on) {
        int b = 0;
        while (b < LAG_BINS - 1 && d > top[b]) b++;
        g_lag.looks++; g_lag.bin[b]++;
        g_lag.jobs_us += g_job_us; g_lag.total_us += d;
        if (d > g_lag.worst_us) { g_lag.worst_us = d; g_lag.worst_job_us = g_job_us; }
        if (d > 33000u) for (uint32_t i = 0; i < g_nseen; i++) keep(g_seen[i]);
    }
    g_on = bg_any() != 0;
    g_nseen = 0; g_job_us = 0; g_look = now;
}

void lag_reset(void) { memset(&g_lag, 0, sizeof g_lag); }
