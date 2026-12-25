/* include/sysreset.h -- Settings > Reset (shell/sysreset.c) */
#pragma once

#define RESET_SETTINGS 1      /* the look, sound, desktop, power... as on day one */
#define RESET_KEEP     2      /* that, the apps and the saved networks; accounts and files stay */
#define RESET_ALL      3      /* everything except HavenDOS itself */

/* why it cannot be done now, or 0 */
const char *sysreset_refuse(void);
/* 0: it is written down and the next start does it (the caller restarts
   the PC). Otherwise the reason why not, for the screen. */
const char *sysreset_request(int kind);
/* kernel/main.c, once, as soon as the disk is mounted and before any
   setting is read from it */
void sysreset_boot(void);
/* what the desktop says afterwards, once; 0: nothing happened */
const char *sysreset_notice(void);
