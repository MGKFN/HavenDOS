/* include/alarms.h -- alarms and the countdown timer (shell/alarms.c),
   v0.9.21. They ring whether the Clock app is open or not. */
#pragma once
#include "types.h"

#define ALARMS_MAX  12
#define ALARM_NAME  32
typedef struct {
    uint8_t h, m, on;
    uint8_t days;                 /* bit 0 Monday ... bit 6 Sunday; 0: once */
    char    name[ALARM_NAME];
} alarm_t;

void     alarms_init(void);                    /* once at boot */
int      alarms_count(void);
alarm_t *alarms_get(int i);
int      alarms_put(int i, const alarm_t *a);  /* i < 0 adds; 0: full or not saved */
int      alarms_remove(int i);
void     alarm_days_text(const alarm_t *a, char *out);      /* 40 chars */
int      alarms_next(char *out);               /* "Mon 07:30", 1 if there is one */

/* the timer: hundredths of a second */
void     timer_begin(uint32_t cs);
void     timer_end(void);
int      timer_running(void);
uint32_t timer_left(void);

int      alarms_ringing(void);
void     alarms_silence(int snooze_minutes);   /* 0: done */
void     alarms_service(void);                 /* from idle waits: the panel */
int      alarms_wake(void);                    /* while the PC sleeps: 1 when one is due */

/* the arithmetic, for tests/test_alarms.c */
int      alarm_due(const alarm_t *a, int weekday, int from, int to);
int      alarm_minutes_to(const alarm_t *a, int weekday, int now);
int      alarms_parse(const char *text, alarm_t *out, int max);
int      alarms_format(const alarm_t *a, int n, char *out, int cap);
