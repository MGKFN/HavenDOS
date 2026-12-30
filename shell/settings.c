/* ================================================================
   shell/settings.c  --  the Settings app.  v0.9.5.

   Kyan: "settings isn't even useful btw. Do make settings make like an
   actual settings".  He was right. The old app (desktop.c) was five
   tabs in a fixed 72x21 window: a theme list, three checkboxes for
   built-in accounts nobody uses, two boot flags, a hostname and a
   screensaver number typed blind, and an About tab that said
   "HavenDOS 0.6.1". It could not change your password, your desktop
   icons, your console size, your prompt, your network address or
   anything about the accounts you actually created. Several things it
   did not offer had a setting in config.c already, and several things
   it did offer were only read on some paths.

   This is a sidebar of sections and a page for each, laid out for the
   console it is shown on. Everything on it is saved the moment it is
   changed, and every setting is read by the code it describes --
   that is the bar for an entry being here at all.

     System                 Display, Sound, Power, Startup, Terminal, About
     Personalization        Appearance, Desktop, Screensaver
     Network and devices    Wi-Fi, Bluetooth, Network
     Accounts and security  Accounts, Security
     Updates and reset      Updates, Reset

   Keys: Up/Down move, Enter or Right opens a section, Left or ESC
   goes back, ESC on the sidebar closes. Each page lists its own keys
   in the footer.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "vga.h"
#include "version.h"
#include "keys.h"
#include "chrome.h"
#include "uimouse.h"
#include "theme.h"
#include "net.h"
#include "netdev.h"
#include "pci.h"
#include "klog.h"

extern int  keyboard_waitchar(void);
extern int  keyboard_getchar(void);
extern void kpoll_sleep_ms(uint32_t ms);
extern void sleep_ms(uint32_t);
extern int  atoi(const char*);
extern uint32_t pmm_total_blocks(void);

/* config.c */
extern void cfg_save(void);
extern int  cfg_desk_info(void);            extern void cfg_set_desk_info(int);
extern int  cfg_desk_small(void);           extern void cfg_set_desk_small(int);   /* v0.9.7 */
extern int  cfg_verbose_boot(void);         extern void cfg_set_verbose_boot(int);
extern int  cfg_post_screen(void);          extern void cfg_set_post_screen(int);
extern int  cfg_screensaver_timeout(void);  extern void cfg_set_screensaver_timeout(int);
extern int  cfg_autologin(void);            extern void cfg_set_autologin(int);
extern const char *cfg_autologin_user(void);extern void cfg_set_autologin_user(const char*);
extern int  cfg_autologin_timeout(void);    extern void cfg_set_autologin_timeout(int);
extern const char *cfg_hostname(void);      extern void cfg_set_hostname(const char*);
extern int  cfg_acct_hidden(int);           extern void cfg_set_acct_hidden(int,int);
extern const char *cfg_prompt(void);        extern void cfg_set_prompt(const char*);
/* login.c */
extern int         get_user_count(void);
extern const char *get_username(int);
extern int         get_user_admin(int);
extern int         get_user_current(void);
extern int         get_user_pwstate(int);
extern int         current_user_admin(void);
extern const char *current_username(void);
extern int         add_user(const char*, const char*, int);
extern int         delete_user(const char*);
extern int         passwd_user(const char*, const char*, const char*);
extern int         set_user_admin(const char*, int);
extern int         shell_verify_password(const char*, const char*);
extern int         user_last_login(const char*, char*, int, int*);
/* shell */
extern void shell_colors_get(int*, int*);
extern void shell_colors_set(int, int);
extern void cmd_resolution_v6(const char*);
extern int  shell_pref_cols(void);
extern int  shell_pref_rows(void);
/* desktop */
extern int         desktop_app_count(void);
extern const char *desktop_app_id(int);
extern const char *desktop_app_name(int);
extern void        desktop_pins_reload(void);
extern int         desktop_app_pinned(const char*, int);
extern int         desktop_app_pin_toggle(const char*, int);
/* net */
extern int  dhcp_request(void);

/* ── layout ───────────────────────────────────────────────────────── */
static int W, H;            /* the console                            */
static int PX, PW;          /* the page: first column and width       */
#define SIDE_W 16

/* Kyan, 25 Dec 2026: "settings should be more categorized". The pages are
   in the order the list shows them, a category's together. A category has
   an overview of its own in the pixel window: S_N + its number. */
enum { S_DISPLAY, S_SOUND, S_POWER, S_STARTUP, S_SHELL, S_ABOUT,
       S_APPEAR, S_DESKTOP, S_SAVER,
       S_WIFI, S_BT, S_NETWORK,
       S_ACCOUNTS, S_SECURITY,
       S_UPDATES, S_RESET, S_N };
enum { C_SYSTEM, C_PERSONAL, C_DEVICES, C_PEOPLE, C_UPKEEP, C_N };
#define S_ALL (S_N + C_N)
static const char *const sect_names[S_ALL] = {
    "Display","Sound","Power","Startup","Terminal","About",
    "Appearance","Desktop","Screensaver",
    "Wi-Fi","Bluetooth","Network",
    "Accounts","Security",
    "Updates","Reset",
    "System","Personalization","Network and devices","Accounts and security","Updates and reset"
};
static const char *const sect_keys[S_ALL] = {      /* `settings <this>`; at most 15 characters */
    "display","sound","power","startup","shell","about",
    "appearance","desktop","saver",
    "wifi","bluetooth","network",
    "accounts","security",
    "updates","reset",
    "system","personalization","devices","people","upkeep"
};
static const char *const cat_text[C_N] = { "System","Personalization","Network/devices","Accounts/safety","Updates, reset" };   /* SIDE_W */
static const int cat_first[C_N + 1] = { S_DISPLAY, S_APPEAR, S_WIFI, S_ACCOUNTS, S_UPDATES, S_N };
static int cat_of(int s){
    if(s >= S_N) return s - S_N;
    int c = 0; while(s >= cat_first[c + 1]) c++;
    return c;
}
static int sect_find(const char *key){
    for(int i=0;i<S_ALL;i++) if(!strcmp(sect_keys[i],key)) return i;
    return -1;
}
/* the list from top to bottom, for Up and Down: each category, then its pages */
static int sect_step(int s, int d, int cats){
    if(!cats) return (s % S_N + d + S_N) % S_N;
    if(d > 0) return s >= S_N ? cat_first[s - S_N] : s + 1 == cat_first[cat_of(s) + 1] ? S_N + (cat_of(s) + 1) % C_N : s + 1;
    return s >= S_N ? cat_first[(s - S_N + C_N - 1) % C_N + 1] - 1 : s == cat_first[cat_of(s)] ? S_N + cat_of(s) : s - 1;
}

/* ── v0.9.19: SETTINGS IN PIXELS ──────────────────────────────────────
   Kyan, 21 Dec: "it's only bothering me that some apps still use the old
   style". Settings was a grid of characters. Its pages stay exactly as
   they were -- each one still takes a key and "draws" rows -- but in a
   pixel window the drawing calls below (row, info, put, preview) RECORD
   what the page wants on a list instead of writing characters, and
   render_px() draws that list the way a modern settings app looks: a
   sidebar of sections with their icons, the page's title, rows grouped
   into rounded cards, on/off values as switches, the volume as a slider,
   the theme preview as a little desktop, and buttons for the page's
   letter keys. A click on a row moves to it and presses Enter. Outside a
   pixel window (opened from the desktop's own task) it is the old grid. */
#include "../include/pxui.h"
#include "../include/wm.h"
static int g_px;                 /* drawing into a pixel window */
enum { SE_ROW, SE_INFO, SE_TEXT, SE_PREVIEW, SE_CARD };
typedef struct { uint8_t kind, sel; int16_t y, x, idx; uint8_t col; char a[84]; char b[64]; const char *sub, *icon; } se_t;
/* idx: the row's number as the page's Up/Down count it, so a click moves
   the right number of steps even when a page shows part of a list */
static int g_row_next;
#define SE_MAX 120
static se_t g_se[SE_MAX];
static int  g_nse;
static void se_add(int kind, int y, int x, int sel, const char *a, const char *b, int col){
    if(g_nse >= SE_MAX) return;
    se_t *e = &g_se[g_nse++];
    e->kind = (uint8_t)kind; e->y = (int16_t)y; e->x = (int16_t)x; e->sel = (uint8_t)(sel != 0); e->col = (uint8_t)col;
    e->idx = (int16_t)(kind == SE_ROW || kind == SE_CARD ? g_row_next++ : -1);
    e->sub = e->icon = 0;
    int i = 0; if(a) for(; a[i] && i < 83; i++) e->a[i] = a[i]; e->a[i] = 0;
    i = 0; if(b) for(; b[i] && i < 63; i++) e->b[i] = b[i]; e->b[i] = 0;
}

static char g_msg[96];      /* one line of feedback under the page    */
static vga_color_t g_msg_col;

static void say(vga_color_t c, const char *m){
    int i=0; while(m[i] && i<95){ g_msg[i]=m[i]; i++; } g_msg[i]=0; g_msg_col=c;
}

/* Selection colours that read on every theme and never blink: the
   accent with its bright bit dropped, as a background. */
static void sel_colors(vga_color_t *fg, vga_color_t *bg){
    int a = ui_theme()->accent & 7;
    if(a==0) a=VGA_LIGHT_GREY;
    *bg=(vga_color_t)a;
    *fg=(a==VGA_BLUE||a==VGA_RED||a==VGA_MAGENTA)?VGA_WHITE:VGA_BLACK;
}

static void put(int x, int y, const char *s, vga_color_t fg, vga_color_t bg){
    if(g_px){ if(y>0 && x>=PX) se_add(SE_TEXT,y,x-PX,0,s,0,fg); return; }
    if(y<0||y>=H) return;
    for(; *s && x<W-1; s++, x++) vga_putchar_at(*s,x,y,fg,bg);
}
static void fill(int x, int y, int w, vga_color_t bg){
    if(g_px) return;
    for(int i=0;i<w && x+i<W;i++) vga_putchar_at(' ',x+i,y,VGA_WHITE,bg);
}
static void utoa_s(uint32_t v, char *o){
    char t[12]; int n=0; do{ t[n++]=(char)('0'+v%10); v/=10; }while(v);
    for(int i=0;i<n;i++) o[i]=t[n-1-i];
    o[n]=0;
}

/* A row on the page: label on the left, value right-aligned to a column,
   highlighted when selected. */
static void row_draw(int y, int sel, const char *label, const char *value, vga_color_t vcol){
    if(g_px) return;
    vga_color_t sf, sb; sel_colors(&sf,&sb);
    vga_color_t bg = sel ? sb : VGA_BLACK;
    fill(PX, y, PW, bg);
    put(PX+1, y, label, sel?sf:VGA_LIGHT_GREY, bg);
    if(value){
        int vx = PX + (PW>=56 ? 30 : PW-7);
        put(vx, y, value, sel?sf:vcol, bg);
    }
}
/* v0.9.6.3: a row that can be chosen is also a row that can be clicked */
static void row(int y, int sel, const char *label, const char *value, vga_color_t vcol){
    if(g_px){ se_add(SE_ROW,y,PW,sel,label,value,vcol); return; }
    row_draw(y, sel, label, value, vcol);
    um_row(0, PX, y, PW, sel);
}
/* A row with a picture and a line that explains it. In cells: that line is
   under it. */
static int g_pitch;                             /* pixels from one card to the next (cards_begin) */
static int cards_begin(int n);
static void card(int y, int sel, const char *icon, const char *label, const char *sub, const char *value, vga_color_t vcol){
    if(!g_px){ row(y, sel, label, value, vcol); if(sub) put(PX+3, y+1, sub, VGA_DARK_GREY, VGA_BLACK); return; }
    int n = g_nse;
    se_add(SE_CARD, y, g_pitch, sel, label, value, vcol);
    if(g_nse > n){ g_se[n].sub = sub; g_se[n].icon = icon; }
}
/* ...and a line of information is neither */
static void info(int y, const char *label, const char *value, vga_color_t vcol){
    if(g_px){ se_add(SE_INFO,y,PW,0,label,value,vcol); return; }
    row_draw(y, 0, label, value, vcol);
}

/* v0.9.19: the pixel layout. A page's cell row y is drawn at py(y); its
   character columns are g_cw pixels wide. H and PW are set so the pages'
   own sums (H-6 rows of list, PW>=60 for a preview beside) still work. */
static int g_pw, g_ph, g_fp, g_rh, g_sb, g_top, g_cw, g_px0, g_pgw;
static int g_scr;                               /* how far the page is scrolled down, in pixels */
static int py(int y){ return g_top + (y - 2) * g_rh - g_scr; }
/* a page of cards: they share the window's height when it is low */
#define CARDS_TOP (g_top + 12)
static int cards_begin(int n){
    g_pitch = g_px ? (g_ph - CARDS_TOP - 4) / n : 0;
    if(g_pitch > g_rh * 2) g_pitch = g_rh * 2;
    if(g_pitch < g_fp + 18) g_pitch = g_fp + 18;
    return g_pitch;
}
static void frame_px(void){
    const pxui_theme_t *t = pxui_theme();
    /* pxui_w() is the size of whoever drew last: the Start menu's, when a
       search opened a page here. Ask for this window's own. */
    if(pxui_begin()) pxui_end();
    g_pw = pxui_w(); g_ph = pxui_h(); g_fp = t->px;
    g_rh = g_fp * 2 + 6;
    g_sb = g_fp * 15; if(g_sb > g_pw / 3) g_sb = g_pw / 3;
    g_cw = px_text_w("abcdefghijklmnopqrstuvwxyz ABCDEFGHIJ", g_fp, 0) / 37 + 1;
    if(g_cw < 5) g_cw = 5;
    g_top = 24 + g_fp * 2 + 16;
    g_px0 = g_sb + 28; g_pgw = g_pw - g_px0 - 28;
    int rows = (g_ph - g_top) / g_rh - 3; if(rows < 8) rows = 8;
    H = rows + 5; PX = SIDE_W + 2; PW = g_pgw / g_cw; if(PW < 30) PW = 30; W = PX + PW + 1;
    g_nse = 0; g_row_next = 0;
    um_frame();
}
extern int boot_is_classic(void);
static void frame(int sect, int focus_page, const char *keys){
    if(g_px){ (void)sect; (void)focus_page; (void)keys; frame_px(); return; }
    const theme_t *th=ui_theme();
    W=vga_cols(); H=vga_rows();
    PX=SIDE_W+2; PW=W-PX-1;
    /* v0.9.6.3: the mouse. A page row needs the focus on the page
       first (Enter); a section is reached from the sidebar (ESC) by
       arrows, and opened with Enter. */
    um_frame();
    if(!focus_page){ int k='\n'; um_group_prefix(0,&k,1); }
    for(int i=0;i<S_N;i++){
        int y=3+i+cat_of(i); if(y>=H-2) break;
        int seq[UM_SEQ_MAX], n=0;
        if(focus_page) seq[n++]=27;
        for(int j=sect;j<i && n<UM_SEQ_MAX-1;j++) seq[n++]=KEY_DOWN;
        for(int j=sect;j>i && n<UM_SEQ_MAX-1;j--) seq[n++]=KEY_UP;
        seq[n++]='\n';
        um_keys(0,y,SIDE_W,1,seq,n);
    }
    for(int y=0;y<H;y++)
        vga_fill_row(y,' ',VGA_LIGHT_GREY,VGA_BLACK);
    vga_fill_row(0,' ',th->bar_fg,th->bar_bg);
    if(boot_is_classic()) ui_draw_taskbar("Settings");      /* v0.9.19.7 */
    else {
    put(1,0,"Settings",th->bar_fg,th->bar_bg);
    chrome_note_header();                       /* v0.9.9: the window's title says it */
    if(W>=60) put(W-1-(int)strlen("HavenDOS " HAVENDOS_VER),0,"HavenDOS " HAVENDOS_VER,th->accent,th->bar_bg);
    }
    vga_color_t sf, sb; sel_colors(&sf,&sb);
    for(int c=0;c<C_N;c++) if(2+cat_first[c]+c<H-2)
        put(1,2+cat_first[c]+c,cat_text[c],cat_of(sect)==c?VGA_WHITE:VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<S_N;i++){
        int on=(i==sect), y=3+i+cat_of(i); if(y>=H-2) break;
        vga_color_t bg = on ? (focus_page?VGA_BLACK:sb) : VGA_BLACK;
        fill(0,y,SIDE_W,bg);
        put(1,y,on?">":" ",on?th->accent:VGA_DARK_GREY,bg);
        put(3,y,sect_names[i], on?(focus_page?th->accent:sf):VGA_LIGHT_GREY, bg);
    }
    for(int y=1;y<H-1;y++) vga_putchar_at('|',SIDE_W,y,VGA_DARK_GREY,VGA_BLACK);
    put(PX,1,sect_names[sect],th->accent,VGA_BLACK);
    vga_fill_row(H-1,' ',VGA_LIGHT_GREY,VGA_DARK_GREY);
    put(1,H-1,focus_page?keys:"Up/Down choose  Enter open  ESC close",VGA_WHITE,VGA_DARK_GREY);
    if(g_msg[0]) put(PX+1,H-3,g_msg,g_msg_col,VGA_BLACK);
}

/* One line of input at the bottom of the page. secret hides it. Returns
   1 on Enter, 0 on ESC. */
static int px_ask(const char *prompt, char *buf, int max, int secret);
static int px_confirm(const char *q);
static int ask(const char *prompt, char *buf, int max, int secret){
    if(g_px) return px_ask(prompt,buf,max,secret);
    int n=0; buf[0]=0;
    int y=H-3;
    for(;;){
        fill(PX,y,PW,VGA_BLACK);
        put(PX+1,y,prompt,VGA_WHITE,VGA_BLACK);
        int x=PX+2+(int)strlen(prompt);
        for(int i=0;i<n && x+i<W-1;i++) vga_putchar_at(secret?'*':buf[i],x+i,y,VGA_LIGHT_GREEN,VGA_BLACK);
        vga_putchar_at('_',x+n,y,VGA_LIGHT_GREEN,VGA_BLACK);
        vga_flush();
        int k=keyboard_waitchar();
        if(k==27) return 0;
        if(k=='\n'||k=='\r'){ buf[n]=0; return 1; }
        if(k=='\b'){ if(n>0) buf[--n]=0; continue; }
        if(k>=32 && k<127 && n<max-1){ buf[n++]=(char)k; buf[n]=0; }
    }
}

