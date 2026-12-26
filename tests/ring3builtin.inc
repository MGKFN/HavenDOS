/* tests/ring3builtin.inc -- what a built-in app in ring 3 may not do. Only in
   a kernel made with R3TEST=1; each game does one thing instead of playing.
   harness/ring3apps_0922.py --only=gate runs it. */
static void r3test(const char *id)
{
    static char b[SYW_FILE_MAX + 16];
    const uintptr_t kern = 0x100000u;
    char own[96];
    const char *u = current_username();
    pxui_in_t in;
    if (!strcmp(id, "2048")) {
        int bad = 0;
        strcpy(own, "HOME/"); strcat(own, u[0] ? u : "guest");
        int n = (int)strlen(own);
#define R3(x) do { if (!(x)) { bad++; S->log("2048 gate BAD: " #x); } } while (0)
        strcpy(own + n, "/GAMES.TXT");
        R3(vfs_write(own, "a 1\n", 4) == 4);  R3(vfs_read(own, b, sizeof b) == 4 && !memcmp(b, "a 1\n", 4));
        R3(vfs_read(own, b, 2) <= 2);
        R3(vfs_write(own, b, SYW_FILE_MAX + 1) < 0);
        R3(vfs_read("HOME/SECRET.TXT", b, 100) < 0);  R3(vfs_read("APPS/RING3", b, 100) < 0);  R3(vfs_write("APPS/RING3", "x", 1) < 0);
        strcpy(own + n, "/../SECRET.TXT");  R3(vfs_read(own, b, 100) < 0);  R3(vfs_write(own, "x", 1) < 0);
        strcpy(own + n, "/GAMES.TXT/../X"); R3(vfs_write(own, "x", 1) < 0);
        strcpy(own + n, "/OTHER.TXT");      R3(vfs_write(own, "x", 1) < 0);
        strcpy(own + n, "/");               R3(vfs_read(own, b, 100) < 0);
        R3(sys(0x210u, 0, 0, 0, 0) == (uintptr_t)-1 || (int)sys(0x210u, 0, 0, 0, 0) == -1);      /* a Python app's */
        R3((int)sys(SYW_END, 0, 0, 0, 0) == -1);
        R3(wm_icon_find("no such icon") < 0);
        px_text(1 << 30, -(1 << 30), "x", 1 << 30, 1, 1, 1, -5);  px_icon(1 << 30, 5, 1 << 30, 1 << 30, 0);  px_icon(5, 5, -7, -9, 0);  R3(px_icon_size(1 << 30) > 0);
        px_mono(1 << 30, 5, "x", 1, 1 << 30, 1, 1);  px_mono(-(1 << 30), -5, "abc", 3, -4, 1, 1);
        R3(vfs_file_size("HOME/SECRET.TXT") < 0);  R3(vfs_file_size("/HOME/SECRET.TXT") < 0);
        R3((int)sys(SYW_KEEP, P(b), 0, 1, 0) == -1);  R3((int)sys(SYW_KEEP, P(b), RING3_KEEP + 1, 1, 0) == -1);
        R3(call(-1, 0, 0) == -1);  R3(call(9999, 0, 0) == -1);
        for (int i = SYC_POLICY; i <= SYC_ALARM_SILENCE; i++) R3(call(i, 0, b) == -1);          /* it has no MAY_ALARMS */
        S->log(bad ? "gate bad" : "gate good");
        return;
    }
    if (!strcmp(id, "snake"))     *(volatile int *)own = *(volatile int *)kern;
    if (!strcmp(id, "tetris"))    sys(SYW_INPUT, kern, (uintptr_t)-1, 0, 0);
    if (!strcmp(id, "memory"))    { pxui_begin(); px_text(5, 5, (const char *)kern, 16, 0, 0, 0, 0); }
    strcpy(own, "HOME/"); strcat(own, u[0] ? u : "guest"); strcat(own, "/GAMES.TXT");
    if (!strcmp(id, "pong"))      vfs_write(own, (const char *)kern, 4096);
    if (!strcmp(id, "tictactoe")) vfs_read(own, (char *)kern, 4);
    if (!strcmp(id, "calc"))      sys(SYW_THEME, kern, 0, 0, 0);
    if (!strcmp(id, "todo"))      sys(SYW_KEEP, kern, 64, 1, 0);
    if (!strcmp(id, "notes"))     sys(SYW_FACE, kern, 16, 0, 0);
    if (!strcmp(id, "clock"))     call(SYC_ALARM_NEXT, 0, (void *)kern);
    if (!strcmp(id, "stopwatch")) call(SYC_ALARM_PUT, 0, (void *)kern);
    if (!strcmp(id, "mines"))     { pxui_begin(); pxui_poll(&in); for (;;) { } }
}
