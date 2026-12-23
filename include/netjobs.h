#pragma once
#include "types.h"
/* include/netjobs.h -- v0.9.20.2: Wi-Fi, Bluetooth and "get an address" as
   background jobs (include/bgjob.h), for Settings, the taskbar's panels
   and the Terminal alike. shell/netjobs.c.

   Start one with wifi_job()/bt_job()/dhcp_job_start(): 1 it runs, 0 one of
   that kind is still going. While it runs, bg_status(kind) is what to
   show; when bg_runs(kind) has gone up it is over, bg_result(kind) is the
   answer and *_job_text() says it in words. */
enum { WJ_START, WJ_SCAN, WJ_ON, WJ_OFF, WJ_JOIN, WJ_SAVED, WJ_SECURITY, WJ_FIRMWARE };
int  wifi_job(int what, const char *ssid, const char *pass);
/* the same for a command: line by line, and back when it is done */
int  wifi_job_run(int what, const char *ssid, const char *pass, void (*line)(const char *s));
const char *wifi_job_text(void);
int  wifi_job_what(void);

/* n: seconds for BJ_SCAN, the number in the scan's list for BJ_PAIR */
enum { BJ_ON, BJ_SCAN, BJ_PAIR };
int  bt_job(int what, int n);
int  bt_job_what(void);
const char *bt_job_text(void);
void bt_command(const char *a1, const char *a2);

int  dhcp_job_start(void);
int  dhcp_job_run(void);              /* a command: 1 with an address */