static int confirm(const char *q){
    if(g_px) return px_confirm(q);
    int y=H-3;
    fill(PX,y,PW,VGA_BLACK);
    put(PX+1,y,q,VGA_YELLOW,VGA_BLACK);
    put(PX+3+(int)strlen(q),y,"Y / N",VGA_WHITE,VGA_BLACK);
    um_key(PX+3+(int)strlen(q),y,1,1,'y');      /* v0.9.6.3: click Y or N */
    um_key(PX+7+(int)strlen(q),y,1,1,'n');
    vga_flush();
    int k=keyboard_waitchar();
    return k=='y'||k=='Y';
}

/* ── Appearance ───────────────────────────────────────────────────── */
/* A miniature desktop in theme n: bar, wallpaper, a window. */
static void preview(int n, int x0, int y0, int w, int h){
    if(g_px){ char nb[4]; nb[0]=(char)('0'+n/10); nb[1]=(char)('0'+n%10); nb[2]=0;
              (void)x0; (void)w; se_add(SE_PREVIEW,y0,h,0,nb,0,0); return; }
    const theme_t *t=ui_theme_get(n);
    if(w<12||h<5) return;
    for(int x=0;x<w;x++) vga_putchar_at(' ',x0+x,y0,t->bar_fg,t->bar_bg);
    put(x0+1,y0,"HavenDOS",t->bar_fg,t->bar_bg);
    for(int y=1;y<h-1;y++){ for(int x=0;x<w;x++){
        char c=' '; vga_color_t fg=t->desk_bg;
        ui_pattern_at_theme(n,x,y,&c,&fg);
        vga_putchar_at(c,x0+x,y0+y,fg,t->desk_bg);
    } }
    put(x0+2,y0+2,"[>_] Shell",t->desk_fg,t->desk_bg);
    int wx=x0+(w>=30?14:w/3), wy=y0+3, ww=x0+w-2-wx, wh=h-5;
    if(ww>=10 && wh>=3){
        /* 0.9.5.1: a window as every app now draws one -- a filled title
           band over a plain body, no dashed frame. */
        vga_color_t tb=(vga_color_t)(t->accent&7); if(tb==t->win_bg) tb=t->title_bg;
        vga_color_t tf=(tb==VGA_BLACK||tb==VGA_BLUE||tb==VGA_RED||tb==VGA_MAGENTA)?VGA_WHITE:VGA_BLACK;
        for(int y=0;y<wh;y++) for(int x=0;x<ww;x++)
            vga_putchar_at(' ',wx+x,wy+y,y==0?tf:t->win_fg,y==0?tb:t->win_bg);
        put(wx+1,wy,t->name,tf,tb);
        if(ww>=20) put(wx+1,wy+2,"Text in a window",t->win_fg,t->win_bg);
    }
    for(int x=0;x<w;x++) vga_putchar_at(' ',x0+x,y0+h-1,t->bar_fg,t->bar_bg);
    put(x0+1,y0+h-1,"Start",t->accent,t->bar_bg);
}

/* v0.9.15.1: the wallpaper is chosen here (Kyan: "wallpapers should be
   in settings"). One row, Left/Right or Enter step through: off, the
   theme's pattern, then the built-in pictures (shell/wallpapers.c). A
   picture set from Images shows by its file name until stepped past. */
extern int  wallpaper_builtin_count(void);
extern const char *wallpaper_builtin_name(int n);
extern int  wallpaper_builtin_apply(int n);
extern int  wallpaper_builtin_of(const char *p);
extern int  boot_is_classic(void);
extern const char *cfg_wall_img(void); extern void cfg_set_wall_img(const char *);
extern int  vga_wm_set_wallpaper(const uint32_t *img, int w, int h);
extern int  vga_wm_on(void);
extern int  vga_wm_lite(void);
static int wall_index(void){            /* 0 off, 1 pattern, 2+n built-in, -1 a picture */
    const char *w=cfg_wall_img();
    int b=wallpaper_builtin_of(w);
    if(b>=0) return 2+b;
    if(w[0]) return -1;
    return ui_desk_pattern()?1:0;
}
static void wall_label(char *o){
    if(boot_is_classic()){ strcpy(o,ui_desk_pattern()?"on":"off"); return; }
    int i=wall_index();
    const char *v = i==0?"off": i==1?"the theme's pattern": i>=2?wallpaper_builtin_name(i-2):0;
    if(!v){ const char *w=cfg_wall_img(); v=w; for(const char *c=w;*c;c++) if(*c=='/') v=c+1; }
    int n=0; o[n++]='<'; o[n++]=' ';
    while(*v && n<34) o[n++]=*v++;
    o[n++]=' '; o[n++]='>'; o[n]=0;
}
static void wall_step(int d){
    /* v0.9.19.7: the Classic look's wallpaper is its theme's pattern; the
       pictures are the other desktop's and stay as they are */
    if(boot_is_classic()){ ui_toggle_desk_pattern(); say(VGA_LIGHT_GREEN,ui_desk_pattern()?"Wallpaper on.":"Wallpaper off."); return; }
    int n=2+wallpaper_builtin_count(), i=wall_index();
    if(i<0) i = d>0 ? n-1 : 0;          /* from a picture: wrap to the ends */
    i=(i+d+n)%n;
    if(i>=2){
        if(vga_wm_on() && vga_wm_lite()){ say(VGA_YELLOW,"Best performance is on (Display): turn it off for pictures."); return; }
        if(vga_wm_on() && wallpaper_builtin_apply(i-2)){ say(VGA_LIGHT_RED,"Not enough memory for a wallpaper."); return; }
        char p[12]; strcpy(p,"builtin:"); p[8]=(char)('0'+(i-2)); p[9]=0;
        cfg_set_wall_img(p); cfg_save();
        say(VGA_LIGHT_GREEN,"Wallpaper applied and saved.");
        return;
    }
    cfg_set_wall_img(""); cfg_save();
    if(vga_wm_on()) vga_wm_set_wallpaper(0,0,0);
    if(ui_desk_pattern()!=(i==1)) ui_toggle_desk_pattern();
    say(VGA_LIGHT_GREEN, i==1?"The theme's pattern.":"Wallpaper off: plain desktop colour.");
}

/* v0.9.19: Dark or Light -- Studio and Studio Light, and the default
   wallpaper follows (Bloom by night, Daylight by day) */
static int theme_by_name(const char *n){
    for(int i=0;i<ui_theme_count();i++) if(!strcmp(ui_theme_name(i),n)) return i;
    return -1;
}
static int mode_light(void){ return !strcmp(ui_theme_name(ui_current_theme()),"Studio Light") || !strcmp(ui_theme_name(ui_current_theme()),"Paper"); }
/* v0.9.19.1: the default wallpaper follows ANY theme choice, not only the
   Mode row -- picking Studio from the list left Daylight behind, and the
   white icon labels were hard to read on it. */
void settings_wall_follow(void){
    if(boot_is_classic()) return;   /* v0.9.19.7: that is the desktop's, not the Classic look's */
    int light=mode_light();
    int w=wallpaper_builtin_of(cfg_wall_img());
    if(w==(light?6:9)){
        int nw=light?9:6;
        if(!(vga_wm_on() && (vga_wm_lite() || wallpaper_builtin_apply(nw)))){
            char p[12]; strcpy(p,"builtin:"); p[8]=(char)('0'+nw); p[9]=0; cfg_set_wall_img(p); cfg_save(); }
    }
}
static void mode_toggle(void){
    if(boot_is_classic()){ say(VGA_YELLOW,"Light and dark mode are for the new desktop."); return; }
    int light=!mode_light();
    int t=theme_by_name(light?"Studio Light":"Studio");
    if(t<0) return;
    ui_set_theme(t);
    settings_wall_follow();
    if(vga_wm_on()){ extern void vga_wm_repaint_all(void) __attribute__((weak)); if(vga_wm_repaint_all) vga_wm_repaint_all(); }
    say(VGA_LIGHT_GREEN, light?"Light mode.":"Dark mode.");
}
/* v0.9.19.2: night light -- off, then warmer in three steps */
extern int  cfg_night(void);  extern void cfg_set_night(int);
extern int  cfg_night_warm(void); extern void cfg_set_night_warm(int);
extern void vga_night_set(int on, int warm);
static int night_level(void){ if(!cfg_night()) return 0; int w=cfg_night_warm(); return w<=35?1:w<=70?2:3; }
static const char *night_name(int l){ return l==0?"< Off >":l==1?"< A little warm >":l==2?"< Warm >":"< Very warm >"; }
static void night_step(int d){
    int l=night_level()+d; if(l<0) l=3; if(l>3) l=0;
    cfg_set_night(l>0); if(l) cfg_set_night_warm(l==1?30:l==2?60:95);
    cfg_save();
    vga_night_set(l>0, cfg_night_warm());
    say(VGA_LIGHT_GREEN, l?"Night light on.":"Night light off.");
}
static int page_appearance(int k, int *sel){
    int nt=ui_theme_count();
    /* themes, wallpaper, info strip, icon size, mode, night light. v0.9.20:
       icon size and mode are the new desktop's: the Classic look has no rows
       for them (it showed two that only said "-") */
    int cl=boot_is_classic(), R_ICONS=cl?-1:nt+2, R_MODE=cl?-1:nt+3, R_NIGHT=cl?nt+2:nt+4;
    int nrows=R_NIGHT+1;
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<nrows-1) (*sel)++;
    else if(*sel==nt && (k==KEY_LEFT||k==KEY_RIGHT)) wall_step(k==KEY_RIGHT?1:-1);
    else if(*sel==R_MODE && (k==KEY_LEFT||k==KEY_RIGHT)) mode_toggle();
    else if(*sel==R_NIGHT && (k==KEY_LEFT||k==KEY_RIGHT)) night_step(k==KEY_RIGHT?1:-1);
    else if(k=='\n'||k=='\r'||k==' '){
        if(*sel<nt){ ui_set_theme(*sel); settings_wall_follow(); say(VGA_LIGHT_GREEN,"Theme applied and saved."); }
        else if(*sel==nt) wall_step(1);
        else if(*sel==nt+1){ cfg_set_desk_info(!cfg_desk_info()); cfg_save(); say(VGA_LIGHT_GREEN,"Saved."); }
        else if(*sel==R_ICONS){ cfg_set_desk_small(!cfg_desk_small()); cfg_save();
               say(VGA_LIGHT_GREEN,cfg_desk_small()?"Small desktop icons: one row each.":"Large desktop icons."); }
        else if(*sel==R_MODE) mode_toggle();
        else night_step(1);
    }
    else if(k) return 0;

    int lw = PW>=60 ? 30 : PW;            /* the left column; preview right */
    int savePW=PW; PW=lw;
    /* v0.9.19.5: the list is rows 3..H-7. This counted one row more, so with
       the last theme (Studio Light) chosen its row was not drawn -- and a
       click counts its steps from the chosen row: with none, no click on
       this page did anything until the page was left. */
    int shown = H-9; if(shown<1) shown=1;
    int top = (*sel < nt && *sel >= shown) ? *sel-shown+1 : 0;
    int y=3;
    put(PX+1,2,"Theme",VGA_DARK_GREY,VGA_BLACK);
    g_row_next=top;
    for(int i=top;i<nt && y<H-6;i++,y++){
        char lab[40]; int p=0;
        lab[p++]= (i==ui_current_theme())?'*':' '; lab[p++]=' ';
        for(const char *c=ui_theme_name(i);*c&&p<38;c++) lab[p++]=*c;
        lab[p]=0;
        row(y,*sel==i,lab,0,VGA_WHITE);
    }
    y++;
    g_row_next=nt;
    { char wv[40]; wall_label(wv); row(y++,*sel==nt, "Wallpaper", wv, VGA_WHITE); }
    row(y++,*sel==nt+1, "Desktop info strip", cfg_desk_info()?"on":"off",VGA_WHITE);
    if(!cl){
        row(y++,*sel==R_ICONS, "Desktop icons", cfg_desk_small()?"small":"large",VGA_WHITE);
        row(y++,*sel==R_MODE,  "Mode",          mode_light()?"< Light >":"< Dark >",VGA_WHITE);
    }
    row(y++,*sel==R_NIGHT, "Night light",        night_name(night_level()),VGA_WHITE);
    PW=savePW;
    if(PW>=60){
        int pv = (*sel<nt)?*sel:ui_current_theme();
        int px=PX+lw+3, pw=PW-lw-4, ph=H-8; if(ph>14) ph=14;
        preview(pv,px,3,pw,ph);
        if(*sel<nt && *sel!=ui_current_theme())
            put(px,3+ph,"preview -- Enter applies",VGA_DARK_GREY,VGA_BLACK);
    }
    return 1;
}

/* ── Display ──────────────────────────────────────────────────────── */
static const struct { const char *label, *arg; } disp_opts[] = {
    {"Fit the screen (recommended)", "fit"},
    {"As much text as fits",         "max"},
    {"80 x 25",                      "80x25"},
    {"100 x 37",                     "100x37"},
    {"120 x 45",                     "120x45"},
    {"160 x 50",                     "160x50"},
    {"Reset to the default",         "reset"},
};
#define NDISP ((int)(sizeof disp_opts/sizeof disp_opts[0]))

/* v0.9.6.3: the HDMI monitor, two rows under the console sizes */
extern int  cfg_monitor_auto(void);  extern void cfg_set_monitor_auto(int);
extern int  cfg_monitor_fit(void);
extern int  gfx_monitor_refit(int fit);
extern int  gfx_monitor_lit(void);
extern const char *xm_fit_name(int fit);
extern const char *xm_why_name(int why);
#define XM_EREFUSED_  16     /* include/xemode.h XM_EREFUSED */
/* v0.9.19: row 0 is the size of everything (Kyan: "higher res or DPI"),
   then the console sizes, the monitor and the desktop */
#define DISP_SIZE     0
#define DISP_GRID0    1
#define DISP_MON_AUTO (NDISP+1)
#define DISP_MON_FIT  (NDISP+2)
/* v0.9.10: the desktop's speed and its picture */
#define DISP_PERF     (NDISP+3)
#define DISP_ANIM     (NDISP+4)
#define DISP_WALL     (NDISP+5)
extern int  cfg_animations(void); extern void cfg_set_animations(int);
extern int  cfg_perf_mode(void);  extern void cfg_set_perf_mode(int);
extern const char *cfg_wall_img(void); extern void cfg_set_wall_img(const char *);
extern void vga_wm_set_lite(int on);
extern int  vga_wm_set_wallpaper(const uint32_t *img, int w, int h);
extern int  vga_wm_on(void);
extern int  vga_ui_scale(void);   extern void vga_set_ui_scale(int);
extern int  cfg_ui_scale(void);   extern void cfg_set_ui_scale(int);
extern void cfg_set_console_grid(int c, int r);
extern int  vga_fb_app_grid(int *cols, int *rows);
extern int  vga_fb_best_grid(int *cols, int *rows);
extern int  vga_fb_active(void);
extern int  vga_set_mode(int cols, int rows);
static const int ui_sizes[] = { 100, 125, 150, 175, 200 };

/* the panel laid out again at the size or grid asked for (a framebuffer
   grid is only a cell size: nothing to confirm, the monitor's mode stays) */
static int regrid(const char *arg){
    int c=0, r=0;
    if(!vga_fb_active()) return 0;
    if(!strcmp(arg,"fit")){ if(!vga_fb_app_grid(&c,&r)) return 0; }
    else if(!strcmp(arg,"max")){ if(!vga_fb_best_grid(&c,&r)) return 0; }
    else if(!strcmp(arg,"reset")){ c=80; r=25; }
    else { const char *p=arg; while(*p>='0'&&*p<='9'){ c=c*10+(*p-'0'); p++; }
           if(*p=='x'){ p++; while(*p>='0'&&*p<='9'){ r=r*10+(*p-'0'); p++; } } }
    if(c<80||r<25) return 0;
    if(!vga_set_mode(c,r)) return 0;
    if(!strcmp(arg,"reset")) cfg_set_console_grid(0,0);
    else cfg_set_console_grid(vga_phys_cols(),vga_phys_rows());   /* the panel's, not this window's */
    { extern void shell_pref_follow(void); shell_pref_follow(); }
    cfg_save();
    return 1;
}
static void size_step(int d){
    int cur=vga_ui_scale(), at=0, n=(int)(sizeof ui_sizes/sizeof ui_sizes[0]);
    for(int i=0;i<n;i++) if(ui_sizes[i]<=cur) at=i;
    at=(at+d+n)%n;
    cfg_set_ui_scale(ui_sizes[at]);
    vga_set_ui_scale(ui_sizes[at]);
    if(!regrid("fit")){ cfg_save(); say(VGA_YELLOW,"Saved -- it is used from the next start."); return; }
    char m[80]; int p=0; const char *t="Size: "; while(*t) m[p++]=*t++;
    char b[8]; utoa_s((uint32_t)vga_ui_scale(),b); for(char *c=b;*c;c++) m[p++]=*c;
    t="%. Everything is laid out again at that size."; while(*t) m[p++]=*t++; m[p]=0;
    say(VGA_LIGHT_GREEN,m);
}

