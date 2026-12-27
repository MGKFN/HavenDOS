/* include/ring3app.h -- built-in apps in ring 3 (shell/ring3apps.c). */
#pragma once

/* In a source file that is also built for ring 3 (RING3_APP): a variable that
   the app still knows when it is opened again. In the kernel every static
   does; a program in ring 3 starts anew each time, so the kernel keeps these
   for it (SYW_KEEP). Together at most RING3_KEEP bytes. */
#ifdef RING3_APP
#define KEEP __attribute__((section("keep")))
#else
#define KEEP
#endif
#define RING3_KEEP 1024

/* what an app may do besides drawing and its files */
#define MAY_ALARMS  1u                     /* alarms, the timer, a tone; go on behind the front */
#define MAY_FOLDERS 2u                     /* see what is in every folder, make one */
#define MAY_NET     4u                     /* get a web page */
#define MAY_WALL    8u                     /* the desktop's picture */
#define MAY_MUSIC   32u                    /* what plays: the queue, the radio, the volume */
#define MAY_LOG     16u                    /* the system's log; who signed in, for an administrator */

typedef struct {
    const char *id, *name;
    /* a space between them: "X" in the person's own folder, "/X" in the top
       one, "*.png" that kind anywhere, "*" all. Never the system's own, like
       the passwords (sys_secret() in shell/sysgate.inc). */
    const char *files;
    uint32_t    may;
} ring3app_t;
