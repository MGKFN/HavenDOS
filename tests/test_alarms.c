/* tests/test_alarms.c -- when an alarm rings, and its file (shell/alarms.c) */
#include <stdio.h>
#define ALARMS_TEST
#include "../shell/alarms.c"
static int bad, n;
#define OK(x) do { n++; if (!(x)) { bad++; printf("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)
int main(void)
{
    alarm_t a = { 7, 30, 1, 31, "School" }, o = { 23, 59, 1, 0, "" }, b[4];
    char t[256], d[40];
    /* Monday 0 ... Sunday 6 */
    OK(alarm_due(&a, 0, 449, 450)); OK(!alarm_due(&a, 0, 450, 451)); OK(!alarm_due(&a, 0, 448, 449));
    OK(alarm_due(&a, 4, 445, 452)); OK(!alarm_due(&a, 5, 449, 450)); OK(!alarm_due(&a, 6, 449, 450));
    a.on = 0; OK(!alarm_due(&a, 0, 449, 450)); a.on = 1;
    /* over midnight: 23:59 looked at 0:01 */
    OK(alarm_due(&o, 3, 1438 - 1440, 1)); OK(!alarm_due(&o, 3, 1439 - 1440, 1));
    o.days = 4; OK(alarm_due(&o, 3, 1438 - 1440, 1)); OK(!alarm_due(&o, 2, 1438 - 1440, 1));     /* Wednesday's, on Thursday */
    alarm_t z = { 0, 0, 1, 1, "" }; OK(alarm_due(&z, 0, -1, 0)); OK(!alarm_due(&z, 1, -1, 0));
    /* how long until */
    OK(alarm_minutes_to(&a, 0, 449) == 1); OK(alarm_minutes_to(&a, 0, 450) == 1440); OK(alarm_minutes_to(&a, 4, 450) == 3 * 1440);
    a.days = 1; OK(alarm_minutes_to(&a, 0, 450) == 7 * 1440); a.days = 0; OK(alarm_minutes_to(&a, 6, 1439) == 451); a.days = 31;
    /* the file */
    alarm_t two[2] = { a, { 9, 5, 0, 127, "" } };
    alarms_format(two, 2, t, sizeof t); OK(!strcmp(t, "07:30 on 31 School\n09:05 off 127 \n"));
    OK(alarms_parse(t, b, 4) == 2 && !memcmp(&b[0], &two[0], sizeof b[0]) && !b[1].on && b[1].days == 127 && !b[1].name[0]);
    OK(alarms_parse("25:00 on 1 x\nhello\n\n 8:5 on 0 A b\r\n10:00 on 200 y\n12:34 off 5", b, 4) == 2);
    OK(b[0].h == 8 && b[0].m == 5 && !strcmp(b[0].name, "A b") && b[1].m == 34);
    OK(alarms_parse("1:00 on 0 a\n2:00 on 0 b\n3:00 on 0 c", b, 2) == 2);
    OK(alarms_parse("7:00 on 0 a name that is much longer than there is room for", b, 4) == 1 && strlen(b[0].name) == ALARM_NAME - 1);
    alarm_days_text(&two[1], d); OK(!strcmp(d, "Every day")); a.days = 66; alarm_days_text(&a, d); OK(!strcmp(d, "Tue Sun"));
    printf("%d/%d passed\n", n - bad, n);
    return bad != 0;
}