static int page_display(int k, int *sel){
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<DISP_WALL) (*sel)++;
    else if(*sel==DISP_SIZE && (k=='\n'||k=='\r'||k==' '||k==KEY_LEFT||k==KEY_RIGHT)){
        size_step(k==KEY_LEFT?-1:1);
    }
    else if(*sel==DISP_PERF && (k=='\n'||k=='\r'||k==' '||k==KEY_LEFT||k==KEY_RIGHT)){
        cfg_set_perf_mode(!cfg_perf_mode()); cfg_save();
        if(vga_wm_on()){
            vga_wm_set_lite(cfg_perf_mode());
            if(!cfg_perf_mode()){ extern void images_desktop_start(void); images_desktop_start(); }
        }
        say(VGA_LIGHT_GREEN, cfg_perf_mode() ? "Best performance: no shadows, animations, round corners or wallpaper."
                                             : "Best looks: shadows, animations, round corners and the wallpaper again.");
    }
    else if(*sel==DISP_ANIM && (k=='\n'||k=='\r'||k==' '||k==KEY_LEFT||k==KEY_RIGHT)){
        cfg_set_animations(!cfg_animations()); cfg_save();
        say(VGA_LIGHT_GREEN, !cfg_animations() ? "Animations are off"
                           : cfg_perf_mode()   ? "On, but Best performance skips them"
                                               : "Animations are on");
    }
    else if(*sel==DISP_WALL && (k=='\n'||k=='\r'||k==' ')){
        if(cfg_wall_img()[0]){
            cfg_set_wall_img(""); cfg_save();
            if(vga_wm_on()) vga_wm_set_wallpaper(0,0,0);
            say(VGA_LIGHT_GREEN,"Wallpaper picture removed.");
        } else say(VGA_YELLOW,"Open a picture in Images and choose Set as wallpaper.");
    }
    else if(*sel==DISP_MON_AUTO && (k=='\n'||k=='\r'||k==' '||k==KEY_LEFT||k==KEY_RIGHT)){
        cfg_set_monitor_auto(!cfg_monitor_auto()); cfg_save();
        say(VGA_LIGHT_GREEN, cfg_monitor_auto() ? "The monitor lights by itself when plugged in."
                                                : "The monitor lights only with `gfx on`.");
    }
    else if(*sel==DISP_MON_FIT && (k=='\n'||k=='\r'||k==' '||k==KEY_LEFT||k==KEY_RIGHT)){
        /* keep -> stretch -> keep; centre is `gfx fit centre` only */
        int f = cfg_monitor_fit()==2 ? 1 : 2, r;
        say(VGA_YELLOW, "Applying...");
        r = gfx_monitor_refit(f);
        say(r ? VGA_YELLOW : VGA_LIGHT_GREEN,
            r == XM_EREFUSED_ ? "Shown unscaled: scaling stopped. `dmesg` says why."
            : r ? xm_why_name(r)
            : gfx_monitor_lit() ? "Monitor picture changed." : "Saved for the monitor.");
    }
    else if(*sel>=DISP_GRID0 && *sel<DISP_GRID0+NDISP && (k=='\n'||k=='\r')){
        const char *arg=disp_opts[*sel-DISP_GRID0].arg;
        if(g_px && vga_fb_active()){
            say(regrid(arg)?VGA_LIGHT_GREEN:VGA_YELLOW, vga_phys_cols()>=80 ? "Console size saved." : "That size does not fit this screen.");
        } else {
            /* The resolution command is the one tested path into a mode
               change, with its revert-if-it-will-not-sync guard; use it. */
            vga_clear(); vga_set_cursor(0,0);
            vga_set_color(VGA_WHITE,VGA_BLACK);
            cmd_resolution_v6(arg);
            vga_set_color(VGA_DARK_GREY,VGA_BLACK);
            vga_puts("\n  Any key returns to Settings.");
            keyboard_waitchar();
            say(VGA_LIGHT_GREEN,"Console size saved.");
        }
    }
    else if(k) return 0;
    char cur[32], a[8], b[8];
    int y=3;
    {   char sz[24]; utoa_s((uint32_t)vga_ui_scale(),sz); strcat(sz,"%");
        char v[40]; strcpy(v,"< "); strcat(v,sz); strcat(v," >");
        row(y++,*sel==DISP_SIZE,"Size of text, icons and windows",v,VGA_WHITE); }
    put(PX+1,y++,"125% suits a 1080p laptop. Bigger sizes keep at least 80x25 of text.",VGA_DARK_GREY,VGA_BLACK);
    y++;
    utoa_s((uint32_t)vga_phys_cols(),a); utoa_s((uint32_t)vga_phys_rows(),b);
    int p=0;
    for(char *c=a;*c;c++) cur[p++]=*c;
    cur[p++]=' '; cur[p++]='x'; cur[p++]=' ';
    for(char *c=b;*c;c++) cur[p++]=*c;
    cur[p]=0;
    put(PX+1,y++,"Terminal grid",VGA_DARK_GREY,VGA_BLACK);
    info(y++,"Characters on screen",cur,VGA_WHITE);
    for(int i=0;i<NDISP;i++) row(y++,*sel==DISP_GRID0+i,disp_opts[i].label,0,VGA_WHITE);
    {
        y++;
        put(PX+1,y++,"HDMI monitor",VGA_DARK_GREY,VGA_BLACK);
        row(y++,*sel==DISP_MON_AUTO,"Light it by itself", cfg_monitor_auto()?"on":"off",VGA_WHITE);
        row(y++,*sel==DISP_MON_FIT, "Picture", cfg_monitor_fit()==2?"stretched":
                                              cfg_monitor_fit()==0?"centred":"fitted",VGA_WHITE);
        y++;
        put(PX+1,y++,"The desktop",VGA_DARK_GREY,VGA_BLACK);
        row(y++,*sel==DISP_PERF,"Best performance (old PCs)", cfg_perf_mode()?"on":"off",VGA_WHITE);
        row(y++,*sel==DISP_ANIM,"Animations", cfg_animations()?"on":"off",VGA_WHITE);
        {
            const char *w=cfg_wall_img(), *bb=w;
            for(const char *c=w;*c;c++) if(*c=='/') bb=c+1;
            if(wallpaper_builtin_of(w)>=0) bb=wallpaper_builtin_name(wallpaper_builtin_of(w));
            row(y++,*sel==DISP_WALL,"Wallpaper picture", w[0]?bb:"none (Appearance or Images)",VGA_WHITE);
        }
    }
    return 1;
}

/* ── Desktop ──────────────────────────────────────────────────────── */
static int page_desktop(int k, int *sel){
    int n=desktop_app_count();
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<n-1) (*sel)++;
    else if(k==KEY_PGDN){ *sel+=H-8; if(*sel>n-1) *sel=n-1; }
    else if(k==KEY_PGUP){ *sel-=H-8; if(*sel<0) *sel=0; }
    else if(k=='\n'||k=='\r'||k=='d'||k=='D'||k==' '){
        int r=desktop_app_pin_toggle(desktop_app_id(*sel),0);
        say(r<0?VGA_YELLOW:VGA_LIGHT_GREEN, r<0?"The desktop is full.":r?"Icon added to the desktop.":"Icon removed.");
    }
    else if(k=='f'||k=='F'){
        int r=desktop_app_pin_toggle(desktop_app_id(*sel),1);
        say(r<0?VGA_YELLOW:VGA_LIGHT_GREEN, r<0?"Favourites are full.":r?"Added to Favorites.":"Removed from Favorites.");
    }
    else if(k) return 0;
    put(PX+1,2,"Icon  Fav   App",VGA_DARK_GREY,VGA_BLACK);
    int vis=H-7, top=*sel-vis+1; if(top<0) top=0;
    for(int i=top, y=3; i<n && y<3+vis; i++, y++){
        char lab[48]; int p=0;
        const char *id=desktop_app_id(i);
        lab[p++]='['; lab[p++]=desktop_app_pinned(id,0)?'x':' '; lab[p++]=']'; lab[p++]=' '; lab[p++]=' ';
        lab[p++]='['; lab[p++]=desktop_app_pinned(id,1)?'*':' '; lab[p++]=']'; lab[p++]=' '; lab[p++]=' ';
        for(const char *c=desktop_app_name(i);*c&&p<46;c++) lab[p++]=*c;
        lab[p]=0;
        row(y,*sel==i,lab,0,VGA_WHITE);
    }
    return 1;
}

/* ── Shell ────────────────────────────────────────────────────────── */
static const char *prompts[] = {
    "\\u@havendos:\\w\\$ ", "\\w> ", "\\u:\\w\\$ ", "[\\t] \\w\\$ ", "\\$ ",
};
#define NPROMPT ((int)(sizeof prompts/sizeof prompts[0]))
static const char *colnames[16] = {
    "black","blue","green","cyan","red","magenta","brown","light grey",
    "dark grey","light blue","light green","light cyan","light red",
    "light magenta","yellow","white"
};

static int page_shell(int k, int *sel){
    int fg, bg; shell_colors_get(&fg,&bg);
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<2) (*sel)++;
    else if(*sel==0 && (k=='\n'||k=='\r'||k==KEY_RIGHT||k==KEY_LEFT)){
        const char *cur=cfg_prompt(); int at=-1;
        for(int i=0;i<NPROMPT;i++) if(!strcmp(cur,prompts[i])) at=i;
        if(!cur[0]) at=0;
        at = (k==KEY_LEFT) ? (at<=0?NPROMPT-1:at-1) : (at+1)%NPROMPT;
        cfg_set_prompt(prompts[at]); cfg_save();
        say(VGA_LIGHT_GREEN,"Prompt saved -- the shell uses it from its next prompt.");
    }
    else if(*sel==1 && (k==KEY_RIGHT||k==KEY_LEFT||k=='\n'||k=='\r')){
        do{ fg = (k==KEY_LEFT) ? (fg+15)%16 : (fg+1)%16; }while(fg==VGA_BLACK);
        shell_colors_set(fg,VGA_BLACK); say(VGA_LIGHT_GREEN,"Saved.");
    }
    else if(*sel==2 && (k=='\n'||k=='\r')){
        cfg_set_prompt(""); cfg_save(); shell_colors_set(VGA_WHITE,VGA_BLACK);
        say(VGA_LIGHT_GREEN,"Prompt and colours back to the defaults.");
    }
    else if(k) return 0;
    shell_colors_get(&fg,&bg);
    const char *pp=cfg_prompt(); if(!pp[0]) pp=prompts[0];
    (void)bg;
    row(3,*sel==0,"Prompt",pp,VGA_WHITE);
    row(4,*sel==1,"Text colour",colnames[fg],(vga_color_t)fg);
    row(5,*sel==2,"Back to the defaults",0,VGA_WHITE);
    put(PX+1,8,"How it looks:",VGA_DARK_GREY,VGA_BLACK);
    put(PX+2,9,"kyan@havendos:HOME/kyan$ ",VGA_LIGHT_GREEN,VGA_BLACK);
    put(PX+27,9,"cat notes.txt",(vga_color_t)fg,VGA_BLACK);
    put(PX+1,11,"\\u user  \\h host  \\w folder  \\$ # or $  \\t time  \\d date",VGA_DARK_GREY,VGA_BLACK);
    put(PX+1,12,"Any other prompt: ps1 <format> in the shell.",VGA_DARK_GREY,VGA_BLACK);
    return 1;
}

/* ── Accounts ─────────────────────────────────────────────────────── */
static int page_accounts(int k, int *sel){
    int n=get_user_count();
    int me=get_user_current();
    int admin=current_user_admin();
    if(*sel>n) *sel=n;
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<n) (*sel)++;
    else if(*sel==n && (k=='\n'||k=='\r'||k=='n'||k=='N')){
        if(!admin){ say(VGA_YELLOW,"Only an administrator can add accounts."); }
        else{
            char nm[16], pw[16], pw2[16];
            if(ask("New account name:",nm,16,0) && nm[0]){
                if(ask("Password (blank for none):",pw,16,1) && ask("Again:",pw2,16,1)){
                    if(strcmp(pw,pw2)) say(VGA_YELLOW,"The passwords did not match. Nothing changed.");
                    else if(add_user(nm,pw,0)) say(VGA_LIGHT_GREEN,"Account created, with a home folder.");
                    else say(VGA_YELLOW,"Could not: that name exists, or there are 16 accounts.");
                }
            }
        }
    }
    else if(*sel<n && (k=='p'||k=='P'||k=='\n'||k=='\r')){
        const char *nm=get_username(*sel);
        if(*sel!=me && !admin){ say(VGA_YELLOW,"You can change only your own password."); }
        else{
            char old[16]="", pw[16], pw2[16];
            int go=1;
            if(!admin){ go=ask("Current password:",old,16,1); }
            if(go && ask("New password:",pw,16,1) && ask("Again:",pw2,16,1)){
                if(strcmp(pw,pw2)) say(VGA_YELLOW,"The passwords did not match. Nothing changed.");
                else{
                    int r=passwd_user(nm,old,pw);
                    say(r==0?VGA_LIGHT_GREEN:VGA_YELLOW, r==0?"Password changed and saved.":r==-2?"That is not the current password.":"No such account.");
                }
            }
        }
    }
    else if(*sel<n && (k=='a'||k=='A')){
        int r=set_user_admin(get_username(*sel),!get_user_admin(*sel));
        say(r==0?VGA_LIGHT_GREEN:VGA_YELLOW, r==0?"Role changed.":r==-3?"That is the last administrator -- keeping it.":"Only an administrator can do that.");
    }
    else if(*sel<n && (k=='d'||k=='D'||k==KEY_DEL)){
        if(!admin) say(VGA_YELLOW,"Only an administrator can delete accounts.");
        else if(*sel==me) say(VGA_YELLOW,"You cannot delete the account you are using.");
        else if(confirm("Delete this account? Its home folder stays.")){
            int r=delete_user(get_username(*sel));
            say(r==0?VGA_LIGHT_GREEN:VGA_YELLOW, r==0?"Deleted.":r==-3?"The built-in admin account cannot be deleted.":"Could not delete it.");
            if(*sel>=get_user_count()) *sel=get_user_count();
        }
    }
    else if(*sel<n && *sel<3 && (k=='h'||k=='H')){
        if(!admin) say(VGA_YELLOW,"Only an administrator can do that.");
        else{ cfg_set_acct_hidden(*sel,!cfg_acct_hidden(*sel)); cfg_save(); say(VGA_LIGHT_GREEN,"Saved."); }
    }
    else if(*sel<n && (k=='l'||k=='L')){
        if(!admin) say(VGA_YELLOW,"Only an administrator can do that.");
        else{
            const char *nm=get_username(*sel);
            int on = cfg_autologin() && !strcmp(cfg_autologin_user(),nm);
            if(on){ cfg_set_autologin(0); say(VGA_LIGHT_GREEN,"Auto-login off: the login screen asks again."); }
            else { cfg_set_autologin(1); cfg_set_autologin_user(nm); say(VGA_YELLOW,"Auto-login on: this machine opens without a password."); }
            cfg_save();
        }
    }
    else if(k) return 0;

    put(PX+1,2," Account         Role    Password  Last sign-in",VGA_DARK_GREY,VGA_BLACK);
    int y=3;
    for(int i=0;i<n && y<H-5;i++,y++){
        char lab[80]; int p=0;
        const char *nm=get_username(i);
        lab[p++]=(i==me)?'*':' ';
        for(const char *c=nm;*c&&p<16;c++) lab[p++]=*c;
        while(p<17) lab[p++]=' ';
        for(const char *c=get_user_admin(i)?"admin":"user";*c;c++) lab[p++]=*c;
        while(p<25) lab[p++]=' ';
        int ps=get_user_pwstate(i);
        for(const char *c=ps==1?"set":ps==2?"DEFAULT":"none";*c;c++) lab[p++]=*c;
        while(p<35) lab[p++]=' ';
        char when[24];
        if(PW>=60){
            if(user_last_login(nm,when,sizeof when,0)) for(char *c=when;*c&&p<60;c++) lab[p++]=*c;
            else for(const char *c="never";*c;c++) lab[p++]=*c;
        }
        if(i<3 && cfg_acct_hidden(i)){ for(const char *c="  hidden";*c&&p<78;c++) lab[p++]=*c; }
        if(cfg_autologin() && !strcmp(cfg_autologin_user(),nm)){ for(const char *c="  auto";*c&&p<78;c++) lab[p++]=*c; }
        lab[p]=0;
        row(y,*sel==i,lab,0,VGA_WHITE);
        if(ps!=1 && *sel!=i && !g_px) put(PX+26,y,ps==2?"DEFAULT":"none",VGA_YELLOW,VGA_BLACK);
    }
    row(y+1,*sel==n,"+ New account",0,VGA_WHITE);
    if(*sel<n && get_user_pwstate(*sel)==2)
        put(PX+1,H-2,"DEFAULT = the password in HavenDOS's source. Press P to change it.",VGA_YELLOW,VGA_BLACK);
    return 1;
}

/* ── Wi-Fi (v0.9.16) ──────────────────────────────────────────────────
   Kyan, 13 Dec: "the wifi setting page and auto reconnect". The switch,
   joining by itself, the networks around (Enter joins; a password is
   asked for once, then the network is saved), and the saved ones (D
   forgets). The work is shell/wifimgr.c's and the driver's; this page
   only asks them, and holds the automatic side off while it does. */
#include "../include/wlan.h"         /* v0.9.18.7: MT7902 or Realtek USB */
static void ip_s(uint32_t ip, char *o);
extern int  wifimgr_count(void);
extern const char *wifimgr_name(int i);
extern int  wifimgr_find(const char *ssid);
extern int  wifimgr_auto(void);
extern void wifimgr_set_auto(int on);
extern int  wifimgr_forget(const char *ssid);
extern int  wifimgr_is_off(void);
#include "../include/bgjob.h"
#include "../include/netjobs.h"

static int g_wscanned;
/* v0.9.20.2: what the Wi-Fi job says while it runs, and how it ended.
   g_wmine: this page asked for it (joining by itself is not reported). */
