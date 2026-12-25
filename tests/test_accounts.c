/* Can you log in to an account that first-run Setup just created?
 *
 * The v0.7.18 handoff left this open and called it blocking: Setup was walked
 * all the way through and the login screen was reached, but scripted keystrokes
 * never got in, so it was unclear whether the account was unusable or the
 * keystrokes were. Driving QEMU answers that badly — the setup wizard eats the
 * first character of a typed word often enough that a failure proves nothing.
 *
 * It is a pure-logic question, so it is answered here instead, against the real
 * shell/login.c: add_user() is exactly what Setup calls, try_login() is exactly
 * what the login screen calls, and both run below unmodified.
 *
 * The case that matters most is a 15-character username. add_user() does
 *
 *     strncpy(users[n].name, name, 15);
 *
 * into a char[16], and strncpy writes NO terminator when the source is already
 * 15 long. Whether that name is then findable by strcmp depends entirely on
 * what byte 15 of that slot happened to hold. Setup's own prompt says "3-15
 * characters", so it invites a person straight into that boundary.
 */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* The OS headers come first, so every stub below matches the real prototype
   exactly. Guessing them produced eight conflicting-type errors: vga takes
   vga_color_t, vfs takes uint32_t lengths, rtc_get_date is (day, month, year)
   not (year, month, day), vfs_set_user takes a second argument, ui_load_theme
   takes none, and virtio_drive_sectors returns uint64_t. */
#include "../include/types.h"
#include "../include/vga.h"
#include "../include/theme.h"
#include "../include/rtc.h"

/* ── stubs: everything login.c reaches for that is not the account logic ── */
void vga_putchar_at(char c,int x,int y,vga_color_t f,vga_color_t b)
{ (void)c;(void)x;(void)y;(void)f;(void)b; }
void vga_puts_at(const char *s,int x,int y,vga_color_t f,vga_color_t b)
{ (void)s;(void)x;(void)y;(void)f;(void)b; }
void vga_set_cursor(int x,int y){ (void)x;(void)y; }
/* v0.7.19: the login tiles size themselves from the active mode, so the
   account logic now links against these too. */
int  vga_cols(void){ return 80; }
int  vga_rows(void){ return 25; }
/* v0.9.7.1: the login screen saves the caller's viewport and pauses
   a window's chrome around itself */
void vga_viewport_clear(void){}
int  vga_viewport_active(void){ return 0; }
void vga_viewport_get(int *x,int *y,int *w,int *h){ *x=*y=0; *w=80; *h=25; }
int  vga_viewport_set(int x,int y,int w,int h){ (void)x;(void)y;(void)w;(void)h; return 1; }
int  vga_viewport_centre(int w,int h){ (void)w;(void)h; return 1; }
int  chrome_pause(void){ return 0; }
void chrome_resume(int was){ (void)was; }

int  keyboard_getchar(void){ return -1; }
extern void exit(int);
static const char *t_keys;       /* v0.9.19.6: typed at the Shell only prompt */
int  keyboard_waitchar(void){ 
    static int idle;                            /* a prompt with nothing left to type fails, not hangs */
    if(t_keys && *t_keys) return *t_keys++;
    if(t_keys && ++idle > 1000){ printf("  FAIL  a prompt waits for keys the test does not type\n"); exit(1); }
    return 27;
}
int  keyboard_haschar(void){ return 0; }
void sleep_ms(uint32_t m){ (void)m; }

/* login.c reboots the machine after three failed attempts. It used to
   do that by writing 0x64 itself; it now calls machine_reset(), which
   is the only thing in the tree that resets anything -- see
   include/machine.h and tools/check_machine_reset.py. Stubbed rather
   than linked, because kernel/machine.c would drag in the whole VGA
   layer and because what this suite tests is the account logic. The
   reset sequence has its own suite: tests/test_machine.c. */
#include <setjmp.h>
static jmp_buf t_reset; static int t_reset_armed;
void machine_reset(void){ if(t_reset_armed) longjmp(t_reset, 1); }
void mouse_get(int *x,int *y,int *b){ (void)x;(void)y;(void)b; }
int  mouse_is_ready(void){ return 0; }

