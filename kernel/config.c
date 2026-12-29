/*
 * config.c — HavenDOS v0.6.2 system configuration
 * Persists to .havendos_config on the VirtIO disk (FAT16).
 *
 * Key=value format, one per line:
 *   setup_done=1
 *   autologin=0
 *   autologin_user=admin
 *   verbose_boot=0      (0 = loading screen, 1 = the scrolling log)
 *   post_screen=1
 *   screensaver_timeout=0      (0 = off, which is the default)
 *   console_cols=120
 *   console_rows=67
 *   hostname=HAVENDOS
 *   account_hidden_admin=1
 *   account_hidden_bootos=1
 *   account_hidden_guest=1
 */
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/types.h"

extern int  vfs_read (const char*, char*, uint32_t);
extern int  vfs_write(const char*, const char*, uint32_t);
extern void utoa(uint32_t, char*, int);
extern int  atoi(const char*);

#define CFG_FILE ".havendos_config"
#define CFG_BUF  2048

/* ── Config state ─────────────────────────────────────────────── */
static int  g_setup_done           = 0;
static int  g_autologin            = 0;
static char g_autologin_user[16]   = "";
/* v0.8.8.4: OFF BY DEFAULT, because the default is now the loading
   screen (kernel/bootsplash.c) rather than a blank one. Turning this
   on replaces the loading screen with the scrolling log; Settings has
   it as "Verbose boot log" and `verbose` on the kernel command line
   does the same for one boot.
   This does not hide anything: the ring buffer keeps every line, the
   loading screen's caption IS the latest one, and `dmesg` replays the
   lot. */
static int  g_verbose_boot         = 0;
static int  g_post_screen          = 1;
/* v0.9.6.3: the HDMI monitor. Lit by itself when one is plugged in
   (Settings > Display turns that off), and its picture fitted keeping
   the 4:3 shape (1) or stretched to fill (2) -- XM_FIT_* values. */
static int  g_monitor_auto         = 1;
static int  g_monitor_fit          = 1;
/* v0.8.8.4: OFF BY DEFAULT. It was 120, and until this release the
   desktop ignored the value anyway and fired at a hardcoded 30
   seconds -- see shell/screensaver.c. Now that the number is read, 0
   is the default, because a screensaver that hides what the machine
   is doing is not what a person wants while they are watching it
   boot, install, or generate a key. `screensaver <secs>` turns it on
   and the setting now works. */
static int  g_screensaver_timeout  = 0;
static int  g_screensaver_kind     = 0;    /* v0.9.20: 0 they take turns, 1 Matrix, 2 Starfield, 3 Pipes */
static int  g_autologin_timeout    = 5;   /* seconds before auto-login fires; 0=instant */
static char g_hostname[24]         = "HAVENDOS";

/* ── v0.8.8.1: the console grid, remembered ──────────────────────────
 * 0.8.8 let the user choose any grid and then forgot it on every
 * reboot, because shell_v076.c held the choice in two plain statics.
 * A feature you have to re-apply every single boot is one nobody uses.
 *
 * 0 means "never chosen" -- not 80x25 -- so that a machine which has
 * never been told anything keeps whatever the console came up with,
 * and a later change to that default is not silently overridden by a
 * config file written before it existed. */
static int  g_console_cols         = 0;
static int  g_console_rows         = 0;

/* v0.9.5: the settings the new Settings app added. Every one is read
   by the code it describes -- a setting that does nothing is the
   complaint ("settings isn't even useful") this release answers. */