static int g_wmine;
static void wifi_news(void){
    if(bg_busy(BG_WIFI)){ const char *l=bg_status(BG_WIFI); say(VGA_WHITE,l[0]?l:"Working..."); return; }
    if(!g_wmine) return;
    g_wmine=0;
    int r=bg_result(BG_WIFI);
    if(wifi_job_what()==WJ_SCAN) g_wscanned = r==0;
    say(r==0?VGA_LIGHT_GREEN:VGA_YELLOW,wifi_job_text());
}
static const char *sig_word(int rssi){
    return rssi>=-55?"strong":rssi>=-67?"good":rssi>=-78?"fair":"weak";
}
static int page_wifi(int k, int *sel){
    int have=wlan_present();
    wifi_news();
    int ns = g_wscanned ? wlan_scan_count() : 0;
    int nsv = wifimgr_count();
    int room = H-4-12; if(room<2) room=2;                   /* rows the two lists may use */
    int shown = ns < room ? ns : room;
    int svshown = nsv < (room-shown>2?room-shown:2) ? nsv : (room-shown>2?room-shown:2);
    int nrows = 3 + shown + svshown;
    if(*sel>=nrows) *sel=nrows-1;
    room--;                                                /* the Address line */

    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<nrows-1) (*sel)++;
    else if(have && (k=='\n'||k=='\r')){
        /* v0.9.20.2: each of these is a background job (shell/netjobs.c).
           It starts here; wifi_news() above says how it went. */
        int go=-1;
        if(*sel==0){
            if(wlan_connected()) go=wifi_job(WJ_OFF,0,0);
            else if(!nsv){ go=wifi_job(WJ_SCAN,0,0); *sel=3; }
            else go=wifi_job(WJ_ON,0,0);
        } else if(*sel==1){
            wifimgr_set_auto(!wifimgr_auto());
            say(VGA_LIGHT_GREEN,wifimgr_auto()?"Saved networks are joined by themselves.":"Wi-Fi joins only when you ask.");
        } else if(*sel==2){
            go=wifi_job(WJ_SCAN,0,0);
        } else if(*sel<3+shown){
            char name[33]; int rssi=0, locked=0, ok=0;
            wlan_scan_entry(*sel-3,name,&rssi,&locked,&ok);
            if(!name[0]) say(VGA_YELLOW,"A network with no name cannot be joined from here.");
            else if(!ok) say(VGA_YELLOW,"That kind of network (WEP, WPA, WPA3, enterprise) is not supported yet.");
            else if(wlan_connected() && !strcmp(wlan_ssid(),name)) say(VGA_WHITE,"Already connected to that network.");
            else {
                char pw[64]; int yes=1;
                pw[0]=0;
                if(locked && wifimgr_find(name)<0) yes=ask("Password:",pw,64,1) && pw[0];
                if(!yes) say(VGA_WHITE,"Not joined.");
                else go=wifi_job(locked && !pw[0] ? WJ_SAVED : WJ_JOIN,name,pw);   /* saved: no password needed */
                memset(pw,0,sizeof pw);
            }
        } else go=wifi_job(WJ_SAVED,wifimgr_name(*sel-3-shown),0);
        if(go==1) g_wmine=1;
        else if(go==0) say(VGA_YELLOW,"Wi-Fi is busy. Try again in a moment.");
        wifi_news();
    }
    else if(have && (k=='d'||k=='D') && *sel>=3+shown && *sel<nrows){
        char nm[33]; strncpy(nm,wifimgr_name(*sel-3-shown),32); nm[32]=0;
        char q[64]; klog_snprintf(q,sizeof q,"Forget %s?",nm);
        if(confirm(q)){ wifimgr_forget(nm); say(VGA_LIGHT_GREEN,"Forgotten."); }
    }
    else if(k) return 0;

    /* draw (counts again: a join or a scan changed them) */
    ns = g_wscanned ? wlan_scan_count() : 0; nsv = wifimgr_count();
    shown = ns < room ? ns : room;
    svshown = nsv < (room-shown>2?room-shown:2) ? nsv : (room-shown>2?room-shown:2);
    nrows = 3 + shown + svshown; if(*sel>=nrows) *sel=nrows-1;
    int y=3;
    if(!have){
        put(PX+1,y++,"This machine has no Wi-Fi card HavenDOS knows.",VGA_YELLOW,VGA_BLACK);
        put(PX+1,y++,"Supported: MT7902, QCA9377, Realtek 8821CU USB stick.",VGA_DARK_GREY,VGA_BLACK);
        return 1;
    }
    char v[64];
    if(wlan_connected()){
        klog_snprintf(v,sizeof v,"On: %s (%s%s)",wlan_ssid(),sig_word(wlan_signal()),wlan_link_fast()?", 802.11n":"");
        row(y++,*sel==0,"Wi-Fi",v,VGA_LIGHT_GREEN);
    } else row(y++,*sel==0,"Wi-Fi",wifimgr_is_off()?"Off (Enter: on)":nsv?"Not connected (Enter: join)":"Not connected (Enter: search)",VGA_YELLOW);
    row(y++,*sel==1,"Join saved ones by itself",wifimgr_auto()?"On":"Off",VGA_WHITE);
    if(wlan_connected() && netdev_active()==wlan_netdev()){
        char b[24]; ip_s(net_get_ip(),b); info(y++,"Address",b,VGA_WHITE);
    }
    row(y++,*sel==2,"Search for networks",0,VGA_WHITE);
    y++;
    put(PX+1,y++,g_wscanned?"Networks around":"Networks around: Search first",VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<shown;i++){
        char name[33]; int rssi=0, locked=0, ok=0;
        wlan_scan_entry(i,name,&rssi,&locked,&ok);
        int cur = wlan_connected() && !strcmp(wlan_ssid(),name);
        klog_snprintf(v,sizeof v,"%s%s%s",cur?"connected, ":wifimgr_find(name)>=0?"saved, ":"",sig_word(rssi),
                      !ok?", not supported":locked?", password":", open");
        row(y++,*sel==3+i,name[0]?name:"(no name)",v,ok?VGA_WHITE:VGA_DARK_GREY);
    }
    y++;
    put(PX+1,y++,nsv?"Saved networks (D forgets one)":"Saved networks: none yet -- join one and it is kept",VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<svshown;i++){
        const char *nm=wifimgr_name(i);
        row(y++,*sel==3+shown+i,nm,wlan_connected()&&!strcmp(wlan_ssid(),nm)?"connected":"Enter joins",VGA_WHITE);
    }
    return 1;
}

/* ── Bluetooth (v0.9.20.2) ────────────────────────────────────────────
   Kyan, 23 Dec: "BT doesnt connect to stuff yet". Turn it on, search,
   pair a mouse or keyboard from the list (Enter), and the paired ones
   below: Enter connects or disconnects, D forgets. The work is
   usb/btusb.c's and usb/bthost.c's. */
#include "../include/bthost.h"
extern int  bt_up(void);
extern int  bt_seen(void);
extern int  bt_found_count(void);
extern int  bt_found_text(int i, char *name, int cap, const char **kind, int *rssi);
static int g_bscanned;
/* v0.9.20.2: turning on, searching and pairing are background jobs
   (shell/netjobs.c); this is their news, as wifi_news() is Wi-Fi's */
static int g_bmine;
static void bt_news(int *sel){
    if(bg_busy(BG_BT)){ const char *l=bg_status(BG_BT); say(VGA_WHITE,l[0]?l:"Working..."); return; }
    if(!g_bmine) return;
    g_bmine=0;
    int r=bg_result(BG_BT), what=bt_job_what();
    if(what==BJ_ON && r==0) say(VGA_LIGHT_GREEN,"Bluetooth is on. Search for devices below.");
    else if(what==BJ_SCAN && r>0){ g_bscanned=1; *sel=2; say(VGA_LIGHT_GREEN,"Choose a device and press Enter to pair it."); }
    else {
        if(what==BJ_SCAN) g_bscanned = r==0;
        say(what==BJ_PAIR && r==0 ? VGA_LIGHT_GREEN : VGA_YELLOW, bt_job_text());
    }
}
static int page_bt(int k, int *sel){
    bt_news(sel);
    int seen = bt_seen(), up = bt_up();
    int nf = g_bscanned && up ? bt_found_count() : 0;
    int np = bthost_count();
    int room = H-4-12; if(room<2) room=2;
    int shown = nf < room ? nf : room;
    int nrows = 2 + shown + np;
    if(*sel>=nrows) *sel=nrows-1;

    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<nrows-1) (*sel)++;
    else if(seen && (k=='\n'||k=='\r')){
        int go=-1;
        if(*sel==0){
            if(up) say(VGA_WHITE,"Bluetooth is on.");
            else go=bt_job(BJ_ON,0);
        } else if(*sel==1){
            go=bt_job(BJ_SCAN,8);                 /* turns it on first */
        } else if(*sel<2+shown){
            go=bt_job(BJ_PAIR,*sel-2);
        } else {
            int i=*sel-2-shown, kind=0, conn=0, le=0; char nm[40]; const uint8_t *a=0;
            bthost_device(i,nm,sizeof nm,&kind,&conn,&a,&le);
            if(!up) say(VGA_YELLOW,"Turn Bluetooth on first.");
            else if(conn){ bthost_disconnect(i); say(VGA_WHITE,"Disconnecting."); }
            else { bthost_connect(i); say(VGA_WHITE,bthost_message(0)); }
        }
        if(go==1) g_bmine=1;
        else if(go==0) say(VGA_YELLOW,"Bluetooth is busy. Try again in a moment.");
        bt_news(sel);
    }
    else if((k=='d'||k=='D') && *sel>=2+shown && *sel<nrows){
        char nm[40]; int kind=0,conn=0,le=0; const uint8_t *a=0;
        bthost_device(*sel-2-shown,nm,sizeof nm,&kind,&conn,&a,&le);
        char q[64]; klog_snprintf(q,sizeof q,"Forget %s?",nm);
        if(confirm(q)){ bthost_forget(*sel-2-shown); say(VGA_LIGHT_GREEN,"Forgotten."); }
    }
    else if(k) return 0;

    up = bt_up(); nf = g_bscanned && up ? bt_found_count() : 0; np = bthost_count();
    shown = nf < room ? nf : room;
    nrows = 2 + shown + np; if(*sel>=nrows) *sel=nrows-1;
    int y=3;
    if(!seen){
        put(PX+1,y++,"This machine has no Bluetooth HavenDOS knows.",VGA_YELLOW,VGA_BLACK);
        put(PX+1,y++,"Supported: MediaTek MT7902 (HP 15).",VGA_DARK_GREY,VGA_BLACK);
        if(np) put(PX+1,y++,"Paired devices are kept for when it is back.",VGA_DARK_GREY,VGA_BLACK);
        return 1;
    }
    char v[64];
    int nc = bthost_connected_count();
    if(up){ if(nc) klog_snprintf(v,sizeof v,"On, %d connected",nc); else strcpy(v,"On"); row(y++,*sel==0,"Bluetooth",v,VGA_LIGHT_GREEN); }
    else row(y++,*sel==0,"Bluetooth","Off (Enter: on)",VGA_YELLOW);
    row(y++,*sel==1,"Search for devices",0,VGA_WHITE);
    y++;
    put(PX+1,y++,g_bscanned&&up?"Devices around (Enter pairs)":"Devices around: Search first",VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<shown;i++){
        char name[40]; const char *kind=""; int rssi=0;
        bt_found_text(i,name,sizeof name,&kind,&rssi);
        klog_snprintf(v,sizeof v,"%s%s%s",kind[0]?kind:"device",
                      bthost_find(bt_found_at_addr(i))>=0?", paired":"", rssi>-60?", near":rssi>-80?"":", far");
        row(y++,*sel==2+i,name,v,VGA_WHITE);
    }
    y++;
    put(PX+1,y++,np?"Paired (Enter connects, D forgets)":"Paired: none yet",VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<np;i++){
        char nm[40]; int kind=0,conn=0,le=0; const uint8_t *a=0;
        bthost_device(i,nm,sizeof nm,&kind,&conn,&a,&le);
        klog_snprintf(v,sizeof v,"%s, %s",kind==BTK_KEYBOARD?"keyboard":kind==BTK_MOUSE?"mouse":kind==BTK_AUDIO?"headphones":"device",conn?"connected":"not connected");
        row(y++,*sel==2+shown+i,nm,v,conn?VGA_LIGHT_GREEN:VGA_WHITE);
    }
    return 1;
}

/* ── Network ──────────────────────────────────────────────────────── */
static void ip_s(uint32_t ip, char *o){ ip_to_str(ip,o); }

/* ── Sound (v0.9.17) ─────────────────────────────────────────────── */
#include "../include/sound.h"
#include "../include/hda.h"
#include "../include/pci.h"
static int page_sound(int k, int *sel){
    int ok=snd_ready();
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<4) (*sel)++;
    else if(*sel==0 && (k==KEY_LEFT||k==KEY_RIGHT||k=='+'||k=='-')){
        snd_set_volume(snd_volume()+((k==KEY_RIGHT||k=='+')?5:-5));
        if(snd_muted()) snd_set_muted(0);
        cfg_save(); snd_system(SND_SYS_VOLUME);
    }
    else if(*sel==3 && (k==KEY_LEFT||k==KEY_RIGHT||k=='\n'||k=='\r'||k==' ')){
        int n=snd_output_count();
        if(n>1){ snd_output_select((snd_output_current()+(k==KEY_LEFT?n-1:1))%n);
                 say(VGA_LIGHT_GREEN,"Output switched."); }
        else say(VGA_YELLOW, n ? "There is one output. A USB headset or Bluetooth headphones add another." : "No sound card is working.");
    }
    else if(k=='\n'||k=='\r'||k==' '){
        if(*sel==0){ snd_system(SND_SYS_VOLUME); }
        else if(*sel==1){ snd_set_muted(!snd_muted()); cfg_save(); say(VGA_LIGHT_GREEN, snd_muted()?"Muted.":"Sound on."); }
        else if(*sel==2){ snd_set_system_sounds(!snd_system_sounds());
                          say(VGA_LIGHT_GREEN, snd_system_sounds()?"Startup, notification and error sounds on.":"System sounds off."); }
        else if(*sel==4){
            if(!ok) say(VGA_YELLOW,"No sound card is working, so nothing can play.");
            else { snd_system(SND_SYS_TEST); say(VGA_LIGHT_GREEN, snd_muted()?"Played -- but the sound is muted.":"Playing a test sound."); }
        }
    }
    else if(k) return 0;

    char b[48];
    int y=3;
    { int v=snd_volume(), n=0, bars=v/5;
      b[n++]='<'; b[n++]=' ';
      for(int i=0;i<20;i++) b[n++]= i<bars ? '#' : '.';
      b[n++]=' '; char t[8]; utoa_s((uint32_t)v,t); for(char *c=t;*c;c++) b[n++]=*c;
      b[n++]='%'; b[n++]=' '; b[n++]='>'; b[n]=0;
      row(y++,*sel==0,"Volume",b,snd_muted()?VGA_DARK_GREY:VGA_WHITE); }
    row(y++,*sel==1,"Mute",snd_muted()?"on":"off",snd_muted()?VGA_YELLOW:VGA_WHITE);
    row(y++,*sel==2,"System sounds",snd_system_sounds()?"on":"off",VGA_WHITE);
    { const char *o = ok ? snd_output_name(snd_output_current()) : "none";
      strcpy(b,"< "); strncat(b,o,40); strcat(b," >");
      row(y++,*sel==3,"Output",snd_output_count()>1?b:o,VGA_WHITE); }
    row(y++,*sel==4,"Play a test sound",0,VGA_WHITE);
    y++;
    const pci_dev_t *p=(const pci_dev_t *)hda_pci();
    if(p){
        char id[24]; static const char hx[]="0123456789ABCDEF"; int n=0;
        for(int sh=12;sh>=0;sh-=4) id[n++]=hx[(p->vendor>>sh)&15];
        id[n++]=':';
        for(int sh=12;sh>=0;sh-=4) id[n++]=hx[(p->device>>sh)&15];
        id[n]=0;
        info(y++,"Sound card",ok?"Intel HD Audio":"Intel HD Audio (not working)",ok?VGA_WHITE:VGA_YELLOW);
        info(y++,"PCI id",id,VGA_DARK_GREY);
        const hda_codec_t *c=hda_codec();
        if(c){
            n=0; for(int sh=28;sh>=0;sh-=4) id[n++]=hx[(c->vendor>>sh)&15]; id[n]=0;
            info(y++,"Codec",id,VGA_DARK_GREY);
        }
    } else info(y++,"Sound card","none found",VGA_YELLOW);
    if(!ok) put(PX+1,y+1,"`sound` in the Terminal says what was found and why it is not playing.",VGA_DARK_GREY,VGA_BLACK);
    else put(PX+1,y+1,"The laptop's volume keys and the sound icon change the volume too.",VGA_DARK_GREY,VGA_BLACK);
    return 1;
}

