#pragma once
/* v0.9.18: battery, charger, lid and buttons from ACPI (kernel/power.c) */
#include "types.h"
void        power_init(void);
void        power_set_off(void);          /* `noacpi` */
int         power_ready(void);
const char *power_why(void);
void        power_poll_now(void);
int         power_battery_count(void);
int         power_battery_percent(void);  /* -1: no battery */
int         power_charging(void);
int         power_discharging(void);
int         power_on_ac(void);            /* 1, 0, or -1 unknown */
int         power_minutes_left(void);     /* -1: unknown */
int         power_lid_closed(void);       /* 1, 0, or -1 no lid */
uint32_t    power_button_presses(void);
void        power_describe(void (*line)(const char *s));
/* sleep (shell/powermgr.c drives it) */
int         power_s3_offered(void);