static int  g_desk_pattern         = 1;    /* the theme's wallpaper      */
static int  g_shell_fg             = -1;   /* -1 = the theme's default   */
static int  g_shell_bg             = -1;
static char g_prompt[64]           = "";   /* "" = \u@havendos:\w\$     */
static int  g_desk_info            = 1;    /* RAM/uptime strip           */
static int  g_desk_small           = 0;    /* v0.9.7 (E-4): small desktop icons */
static char g_wall_img[96]         = "";   /* v0.9.10: a PNG/BMP as the wallpaper */
static int  g_animations           = 1;    /* windows, menus and panels move (drivers/wm_anim.inc) */
static int  g_perf_mode            = 0;    /* v0.9.10: best performance (no shadows, wallpaper, effects) */
static int  g_ui_scale             = 0;    /* v0.9.19: Settings > Display > Size, % (0 = never chosen) */
static int  g_night                = 0;    /* v0.9.19: night light: 0 off, 1 on, 2 on a schedule */
static int  g_night_warm           = 50;   /* v0.9.19: how warm, 10..100 */
static int  g_wall_set             = 0;    /* v0.9.19: the default wallpaper was put once */
static int  g_lock_after           = 0;    /* Settings > Security: seconds until it locks itself, 0 never */
static int  g_lock_saver           = 0;    /* ... and after the screensaver */
static int  g_defender             = 7;    /* HavenDefender's switches (include/defender.h): all but HDS_UPDATE */
static int  g_ring3_apps           = 0;    /* Settings > Security: apps in ring 3 (shell/ring3apps.c, nativeapp.c) */
/* v0.9.17: sound -- volume 0..100, mute, the system sounds */
static int  g_snd_volume           = 60;
static int  g_snd_muted            = 0;
static int  g_snd_system           = 1;

/* Per-account hidden flags (index maps to login.c user order) */
/* 0=admin 1=bootos 2=guest */
static int  g_acct_hidden[3]       = {1, 1, 1};

static int  g_loaded = 0;

/* ── Helpers ──────────────────────────────────────────────────── */
static int cfg_startswith(const char *s, const char *prefix){
    while(*prefix) if(*s++!=*prefix++) return 0;
    return 1;
}
static int cfg_val_int(const char *line, const char *key){
    int kl=(int)strlen(key);
    return atoi(line+kl+1); /* skip "key=" */
}
static void cfg_val_str(const char *line, const char *key, char *out, int max){
    int kl=(int)strlen(key)+1; /* skip "key=" */
    int i=0;
    const char *p=line+kl;
    while(*p&&*p!='\n'&&i<max-1) out[i++]=*p++;
    out[i]=0;
}

/* ── Load ─────────────────────────────────────────────────────── */
/* v0.9.20.1: 1 when the disk did not give the settings. Then they are not
   "none": setup must not run and nothing may be saved over them. */
extern uint32_t blk_read_fails(void) __attribute__((weak));
static int g_unread;
int cfg_unreadable(void){ return g_unread; }