static int g_nmine;                     /* v0.9.20.2: this page asked for an address */
static int page_network(int k, int *sel){
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<2) (*sel)++;
    else if(k=='\n'||k=='\r'){
        if(netdev_count()<=0){ say(VGA_YELLOW,"There is no network adapter to configure."); }
        else if(*sel==0){
            if(dhcp_job_start()) g_nmine=1; else say(VGA_YELLOW,"The network is busy. Try again in a moment.");
        } else if(*sel==1){
            char a[20], g[20];
            if(ask("Address (e.g. 192.168.1.50):",a,20,0) && a[0] &&
               ask("Gateway:",g,20,0) && g[0]){
                uint32_t ip=ip_from_str(a), gw=ip_from_str(g);
                if(!ip||!gw) say(VGA_YELLOW,"That is not an address like 192.168.1.50.");
                else{ net_set_ip(ip,0x00FFFFFFu,gw); net_config_source_set(NET_CFG_MANUAL); say(VGA_LIGHT_GREEN,"Address set (mask 255.255.255.0)."); }
            }
        } else {
            char d[20];
            if(ask("DNS server:",d,20,0) && d[0]){
                uint32_t ip=ip_from_str(d);
                if(!ip) say(VGA_YELLOW,"That is not an address.");
                else{ net_set_dns(ip); say(VGA_LIGHT_GREEN,"DNS server set."); }
            }
        }
    }
    else if(k) return 0;

    if(g_nmine && bg_busy(BG_NET)) say(VGA_WHITE,"Asking the network for an address...");
    else if(g_nmine){
        g_nmine=0;
        if(bg_result(BG_NET)==1) say(VGA_LIGHT_GREEN,"Got an address from DHCP.");
        else say(VGA_YELLOW,"No DHCP server answered. The address is unchanged.");
    }
    char b[24];
    int y=3;
    if(netdev_count()<=0){
        put(PX+1,y++,"No network adapter found.",VGA_YELLOW,VGA_BLACK);
        put(PX+1,y++,"`lspci` and `usb eth` show what the machine has.",VGA_DARK_GREY,VGA_BLACK);
        y++;
    } else {
        int a=netdev_active(); if(a<0) a=0;           /* v0.9.16: the one in use, not the first */
        info(y++,"Adapter",netdev_bus_name(a),VGA_WHITE);
        info(y++,"Link",netdev_link_up(a)?"up":"down",netdev_link_up(a)?VGA_WHITE:VGA_YELLOW);
        ip_s(net_get_ip(),b);  info(y++,"Address",b,VGA_WHITE);
        ip_s(net_get_gw(),b);  info(y++,"Gateway",b,VGA_WHITE);
        ip_s(net_get_dns(),b); info(y++,"DNS",b,VGA_WHITE);
        int src=net_config_source();
        info(y++,"Came from",src==NET_CFG_DHCP?"DHCP":src==NET_CFG_MANUAL?"set by hand":"fallback -- does not route",
            src==NET_CFG_FALLBACK?VGA_YELLOW:VGA_WHITE);
        y++;
    }
    row(y++,*sel==0,"Get an address from DHCP",0,VGA_WHITE);
    row(y++,*sel==1,"Set an address by hand",0,VGA_WHITE);
    row(y++,*sel==2,"Set the DNS server",0,VGA_WHITE);
    y++;
    put(PX+1,y,"Changes last until the next boot, which asks DHCP again.",VGA_DARK_GREY,VGA_BLACK);
    return 1;
}

/* ── Startup ──────────────────────────────────────────────────────── */
static const int ss_steps[] = { 0, 60, 120, 300, 600, 1800 };
#define NSS ((int)(sizeof ss_steps/sizeof ss_steps[0]))
static const int al_steps[] = { 0, 3, 5, 10 };

static int page_startup(int k, int *sel){
    int admin=current_user_admin();
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<3) (*sel)++;
    else if(k=='\n'||k=='\r'||k==KEY_RIGHT||k==KEY_LEFT||k==' '){
        if(!admin){ say(VGA_YELLOW,"Startup settings are for administrators."); }
        else switch(*sel){
        case 0: cfg_set_verbose_boot(!cfg_verbose_boot()); cfg_save(); say(VGA_LIGHT_GREEN,"Saved: next boot."); break;
        case 1: cfg_set_post_screen(!cfg_post_screen());   cfg_save(); say(VGA_LIGHT_GREEN,"Saved: next boot."); break;
        case 2: {
            int cur=cfg_autologin_timeout(), at=0;
            for(int i=0;i<4;i++) if(al_steps[i]==cur) at=i;
            at = (k==KEY_LEFT) ? (at+3)%4 : (at+1)%4;
            cfg_set_autologin_timeout(al_steps[at]); cfg_save(); say(VGA_LIGHT_GREEN,"Saved.");
            break; }
        case 3: {
            char h[24];
            if(ask("Hostname:",h,24,0) && h[0]){ cfg_set_hostname(h); cfg_save(); say(VGA_LIGHT_GREEN,"Hostname saved."); }
            break; }
        }
    }
    else if(k) return 0;
    char al[24]; utoa_s((uint32_t)cfg_autologin_timeout(),al); { int p=(int)strlen(al); const char *u=" s"; while(*u) al[p++]=*u++; al[p]=0; }
    row(3,*sel==0,"Boot log",cfg_verbose_boot()?"scrolling log":"loading screen",VGA_WHITE);
    row(4,*sel==1,"Hardware summary at boot",cfg_post_screen()?"shown":"skipped",VGA_WHITE);
    row(5,*sel==2,"Auto-login countdown",al,VGA_WHITE);
    row(6,*sel==3,"Hostname",cfg_hostname(),VGA_WHITE);
    put(PX+1,8, cfg_autologin()?"Auto-login is on (Accounts, L to change).":"Auto-login is off (Accounts, L on an account).",VGA_DARK_GREY,VGA_BLACK);
    return 1;
}

/* ── Screensaver ──────────────────────────────────────────────────────
   v0.9.20: which one, after how long, and a look at it. They were four
   apps in Start (Kyan: "all the screensaver types are also apps why??"). */
extern int  cfg_screensaver_kind(void);  extern void cfg_set_screensaver_kind(int);
extern void screensaver_run_matrix(void), screensaver_run_stars(void), screensaver_run_pipes(void);
static const char *const saver_name[4] = { "They take turns", "Matrix", "Starfield", "Pipes" };
static const char *const saver_what[4] = { "", "falling green characters", "flying through the stars", "coloured pipes that fill the screen" };
static void saver_show(int kind){
    if(kind==2) screensaver_run_stars(); else if(kind==3) screensaver_run_pipes(); else screensaver_run_matrix();
}
static int page_saver(int k, int *sel){
    int cur=cfg_screensaver_timeout(), kind=cfg_screensaver_kind();
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<5) (*sel)++;
    else if(*sel==4 && (k==KEY_RIGHT||k==KEY_LEFT||k=='\n'||k=='\r'||k==' ')){
        int at=0;
        for(int i=0;i<NSS;i++) if(ss_steps[i]<=cur) at=i;
        at = (k==KEY_LEFT) ? (at+NSS-1)%NSS : (at+1)%NSS;
        cfg_set_screensaver_timeout(cur=ss_steps[at]); cfg_save();
        say(VGA_LIGHT_GREEN,cur?"Saved.":"The screensaver stays off.");
    }
    else if(k=='\n'||k=='\r'||k==' '){
        if(*sel<4){
            cfg_set_screensaver_kind(kind=*sel);
            if(!cur) cfg_set_screensaver_timeout(cur=300);        /* choosing one turns it on */
            cfg_save(); say(VGA_LIGHT_GREEN,"Saved.");
        } else saver_show(kind);
    }
    else if(k) return 0;
    put(PX+1,2,"Which one",VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<4;i++){
        char lab[40]; int p=0; lab[p++]=i==kind?'*':' '; lab[p++]=' ';
        for(const char *c=saver_name[i];*c;c++) lab[p++]=*c;
        lab[p]=0;
        row(3+i,*sel==i,lab,saver_what[i][0]?saver_what[i]:0,VGA_DARK_GREY);
    }
    char ss[24];
    if(!cur) strcpy(ss,"< Never >");
    else { strcpy(ss,"< "); utoa_s((uint32_t)(cur>=60?cur/60:cur),ss+2); strcat(ss,cur>=60?" min >":" s >"); }
    row(8,*sel==4,"Start it after",ss,VGA_WHITE);
    row(9,*sel==5,"Show it now",0,VGA_WHITE);
    put(PX+1,11,"It fills the whole screen. A key, a click or a move of the mouse stops it.",VGA_DARK_GREY,VGA_BLACK);
    return 1;
}

/* ── Updates ──────────────────────────────────────────────────────────
   v0.9.20: the Updates app, as a page (shell/updates.c does the work). */
#include "../include/upd_ui.h"
#include "../include/verinfo.h"
extern int  ver_set_subscription(int ch);
extern void machine_reset(void);
static int g_page_live;                 /* the page has the focus: not a look at it from the list */
static int page_updates(int k, int *sel){
    static int looked;
    updpage_t u; updpage_get(&u);
    enum { U_CHECK, U_INSTALL, U_BACK, U_CHAN, U_ARCH, U_N };
    int go=-1;
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<U_N-1) (*sel)++;
    else if(*sel==U_CHAN && (k==KEY_RIGHT||k==KEY_LEFT||k=='\n'||k=='\r'||k==' ')){
        int now=ver_subscription(), to=ver_channel_parse(now>=50?"beta":"stable");
        if(!current_user_admin()) say(VGA_YELLOW,"Only an administrator can change this.");
        else if(ver_set_subscription(to)){ say(VGA_LIGHT_GREEN,"Saved. Check for updates looks there."); }
        else say(VGA_LIGHT_RED,"Could not save that.");
    }
    else if(*sel==U_ARCH && (k=='\n'||k=='\r'||k==' ')){
        /* 0.9.20, Kyan (card, 22 Dec): 64-bit is offered, never forced */
        if(!updpage_can_offer_64()) say(VGA_DARK_GREY,HAVENDOS_ARCH_BITS==64?"This is the 64-bit kernel.":
                                       ver_cpu_has_lm()?"Install the update to switch; going back returns to 32-bit.":
                                       "This processor runs only the 32-bit kernel.");
        else if(!current_user_admin()) say(VGA_YELLOW,"Only an administrator can change this.");
        else if(!updpage_switch_64()) say(VGA_LIGHT_RED,"Could not save that (/boot/arch.inf).");
        else g_msg[0]=0;
    }
    else if(k=='\n'||k=='\r'||k==' ') go=*sel;
    else if(k) return 0;
    if(!looked && k==0 && go<0 && !u.busy && g_page_live){ looked=1; go=U_CHECK; }   /* the first time the page opens */
    if(go==U_CHECK && !u.busy){ looked=1; g_msg[0]=0; updpage_check(); }
    if(go==U_INSTALL && u.done){ machine_reset(); }
    else if(go==U_INSTALL && u.busy) say(VGA_WHITE,"It is working on it. You can go on with something else.");
    else if(go==U_INSTALL){
        if(!current_user_admin()) say(VGA_YELLOW,"Only an administrator can install updates.");
        else if(u.can_install) updpage_run(0);
        else say(VGA_YELLOW,u.checked?"There is nothing to install.":"Check for updates first.");
    }
    if(go==U_BACK){
        if(!current_user_admin()) say(VGA_YELLOW,"Only an administrator can do that.");
        else if(u.can_back) updpage_run(1);
        else say(VGA_YELLOW,"There is no previous version kept.");
    }
    /* v0.9.20.2: it runs behind; what it wants to know is asked here */
    if(g_page_live && k==0 && bg_question(BG_UPDATE)){
        char q[120]; strncpy(q,bg_question(BG_UPDATE),119); q[119]=0;
        bg_answer(BG_UPDATE,confirm(q));
    }
    updpage_get(&u);
    { extern const char *ver_display(void); info(3,"This computer has",ver_display(),VGA_WHITE); }
    put(PX+1,4,u.busy && u.pct<0 && !u.nlog?"Looking for updates...":u.checked?u.status:"Not checked yet.",u.can_install||u.done?VGA_LIGHT_GREEN:VGA_WHITE,VGA_BLACK);
    if(u.checked && !u.busy) put(PX+1,5,u.detail,VGA_DARK_GREY,VGA_BLACK);
    if(u.pct>=0){
        char b[40]; int p=0; b[p++]='<'; b[p++]=' ';
        for(int i=0;i<20;i++) b[p++]=i*5<u.pct?'#':'.';
        b[p++]=' '; utoa_s((uint32_t)u.pct,b+p); strcat(b,"% >");
        info(5,"Progress",b,VGA_WHITE);
    }
    row(7,*sel==U_CHECK,"Check for updates",0,VGA_WHITE);
    { char v[40]; v[0]=0;
      if(u.can_install){ strcpy(v,"HavenDOS "); strncat(v,u.version,24); }
      row(8,*sel==U_INSTALL,u.done?"Restart now":"Install the update",u.done?"ready":u.can_install?v:"nothing new",u.done||u.can_install?VGA_LIGHT_GREEN:VGA_DARK_GREY); }
    row(9,*sel==U_BACK,"Go back to the previous version",u.can_back?"kept":"none kept",VGA_DARK_GREY);
    { char v[40]; strcpy(v,"< "); strcat(v,ver_channel_name(ver_subscription())); strcat(v," >");
      row(10,*sel==U_CHAN,"Which versions",v,VGA_WHITE); }
    row(11,*sel==U_ARCH,updpage_can_offer_64()?"Switch to 64-bit":"Kernel",
        HAVENDOS_ARCH_BITS==64?"64-bit":updpage_can_offer_64()?"32-bit now, 64-bit offered":
        ver_wants_x64()?"64-bit at the next update":"32-bit",
        updpage_can_offer_64()?VGA_LIGHT_CYAN:VGA_DARK_GREY);
    if(u.nlog){
        int room=H-3-14; if(room<1) room=1;
        int first=u.nlog-room; if(first<0) first=0;
        put(PX+1,13,"What the updater did",VGA_LIGHT_GREY,VGA_BLACK);
        for(int i=first,y=14;i<u.nlog && y<H-3;i++,y++){
            uint8_t c; const char *l=updpage_log(i,&c); while(*l==' ') l++;
            if(*l) put(PX+1,y,l,(vga_color_t)c,VGA_BLACK);
        }
    }
    return 1;
}

/* ── About ────────────────────────────────────────────────────────── */
static int page_about(int k, int *sel){
    (void)sel;
    if(k && k!=KEY_UP && k!=KEY_DOWN) return 0;
    const theme_t *th=ui_theme();
    char mem[24]; utoa_s((pmm_total_blocks()*4u)/1024u,mem); { int p=(int)strlen(mem); const char *u=" MB"; while(*u) mem[p++]=*u++; mem[p]=0; }
    /* v0.9.7: the one version string (kernel/verinfo.c) */
    { extern const char *ver_display(void); put(PX+1,3,ver_display(),th->accent,VGA_BLACK); }
    put(PX+1,4,"Written from scratch in C and x86 assembly.",VGA_LIGHT_GREY,VGA_BLACK);
    info(6,"Made by",HAVENDOS_VENDOR,VGA_WHITE);
    info(7,"Kernel",HAVENDOS_ARCH_BITS==64?"x86 64-bit, Multiboot, GRUB 2":"x86 32-bit, Multiboot, GRUB 2",VGA_WHITE);
    info(8,"Memory",mem,VGA_WHITE);
    info(9,"Hostname",cfg_hostname(),VGA_WHITE);
    info(10,"Signed in as",current_username(),VGA_WHITE);
    info(12,"Source and releases","github.com/MGKFN/HavenDOS",VGA_WHITE);
    info(13,"Updates","the Updates page, or `update` in the Terminal",VGA_WHITE);
    info(14,"Everything else","`system`, `help`, `guide`",VGA_WHITE);
    put(PX+1,16,HAVENDOS_EA_LINE1,VGA_YELLOW,VGA_BLACK);
    return 1;
}

/* ── Power ────────────────────────────────────────────────────────────
   What `power lid` and `power key` did, and the battery. */
#include "../include/power.h"
extern int  powermgr_lid(void), powermgr_key(void);
extern void powermgr_set_lid(int), powermgr_set_key(int);
extern void powermgr_request_sleep(const char *why);
static void battery_say(char *o, int cap){
    int pct=power_battery_percent(), min=power_minutes_left();
    if(pct<0){ strcpy(o,"No battery"); return; }
    if(min>=0 && !power_charging()) klog_snprintf(o,(uint32_t)cap,"%d %%, about %d h %02d min left",pct,min/60,min%60);
    else klog_snprintf(o,(uint32_t)cap,"%d %%, %s",pct,power_charging()?"charging":power_on_ac()==1?"plugged in":"on battery");
}
static int page_power(int k, int *sel){
    static const char *const does[3] = { "< Sleep >", "< Turn the screen off >", "< Nothing >" };
    int lid=power_ready()?power_lid_closed():-1;
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<2) (*sel)++;
    else if(k=='\n'||k=='\r'||k==' '||k==KEY_LEFT||k==KEY_RIGHT){
        if(!power_ready()) say(VGA_YELLOW,"This PC's firmware does not let HavenDOS do that.");
        else if(*sel==0 && lid<0) say(VGA_YELLOW,"This PC has no lid.");
        else if(*sel==0){ powermgr_set_lid((powermgr_lid()+(k==KEY_LEFT?2:1))%3); say(VGA_LIGHT_GREEN,"Saved."); }
        else if(*sel==1){ powermgr_set_key(powermgr_key()==0?2:0); say(VGA_LIGHT_GREEN,"Saved."); }
        else if(k!=KEY_LEFT && k!=KEY_RIGHT) powermgr_request_sleep("Settings");
    }
    else if(k) return 0;
    char b[64];
    battery_say(b,sizeof b);
    info(3,"Battery",power_ready()?b:"unknown",VGA_WHITE);
    info(4,"Charger",!power_ready()||power_on_ac()<0?"unknown":power_on_ac()?"connected":"not connected",VGA_WHITE);
    row(6,*sel==0,"When the lid is closed",lid<0?"no lid":does[powermgr_lid()],lid<0?VGA_DARK_GREY:VGA_WHITE);
    row(7,*sel==1,"When the power key is pressed",does[powermgr_key()],VGA_WHITE);
    row(8,*sel==2,"Sleep now",0,VGA_WHITE);
    put(PX+1,10,"A key, the lid or the power key wakes it up.",VGA_DARK_GREY,VGA_BLACK);
    if(!power_ready()) put(PX+1,11,"ACPI is not running: no battery, no lid.",VGA_YELLOW,VGA_BLACK);
    return 1;
}

/* ── Security ─────────────────────────────────────────────────────────
   What is not safe yet, the lock, and who signed in. The waiting after
   wrong passwords and how passwords are kept: shell/login.c. The lock when
   nobody is there: shell/powermgr.c. */
extern int  cfg_lock_after(void);  extern void cfg_set_lock_after(int);
extern int  cfg_lock_saver(void);  extern void cfg_set_lock_saver(int);
extern int  cfg_ring3_apps(void);  extern void cfg_set_ring3_apps(int);
extern int  applib_ring3_count(int *of), userland_ready(void);
extern int  audit_recent(int n, char *who, char *what, char *when);
extern int  cfg_defender(void);
static int g_goto = -1;                 /* a page opens another one */
static const int lock_steps[] = { 0, 60, 120, 300, 600, 1800 };
#define NLOCK ((int)(sizeof lock_steps/sizeof lock_steps[0]))

/* how many of the OTHER accounts anybody could open; the built-in ones that
   the sign-in screen does not offer cannot be */
