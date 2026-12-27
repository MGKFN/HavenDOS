/* include/reminders.h -- the Reminders (shell/reminders.c) */
#pragma once
#define REM_MAX  24
#define REM_TEXT 56

typedef struct {
    char text[REM_TEXT];
    int  done;
    /* due date (0 = not set) */
    int  due_y, due_mo, due_d;
    int  due_h, due_min;
} reminder_t;

extern reminder_t reminders[REM_MAX];
extern int        rem_count;
extern int        rem_alerted[REM_MAX];   /* 1: the person was told, since the start */

void reminders_save(void);
void reminders_load(void);
void reminders_reload(void);              /* somebody else wrote the file */
void reminders_check(void);               /* once a second: warns about what is due */
int  parse_due(const char *s, int *y, int *mo, int *d, int *h, int *mi);
int  app_todo_px(void);                   /* 0: no window for pixels */