void cfg_load(void){
    if(g_loaded) return;
    g_loaded=1;
    char buf[CFG_BUF];
    uint32_t f0=blk_read_fails?blk_read_fails():0;
    int n=vfs_read(CFG_FILE,buf,CFG_BUF-1);
    if(n<=0 && blk_read_fails && blk_read_fails()!=f0){
        g_unread=1;
        klog(KLOG_WARN,"settings: the disk could not be read; nothing is saved over them");
    }
    if(n<=0) return;
    buf[n]=0;
    char *line=buf;
    while(*line){
        char *end=line; while(*end&&*end!='\n')end++;
        char sv=*end; *end=0;
        if(cfg_startswith(line,"setup_done="))
            g_setup_done=cfg_val_int(line,"setup_done");
        else if(cfg_startswith(line,"autologin="))
            g_autologin=cfg_val_int(line,"autologin");
        else if(cfg_startswith(line,"autologin_user="))
            cfg_val_str(line,"autologin_user",g_autologin_user,16);
        else if(cfg_startswith(line,"verbose_boot="))
            g_verbose_boot=cfg_val_int(line,"verbose_boot");
        else if(cfg_startswith(line,"post_screen="))
            g_post_screen=cfg_val_int(line,"post_screen");
        else if(cfg_startswith(line,"monitor_auto="))
            g_monitor_auto=cfg_val_int(line,"monitor_auto") ? 1 : 0;
        else if(cfg_startswith(line,"monitor_fit=")){
            int f=cfg_val_int(line,"monitor_fit");
            g_monitor_fit=(f>=0&&f<=2)?f:1;
        }
        else if(cfg_startswith(line,"screensaver_timeout="))
            g_screensaver_timeout=cfg_val_int(line,"screensaver_timeout");
        else if(cfg_startswith(line,"screensaver_kind="))
            g_screensaver_kind=cfg_val_int(line,"screensaver_kind") & 3;
        else if(cfg_startswith(line,"autologin_timeout="))
            g_autologin_timeout=cfg_val_int(line,"autologin_timeout");
        else if(cfg_startswith(line,"console_cols="))
            g_console_cols=cfg_val_int(line,"console_cols");
        else if(cfg_startswith(line,"console_rows="))
            g_console_rows=cfg_val_int(line,"console_rows");
        else if(cfg_startswith(line,"hostname="))
            cfg_val_str(line,"hostname",g_hostname,24);
        else if(cfg_startswith(line,"snd_volume="))
            g_snd_volume=cfg_val_int(line,"snd_volume");
        else if(cfg_startswith(line,"snd_muted="))
            g_snd_muted=cfg_val_int(line,"snd_muted")?1:0;
        else if(cfg_startswith(line,"snd_system="))
            g_snd_system=cfg_val_int(line,"snd_system")?1:0;
        else if(cfg_startswith(line,"desk_pattern="))
            g_desk_pattern=cfg_val_int(line,"desk_pattern");
        else if(cfg_startswith(line,"desk_info="))
            g_desk_info=cfg_val_int(line,"desk_info");
        else if(cfg_startswith(line,"desk_small="))
            g_desk_small=cfg_val_int(line,"desk_small")?1:0;
        else if(cfg_startswith(line,"wall_img="))
            cfg_val_str(line,"wall_img",g_wall_img,96);
        else if(cfg_startswith(line,"animations="))
            g_animations=cfg_val_int(line,"animations")?1:0;
        else if(cfg_startswith(line,"perf_mode="))
            g_perf_mode=cfg_val_int(line,"perf_mode")?1:0;
        else if(cfg_startswith(line,"ui_scale="))
            g_ui_scale=cfg_val_int(line,"ui_scale");
        else if(cfg_startswith(line,"night="))
            g_night=cfg_val_int(line,"night");
        else if(cfg_startswith(line,"night_warm="))
            g_night_warm=cfg_val_int(line,"night_warm");
        else if(cfg_startswith(line,"lock_after="))
            g_lock_after=cfg_val_int(line,"lock_after");
        else if(cfg_startswith(line,"lock_saver="))
            g_lock_saver=cfg_val_int(line,"lock_saver")?1:0;
        else if(cfg_startswith(line,"defender="))
            g_defender=cfg_val_int(line,"defender")&15;
        else if(cfg_startswith(line,"ring3_apps="))
            g_ring3_apps=cfg_val_int(line,"ring3_apps")?1:0;
        else if(cfg_startswith(line,"wall_set="))
            g_wall_set=cfg_val_int(line,"wall_set");
        else if(cfg_startswith(line,"shell_fg="))
            g_shell_fg=cfg_val_int(line,"shell_fg");
        else if(cfg_startswith(line,"shell_bg="))
            g_shell_bg=cfg_val_int(line,"shell_bg");
        else if(cfg_startswith(line,"prompt="))
            cfg_val_str(line,"prompt",g_prompt,64);
        else if(cfg_startswith(line,"account_hidden_admin="))
            g_acct_hidden[0]=cfg_val_int(line,"account_hidden_admin");
        else if(cfg_startswith(line,"account_hidden_bootos="))
            g_acct_hidden[1]=cfg_val_int(line,"account_hidden_bootos");
        else if(cfg_startswith(line,"account_hidden_guest="))
            g_acct_hidden[2]=cfg_val_int(line,"account_hidden_guest");
        *end=sv;
        line=(*end)?end+1:end;
    }
}