static int accounts_open(int *with_default, int *with_none){
    int me=get_user_current(), d=0, e=0;
    for(int i=0;i<get_user_count();i++) if(i!=me && !(i<3 && cfg_acct_hidden(i))){ int p=get_user_pwstate(i); if(p==2) d++; else if(!p) e++; }
    if(with_default) *with_default=d;
    if(with_none) *with_none=e;
    return d+e;
}
static int safety_open(void){
    return (get_user_pwstate(get_user_current())!=1) + (accounts_open(0,0)>0) + (cfg_autologin()!=0);
}
/* the password of whoever is signed in, before something they would not
   want a passer-by to do. 1: it is right, or there is none. */
static int ask_who(void){
    char pw[16];
    if(!get_user_pwstate(get_user_current())) return 1;
    if(!ask("Your password:",pw,16,1)) return 0;
    int ok=shell_verify_password(current_username(),pw);
    memset(pw,0,sizeof pw);
    if(!ok) say(VGA_YELLOW,"That is not your password. Nothing changed.");
    return ok;
}
static void change_mine(void){
    char pw[16], pw2[16], old[16]="";
    const char *me=current_username();
    if(get_user_pwstate(get_user_current())){
        if(!ask("Your password now:",old,16,1)) return;
        if(!shell_verify_password(me,old)){ say(VGA_YELLOW,"That is not your password. Nothing changed."); return; }
    }
    if(ask("New password:",pw,16,1) && ask("Again:",pw2,16,1)){
        if(strcmp(pw,pw2)) say(VGA_YELLOW,"The passwords did not match. Nothing changed.");
        else if(passwd_user(me,old,pw)) say(VGA_YELLOW,"Could not change it.");
        else say(pw[0]?VGA_LIGHT_GREEN:VGA_YELLOW,pw[0]?"Password changed.":"You have no password now.");
    }
    memset(pw,0,sizeof pw); memset(pw2,0,sizeof pw2); memset(old,0,sizeof old);
}
static int page_security(int k, int *sel){
    int admin=current_user_admin();
    enum { P_MINE, P_OTHERS, P_AUTO, P_AWAY, P_SAVER, P_RING3, P_DEFEND, P_N };
    int act = k=='\n'||k=='\r'||k==' ', side = k==KEY_LEFT||k==KEY_RIGHT;
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<P_N-1) (*sel)++;
    else if(act || side){
        if(*sel==P_MINE){ if(act) change_mine(); }
        else if(*sel==P_OTHERS){ if(act){ g_goto=S_ACCOUNTS; return 1; } }
        else if(*sel==P_DEFEND){ if(act){ extern void defender_show(int page); defender_show(3); } }   /* v0.9.21.6 */
        else if(!admin) say(VGA_YELLOW,"Only an administrator can change this.");
        else if(*sel==P_AUTO){
            if(cfg_autologin()){ cfg_set_autologin(0); say(VGA_LIGHT_GREEN,"HavenDOS asks who you are at every start."); }
            else if(ask_who()){ cfg_set_autologin(1); cfg_set_autologin_user(current_username());
                                say(VGA_YELLOW,"On: whoever turns this PC on is in your account."); }
            cfg_save();
        }
        else if(*sel==P_AWAY){
            int at=0; for(int i=0;i<NLOCK;i++) if(lock_steps[i]<=cfg_lock_after()) at=i;
            cfg_set_lock_after(lock_steps[(at+(k==KEY_LEFT?NLOCK-1:1))%NLOCK]); cfg_save();
            say(VGA_LIGHT_GREEN,cfg_lock_after()?"Saved. Games and films keep it open.":"Saved. Windows+L locks it now.");
        }
        else if(*sel==P_RING3){
            if(!userland_ready()) say(VGA_YELLOW,"This PC can't do that: ring 3 did not start.");
            else { cfg_set_ring3_apps(!cfg_ring3_apps()); cfg_save();
                   say(VGA_LIGHT_GREEN,cfg_ring3_apps()?"On, for every app you open from now on.":"Off, for every app you open from now on."); }
        }
        else { cfg_set_lock_saver(!cfg_lock_saver()); cfg_save();
               if(cfg_lock_saver() && !cfg_screensaver_timeout()) say(VGA_YELLOW,"Saved, but the screensaver itself is off.");
               else say(VGA_LIGHT_GREEN,"Saved."); }
    }
    else if(k) return 0;

    int ps=get_user_pwstate(get_user_current()), d, e, y=3;
    char b[64];
    put(PX+1,2,"How safe is this PC",VGA_DARK_GREY,VGA_BLACK);
    row(y++,*sel==P_MINE,"Your password",ps==1?"set":ps==2?"the default one: change it":"none: choose one",ps==1?VGA_LIGHT_GREEN:VGA_YELLOW);
    if(!accounts_open(&d,&e)) strcpy(b,"all have a password");
    else if(d && e) klog_snprintf(b,sizeof b,"%d with the default password, %d with none",d,e);
    else klog_snprintf(b,sizeof b,d?"%d with the default password":"%d without a password",d?d:e);
    row(y++,*sel==P_OTHERS,"Other accounts",b,d||e?VGA_YELLOW:VGA_LIGHT_GREEN);
    row(y++,*sel==P_AUTO,"Sign in by itself",cfg_autologin()?"on":"off",cfg_autologin()?VGA_YELLOW:VGA_WHITE);
    put(PX+1,++y-1,"Lock",VGA_DARK_GREY,VGA_BLACK);
    { int s=cfg_lock_after();
      if(!s) strcpy(b,"< Never >"); else klog_snprintf(b,sizeof b,"< After %d min >",(s+59)/60);
      row(y++,*sel==P_AWAY,"Lock when I am away",b,VGA_WHITE); }
    row(y++,*sel==P_SAVER,"Password after the screensaver",cfg_lock_saver()?"on":"off",VGA_WHITE);
    /* Kyan, 27 Dec 2026: ring 3 in the normal release, "Off, with a Settings switch" */
    put(PX+1,++y-1,"Apps that crash or hang can't take HavenDOS with them",VGA_DARK_GREY,VGA_BLACK);
    row(y++,*sel==P_RING3,"Run apps in ring 3",cfg_ring3_apps()?"on":"off",VGA_WHITE);
    { int of, n=applib_ring3_count(&of);
      klog_snprintf(b,sizeof b,"%d of %d",userland_ready()?n:0,of);
      info(y++,"Apps in ring 3 now",b,VGA_WHITE); }
    put(PX+1,++y-1,"Against viruses and other malware",VGA_DARK_GREY,VGA_BLACK);
    { int on=cfg_defender()&7;
      row(y++,*sel==P_DEFEND,"HavenDefender",on==7?"on":on?"partly on":"off",on==7?VGA_LIGHT_GREEN:VGA_YELLOW); }
    { char who[16], what[40], when[20], l[84];
      int room=(g_px?(g_ph-12-g_top)/g_rh+2:H-3)-(y+1), n=0; if(room>8) room=8;
      for(;n<room && audit_recent(n,who,what,when);n++){
          if(!n) put(PX+1,y++,"Last sign-ins. After five wrong passwords there is a wait",VGA_DARK_GREY,VGA_BLACK);
          int bad=strstr(what,"FAILED")!=0;
          klog_snprintf(l,sizeof l,"%s%s",who,bad?": wrong password":!strcmp(what,"auto-login")?", by itself":"");
          info(y++,l,when,bad?VGA_YELLOW:VGA_WHITE);
      } }
    return 1;
}

/* ── Reset ────────────────────────────────────────────────────────────
   Kyan, 25 Dec 2026: "an HavenOS reset function in settings should be
   nice". shell/sysreset.c does it, at the next start. */
#include "../include/sysreset.h"
static const struct { const char *name, *sub, *icon, *ask, *ask1; } g_resets[3] = {
    { "Reset the settings", "The look, sound, desktop and power. Everything else stays.", "settings",
      "The look, the sound, the desktop, power and startup go back to how they were on the first day.\n"
      "Your apps, networks, accounts and files stay.\n\nThe PC restarts now. Save your work in other apps first.",
      "Reset the settings and restart now?" },
    { "Reset HavenDOS, keep my files", "Settings, apps, networks go. Accounts and files stay.", "_history",
      "The settings go back to the first day. Apps from the App Library, saved Wi-Fi networks and paired Bluetooth devices are removed.\n"
      "Accounts, your files and what your apps saved stay.\n\nThe PC restarts now. Save your work in other apps first.",
      "Remove apps and settings, and restart now?" },
    { "Remove everything", "Accounts, files, apps, settings. For a PC you give away.", "trash",
      "Every account, every file on the HavenDOS disk, every app and setting is removed. This cannot be undone.\n"
      "HavenDOS stays, and starts with its first-time setup. Other systems on this PC and USB sticks are not touched.",
      "Remove EVERY account, file and app?" },
};
static void px_again(void);
static void reset_go(int kind){
    const char *no=sysreset_refuse();
    if(no){ say(VGA_YELLOW,no); return; }
    if(g_px){
        /* Enter alone is "Cancel" */
        static const char *const b[] = { "Cancel", "Go on" };
        px_again();
        if(pxui_dialog(g_resets[kind-1].name,g_resets[kind-1].ask,b,2)!=1) return;
    } else if(!confirm(g_resets[kind-1].ask1)) return;
    if(!ask_who()) return;
    if(kind==RESET_ALL){
        char w[12];
        if(!ask("Type RESET to remove everything:",w,12,0)) return;
        if(strcmp(w,"RESET")&&strcmp(w,"reset")){ say(VGA_YELLOW,"Nothing was changed."); return; }
    }
    if((no=sysreset_request(kind))){ say(VGA_LIGHT_RED,no); return; }
    machine_reset();
}
static int page_reset(int k, int *sel){
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<2) (*sel)++;
    else if(k=='\n'||k=='\r'||k==' ') reset_go(*sel+1);
    else if(k) return 0;
    cards_begin(3);
    for(int i=0;i<3;i++) card(3+i*2+(g_px?0:i),*sel==i,g_resets[i].icon,g_resets[i].name,g_resets[i].sub,0,VGA_WHITE);
    int y=g_px?9:12;
    const char *no=sysreset_refuse();
    if(no) put(PX+1,y++,no,VGA_YELLOW,VGA_BLACK);
    put(PX+1,y++,"It asks for your password, then restarts to do it.",VGA_DARK_GREY,VGA_BLACK);
    put(PX+1,y++,"To undo an update, see Updates: Go back.",VGA_DARK_GREY,VGA_BLACK);
    put(PX+1,y,"A recovery program may still find parts of removed files.",VGA_DARK_GREY,VGA_BLACK);
    return 1;
}

/* ── a category's overview ────────────────────────────────────────── */
static const char *const sect_icon[S_N] = {
    "_desktop", "music", "power", "_start", "shell", "neofetch",
    "themes", "wallpapers", "screensvr",
    "net", "pci", "net",
    "users", "_lock",
    "updates", "_history"
};
static const char *const sect_sub[S_ALL] = {
    "Size, screen, performance", "Volume, output, sounds", "Battery, lid, power key, sleep", "Boot and the name of this PC",
    "Prompt and colours", "This HavenDOS",
    "Dark or light, theme, wallpaper, night light", "Icons and favourites", "When nobody touches the computer",
    "Networks and passwords", "Mice, keyboards and headphones", "Address, DHCP, DNS",
    "People who use this computer", "Passwords, locking, who signed in",
    "New versions of HavenDOS", "Start again, with or without your files",
    "The screen, sound, power and how it starts", "How HavenDOS looks", "Wi-Fi, Bluetooth and cables",
    "Who can use this PC", "Keep it new, or start again"
};
/* what a page is set to, in a few words; empty: nothing worth saying */
static vga_color_t sect_now(int s, char *o, int cap){
    uint32_t n=(uint32_t)cap; o[0]=0;
    switch(s){
    case S_DISPLAY: klog_snprintf(o,n,"%d x %d, %d %%",vga_screen_w(),vga_screen_h(),vga_ui_scale()); break;
    case S_SOUND:   if(!snd_ready()) strcpy(o,"No sound card"); else if(snd_muted()) strcpy(o,"Muted"); else klog_snprintf(o,n,"%d %%",snd_volume()); break;
    case S_POWER:   if(power_ready() && power_battery_percent()>=0) klog_snprintf(o,n,"%d %%%s",power_battery_percent(),power_charging()?", charging":""); break;
    case S_STARTUP: klog_snprintf(o,n,"%s",cfg_hostname()); break;
    case S_ABOUT:   klog_snprintf(o,n,"%s",HAVENDOS_VER); break;
    case S_APPEAR:  klog_snprintf(o,n,"%s",ui_theme_name(ui_current_theme())); break;
    case S_SAVER:   if(cfg_screensaver_timeout()) klog_snprintf(o,n,"After %d min",(cfg_screensaver_timeout()+59)/60); else strcpy(o,"Never"); break;
    case S_WIFI:    if(!wlan_present()) strcpy(o,"No adapter"); else klog_snprintf(o,n,"%s",wlan_connected()?wlan_ssid():"Not connected"); break;
    case S_BT:      if(!bt_seen()) strcpy(o,"No adapter"); else if(!bt_up()) strcpy(o,"Not on"); else klog_snprintf(o,n,"%d connected",bthost_connected_count()); break;
    case S_NETWORK: if(netdev_count()<=0) strcpy(o,"No adapter"); else if(net_config_source()==NET_CFG_FALLBACK) strcpy(o,"No address yet"); else ip_s(net_get_ip(),o); break;
    case S_ACCOUNTS: klog_snprintf(o,n,"%s",current_username()); break;
    case S_SECURITY: { int c=safety_open(); if(!c) strcpy(o,"Looks good"); else klog_snprintf(o,n,c==1?"%d thing to look at":"%d things to look at",c);
                       return c?VGA_YELLOW:VGA_LIGHT_GREEN; }
    case S_UPDATES: { updpage_t u; updpage_get(&u);
                      if(u.done) strcpy(o,"Restart to finish"); else if(u.can_install) klog_snprintf(o,n,"%s is ready",u.version);
                      else strcpy(o,u.checked?"Up to date":"Not checked yet");
                      if(u.done||u.can_install) return VGA_LIGHT_GREEN; } break;
    }
    return VGA_DARK_GREY;
}
static int page_overview(int c, int k, int *sel){
    int n=cat_first[c+1]-cat_first[c];
    if(k==KEY_UP && *sel>0) (*sel)--;
    else if(k==KEY_DOWN && *sel<n-1) (*sel)++;
    else if(k=='\n'||k=='\r'||k==' '||k==KEY_RIGHT){ g_goto=cat_first[c]+*sel; return 1; }
    else if(k) return 0;
    cards_begin(n);
    for(int i=0;i<n;i++){
        char v[64]; int s=cat_first[c]+i;
        vga_color_t col=sect_now(s,v,40);
        card(2+i,*sel==i,sect_icon[s],sect_names[s],sect_sub[s],v,col);
    }
    return 1;
}

/* ── v0.9.19: the pixel renderer ──────────────────────────────────── */
static se_t g_shown[SE_MAX];        /* the last page drawn: a prompt draws over it */
static int  g_nshown, g_sect_px, g_focus_px, g_hover = -1;

static uint32_t vga_std_rgb(int i){
    static const uint32_t v[16] = { 0x000000,0x0000AA,0x00AA00,0x00AAAA,0xAA0000,0xAA00AA,0xAA5500,0xAAAAAA,
                                    0x555555,0x5555FF,0x55FF55,0x55FFFF,0xFF5555,0xFF55FF,0xFFFF55,0xFFFFFF };
    return v[i & 15];
}
static uint32_t th_rgb(const theme_t *t, int i){ return t->pal ? t->pal[i & 15] : vga_std_rgb(i); }

/* a value's colour on the page, from the VGA colour the page asked for */
static uint32_t val_rgb(int col, const pxui_theme_t *t){
    switch(col){
    case VGA_YELLOW: case VGA_BROWN:            return 0xE0A030u;
    case VGA_LIGHT_GREEN: case VGA_GREEN:       return 0x34C759u;
    case VGA_LIGHT_RED: case VGA_RED:           return 0xFF453Au;
    case VGA_DARK_GREY:                         return t->muted;
    case VGA_LIGHT_CYAN: case VGA_CYAN:         return t->accent;
    default:                                    return t->muted;
    }
}
static int is_onoff(const char *v){
    return !strcmp(v,"on")||!strcmp(v,"off")||!strcmp(v,"On")||!strcmp(v,"Off");
}
static void sw_draw(int x, int y, int on, uint32_t under, const pxui_theme_t *t){
    int h = g_fp + 6, w = h * 2 - 4;
    uint32_t track = on ? 0x34C759u : t->raised;
    px_round(x, y, w, h, h / 2, track, under);
    int k = h - 6;
    px_round(on ? x + w - k - 3 : x + 3, y + 3, k, k, k / 2, 0xffffffu, track);
}
/* label text with columns: runs of 2+ spaces start a new column at its
   character position; [x] [ ] [*] become checkboxes */
static void cols_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int maxw, const pxui_theme_t *t){
    int i = 0, n = (int)strlen(s);
    while(i < n){
        while(i < n && s[i] == ' ') i++;
        if(i >= n) break;
        int st = i; char seg[84]; int k = 0;
        while(i < n && k < 83 && !(s[i] == ' ' && (i + 1 >= n || s[i+1] == ' '))) seg[k++] = s[i++];
        seg[k] = 0;
        int sx = x + st * g_cw;
        if(sx - x >= maxw) break;
        if(k == 3 && seg[0] == '[' && seg[2] == ']'){
            int bs = g_fp + 2, by = y + (px_text_h(g_fp,0) - bs) / 2;
            int on = seg[1] != ' ';
            uint32_t c = seg[1] == '*' ? 0xFFB300u : t->accent;
            px_round(sx, by, bs, bs, bs / 4, on ? c : t->border, bg);
            if(!on) px_round(sx + 1, by + 1, bs - 2, bs - 2, bs / 4, bg, t->border);
            else {
                px_line(sx + bs/4, by + bs/2, sx + bs*5/12, by + bs*3/4 - 1, 2, 0xffffffu, c);
                px_line(sx + bs*5/12, by + bs*3/4 - 1, sx + bs*3/4, by + bs/4, 2, 0xffffffu, c);
            }
            continue;
        }
        px_text(sx, y, seg, g_fp, 0, fg, bg, maxw - (sx - x));
    }
}
static int has_cols(const char *s){ for(; *s; s++) if(s[0]==' ' && s[1]==' ' && s[2] && s[2]!=' ') return 1; return 0; }

