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
#include "../ring3/syswire.h"

extern int vfs_exists(const char *name);
extern int vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int vfs_write(const char *name, const char *data, uint32_t size);
extern int vfs_is_dir(const char *name);
extern int vfs_mkdir(const char *name);
extern int nativeapp_builtin(const char *id, const char *files, int *rc, char *why, int cap);

#define FILE_ON "APPS/RING3"
/* files: what of the person's own folder it may read and write */
static const struct { const char *id, *name, *files; } BI[] = {
    { "2048", "2048", "GAMES.TXT" }, { "tetris", "Tetris", "GAMES.TXT" }, { "snake", "Snake", "GAMES.TXT" },
    { "memory", "Memory", "GAMES.TXT" }, { "tictactoe", "Tic-Tac-Toe", "GAMES.TXT" }, { "breakout", "Breakout", "GAMES.TXT" },
    { "pong", "Pong", "GAMES.TXT" }, { "mines", "Minefield", "GAMES.TXT" },
};
#define NBI ((int)(sizeof BI / sizeof BI[0]))

static int find(const char *id) { for (int i = 0; id && i < NBI; i++) if (!strcmp(BI[i].id, id)) return i; return -1; }
static uint32_t chosen(void)                     /* a bit for each */
{
    char b[256], w[16];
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
int ring3apps_on(int i) { return chosen() >> i & 1u; }
int ring3apps_set(int i, int on)
{
    uint32_t c = chosen(), want = on > 0 ? c | 1u << i : c & ~(1u << i);
    char b[256] = "";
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
    int bad = nativeapp_builtin(id, BI[i].files, &rc, why, sizeof why);
    if (bad < 0) { klog(KLOG_WARN, "app %s: not in ring 3 this time: %s", id, why); return 0; }
    if (bad) {
        static const char *const ok[] = { "Close" };
        char title[48]; strcpy(title, BI[i].name); strcat(title, " stopped");
        if (pxui_begin()) { pxui_dialog(title, why, ok, 1); pxui_end(); }
        return 1;
    }
    return rc != SYW_NO_WINDOW;                  /* also when its X closed one that hung */
}