void rtc_get_time(uint8_t *h,uint8_t *m,uint8_t *s){ *h=12;*m=0;*s=0; }
void rtc_get_date(uint8_t *d,uint8_t *m,uint16_t *y){ *d=28;*m=9;*y=2026; }

/* The account file is held in memory, so accounts_save()/accounts_load()
   round-trip through this instead of a disk. That is the point: it lets the
   test prove a saved account can still be logged into after a reload. */
#define FAKEFS 4096
static char g_file[FAKEFS];
static int  g_filelen = -1;          /* -1 = the file does not exist */
/* v0.9.5: the login log is a file of its own now (it is read back at
   boot), so the fake disk keeps it apart from .accounts. */
static char g_log[FAKEFS];
static int  g_loglen = -1;
static int is_log(const char *p){ return p && strstr(p, "loginlog") != 0; }
/* v0.9.22: .passwd, its copy, and the kernel of the version before */
static char g_pw[FAKEFS], g_pw2[FAKEFS];
static int  g_pwlen = -1, g_pw2len = -1, g_bak;
static char *f_of(const char *p, int **len)
{
    if(is_log(p)){ *len = &g_loglen; return g_log; }
    if(!strcmp(p, ".passwd")){ *len = &g_pwlen; return g_pw; }
    if(!strcmp(p, ".passwd2")){ *len = &g_pw2len; return g_pw2; }
    *len = &g_filelen; return g_file;
}
int vfs_exists(const char *p)
{
    int *l;
    if(!strcmp(p, "/boot/havendos.bak")) return g_bak;
    f_of(p, &l); return *l >= 0;
}
int vfs_write(const char *p, const char *d, uint32_t n)
{
    int *fl; char *f = f_of(p, &fl);
    if(n > FAKEFS-1) n = FAKEFS-1;
    memcpy(f, d, (size_t)n);
    f[n] = 0;
    *fl = (int)n;
    return (int)n;
}
/* v0.9.20.1: a disk that does not give the file */
static int t_bad; static uint32_t t_fails;
uint32_t blk_read_fails(void){ return t_fails; }
int cfg_unreadable(void){ return 0; }
int vfs_read(const char *p, char *out, uint32_t max)
{
    if(t_bad){ t_fails++; return -1; }
    int *l; char *f = f_of(p, &l); int fl = *l;
    if(fl < 0) return -1;
    uint32_t n = (uint32_t)fl < max-1 ? (uint32_t)fl : max-1;
    memcpy(out, f, (size_t)n);
    out[n] = 0;
    return (int)n;
}
void vfs_set_user(const char *u, int admin){ (void)u; (void)admin; }
void setup_user_home(const char *u){ (void)u; }
void shell_set_home(const char *u){ (void)u; }

static int  g_hidden[16];
int  cfg_acct_hidden(int i){ return (i>=0 && i<16) ? g_hidden[i] : 0; }
static int t_auto;               /* v0.9.19.5: automatic sign-in, for the Lock check */
int  cfg_autologin(void){ return t_auto; }
int  cfg_autologin_timeout(void){ return 0; }
const char *cfg_autologin_user(void){ return t_auto ? "guest" : ""; }

uint32_t pmm_total_blocks(void){ return 1024; }
/* 0.9.5.1: the welcome screen asks these instead of naming two NICs and
   one disk bus; login.c uses ui_sel_colors for its highlights. */
int  vfs_using_disk(void){ return 1; }
int  netdev_count(void){ return 0; }
void vga_set_color(vga_color_t f, vga_color_t b){ (void)f; (void)b; }
void vga_clear(void){}
void vga_puts(const char *t){ (void)t; }
void vga_putchar(char c){ (void)c; }
void vga_flush(void){}
void ui_sel_colors(vga_color_t *f, vga_color_t *b){ *f=VGA_BLACK; *b=VGA_BLACK; }

static theme_t g_theme;
theme_t *ui_theme(void){ return &g_theme; }
int  ui_current_theme(void){ return 0; }
void ui_load_theme(void){}
void ui_set_theme(int n){ (void)n; }
int  ui_pattern_at(int x,int y,char *c,vga_color_t *fg){ (void)x;(void)y;(void)c;(void)fg; return 0; }
int  ui_theme_count(void){ return 1; }
const char *ui_theme_name(int i){ (void)i; return "Default"; }
void ui_draw_window(int x,int y,int w,int h,const char *t)
{ (void)x;(void)y;(void)w;(void)h;(void)t; }
void ui_draw_taskbar(const char *t){ (void)t; }