/* the theme preview: a little desktop in its colours */
static void preview_px(int n, int x, int y, int w, int h, uint32_t under){
    const theme_t *t = ui_theme_get(n);
    uint32_t top = t->grad_top ? t->grad_top : th_rgb(t, t->desk_bg), bot = t->grad_bot ? t->grad_bot : top;
    int r = g_fp / 2;
    px_round(x, y, w, h, r, top, under);
    for(int yy = y + r; yy < y + h - r; yy++){
        uint32_t f = (uint32_t)(yy - y) * 255u / (uint32_t)h;
        uint32_t c = ((((top>>16)&255)*(255-f) + ((bot>>16)&255)*f)/255)<<16 | ((((top>>8)&255)*(255-f) + ((bot>>8)&255)*f)/255)<<8 | (((top&255)*(255-f) + (bot&255)*f)/255);
        px_fill(x, yy, w, 1, c);
    }
    int bh = h / 9; if(bh < 8) bh = 8;
    px_fill(x + r, y + h - bh, w - 2 * r, bh, th_rgb(t, t->bar_bg));
    int wx = x + w / 6, wy = y + h / 6, ww = w * 3 / 5, wh = h / 2;
    px_round(wx, wy, ww, wh, r / 2, th_rgb(t, t->win_bg), top);
    px_fill(wx, wy, ww, bh, th_rgb(t, t->title_bg));
    px_text(wx + 6, wy + (bh - px_text_h(g_fp - 3, 0)) / 2, t->name, g_fp - 3, 0, th_rgb(t, t->title_fg), th_rgb(t, t->title_bg), ww - 12);
    for(int i = 0; i < 3; i++) px_fill(wx + 8, wy + bh + 8 + i * (bh / 2 + 3), ww / 2 - i * ww / 8, bh / 4 + 1, th_rgb(t, t->win_fg));
    px_round(x + r + 4, y + h - bh + 2, bh - 4, bh - 4, 2, th_rgb(t, t->accent), th_rgb(t, t->bar_bg));
}

/* where things were drawn, for the clicks */
typedef struct { prect_t r; int kind, idx; } shit_t;
static shit_t g_hits_s[SE_MAX + 24];
static int g_nh;
static void hit_add(prect_t r, int kind, int idx){ if(g_nh < SE_MAX + 24){ g_hits_s[g_nh].r = r; g_hits_s[g_nh].kind = kind; g_hits_s[g_nh].idx = idx; g_nh++; } }

typedef struct { int key; const char *label; } sbtn_t;
static int page_buttons(int s, sbtn_t *b){
    int n = 0;
    switch(s){
    case S_DESKTOP:  b[n].key='d'; b[n++].label="Desktop icon"; b[n].key='f'; b[n++].label="Favourite"; break;
    case S_ACCOUNTS: b[n].key='p'; b[n++].label="Password"; b[n].key='a'; b[n++].label="Admin"; b[n].key='l'; b[n++].label="Auto sign-in";
                     b[n].key='h'; b[n++].label="Hide"; b[n].key='d'; b[n++].label="Delete"; break;
    case S_WIFI:     b[n].key='d'; b[n++].label="Forget network"; break;
    case S_BT:       b[n].key='d'; b[n++].label="Forget device"; break;
    }
    return n;
}

/* v0.9.21.3: a page longer than the window scrolls: with the chosen row, the
   wheel, or the bar at the right. Rows below the edge could not be seen before. */
static int g_scr_max, g_scr_shown, g_scr_follow, g_scr_sect = -1;
static prect_t g_scr_bar;
static void scroll_px(const se_t *L, int nl, int sect, int focus){
    int end = 0, sel = -1, first = -1, last = -1, room = g_ph - 8 - g_top;
    sbtn_t b[8];
    if(focus && page_buttons(sect, b)) room -= g_rh + 6;
    if(sect != g_scr_sect){ g_scr = 0; g_scr_follow = 1; g_scr_sect = sect; }
    for(int i = 0; i < nl; i++){
        if(L[i].kind == SE_CARD || L[i].kind == SE_PREVIEW) continue;      /* those fit by themselves */
        int y = (L[i].y - 2) * g_rh;
        if(y + g_rh > end) end = y + g_rh;
        if(L[i].kind != SE_ROW) continue;
        if(first < 0 || y < first) first = y;
        if(y > last) last = y;
        if(L[i].sel) sel = y;
    }
    g_scr_shown = room; g_scr_max = end > room ? end - room : 0;
    if(g_scr_follow && focus && sel >= 0){
        if(sel == first) g_scr = 0;                                         /* with what is above it */
        else if(sel - g_rh < g_scr) g_scr = sel - g_rh;                     /* with its heading */
        if(sel == last) g_scr = g_scr_max;                                  /* with what is below it */
        else if(sel + g_rh > g_scr + room) g_scr = sel + g_rh - room;
    }
    g_scr_follow = 0;
    if(g_scr > g_scr_max) g_scr = g_scr_max;
    if(g_scr < 0) g_scr = 0;
}
/* a click on what is under the title is not a click on the row there */
static void hit_row(prect_t r, int idx){
    if(r.y < g_top && g_scr){ r.h -= g_top - r.y; r.y = g_top; }
    if(r.h > 0) hit_add(r, 2, idx);
}

static void render_px(const se_t *L, int nl, int sect, int focus, const char *status){
    if(!pxui_begin()) return;
    scroll_px(L, nl, sect, focus);
    const pxui_theme_t *t = pxui_theme();
    int dark = ((t->bg >> 16 & 255) * 3 + (t->bg >> 8 & 255) * 6 + (t->bg & 255)) / 10 < 128;
    uint32_t side = dark ? (t->bg & 0xfefefe) / 2 + 0x0a0a0a : t->panel;
    uint32_t card = t->panel, sep = t->border;
    g_nh = 0;
    px_fill(0, 0, g_pw, g_ph, t->bg);
    /* the sidebar */
    px_fill(0, 0, g_sb, g_ph, side);
    px_fill(g_sb - 1, 0, 1, g_ph, sep);
    int sy = 16, ih = g_fp * 2 + 8, isz = px_icon_size(g_fp + 10), open = cat_of(sect);
    px_text(16, sy, "Settings", g_fp + 6, 1, t->text, side, g_sb - 24);
    sy += g_fp * 2 + 16;
    /* the categories, and the pages of the one that is open: at most 11 */
    { int room = (g_ph - sy - 8) / 11 - 2; if(room < ih) ih = room < g_fp + 8 ? g_fp + 8 : room; }
    if(isz > ih - 2) isz = px_icon_size(ih - 2);
    for(int s = S_N; sy + ih < g_ph; sy += ih + 2){
        int cat = s >= S_N, in = cat ? 0 : 12;
        prect_t r = { 8 + in, sy, g_sb - 16 - in, ih };
        uint32_t b = side, fg = t->text;
        if(s == sect){
            b = focus ? t->raised : t->accent; fg = focus ? t->text : t->on_accent;
            px_round(r.x, r.y, r.w, r.h, g_fp / 2, b, side);
        }
        else if(g_hover == 1000 + s) { b = dark ? side + 0x0c0c0c : t->raised; px_round(r.x, r.y, r.w, r.h, g_fp / 2, b, side); }
        int ty = r.y + (ih - px_text_h(g_fp, 0)) / 2;
        if(cat){
            int ax = r.x + 9, ay = r.y + ih / 2; uint32_t c = s == sect ? fg : t->muted;
            if(cat_of(s) == open){ px_line(ax - 2, ay - 2, ax + 2, ay + 2, 2, c, b); px_line(ax + 2, ay + 2, ax + 6, ay - 2, 2, c, b); }
            else { px_line(ax, ay - 4, ax + 4, ay, 2, c, b); px_line(ax + 4, ay, ax, ay + 4, 2, c, b); }
            px_text(r.x + 22, ty, sect_names[s], g_fp, 1, fg, b, r.w - 26);
        } else {
            px_icon(r.x + 8, r.y + (ih - isz) / 2, wm_icon_find(sect_icon[s]), isz, b);
            px_text(r.x + 16 + isz, ty, sect_names[s], g_fp, s == sect, fg, b, r.w - isz - 20);
        }
        hit_add(r, 1, s);
        int c = cat_of(s);
        if(cat && c == open) s = cat_first[c];
        else if(!cat && s + 1 < cat_first[c + 1]) s++;
        else if(c + 1 < C_N) s = S_N + c + 1;
        else break;
    }
    /* the page: cards of rows */
    int full = g_pgw, narrow = g_pgw * 56 / 100;
    int ri = 0, hl = -1;
    for(int i = 0; i < nl; i++){
        const se_t *e = &L[i];
        if(e->kind == SE_TEXT){
            int y = py(e->y);
            if(y <= g_top - g_rh) continue;
            uint32_t c = e->col == VGA_DARK_GREY ? t->muted : e->col == VGA_YELLOW ? 0xE0A030u :
                         e->col == VGA_LIGHT_GREEN ? 0x34C759u : e->col == VGA_LIGHT_RED ? 0xFF453Au : t->text;
            int heading = e->col == VGA_DARK_GREY && i + 1 < nl && (L[i+1].kind == SE_ROW || L[i+1].kind == SE_INFO) && L[i+1].y == e->y + 1;
            int x = g_px0 + (e->x - 1) * g_cw;
            /* v0.9.19.5: a heading with columns stands over the rows' columns */
            if(heading && has_cols(e->a)) cols_text(g_px0 + 16, y + g_rh - px_text_h(g_fp, 0) - 6, e->a, t->muted, t->bg, full - 16, t);
            else if(heading) px_text(g_px0 + 6, y + g_rh - px_text_h(g_fp - 1, 1) - 6, e->a, g_fp - 1, 1, t->muted, t->bg, full);
            else if(has_cols(e->a)) cols_text(x, y + (g_rh - px_text_h(g_fp,0)) / 2, e->a, c, t->bg, full - (x - g_px0), t);
            else px_text(x, y + (g_rh - px_text_h(g_fp - 1, 0)) / 2, e->a, g_fp - 1, 0, c, t->bg, full - (x - g_px0));
            continue;
        }
        if(e->kind == SE_PREVIEW){
            int pw = full - narrow - 24, ph = pw * 5 / 8;
            int n = (e->a[0] - '0') * 10 + (e->a[1] - '0');
            preview_px(n, g_px0 + narrow + 24, py(e->y) + 8, pw, ph, t->bg);
            continue;
        }
        if(e->kind == SE_CARD){
            int ch = e->x - 8, two = ch >= g_fp * 2 + 16, on = e->sel && focus;
            prect_t r = { g_px0, CARDS_TOP + e->idx * e->x, full, ch };
            uint32_t b = on ? t->accent : g_hover == e->idx ? (dark ? card + 0x0a0a0a : t->raised) : card;
            uint32_t fg = on ? t->on_accent : t->text, mu = on ? t->on_accent : t->muted;
            int is = px_icon_size(two ? ch - 14 : g_fp + 8), x = r.x + 12, tx = x + is + 12, th = px_text_h(g_fp, 0);
            px_round(r.x, r.y, r.w, r.h, g_fp / 2 + 2, b, t->bg);
            if(e->icon) px_icon(x, r.y + (ch - is) / 2, wm_icon_find(e->icon), is, b); else tx = x + 6;
            int vw = e->b[0] ? px_text_w(e->b, g_fp, 0) : 0, vm = full / 3; if(vw > vm) vw = vm;
            int ax = r.x + r.w - 20, ay = r.y + ch / 2, room = ax - 14 - vw - tx - 12;
            px_line(ax, ay - 5, ax + 5, ay, 2, mu, b); px_line(ax + 5, ay, ax, ay + 5, 2, mu, b);
            if(vw) px_text(ax - 14 - vw, r.y + (ch - th) / 2, e->b, g_fp, 0, on ? t->on_accent : val_rgb(e->col, t), b, vm);
            if(two && e->sub){
                int h2 = px_text_h(g_fp - 1, 0), y = r.y + (ch - th - h2 - 3) / 2;
                px_text(tx, y, e->a, g_fp, 1, fg, b, room);
                px_text(tx, y + th + 3, e->sub, g_fp - 1, 0, mu, b, room);
            } else px_text(tx, r.y + (ch - th) / 2, e->a, g_fp, 1, fg, b, room);
            hit_add(r, 2, e->idx);
            continue;
        }
        /* a card: this row and the ones straight under it */
        int j = i;
        while(j + 1 < nl && (L[j+1].kind == SE_ROW || L[j+1].kind == SE_INFO) && L[j+1].y == L[j].y + 1) j++;
        int cw = L[i].x < PW ? narrow : full;
        int y0 = py(L[i].y), ch = (j - i + 1) * g_rh;
        px_round(g_px0, y0, cw, ch, g_fp / 2 + 2, card, t->bg);
        for(int k = i; k <= j; k++){
            const se_t *r = &L[k];
            int y = py(r->y);
            if(r->kind == SE_ROW && y <= g_top - g_rh){ if(r->sel) hl = ri; ri++; continue; }
            prect_t rr = { g_px0, y, cw, g_rh };
            uint32_t b = card, fg = t->text, vc = val_rgb(r->col, t);
            int on_sel = r->kind == SE_ROW && r->sel && focus;
            if(r->kind == SE_ROW){
                if(on_sel){ b = t->accent; fg = t->on_accent; vc = t->on_accent; }
                else if(g_hover == r->idx) b = dark ? card + 0x0a0a0a : t->raised;
                if(b != card) px_round(rr.x + 3, rr.y + 2, rr.w - 6, rr.h - 4, g_fp / 2, b, card);
                hit_row(rr, r->idx);
                if(r->sel) hl = ri;
                ri++;
            }
            if(k > i) px_fill(g_px0 + 14, y, cw - 28, 1, sep);
            int ty = y + (g_rh - px_text_h(g_fp, 0)) / 2;
            int lx = g_px0 + 16, vw = 0;
            /* the value: a switch, a slider, chevrons or text, on the right */
            if(r->b[0]){
                const char *v = r->b;
                if(is_onoff(v)){
                    int h = g_fp + 6, w = h * 2 - 4; vw = w;
                    sw_draw(g_px0 + cw - 16 - w, y + (g_rh - h) / 2, v[1] == 'n', b, t);
                } else if(v[0] == '<' && v[1] == ' ' && (strchr(v, '#') || strchr(v, '.')) && strchr(v, '%')){
                    int filled = 0, tot = 0; for(const char *c = v; *c; c++){ if(*c == '#'){ filled++; tot++; } else if(*c == '.' ) tot++; }
                    const char *pc = v; while(*pc && !(*pc >= '0' && *pc <= '9')) pc++;
                    char pct[8]; int q = 0; while(*pc && *pc != ' ' && q < 7) pct[q++] = *pc++; pct[q] = 0;
                    int sw = cw / 3, sh = 6, sx = g_px0 + cw - 16 - sw - px_text_w("100%", g_fp, 0) - 12, syy = y + g_rh / 2 - sh / 2;
                    px_round(sx, syy, sw, sh, 3, on_sel ? t->on_accent : t->raised, b);
                    int fw = tot ? sw * filled / tot : 0;
                    if(fw > 0) px_round(sx, syy, fw, sh, 3, r->col == VGA_DARK_GREY ? t->muted : (on_sel ? 0xffffffu : t->accent), on_sel ? t->on_accent : t->raised);
                    px_round(sx + fw - 7, y + g_rh / 2 - 8, 16, 16, 8, 0xffffffu, b);
                    px_text(g_px0 + cw - 16 - px_text_w(pct, g_fp, 0), ty, pct, g_fp, 0, vc, b, 0);
                    vw = cw - (sx - g_px0) + 8;
                } else {
                    char tv[64]; int q = 0;
                    if(v[0] == '<' && v[1] == ' '){ v += 2; }
                    while(*v && q < 63) tv[q++] = *v++;
                    tv[q] = 0;
                    int ch2 = q >= 2 && tv[q-1] == '>' && tv[q-2] == ' ';
                    if(ch2) tv[q-2] = 0;
                    int tw = px_text_w(tv, g_fp, 0);
                    int maxv = cw / 2;
                    if(tw > maxv) tw = maxv;
                    int vx = g_px0 + cw - 16 - tw - (ch2 ? 18 : 0);
                    if(ch2){
                        int ax = g_px0 + cw - 22, ay = y + g_rh / 2;
                        px_line(ax, ay - 5, ax + 5, ay, 2, vc, b); px_line(ax + 5, ay, ax, ay + 5, 2, vc, b);
                        px_line(vx - 10, ay - 5, vx - 15, ay, 2, vc, b); px_line(vx - 15, ay, vx - 10, ay + 5, 2, vc, b);
                    }
                    px_text(vx, ty, tv, g_fp, 0, vc, b, maxv);
                    vw = tw + (ch2 ? 40 : 0);
                }
            }
            /* the label: a theme's '*' is a dot, a '*' account is "you" */
            const char *lab = r->a;
            if((lab[0] == '*' || lab[0] == ' ') && lab[1] == ' ' && !has_cols(lab + 2)){
                if(lab[0] == '*') px_round(lx, y + g_rh / 2 - 4, 8, 8, 4, on_sel ? t->on_accent : 0x34C759u, b);
                lx += 16; lab += 2;
            }
            if(has_cols(lab)) cols_text(lx, ty, lab, fg, b, cw - 32 - vw, t);
            else px_text(lx, ty, lab, g_fp, 0, fg, b, cw - 40 - vw);
        }
        i = j;
    }
    (void)hl;
    if(g_scr) px_fill(g_sb, 0, g_pw - g_sb, g_top, t->bg);                  /* the title stays */
    /* the page's title, after its category's, which is a way back to it */
    {
        int x = g_px0, tp = g_fp + 10;
        const char *m = status && status[0] ? status : g_msg;       /* it comes at the right of this line */
        int free = g_pgw - (m[0] ? px_text_w(m, g_fp, 0) + 56 : 0);
        if(sect < S_N){
            const char *c = sect_names[S_N + open];
            int w = px_text_w(c, tp, 0);
            if(w + 24 + px_text_w(sect_names[sect], tp, 1) <= free){
                prect_t r = { x, 14, w, tp + 14 };
                px_text(x, 20, c, tp, 0, g_hover == 1000 + S_N + open ? t->text : t->muted, t->bg, 0);
                hit_add(r, 1, S_N + open);
                x += w + 9;
                int ay = 20 + px_text_h(tp, 0) / 2;
                px_line(x, ay - 5, x + 5, ay, 2, t->muted, t->bg); px_line(x + 5, ay, x, ay + 5, 2, t->muted, t->bg);
                x += 15;
            }
        }
        px_text(x, 20, sect_names[sect], tp, 1, t->text, t->bg, g_pgw - (x - g_px0));
    }
    px_text(g_px0, 20 + g_fp + 16, sect_sub[sect], g_fp - 1, 0, t->muted, t->bg, g_pgw);
    if(g_scr_max){
        int th = g_scr_shown * g_scr_shown / (g_scr_shown + g_scr_max);
        g_scr_bar = (prect_t){ g_pw - 18, g_top, 14, g_scr_shown };
        px_round(g_pw - 14, g_top + (g_scr_shown - th) * g_scr / g_scr_max, 6, th, 3, sep, t->bg);
    }
    /* the message, the page's buttons */
    {
        const char *m = status && status[0] ? status : g_msg;
        int by = g_ph - g_rh - 10;
        sbtn_t bt[8]; int nb = focus ? page_buttons(sect, bt) : 0;
        int bx = g_px0;
        for(int i = 0; i < nb; i++){
            int w = px_text_w(bt[i].label, g_fp, 0) + 28;
            prect_t r = { bx, by, w, g_rh - 8 };
            uint32_t b = g_hover == 2000 + i ? t->accent : t->raised, fg = g_hover == 2000 + i ? t->on_accent : t->text;
            px_round(r.x, r.y, r.w, r.h, r.h / 2, b, t->bg);
            px_text(r.x + 14, r.y + (r.h - px_text_h(g_fp, 0)) / 2, bt[i].label, g_fp, 0, fg, b, 0);
            hit_add(r, 3, bt[i].key);
            bx += w + 10;
        }
        if(m && m[0]){
            uint32_t c = status && status[0] ? t->text : val_rgb(g_msg_col == VGA_WHITE ? VGA_DARK_GREY : g_msg_col, t);
            /* v0.9.19.3: top right, beside the page's title -- at the
               bottom it covered the last row (Night light) on a page
               that reaches the bottom of the window */
            int mw = px_text_w(m, g_fp, 0) + 44; if(mw > g_pgw * 6 / 10) mw = g_pgw * 6 / 10;
            int my = 12, mx = g_px0 + g_pgw - mw;
            uint32_t pb = dark ? 0x2a2e36u : 0xe8e8eeu;
            px_round(mx, my, mw, g_rh - 10, (g_rh - 10) / 2, pb, t->bg);
            px_round(mx + 12, my + (g_rh - 10) / 2 - 4, 8, 8, 4, status && status[0] ? t->accent : c, pb);
            px_text(mx + 26, my + (g_rh - 10 - px_text_h(g_fp, 0)) / 2, m, g_fp, 0, t->text, pb, mw - 34);
        }
    }
    pxui_present();
    pxui_end();
}
static void keep_shown(int sect, int focus){
    memcpy(g_shown, g_se, sizeof(se_t) * (size_t)g_nse); g_nshown = g_nse;
    g_sect_px = sect; g_focus_px = focus;
}
static void px_again(void){ render_px(g_shown, g_nshown, g_sect_px, g_focus_px, 0); }
static int px_confirm(const char *q){
    render_px(g_shown, g_nshown, g_sect_px, g_focus_px, 0);
    static const char *const b[] = { "Yes", "No" };
    return pxui_dialog("Settings", q, b, 2) == 0;
}
/* one line of input in a box over the page; Ctrl+V pastes */
static int px_ask(const char *prompt, char *buf, int max, int secret){
    int n = 0; buf[0] = 0;
    pxui_in_t in; memset(&in, 0, sizeof in);
    int ok = -1;
    while(ok < 0){
        render_px(g_shown, g_nshown, g_sect_px, g_focus_px, 0);
        if(!pxui_begin()) return 0;
        const pxui_theme_t *t = pxui_theme();
        int w = g_pgw * 3 / 4; if(w < 360) w = 360; if(w > g_pw - 20) w = g_pw - 20;
        int h = g_rh * 4 + 20, x = (g_pw - w) / 2, y = (g_ph - h) / 2;
        px_round(x - 1, y - 1, w + 2, h + 2, g_fp, t->border, t->bg);
        px_round(x, y, w, h, g_fp, t->raised, t->border);
        px_text(x + 20, y + 16, prompt, g_fp + 1, 1, t->text, t->raised, w - 40);
        prect_t f = { x + 20, y + 16 + g_rh, w - 40, g_rh };
        px_round(f.x, f.y, f.w, f.h, g_fp / 2, t->accent, t->raised);
        px_round(f.x + 2, f.y + 2, f.w - 4, f.h - 4, g_fp / 2 - 1, t->field, t->accent);
        char shown[80]; int k = 0;
        for(int i = (n > 60 ? n - 60 : 0); i < n && k < 79; i++) shown[k++] = secret ? '*' : buf[i];
        shown[k] = 0;
        int tw = px_text(f.x + 12, f.y + (f.h - px_text_h(g_fp, 0)) / 2, shown, g_fp, 0, t->text, t->field, f.w - 24);
        px_fill(f.x + 13 + tw, f.y + 8, 2, f.h - 16, t->accent);
        prect_t bo = { x + w - 20 - 110, y + h - g_rh - 10, 110, g_rh - 6 }, bc = { bo.x - 120, bo.y, 110, g_rh - 6 };
        if(pxui_button(bo, "OK", 1, 1, &in)) ok = 1;
        if(pxui_button(bc, "Cancel", 0, 1, &in)) ok = 0;
        pxui_present();
        pxui_end();
        if(ok >= 0) break;
        int c = pxui_wait(&in);
        if(c == 27){ ok = 0; break; }
        if(c == '\n' || c == '\r'){ ok = 1; break; }
        if(c == '\b'){ if(n > 0) buf[--n] = 0; continue; }
        if(c == 0x16){                                  /* Ctrl+V */
            extern int clip_get(char *out, int max);
            char cl[128]; int cn = clip_get(cl, sizeof cl);
            for(int i = 0; i < cn && cl[i] != '\n' && cl[i] != '\r' && n < max - 1; i++)
                if((unsigned char)cl[i] >= 32 && (unsigned char)cl[i] < 127){ buf[n++] = cl[i]; buf[n] = 0; }
            continue;
        }
        if(c >= 32 && c < 127 && n < max - 1){ buf[n++] = (char)c; buf[n] = 0; }
    }
    buf[n] = 0;
    return ok == 1;
}

