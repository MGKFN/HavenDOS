#pragma once
/* v0.9.18: safe updates. See fs/safeboot.c. */
void        safeboot_set_rollback_boot(void);  /* cmdline rollback=auto     */
void        safeboot_boot(void);               /* once the system volume is up */
void        safeboot_reached(void);            /* desktop or shell prompt   */
int         safeboot_mark_pending(const char *newver); /* `update`, after verify */
void        safeboot_clear(void);              /* `rollback`                */
int         safeboot_trial(void);              /* 0, 1 or 2                 */
const char *safeboot_notice(void);             /* what to tell the user, or 0 */
void        safeboot_notice_shown(void);
int         safeboot_failed_version(char *out, int max);