void utoa(uint32_t v, char *buf, int base)
{
    char tmp[12]; int n = 0;
    if(!v){ buf[0]='0'; buf[1]=0; return; }
    while(v && n < 11){ int d = (int)(v % (uint32_t)base);
                        tmp[n++] = (char)(d < 10 ? '0'+d : 'a'+d-10); v /= (uint32_t)base; }
    for(int i=0;i<n;i++) buf[i] = tmp[n-1-i];
    buf[n] = 0;
}

/* the clock: a wait on the screen moves it, and so does looking at it */
static uint32_t t_ms = 1000, t_waited;
uint32_t boot_ms(void){ return ++t_ms; }
void kpoll_sleep_ms(unsigned int ms){ t_ms += ms; t_waited += ms; }
void tlsb_entropy(unsigned char o[32]){ static unsigned char n; for(int i = 0; i < 32; i++) o[i] = (unsigned char)(n += 37); }
#define kpoll_sleep_ms ts_kpoll_sleep_ms
#include "taskstub.inc"     /* v0.9.6: tasks off */
#undef kpoll_sleep_ms
void notif_push(const char *m){ (void)m; }
void klog(int l, const char *f, ...){ (void)l; (void)f; }
#include "../shell/login.c"
#include "../shell/passhash.c"
/* v0.9.19.5: the pixel screens (shell/pxstage.c) are not linked here. No
   stage, so login.c takes its text path, as in the Classic look; the rest
   can never be reached and only has to link. */
static jmp_buf t_asks; static int t_armed;
int  stage_open(void){ if(t_armed) longjmp(t_asks, 1); return 0; }
void stage_close(void){}
int  stage_frame(stage_t *s){ (void)s; return 0; }
void stage_show(void){}
int  stage_wait(pxui_in_t *in, int ms){ (void)in;(void)ms; return 0; }
prect_t stage_card(stage_t *s, int w, int h){ (void)s; prect_t r={0,0,w,h}; return r; }
void stage_avatar(int cx,int cy,int r,const char *n){ (void)cx;(void)cy;(void)r;(void)n; }
int  stage_ctext(int cx,int y,const char *s,int px,int b,uint32_t f,uint32_t g,int m){ (void)cx;(void)y;(void)s;(void)px;(void)b;(void)f;(void)g;(void)m; return 0; }
void stage_spinner(int cx,int cy,int r,uint32_t t,uint32_t c){ (void)cx;(void)cy;(void)r;(void)t;(void)c; }
uint32_t gx_mix(uint32_t a,uint32_t b,int t){ (void)b;(void)t; return a; }
int  px_account_form(char *n,char *p,int *a,int m,int st,int c){ (void)n;(void)p;(void)a;(void)m;(void)st;(void)c; return 0; }
void px_fill(int x,int y,int w,int h,uint32_t c){ (void)x;(void)y;(void)w;(void)h;(void)c; }
void px_glass(int x,int y,int w,int h,int r,uint32_t t,int a){ (void)x;(void)y;(void)w;(void)h;(void)r;(void)t;(void)a; }
void px_icon(int x,int y,int i,int s,uint32_t b){ (void)x;(void)y;(void)i;(void)s;(void)b; }
int  px_icon_size(int w){ return w; }
void px_line(int a,int b,int c,int d,int t,uint32_t e,uint32_t f){ (void)a;(void)b;(void)c;(void)d;(void)t;(void)e;(void)f; }
void px_round(int x,int y,int w,int h,int r,uint32_t c,uint32_t b){ (void)x;(void)y;(void)w;(void)h;(void)r;(void)c;(void)b; }
int  px_text(int x,int y,const char *s,int p,int b,uint32_t f,uint32_t g,int m){ (void)x;(void)y;(void)s;(void)p;(void)b;(void)f;(void)g;(void)m; return 0; }
int  px_text_w(const char *s,int p,int b){ (void)s;(void)p;(void)b; return 0; }
int  px_text_h(int p,int b){ (void)b; return p; }
int  pxui_hit(prect_t r,const pxui_in_t *in){ (void)r;(void)in; return 0; }
const pxui_theme_t *pxui_theme(void){ static pxui_theme_t t; return &t; }
int  wm_icon_find(const char *n){ (void)n; return 0; }
/* v0.9.6.3: shell/uimouse.c is not linked here */
void um_set_mode(int m){ (void)m; }

