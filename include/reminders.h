/* include/reminders.h -- the Reminders (shell/reminders.c) */
#pragma once
#include "types.h"
#define REM_MAX  40
#define REM_TEXT 56

/* how often it comes back */
enum { REP_NO, REP_DAY, REP_WEEK, REP_MONTH, REP_YEAR };

typedef struct {
    char text[REM_TEXT];
    int  done;
    /* due date (0 = not set) */
    int  due_y, due_mo, due_d;
    int  due_h, due_min;
    uint8_t rep;          /* REP_* */
    uint8_t rep_d;        /* every month: the day it began on, so the 31st stays the 31st */
} reminder_t;

extern reminder_t reminders[REM_MAX];
extern int        rem_count;
extern int        rem_alerted[REM_MAX];   /* 1: the person was told, since the start */

void reminders_save(void);
void reminders_load(void);
void reminders_reload(void);              /* somebody else wrote the file */
void reminders_check(void);               /* once a second: warns about what is due */
void reminders_service(void);             /* from idle waits: the same, whatever is in front */
/* "tomorrow 9:30", "fri 14:00", "in 20 min", "15 jan", "every week",
   "2027-01-15 09:30" into its due date and rep. 0: not understood, and the
   reminder is as it was. "" is no date. */
int  reminders_parse(const char *s, reminder_t *r);
void reminders_when(const reminder_t *r, char out[48]);   /* "Tomorrow 09:30, every week" */
int  reminders_tick(int i);               /* done or not done; 1: it comes back, and moved to its next day */
void reminders_remove(int i);
int  reminders_on(const reminder_t *r, int y, int mo, int d);   /* is it (again) on that day? */

/* days, for Reminders and the Calendar */
int  cal_dow(int y, int m, int d);        /* 0 Sunday */
int  cal_mdays(int y, int m);
int  cal_week(int y, int m, int d);       /* the ISO week, 1 to 53 */
void cal_add(int *y, int *m, int *d, int days);           /* days >= 0 */
int  app_todo_px(void);                   /* 0: no window for pixels */
