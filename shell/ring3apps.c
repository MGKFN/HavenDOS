/* shell/ring3apps.c -- the built-in apps that can run in ring 3.

   The desktop starts every built-in app in one place (app_run_inline() in
   shell/desktop.c), and that asks here first. An app in this list with ring
   3 turned on runs as a program with memory of its own (ring3/builtin.c);
   any other, and all of them when ring 3 is off, as the part of the kernel
   it always was.

   What a person chose is one line in APPS/RING3: the ids, a space between
   them. Nothing chosen: ring 0. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/pxui.h"
#include "../include/userland.h"
#include "../include/ring3app.h"
#include "../include/calc.h"
#include "../include/reminders.h"
#include "../include/task.h"
#include "../ring3/syswire.h"

int ring3apps_on(int i);
extern int images_take_open(char *path);
extern int music_take_open(char *path);
extern int hcode_take_open(char *path, int *hex);
extern int vfs_exists(const char *name);
extern int vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int vfs_write(const char *name, const char *data, uint32_t size);
extern int vfs_is_dir(const char *name);
extern int vfs_mkdir(const char *name);
extern int nativeapp_builtin(const ring3app_t *a, int *rc, char *why, int cap);

#define FILE_ON "APPS/RING3"
static const ring3app_t BI[] = {
    { "2048", "2048", "GAMES.TXT", 0 }, { "tetris", "Tetris", "GAMES.TXT", 0 }, { "snake", "Snake", "GAMES.TXT", 0 },
    { "memory", "Memory", "GAMES.TXT", 0 }, { "tictactoe", "Tic-Tac-Toe", "GAMES.TXT", 0 }, { "breakout", "Breakout", "GAMES.TXT", 0 },
    { "pong", "Pong", "GAMES.TXT", 0 }, { "mines", "Minefield", "GAMES.TXT", 0 },
    { "calc", "Calculator", "/.calc_history", 0 }, { "todo", "Reminders", "/.reminders", 0 }, { "notes", "Notes", "NOTES.TXT", 0 },
    { "calendar", "Calendar", "/.reminders", 0 }, { "clock", "Clock", "", MAY_ALARMS }, { "stopwatch", "Stopwatch", "", MAY_ALARMS },
    { "guide", "User Guide", "", 0 }, { "manual", "Manual", "", 0 }, { "legal", "Terms and Privacy", "", 0 },
    { "images", "Images", "*.png *.bmp *.jpg *.jpeg *.gif", MAY_FOLDERS | MAY_WALL }, { "events", "Event Log", "/EVENTS.TXT //USB/EVENTS.TXT", MAY_LOG },
    { "music", "Music", "*.mp3 *.wav", MAY_FOLDERS | MAY_MUSIC },
    { "edit", "Text Editor", "*", MAY_FOLDERS }, { "code", "Haven Code", "*", MAY_FOLDERS | MAY_NET }, { "python", "Python", "*", MAY_FOLDERS | MAY_NET },
};
#define NBI ((int)(sizeof BI / sizeof BI[0]))
_Static_assert(sizeof BI / sizeof BI[0] <= 32, "chosen() has a bit for each");

/* How it was opened: the Calculator with Convert in front. */
int ring3apps_arg(const ring3app_t *a)
{
    int r = 0;
    if (!strcmp(a->id, "calc")) { r = g_calc_conv; g_calc_conv = 0; }
    return r;
}
/* The file it is asked to open: from Files, the desktop, or Search. The
   Text Editor and Haven Code are asked in the same place, so the one in
   front takes it. */
int ring3apps_open(const ring3app_t *a, char *path, int32_t *hex)
{
    int h = 0, r = 0;
    if (!strcmp(a->id, "images")) r = images_take_open(path);
    else if (!strcmp(a->id, "music")) r = music_take_open(path);
    else if ((!strcmp(a->id, "edit") || !strcmp(a->id, "code")) && task_is_front()) r = hcode_take_open(path, &h);
    *hex = h;
    return r;
}
/* It wrote one of its files, and the kernel has what is in it too. */
void ring3apps_wrote(const ring3app_t *a) { if (!strcmp(a->id, "todo") || !strcmp(a->id, "calendar")) reminders_reload(); }

static int find(const char *id) { for (int i = 0; id && i < NBI; i++) if (!strcmp(BI[i].id, id)) return i; return -1; }
static uint32_t chosen(void)                     /* a bit for each */
{
    char b[512], w[16];
    uint32_t on = 0;
    int n = vfs_exists(FILE_ON) ? vfs_read(FILE_ON, b, sizeof b - 1) : 0;
    b[n > 0 && n < (int)sizeof b ? n : 0] = 0;
    for (const char *s = b; *s; ) {
        int k = 0;
        while (*s > ' ') { if (k < (int)sizeof w - 1) w[k++] = *s; s++; }
        w[k] = 0;
        if ((k = find(w)) >= 0) on |= 1u << k;
        while (*s && *s <= ' ') s++;
    }
    return on;
}

int ring3apps_count(void) { return NBI; }
const char *ring3apps_id(int i) { return BI[i].id; }
const char *ring3apps_name(int i) { return BI[i].name; }
int ring3apps_find(const char *id) { return find(id); }
/* 1: Text Editor and Haven Code are two programs, so both can be open. In
   ring 0 they are one, with one set of files. */
int ring3apps_editors(void) { return ring3apps_on(find("edit")) || ring3apps_on(find("code")); }
int ring3apps_on(int i) { return chosen() >> i & 1u; }
int ring3apps_set(int i, int on)
{
    uint32_t c = chosen(), want = on > 0 ? c | 1u << i : c & ~(1u << i);
    char b[512] = "";
    if (want == c) return 0;
    for (int k = 0; k < NBI; k++) if (want >> k & 1u) { strcat(b, BI[k].id); strcat(b, " "); }
    if (!vfs_is_dir("APPS")) vfs_mkdir("APPS");
    int n = (int)strlen(b);
    return vfs_write(FILE_ON, b, (uint32_t)n) == n ? 0 : -1;
}

/* 1: it ran, or was stopped, and that was said. 0: run it the old way. */
int ring3apps_run(const char *id)
{
    int i = find(id), rc = 0;
    char why[96];
    if (i < 0 || !userland_ready() || !ring3apps_on(i) || !pxui_begin()) return 0;      /* no pixels: the text version */
    pxui_end();
    int bad = nativeapp_builtin(&BI[i], &rc, why, sizeof why);
    if (bad < 0) { klog(KLOG_WARN, "app %s: not in ring 3 this time: %s", id, why); return 0; }
    if (bad) {
        static const char *const ok[] = { "Close" };
        char title[48]; strcpy(title, BI[i].name); strcat(title, " stopped");
        if (pxui_begin()) { pxui_dialog(title, why, ok, 1); pxui_end(); }
        return 1;
    }
    return rc != SYW_NO_WINDOW;                  /* also when its X closed one that hung */
}