/* ── checks ──────────────────────────────────────────────────────── */
static int fails = 0, total = 0;
static void ck(const char *what, int cond, const char *detail)
{
    total++;
    if(cond) printf("  ok    %s\n", what);
    else { fails++; printf("  FAIL  %s\n          %s\n", what,
                           detail ? detail : ""); }
}
static void head(const char *t){ printf("\n%s\n", t); }

/* What Setup does, in the order it does it. */
static int setup_creates(const char *name, const char *pass, int admin)
{
    return add_user(name, pass, admin);
}

int main(void)
{
    printf("Setup-created accounts can be logged into\n");
    printf("========================================\n");

    accounts_load();

    head("the ordinary case");
    ck("Setup can create an account", setup_creates("kyan", "Secret1!", 1) == 1, "");
    ck("...and the login screen finds it",
       try_login("kyan", "Secret1!") >= 0, "try_login refused it");
    ck("a wrong password is refused",
       try_login("kyan", "Secret2!") < 0, "it accepted a wrong password");
    ck("an unknown account is refused",
       try_login("nobody", "Secret1!") < 0, "");
    ck("the administrator flag survives",
       users[user_count-1].admin == 1, "");

    head("the boundary Setup's own prompt invites: 15 characters");
    /* Setup says "Username (3-15 characters)". add_user copies 15 bytes into a
       char[16] with strncpy, which writes no terminator at exactly 15. */
    const char *n15 = "abcdefghijklmno";              /* exactly 15 */
    ck("the name really is 15 characters", strlen(n15) == 15, "");
    ck("Setup accepts a 15-character name",
       setup_creates(n15, "Secret1!", 0) == 1, "add_user refused it");
    ck("the stored name is NUL-terminated",
       users[user_count-1].name[15] == 0,
       "name[15] is not 0 - the name runs into the next field");
    ck("...and you can log in with it",
       try_login(n15, "Secret1!") >= 0,
       "a 15-character account cannot be logged into");

    head("a 15-character name after the slot has been reused");
    /* The slot a new account lands in may have held a previous one. If byte 15
       is not cleared, the SECOND 15-character name is the one that breaks. */
    ck("a 16th-character name is refused outright",
       setup_creates("abcdefghijklmnop", "Secret1!", 0) == 0, "");
    /* delete_user() is admin-gated, which is correct; become the admin
       account the way a real session would before removing anything. */
    logged_in_idx = try_login("kyan", "Secret1!");
    ck("the admin account is the one signed in", current_user_admin() == 1, "");
    ck("the account can be removed", delete_user(n15) == 0, "delete_user refused");
    ck("...and no longer logs in", try_login(n15, "Secret1!") < 0, "");
    const char *m15 = "ABCDEFGHIJKLMNO";
    ck("a second 15-character account can be created",
       setup_creates(m15, "Secret1!", 0) == 1, "");
    ck("it is terminated too", users[user_count-1].name[15] == 0,
       "byte 15 survived from the previous occupant");
    ck("and it can be logged into", try_login(m15, "Secret1!") >= 0,
       "the reused slot left the name unterminated");

    head("Setup offers a blank password");
    ck("an account with no password can be created",
       setup_creates("guestish", "", 0) == 1, "");
    ck("...and signed into with an empty password",
       try_login("guestish", "") >= 0, "");
    ck("a blank password does not open another account",
       try_login("kyan", "") < 0, "empty password matched a real one");

    head("passwords with the characters people actually use");
    ck("specials are accepted",
       setup_creates("specials", "p@ss W0rd!#$%", 0) == 1, "");
    ck("...and match exactly",
       try_login("specials", "p@ss W0rd!#$%") >= 0, "");
    ck("one character different is refused",
       try_login("specials", "p@ss W0rd!#$&") < 0, "");

    head("names are compared exactly");
    ck("a different case is a different account",
       try_login("KYAN", "Secret1!") < 0,
       "login is case-insensitive, which add_user's duplicate check is not");
    ck("a duplicate name is refused",
       setup_creates("kyan", "Other1!", 0) == 0, "");

    head("the account survives being written and read back");
    accounts_save();
    /* Wipe the in-memory table and reload from the fake file, which is what a
       reboot does. An account that only exists in RAM would pass every check
       above and still be unusable on the next boot. */
    user_count = 0;
    memset(users, 0, sizeof(users));
    accounts_load();
    ck("the account is still there after a reload",
       try_login("kyan", "Secret1!") >= 0,
       "the account did not survive accounts_save/accounts_load");
    ck("the 15-character one survived too",
       try_login(m15, "Secret1!") >= 0,
       "a 15-character name did not survive the round trip");
    ck("its password still does not match a wrong one",
       try_login("kyan", "nope") < 0, "");

    head("v0.9.5: the login log has times, survives, and says who logged in when");
    {
        audit("kyan", "login OK");
        ck("a log line starts with the date and time",
           strstr(g_log, "2026-09-28 12:00  kyan  login OK\n") != 0, g_log);
        char when[24]; int n = 0;
        ck("the last login is found", user_last_login("kyan", when, sizeof when, &n) == 1, "");
        ck("...with its time", !strcmp(when, "2026-09-28 12:00"), when);
        ck("and counted", n == 1, "");
        ck("an account that never logged in has no last login",
           user_last_login(m15, when, sizeof when, &n) == 0, "");
        audit("kyan", "login FAILED");
        user_last_login("kyan", when, sizeof when, &n);
        ck("a failed login is not a login", n == 1, "");

        /* A log from 0.9.4: no dates. */
        audit_len = 0; audit_buf[0] = 0;
        const char *old = "[bob] login OK\n";
        memcpy(audit_buf, old, strlen(old)); audit_len = (int)strlen(old); audit_buf[audit_len] = 0;
        ck("an undated 0.9.4 line still counts",
           user_last_login("bob", when, sizeof when, &n) == 1 && !strcmp(when, "before 0.9.5"), when);

        for(int i = 0; i < 300; i++) audit("kyan", "login OK");
        ck("the log stays under its cap", audit_len < AUDIT_MAX, "");
        ck("and rotates whole lines (it starts with a date)",
           audit_buf[0] == '2' && audit_buf[4] == '-', audit_buf);
        ck("what is in memory is what is on disk",
           g_loglen == audit_len && !memcmp(g_log, audit_buf, (size_t)audit_len), "");

        /* Read back at boot, not started empty. */
        int before = audit_len;
        audit_loaded = 0; audit_len = 0;
        audit_load();
        ck("the log is read back at the next boot", audit_len == before, "");
    }

    head("v0.9.5: passwd is saved; users can tell a default password");
    {
        logged_in_idx = try_login("kyan", "Secret1!");
        ck("a password change succeeds", passwd_user("kyan", "", "NewPass9") == 0, "");
        user_count = 0; memset(users, 0, sizeof(users));
        accounts_load();
        ck("...and survives a reload (it never used to)",
           try_login("kyan", "NewPass9") >= 0, "the old password came back");
        ck("the old one no longer works", try_login("kyan", "Secret1!") < 0, "");
        logged_in_idx = try_login("kyan", "NewPass9");
        int k = logged_in_idx;
        ck("kyan's password is his own", get_user_pwstate(k) == 1, "");
        users[0].pw_hash = pw_hash("Admin@123");     /* as login_init() sets it */
        ck("admin's is still the published default", get_user_pwstate(0) == 2, "");
        ck("guest has none", get_user_pwstate(2) == 0, "");
    }

    head("v0.9.5: roles");
    {
        int k = try_login("kyan", "NewPass9");
        logged_in_idx = k;
        ck("an admin can make another account an admin",
           set_user_admin(m15, 1) == 0 && get_user_admin(try_login(m15, "Secret1!")), "");
        ck("and back", set_user_admin(m15, 0) == 0, "");
        ck("an admin can step down while another admin exists",
           set_user_admin("kyan", 0) == 0, "");
        ck("a standard user cannot change roles", set_user_admin(m15, 1) == -2, "");
        /* The built-in admin. (After the memset above it is not at index 0:
           accounts_load() appends what it does not find by name.) */
        for(int i = 0; i < user_count; i++) if(!strcmp(users[i].name, "admin")) logged_in_idx = i;
        int admins = 0;
        for(int i = 0; i < user_count; i++) admins += users[i].admin;
        char why[64]; snprintf(why, sizeof why, "%d admin(s) before, got %d", admins, set_user_admin("admin", 0));
        ck("the last administrator cannot be demoted",
           admins == 1 && set_user_admin("admin", 0) == -3, why);
        user_count = 0; memset(users, 0, sizeof(users));
        accounts_load();
        ck("roles survive a reload", get_user_admin(try_login("kyan", "NewPass9")) == 0, "");
    }

    head("v0.9.19.5: Lock stays locked with automatic sign-in");
    {
        t_auto = 1; logged_in_idx = 0;
        login_screen();
        ck("the first sign-in after power-on is automatic",
           !strcmp(users[logged_in_idx].name, "guest"), "");
        int asked = 1;
        if(!setjmp(t_asks)){ t_armed = 1; login_screen(); asked = 0; }
        t_armed = 0; t_auto = 0;
        ck("Lock after that asks who it is", asked, "it signed guest straight back in");
        /* v0.9.19.7: the live ISO hides guest, and Lock offered only admin */
        g_hidden[0] = g_hidden[1] = g_hidden[2] = 1;
        if(!setjmp(t_asks)){ t_armed = 1; login_screen(); }
        t_armed = 0;
        ck("whoever locked it is offered first, hidden or not",
           vis_users[0] == logged_in_idx && !strcmp(users[vis_users[0]].name, "guest"), "");
        g_hidden[0] = g_hidden[1] = g_hidden[2] = 0;
    }

    head("v0.9.19.6: Shell only asks for the password");
    {
        /* one own account: kyan, password NewPass9 */
        user_count = 0; memset(users, 0, sizeof(users));
        accounts_load();
        int kyan = -1;
        for(int i = 0; i < user_count; i++) if(!strcmp(users[i].name, "kyan")) kyan = i;
        ck("the test account is there", kyan > 2, "");
        if(kyan > 2){ users[3] = users[kyan]; kyan = 3; user_count = 4; }   /* and nobody else's */
        t_auto = 0; g_hidden[0] = g_hidden[1] = g_hidden[2] = 1;

        logged_in_idx = 0; t_keys = "\nNewPass9\n";
        ck("Enter and the right password sign in", login_shell() == 1 && logged_in_idx == kyan, "");
        logged_in_idx = 0; t_keys = "\nwrong\nkyan\nNewPasx\b9\n\nNewPass9\n";
        ck("a wrong password asks again", login_shell() == 1 && logged_in_idx == kyan && !*t_keys, "");

        int reset = 0; logged_in_idx = 0; t_reset_armed = 1;
        if(setjmp(t_reset)) reset = 1;
        /* v0.9.22: no restart, which cost the owner their open work */
        t_keys = "\nx\n\n\nadmin\nAdmin@123\n\nNewPass9\n"; t_waited = 0;
        ck("three wrong ones do not restart, and a hidden admin is a wrong one",
           login_shell() == 1 && !reset && logged_in_idx == kyan && !*t_keys && t_waited < 1000, "");
        logged_in_idx = 0; t_waited = 0;
        t_keys = "\n1\n\n2\n\n3\n\n4\n\n5\n\nNewPass9\n";
        ck("the fifth costs half a minute, and then the right one is taken",
           login_shell() == 1 && logged_in_idx == kyan && t_waited >= 25000 && t_waited <= 31000, "");
        logged_in_idx = 0; t_waited = 0; nobody.bad = 0;
        t_keys = "a\n1\nb\n2\nc\n3\nd\n4\ne\n5\n\nNewPass9\n";
        ck("so do five names that are not there", login_shell() == 1 && t_waited >= 25000, "");
        nobody.bad = 0;

        t_auto = 1; t_keys = "kyan\na\nkyan\nNewPass9\n"; logged_in_idx = 0;
        ck("automatic sign-in does not skip the question", login_shell() == 1 && logged_in_idx == kyan && !*t_keys, "");
        t_reset_armed = 0; t_auto = 0; t_keys = 0;

        int n = user_count; user_count = 3;
        strcpy(users[0].name, "admin"); strcpy(users[1].name, "bootos"); strcpy(users[2].name, "guest");
        ck("nobody has an account yet: nothing to ask", login_shell() == 0, "");
        user_count = n; g_hidden[0] = g_hidden[1] = g_hidden[2] = 0;
    }

    head("v0.9.20.1: accounts the disk does not give are not 'no accounts'");
    {
        char was[FAKEFS]; int wl = g_filelen; memcpy(was, g_file, sizeof was);
        t_bad = 1; accounts_load(); t_bad = 0;
        accounts_save();
        ck("nothing is written over the file", g_filelen == wl && !memcmp(was, g_file, sizeof was), "accounts_save() replaced it");
        int stopped = 0, reset = 0; logged_in_idx = 0; signed_once = 0;
        t_reset_armed = 1; t_keys = "\n";
        if(!setjmp(t_reset)) login_shell(); else reset = 1;
        ck("Shell only stops and offers a restart, it lets nobody in", reset && logged_in_idx == 0, "");
        if(!setjmp(t_asks)){ t_armed = 1; login_screen(); } else stopped = 1;
        t_armed = 0; t_reset_armed = 0; t_keys = 0;
        ck("the desktop does not ask to make a new account", stopped && logged_in_idx == 0, "");
        accounts_unread = 0; g_filelen = -1; accounts_load();
        ck("a file that is simply not there is still a new PC", !accounts_unread, "");
    }

    head("v0.9.22: how passwords are kept");
    {
        /* the right answers are Python's hashlib.pbkdf2_hmac */
        static const struct { const char *pw; int salt; uint32_t n; const char *hex; } v[] = {
            { "password", 0, 1, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b" },
            { "password", 0, 4096, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a" },
            { "Secret1!", 1, 1000, "c29f9425bedb051affe03a15af74274ca0e59a609196aa4e24215f634e3007ae" },
            { "a password longer than one block of sha-256, which is sixty-four bytes", 1, 7, "3a65d9fab39f79aa593fabd8c3a2ade54ef732f2dad434be97e9513981d45fcb" },
        };
        uint8_t s16[16], k[32]; char hx[65]; int ok = 1;
        for(int i = 0; i < 16; i++) s16[i] = (uint8_t)i;
        for(int i = 0; i < (int)(sizeof v / sizeof v[0]); i++){
            if(v[i].salt) ph_pbkdf2(v[i].pw, s16, 16, v[i].n, k); else ph_pbkdf2(v[i].pw, (const uint8_t *)"salt", 4, v[i].n, k);
            hx[hex_put(hx, k, 32)] = 0;
            if(strcmp(hx, v[i].hex)) ok = 0;
        }
        ck("PBKDF2-HMAC-SHA256 gives what everybody else's gives", ok, hx);

        /* a system from 0.9.21, updated: its .accounts and no .passwd */
        char line[64];
        #define REBOOT() do{ user_count = 0; memset(users, 0, sizeof users); accounts_unread = 0; accounts_load(); }while(0)
        #define OLDFILE(pw) do{ g_filelen = snprintf(g_file, FAKEFS, "admin:%010u:1\nkyan:%010u:1\n", pw_hash("Admin@123"), pw_hash(pw)); }while(0)
        g_pwlen = g_pw2len = -1; g_bak = 1; OLDFILE("School26"); REBOOT();
        int me = user_named("kyan");
        ck("a password from before the update opens the account", me >= 0 && !users[me].strong && try_login("kyan", "School26") == me, "");
        ck("...and from then on it is kept the new way", users[me].strong && g_pwlen > 0 && strstr(g_pw, " kyan\n") && !strstr(g_pw, "School26"), g_pw);
        snprintf(line, sizeof line, "kyan:%010u:1", pw_hash("School26"));
        ck("while the version before is kept, going back still works", strstr(g_file, line) != 0, g_file);
        REBOOT(); me = user_named("kyan");
        ck("the new way is read back at the next boot", users[me].strong && try_login("kyan", "School26") == me && try_login("kyan", "school26") < 0, "");

        /* back in 0.9.21 the password is changed; then 0.9.22 again */
        OLDFILE("Changed1"); REBOOT(); me = user_named("kyan");
        ck("a password changed in the older version counts, not the one before",
           try_login("kyan", "Changed1") == me && try_login("kyan", "School26") < 0, "");

        /* the update after: the weak number goes */
        { char *q = strstr(g_pw, "since "); if(q) q[6] = '1'; }
        REBOOT(); me = user_named("kyan");
        ck("after the next update the old number is gone", users[me].pw_hash == PW_GONE && strstr(g_file, "kyan:4294967295:1") != 0, g_file);
        ck("...and the password still opens it", try_login("kyan", "Changed1") == me, "");
        REBOOT(); me = user_named("kyan");
        ck("...at the next boot too", try_login("kyan", "Changed1") == me, "");
        ck("nothing else does, an empty one neither", try_login("kyan", "") < 0 && try_login("kyan", "x") < 0, "");
        try_login("kyan", "Changed1");
        g_pwlen = 40; g_pw[40] = 0;                         /* the power went while it was written */
        REBOOT(); me = user_named("kyan");
        ck("half a .passwd locks nobody out: there is a copy", users[me].strong && try_login("kyan", "Changed1") == me, "");

        g_bak = 0; g_pwlen = g_pw2len = -1; OLDFILE("School26"); REBOOT(); me = user_named("kyan");
        try_login("kyan", "School26");
        ck("with no older version kept, the weak number goes at once", users[me].pw_hash == PW_GONE, "");
        ck("two people with the same password have different lines",
           add_user("twin", "School26", 0) && memcmp(users[me].key, users[user_named("twin")].key, 32) != 0, "");
    }

    head("v0.9.22: wrong passwords");
    {
        REBOOT(); int me = user_named("kyan");
        for(int i = 0; i < 4; i++) try_login("kyan", "no");
        ck("four wrong ones cost nothing", login_wait_left("kyan") == 0 && try_login("kyan", "School26") == me, "");
        for(int i = 0; i < 5; i++) try_login("kyan", "no");
        ck("five: half a minute", login_wait_left("kyan") >= 29 && login_wait_left("kyan") <= 30, "");
        ck("the right one has to wait too", try_login("kyan", "School26") < 0, "");
        ck("nobody else has to", login_wait_left("twin") == 0 && try_login("twin", "School26") >= 0, "");
        t_ms += 15000; REBOOT(); me = user_named("kyan");
        users[me].bad_at = t_ms;                            /* a boot: the clock starts again */
        ck("restarting does not help", login_wait_left("kyan") >= 29, "");
        t_ms += 31000;
        try_login("kyan", "no");
        ck("the sixth: a minute", login_wait_left("kyan") > 55, "");
        for(int i = 0; i < 9; i++){ t_ms += 901000; try_login("kyan", "no"); }
        ck("never more than a quarter of an hour", login_wait_left("kyan") <= 900 && login_wait_left("kyan") > 890, "");
        t_ms += 901000;
        ck("then the right one is taken, and the count starts again", try_login("kyan", "School26") == me && !users[me].bad && !strstr(g_pw, "bad "), g_pw);
    }

    head("v0.9.22: who signed in, for Settings > Security");
    {
        char who[16], what[40], when[20];
        audit_len = 0; audit_buf[0] = 0; audit_loaded = 1;
        audit("kyan", "login OK"); audit("twin", "login FAILED"); audit("kyan", "password changed");
        logged_in_idx = user_named("kyan");
        ck("the newest sign-in first, and only sign-ins", audit_recent(0, who, what, when) && !strcmp(who, "twin") && !strcmp(what, "login FAILED")
           && !strcmp(when, "2026-09-28 12:00") && audit_recent(1, who, what, when) && !strcmp(who, "kyan") && !audit_recent(2, who, what, when), who);
        logged_in_idx = user_named("twin");
        ck("a standard user sees only their own", audit_recent(0, who, what, when) && !strcmp(who, "twin") && !audit_recent(1, who, what, when), who);
    }

    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