/* ── the loop ─────────────────────────────────────────────────────── */
static const char *page_keys(int s){
    switch(s){
    case S_APPEAR:   return "Up/Down choose  Enter apply  Left back";
    case S_DISPLAY:  return "Up/Down choose  Enter apply/change  Left back";
    case S_DESKTOP:  return "Enter/D desktop icon  F favourite  Left back";
    case S_SHELL:    return "Up/Down choose  Left/Right change  ESC back";
    case S_ACCOUNTS: return "P password  A role  D delete  H hide  L auto-login  ESC back";
    case S_NETWORK:  return "Up/Down choose  Enter do it  Left back";
    case S_WIFI:     return "Up/Down choose  Enter join/switch  D forget  Left back";
    case S_BT:       return "Up/Down choose  Enter pair/connect  D forget  Left back";
    case S_SOUND:    return "Up/Down choose  Left/Right volume  Enter change  ESC back";
    case S_STARTUP: case S_POWER: case S_SECURITY:
                     return "Up/Down choose  Enter/Left/Right change  ESC back";
    case S_RESET:    return "Up/Down choose  Enter do it  ESC back";
    case S_SAVER:    return "Up/Down choose  Enter choose  Left/Right time  ESC back";
    case S_UPDATES:  return "Up/Down choose  Enter do it  ESC back";
    }
    return "Left or ESC back";
}

/* the pages where Left changes a value; on the others it goes back */
static int page_uses_left(int s){
    return s==S_SHELL||s==S_STARTUP||s==S_SAVER||s==S_UPDATES||s==S_SOUND||s==S_POWER||s==S_SECURITY;
}

static int run_page(int s, int k, int *sel){
    switch(s){
    case S_APPEAR:   return page_appearance(k,sel);
    case S_DISPLAY:  return page_display(k,sel);
    case S_DESKTOP:  return page_desktop(k,sel);
    case S_SHELL:    return page_shell(k,sel);
    case S_ACCOUNTS: return page_accounts(k,sel);
    case S_NETWORK:  return page_network(k,sel);
    case S_WIFI:     return page_wifi(k,sel);
    case S_BT:       return page_bt(k,sel);
    case S_SOUND:    return page_sound(k,sel);
    case S_STARTUP:  return page_startup(k,sel);
    case S_SAVER:    return page_saver(k,sel);
    case S_UPDATES:  return page_updates(k,sel);
    case S_ABOUT:    return page_about(k,sel);
    case S_POWER:    return page_power(k,sel);
    case S_SECURITY: return page_security(k,sel);
    case S_RESET:    return page_reset(k,sel);
    }
    return s>=S_N ? page_overview(s-S_N,k,sel) : 0;
}

static char g_next_sect[16];

/* v0.9.20.2: the old grid's wait. While a background job runs, its news
   is a reason to draw again too. */
static int wait_key_or_job(void){
    uint32_t seen=bg_seq();
    while(bg_any()){
        int k=keyboard_getchar();
        if(k!=-1) return k;
        kpoll_sleep_ms(50);
        if(bg_seq()!=seen) return KEY_RESIZE;
    }
    return bg_seq()!=seen ? KEY_RESIZE : keyboard_waitchar();
}

void settings_open(const char *section){
    int sect=S_N, focus=0, sel[S_ALL];
    /* v0.9.6.5: the mouse is Settings' however it was opened -- the
       desktop's right-click menu and the Accounts shortcut call this
       inside the desktop's own task, where the mouse layer is off
       because the desktop reads the mouse itself. */
    int um_was=um_mode();
    um_set_mode(UM_ALL);
    for(int i=0;i<S_ALL;i++) sel[i]=0;
    g_goto=-1;
    sel[S_APPEAR]=ui_current_theme();
    g_msg[0]=0;
    desktop_pins_reload();
    if(section && section[0]){
        int i=sect_find(section); if(i>=0){ sect=i; focus=1; }
    }
    int key=0;
    /* v0.9.19: in a pixel window, the pixel renderer */
    g_px = pxui_begin();
    if(g_px){ pxui_end(); pxui_take_wheel(1); pxui_watch_jobs(1); }
    if(!g_px && sect>=S_N){ sect=cat_first[sect-S_N]; focus=0; }       /* the overviews are pictures */
    int q[64], nq=0;
    pxui_in_t in; memset(&in,0,sizeof in);
    for(;;){
        /* v0.9.20: asked for a page while it was already open */
        if(g_px && g_next_sect[0]){
            int i=sect_find(g_next_sect); if(i>=0){ sect=i; focus=1; key=0; nq=0; g_msg[0]=0; }
            g_next_sect[0]=0;
        }
        g_page_live=focus;
        if(g_px){
            frame(sect,focus,0);
            /* v0.9.19.5: draw again whether the page took the key or not. A
               page returns before drawing on a key it does not know, so
               Space on About left the page empty. */
            run_page(sect, focus ? key : 0, &sel[sect]);
            if(g_goto>=0){ sect=g_goto; g_goto=-1; focus=1; key=0; nq=0; g_msg[0]=0; continue; }
            if(focus && key){ frame(sect,focus,0); run_page(sect,0,&sel[sect]); g_scr_follow=1; }
            keep_shown(sect,focus);
            if(!nq) render_px(g_se,g_nse,sect,focus,0);
            if(nq){ key=q[0]; for(int i=1;i<nq;i++) q[i-1]=q[i]; nq--; }
            else {
            wait_again:
                key=pxui_wait(&in);
                if(key==KEY_RESIZE){ key=0; continue; }
                if(key==27 && chrome_take_close()) break;
                /* the pointer over a row, a section or a button */
                int hv=-1;
                for(int i=0;i<g_nh;i++) if(pxui_hit(g_hits_s[i].r,&in)){
                    hv = g_hits_s[i].kind==1 ? 1000+g_hits_s[i].idx : g_hits_s[i].kind==2 ? g_hits_s[i].idx : 2000+i; break; }
                if(hv>=2000){ /* buttons are numbered by their place in the hits */
                    int b=0; for(int i=0;i<g_nh && i<hv-2000;i++) if(g_hits_s[i].kind==3) b++; hv=2000+b; }
                int moved = hv!=g_hover; g_hover=hv;
                if(g_scr_max && in.down && pxui_hit(g_scr_bar,&in)){
                    int th=g_scr_shown*g_scr_shown/(g_scr_shown+g_scr_max);
                    g_scr=(in.my-g_scr_bar.y-th/2)*g_scr_max/(g_scr_shown-th>0?g_scr_shown-th:1);
                    key=0; continue;
                }
                if(in.wheel && (in.wheel>0 ? g_scr>0 : g_scr<g_scr_max)){
                    g_scr-=in.wheel*g_rh*2; key=0; continue;
                }
                /* a long page only scrolls; the ones with a list of their own go on in it */
                int list=sect==S_APPEAR||sect==S_DESKTOP||sect==S_ACCOUNTS||sect==S_WIFI||sect==S_BT||sect==S_SAVER;
                if(in.wheel && nq<60 && (list||!g_scr_max)){
                    int n=in.wheel<0?-in.wheel:in.wheel; if(!focus){ focus=1; g_msg[0]=0; }
                    for(int i=0;i<n*3 && nq<60;i++) q[nq++]= in.wheel>0?KEY_UP:KEY_DOWN;
                }
                if(in.released && in.in){
                    for(int i=0;i<g_nh;i++){
                        if(!pxui_hit(g_hits_s[i].r,&in)) continue;
                        if(g_hits_s[i].kind==1){ if(sect!=g_hits_s[i].idx){ sect=g_hits_s[i].idx; g_msg[0]=0; } focus=1; }
                        else if(g_hits_s[i].kind==3){ focus=1; if(nq<60) q[nq++]=g_hits_s[i].idx; }
                        else {
                            int j=g_hits_s[i].idx, c=-1, r=0;
                            for(int k=0;k<g_nshown;k++) if(g_shown[k].kind==SE_ROW||g_shown[k].kind==SE_CARD){ if(g_shown[k].sel) c=g_shown[k].idx; r++; }
                            if(c<0) c=sel[sect];          /* the chosen row is not in view */
                            int was=focus; focus=1;
                            if(c>=0){ for(int k=c;k<j && nq<60;k++) q[nq++]=KEY_DOWN; for(int k=c;k>j && nq<60;k--) q[nq++]=KEY_UP; }
                            /* Accounts and Desktop: a click chooses, a double click (or a button) acts */
                            int act = (sect==S_ACCOUNTS||sect==S_DESKTOP) ? (in.dbl && c==j) : 1;
                            if(sect==S_WIFI && !was) act=0;
                            if(act && c>=0 && nq<60) q[nq++]='\n';
                        }
                        break;
                    }
                    if(nq){ key=0; continue; }
                    key=0; continue;
                }
                if(key<0){ key=0; if(moved||nq||in.bg) continue; goto wait_again; }
            }
        } else {
        vga_begin_frame();
        frame(sect,focus,page_keys(sect));
        /* Pages take the key and draw; with focus on the sidebar they only draw. */
        run_page(sect, focus ? key : 0, &sel[sect]);
        if(g_goto>=0){ sect=g_goto; g_goto=-1; focus=1; key=0; g_msg[0]=0; vga_end_frame(); continue; }
        /* redraw once more so a page's state change shows this frame, and
           so a key the page does not know leaves it on the screen */
        if(focus && key){
            frame(sect,focus,page_keys(sect));
            run_page(sect,0,&sel[sect]);
        }
        vga_end_frame();
        vga_flush();

        key=wait_key_or_job();
        if(key==KEY_RESIZE){ key=0; continue; }   /* v0.9.9: the window changed size: lay out again */
        }
        if(!focus){
            g_msg[0]=0;
            if(key==27||key=='q'||key=='Q') break;
            if(key==KEY_UP)   { sect=sect_step(sect,-1,g_px); key=0; }
            else if(key==KEY_DOWN) { sect=sect_step(sect,1,g_px); key=0; }
            else if(key=='\n'||key=='\r'||key==KEY_RIGHT){ focus=1; key=0; }
            else key=0;
        } else {
            if(key==27 || (key==KEY_LEFT && !page_uses_left(sect))){
                focus=0; key=0; g_msg[0]=0;
            }
        }
    }
    um_set_mode(um_was);
    if(g_px){ pxui_take_wheel(0); pxui_watch_jobs(0); g_px=0; }
    vga_clear();
}

/* v0.9.16: the quick panel's Wi-Fi row opens Settings on its page */
void settings_next(const char *section){
    int i=0; while(section && section[i] && i<15){ g_next_sect[i]=section[i]; i++; } g_next_sect[i]=0;
    bg_poke();                              /* it may be open already, and waiting for a key */
}
void app_settings_v2(void){
    char s[16]; memcpy(s,g_next_sect,16); g_next_sect[0]=0;
    settings_open(s);
}
