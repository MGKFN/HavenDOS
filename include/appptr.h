/* HavenDOS -- the pointer of the app in front (shell/appptr.c, v0.9.20.2) */
#ifndef APPPTR_H
#define APPPTR_H

/* the same numbers as HV_PTR_... in sdk/include/haven_abi.h */
#define APPPTR_ARROW  0
#define APPPTR_HIDDEN 1      /* over the app's own content only */
#define APPPTR_TEXT   2
#define APPPTR_EW     3
#define APPPTR_NS     4
#define APPPTR_NWSE   5
#define APPPTR_NESW   6

void appptr_shape(int shape);     /* for the task that calls; back to ARROW by itself when it ends */
void appptr_show(int on);         /* 1/0 around a dialog or a menu of that task: the arrow shows */
int  appptr_capture(void);        /* the task looks around with the mouse: 1 while it has the mouse */

int  appptr_hidden(void);         /* the driver: no pointer here now */
int  appptr_back(void);           /* the driver: the pointer shows, although a key was the last thing */
int  appptr_frozen(void);         /* the driver: movement counts, the pointer stays */
int  appptr_kind(void);           /* the window manager: PTR_... over the content in front */
void appptr_key(int sc, int e0);  /* a key went down */
void appptr_press(void);          /* a click on the content of the app in front */
void appptr_letgo(void);          /* something of the desktop's opened: the pointer is free */
#endif