/* ── Save ─────────────────────────────────────────────────────── */
void cfg_save(void){
    if(g_unread) return;
    char buf[CFG_BUF]; int p=0;
    #define EMIT_KV(k,v) do{ \
        const char *_k=(k); while(*_k)buf[p++]=*_k++; \
        buf[p++]='='; \
        char _vb[12]; utoa((uint32_t)(v),_vb,10); \
        const char *_v=_vb; while(*_v)buf[p++]=*_v++; \
        buf[p++]='\n'; \
    }while(0)
    #define EMIT_KS(k,s) do{ \
        const char *_k=(k); while(*_k)buf[p++]=*_k++; \
        buf[p++]='='; \
        const char *_s=(s); while(*_s&&p<CFG_BUF-4)buf[p++]=*_s++; \
        buf[p++]='\n'; \
    }while(0)

    EMIT_KV("setup_done",           g_setup_done);
    EMIT_KV("autologin",            g_autologin);
    EMIT_KS("autologin_user",       g_autologin_user);
    EMIT_KV("verbose_boot",         g_verbose_boot);
    EMIT_KV("post_screen",          g_post_screen);
    EMIT_KV("monitor_auto",         g_monitor_auto);
    EMIT_KV("monitor_fit",          g_monitor_fit);
    EMIT_KV("screensaver_timeout",  g_screensaver_timeout);
    EMIT_KV("screensaver_kind",     g_screensaver_kind);
    EMIT_KV("autologin_timeout",    g_autologin_timeout);
    EMIT_KV("console_cols",         g_console_cols);
    EMIT_KV("console_rows",         g_console_rows);
    EMIT_KS("hostname",             g_hostname);
    EMIT_KV("desk_pattern",         g_desk_pattern);
    EMIT_KV("desk_info",            g_desk_info);
    EMIT_KV("desk_small",           g_desk_small);
    EMIT_KS("wall_img",             g_wall_img);
    EMIT_KV("perf_mode",            g_perf_mode);
    EMIT_KV("animations",           g_animations);
    EMIT_KV("ui_scale",             g_ui_scale);
    EMIT_KV("night",                g_night);
    EMIT_KV("night_warm",           g_night_warm);
    EMIT_KV("wall_set",             g_wall_set);
    EMIT_KV("lock_after",           g_lock_after);
    EMIT_KV("lock_saver",           g_lock_saver);
    EMIT_KV("defender",             g_defender);
    EMIT_KV("ring3_apps",           g_ring3_apps);
    EMIT_KV("snd_volume",           g_snd_volume);
    EMIT_KV("snd_muted",            g_snd_muted);
    EMIT_KV("snd_system",           g_snd_system);
    /* -1 does not survive utoa, so "unset" is written as 99 and read
       back as out of range. */
    EMIT_KV("shell_fg",             g_shell_fg<0?99:g_shell_fg);
    EMIT_KV("shell_bg",             g_shell_bg<0?99:g_shell_bg);
    EMIT_KS("prompt",               g_prompt);
    EMIT_KV("account_hidden_admin", g_acct_hidden[0]);
    EMIT_KV("account_hidden_bootos",g_acct_hidden[1]);
    EMIT_KV("account_hidden_guest", g_acct_hidden[2]);

    #undef EMIT_KV
    #undef EMIT_KS
    buf[p]=0;
    vfs_write(CFG_FILE,buf,(uint32_t)p);
}

/* ── Accessors ────────────────────────────────────────────────── */
int         cfg_setup_done(void)              { return g_setup_done; }
void        cfg_set_setup_done(int v)         { g_setup_done=v; }
int         cfg_autologin(void)               { return g_autologin; }
void        cfg_set_autologin(int v)          { g_autologin=v; }
const char *cfg_autologin_user(void)          { return g_autologin_user; }
void        cfg_set_autologin_user(const char*u){ strncpy(g_autologin_user,u,15); }
int         cfg_verbose_boot(void)            { return g_verbose_boot; }
void        cfg_set_verbose_boot(int v)       { g_verbose_boot=v; }
int         cfg_post_screen(void)             { return g_post_screen; }
void        cfg_set_post_screen(int v)        { g_post_screen=v; }
int         cfg_monitor_auto(void)            { return g_monitor_auto; }
void        cfg_set_monitor_auto(int v)       { g_monitor_auto=v?1:0; }
int         cfg_monitor_fit(void)             { return g_monitor_fit; }
void        cfg_set_monitor_fit(int v)        { if(v>=0&&v<=2) g_monitor_fit=v; }
int         cfg_screensaver_timeout(void)     { return g_screensaver_timeout; }
void        cfg_set_screensaver_timeout(int v){ g_screensaver_timeout=v; }
int         cfg_screensaver_kind(void)        { return g_screensaver_kind; }
void        cfg_set_screensaver_kind(int v)   { g_screensaver_kind=v & 3; }
int         cfg_autologin_timeout(void)       { return g_autologin_timeout; }
void        cfg_set_autologin_timeout(int v)  { g_autologin_timeout=(v<0)?0:v; }
int         cfg_console_cols(void)             { return g_console_cols; }
int         cfg_console_rows(void)             { return g_console_rows; }
/* Both or neither: half a grid is not a grid, and a config file with
   one of the two set would otherwise apply a column count to whatever
   row count happened to be current. */
void        cfg_set_console_grid(int c,int r){
    if(c>0 && r>0){ g_console_cols=c; g_console_rows=r; }
    else          { g_console_cols=0; g_console_rows=0; }
}
const char *cfg_hostname(void)                { return g_hostname; }
void        cfg_set_hostname(const char *h)   { strncpy(g_hostname,h,23); }
int         cfg_acct_hidden(int idx)          { return (idx>=0&&idx<3)?g_acct_hidden[idx]:0; }
void        cfg_set_acct_hidden(int idx,int v){ if(idx>=0&&idx<3)g_acct_hidden[idx]=v; }

int         cfg_snd_volume(void)              { return g_snd_volume; }
void        cfg_set_snd_volume(int v)         { g_snd_volume=(v<0)?0:(v>100?100:v); }
int         cfg_snd_muted(void)               { return g_snd_muted; }
void        cfg_set_snd_muted(int v)          { g_snd_muted=v?1:0; }
int         cfg_snd_system(void)              { return g_snd_system; }
void        cfg_set_snd_system(int v)         { g_snd_system=v?1:0; }
int         cfg_desk_pattern(void)            { return g_desk_pattern; }
void        cfg_set_desk_pattern(int v)       { g_desk_pattern=v?1:0; }
const char *cfg_wall_img(void)                { return g_wall_img; }
void        cfg_set_wall_img(const char *p)   { strncpy(g_wall_img,p?p:"",95); g_wall_img[95]=0; }
int         cfg_animations(void)              { return g_animations; }
void        cfg_set_animations(int v)         { g_animations=v?1:0; }
int         cfg_perf_mode(void)               { return g_perf_mode; }
void        cfg_set_perf_mode(int v)          { g_perf_mode=v?1:0; }
int         cfg_ui_scale(void)                { return g_ui_scale; }
void        cfg_set_ui_scale(int v)           { g_ui_scale=v; }
int         cfg_night(void)                   { return g_night; }
void        cfg_set_night(int v)              { g_night=v; }
int         cfg_night_warm(void)              { return g_night_warm<10?10:g_night_warm>100?100:g_night_warm; }
void        cfg_set_night_warm(int v)         { g_night_warm=v; }
int         cfg_lock_after(void)              { return g_lock_after<0?0:g_lock_after; }
void        cfg_set_lock_after(int v)         { g_lock_after=v; }
int         cfg_lock_saver(void)              { return g_lock_saver; }
void        cfg_set_lock_saver(int v)         { g_lock_saver=v?1:0; }
int         cfg_defender(void)                { return g_defender; }
void        cfg_set_defender(int v)           { g_defender=v&15; }
int         cfg_ring3_apps(void)              { return g_ring3_apps; }
void        cfg_set_ring3_apps(int v)         { g_ring3_apps=v?1:0; }
int         cfg_wall_set(void)                { return g_wall_set; }
void        cfg_set_wall_set(int v)           { g_wall_set=v; }
int         cfg_desk_info(void)               { return g_desk_info; }
void        cfg_set_desk_info(int v)          { g_desk_info=v?1:0; }
int         cfg_desk_small(void)              { return g_desk_small; }     /* v0.9.7 */
void        cfg_set_desk_small(int v)         { g_desk_small=v?1:0; }
int         cfg_shell_fg(void)                { return (g_shell_fg>=0&&g_shell_fg<16)?g_shell_fg:-1; }
int         cfg_shell_bg(void)                { return (g_shell_bg>=0&&g_shell_bg<16)?g_shell_bg:-1; }
void        cfg_set_shell_colors(int fg,int bg){ g_shell_fg=fg; g_shell_bg=bg; }
const char *cfg_prompt(void)                  { return g_prompt; }
void        cfg_set_prompt(const char *p)     { strncpy(g_prompt,p?p:"",63); g_prompt[63]=0; }
