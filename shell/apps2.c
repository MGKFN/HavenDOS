/* ================================================================
   shell/apps2.c  --  three new apps for v0.9.5.1.

     Stopwatch    a stopwatch with laps, and a countdown timer that beeps
     Converter    length, weight, temperature, data size, speed, time
     Notes        short notes, kept in your home folder

   Drawn in the 0.9.5.1 look (shell/ui.c). Laid out for 80x25; the
   desktop centres that on a bigger console.

   No floating point anywhere: the kernel never sets up the FPU for
   apps, and 32-bit code dividing 64-bit numbers pulls in libgcc, which
   the kernel does not link. The converter carries values in millionths
   and divides with its own 64-by-32 long division.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "vga.h"
#include "keys.h"
#include "theme.h"
#include "task.h"      /* v0.9.6: TP_RUN while the stopwatch counts */

extern int      keyboard_getchar(void);
extern int      keyboard_waitchar(void);
extern void     sleep_ms(uint32_t);
extern uint32_t get_ticks(void);
extern void     speaker_beep(uint32_t freq, uint32_t ms);
extern void     speaker_tone(uint32_t freq);   /* v0.9.6 */
extern void     speaker_off(void);
extern void     kpoll_sleep_ms(uint32_t ms);
int app_clock_px(int tab); int app_notes_px(void); int app_calendar_px(void);
#ifdef HD_NO_PX   /* tests/test_games2.c */
#define app_clock_px(t) 0
#define app_notes_px() 0
#endif
extern int      vfs_read(const char*, char*, uint32_t);
extern int      vfs_write(const char*, const char*, uint32_t);
extern int      vfs_mkdir(const char*);
extern const char *current_username(void);

static void ap_put(int x,int y,const char *s,vga_color_t fg,vga_color_t bg){
    for(;*s && x<vga_cols();s++,x++) vga_putchar_at(*s,x,y,fg,bg);
}
static void ap_fill(int x,int y,int w,int h,vga_color_t bg){
    for(int r=0;r<h;r++) for(int c=0;c<w;c++) vga_putchar_at(' ',x+c,y+r,VGA_WHITE,bg);
}

/* ── big digits, 3 cells wide and 5 tall, drawn as solid blocks ───── */
static const uint16_t font35[12] = {
    /* 15 bits, row-major, top-left first: 0-9, ':', '.' */
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,
    0x0410, 0x0002
};
static int glyph(char c){ return c>='0'&&c<='9' ? c-'0' : c==':' ? 10 : c=='.' ? 11 : -1; }
/* Each font cell is two screen columns wide so the digits are square-ish. */
static int big_width(const char *s){ int w=0; for(;*s;s++) w += (glyph(*s)>=10 ? 3 : 7); return w; }
static void big_text(int x,int y,const char *s,vga_color_t c){
    for(;*s;s++){
        int g=glyph(*s);
        if(g<0){ x+=7; continue; }
        int cols = g>=10 ? 1 : 3;
        for(int r=0;r<5;r++) for(int k=0;k<3;k++){
            int bit = 14-(r*3+k);
            if(g>=10 && k!=1) continue;
            if(font35[g]>>bit & 1){
                int xx = x + (g>=10 ? 0 : k*2);
                vga_putchar_at(' ',xx,y+r,c,c);
                if(g<10) vga_putchar_at(' ',xx+1,y+r,c,c);
            }
        }
        x += (cols==1 ? 3 : 7);
    }
}

static void two(char *o, uint32_t v){ o[0]=(char)('0'+(v/10)%10); o[1]=(char)('0'+v%10); }

/* hh:mm:ss.cc from hundredths (one PIT tick each). */
static void fmt_time(uint32_t cs, char *o, int with_hours){
    uint32_t s=cs/100, h=s/3600, m=(s/60)%60; s%=60;
    int n=0;
    if(with_hours){ two(o+n,h); n+=2; o[n++]=':'; }
    two(o+n,m); n+=2; o[n++]=':'; two(o+n,s); n+=2;
    o[n++]='.'; two(o+n,cs%100); n+=2; o[n]=0;
}

/* ================================================================
   STOPWATCH AND TIMER
   ================================================================ */
void app_stopwatch(void){
    if(app_clock_px(1)) return;   /* v0.9.19.2: in pixels when it has a window */
    int mode=0;                         /* 0 stopwatch, 1 timer */
    int running=0;
    uint32_t base=0, acc=0;             /* stopwatch: ticks accumulated   */
    uint32_t laps[8]; int nlaps=0;
    uint32_t tset=5*60*100, tleft=tset; /* timer, hundredths              */
    int rang=0;
    vga_color_t sf,sb; ui_sel_colors(&sf,&sb); (void)sf;

    for(;;){
        uint32_t now=get_ticks();
        uint32_t elapsed = acc + (running ? now-base : 0);
        if(mode==1 && running){
            uint32_t gone = now-base;
            tleft = gone>=acc ? 0 : acc-gone;
            if(!tleft && !rang){
                running=0; rang=1;
                /* v0.9.6: timed by the clock and yielding, so a timer
                   that rings behind the front does not stall the app
                   in front for the length of the alarm. */
                for(int i=0;i<3;i++){
                    speaker_tone(880); kpoll_sleep_ms(150);
                    speaker_off();     kpoll_sleep_ms(100);
                }
            }
        }

        vga_begin_frame();
        ui_kit_begin(mode? "Timer" : "Stopwatch",
                     mode? "Space start/stop   Up/Down minutes   R reset   Tab stopwatch   Q quit"
                         : "Space start/stop   L lap   R reset   Tab timer   Q quit");
        /* mode switch */
        ap_put(28,2," Stopwatch ",mode?VGA_LIGHT_GREY:VGA_BLACK,mode?VGA_BLACK:sb);
        ap_put(41,2," Timer ",mode?VGA_BLACK:VGA_LIGHT_GREY,mode?sb:VGA_BLACK);

        char t[16];
        if(mode==0) fmt_time(elapsed,t,elapsed>=360000);
        else        fmt_time(tleft,t,tleft>=360000);
        vga_color_t dc = mode==1 && rang ? VGA_RED : running ? VGA_GREEN : sb;
        big_text((80-big_width(t))/2,6,t,dc);
        ap_put((80-12)/2,12, running?"   running  ":(mode==1&&rang?"  time's up ":"   stopped  "),
            running?VGA_LIGHT_GREEN:VGA_DARK_GREY,VGA_BLACK);

        if(mode==0){
            for(int i=0;i<nlaps;i++){
                char l[32]="Lap  "; l[4]=(char)('1'+i);
                char lt[16]; fmt_time(laps[i],lt,0);
                ap_put(30,14+i,l,VGA_DARK_GREY,VGA_BLACK);
                ap_put(38,14+i,lt,VGA_WHITE,VGA_BLACK);
                if(i){ char d[16]; fmt_time(laps[i]-laps[i-1],d,0);
                       ap_put(50,14+i,"+",VGA_DARK_GREY,VGA_BLACK); ap_put(52,14+i,d,VGA_DARK_GREY,VGA_BLACK); }
            }
        } else {
            char st[16]; fmt_time(tset,st,0);
            ap_put(30,14,"Set to",VGA_DARK_GREY,VGA_BLACK); ap_put(38,14,st,VGA_WHITE,VGA_BLACK);
        }
        vga_end_frame();

        /* v0.9.6: it runs behind the front only while it is counting.
           Stopped, it has nothing to do there, so it pauses like any
           app instead of redrawing an unchanging time in a console
           nobody can see. */
        task_set_policy(running ? TP_RUN : TP_PAUSE);
        int k=keyboard_getchar();
        /* v0.9.6: the Stopwatch keeps running behind the front (TK_RUN
           in the registry), so its idle wait must let the others run:
           kpoll_sleep_ms() yields, sleep_ms() would hold the app in
           front up for 30 ms every frame. */
        if(k==-1){ kpoll_sleep_ms(30); continue; }
        if(k=='q'||k=='Q'||k==27) return;
        if(k=='\t'){
            mode=!mode; running=0; rang=0;
            if(mode) tleft=tset; else { acc=0; nlaps=0; }
            continue;
        }
        if(k==' '){
            if(mode==0){
                if(running){ acc+=get_ticks()-base; running=0; }
                else { base=get_ticks(); running=1; }
            } else {
                if(running){ acc=tleft; running=0; }
                else if(tleft){ base=get_ticks(); acc=tleft; running=1; rang=0; }
            }
        }
        if(k=='r'||k=='R'){
            running=0; rang=0;
            if(mode==0){ acc=0; nlaps=0; } else tleft=tset;
        }
        if(mode==0 && (k=='l'||k=='L') && running && nlaps<8) laps[nlaps++]=elapsed;
        if(mode==1 && !running){
            if(k==KEY_UP   && tset < 99*60*100) { tset+=60*100; tleft=tset; rang=0; }
            if(k==KEY_DOWN && tset > 60*100)    { tset-=60*100; tleft=tset; rang=0; }
        }
    }
}

/* ================================================================
   CONVERTER
   ================================================================ */
/* n / d for a 64-bit n and a 32-bit d, without libgcc. */
static uint64_t udiv64(uint64_t n, uint32_t d, uint32_t *rem){
    uint64_t q=0, r=0;
    for(int i=63;i>=0;i--){
        r = (r<<1) | ((n>>i)&1);
        if(r>=d){ r-=d; q |= (uint64_t)1<<i; }
    }
    if(rem) *rem=(uint32_t)r;
    return q;
}
static int64_t sdiv64(int64_t n, uint32_t d){
    if(n<0) return -(int64_t)udiv64((uint64_t)(-n),d,0);
    return (int64_t)udiv64((uint64_t)n,d,0);
}

typedef struct { const char *name; uint32_t num, den; } unit_t;   /* value in base = v*num/den */
typedef struct { const char *name; const unit_t *u; int n; } cat_t;

static const unit_t u_len[] = { {"millimetres",1,1000},{"centimetres",1,100},{"metres",1,1},
    {"kilometres",1000,1},{"inches",254,10000},{"feet",3048,10000},{"yards",9144,10000},{"miles",1609344,1000} };
static const unit_t u_mass[] = { {"grams",1,1000},{"kilograms",1,1},{"tonnes",1000,1},
    {"ounces",28349523,1000000000},{"pounds",45359237,100000000},{"stone",635029318,100000000} };
static const unit_t u_data[] = { {"bytes",1,1},{"kilobytes (KB)",1024,1},{"megabytes (MB)",1048576,1},
    {"gigabytes (GB)",1073741824,1},{"bits",1,8} };
static const unit_t u_speed[] = { {"km per hour",1000,3600},{"metres per second",1,1},
    {"miles per hour",1609344,3600000},{"knots",1852,3600} };
static const unit_t u_time[] = { {"seconds",1,1},{"minutes",60,1},{"hours",3600,1},{"days",86400,1},{"weeks",604800,1} };
static const unit_t u_temp[] = { {"Celsius",0,0},{"Fahrenheit",0,0},{"Kelvin",0,0} };

static const cat_t cats[] = {
    {"Length",u_len,8},{"Weight",u_mass,6},{"Temperature",u_temp,3},
    {"Data size",u_data,5},{"Speed",u_speed,4},{"Time",u_time,5},
};
#define NCATS 6
#define MICRO 1000000

/* Parse "-12.5" into millionths. 0 on garbage. */
static int parse_micro(const char *s, int64_t *out){
    int neg=0; int64_t v=0, frac=0; int fd=0, any=0;
    if(*s=='-'){ neg=1; s++; }
    while(*s>='0'&&*s<='9'){ v=v*10+(*s-'0'); s++; any=1; if(v>2000000000LL) return 0; }
    if(*s=='.'){ s++; while(*s>='0'&&*s<='9'){ if(fd<6){ frac=frac*10+(*s-'0'); fd++; } s++; any=1; } }
    if(*s || !any) return 0;
    while(fd<6){ frac*=10; fd++; }
    *out = (v*MICRO+frac) * (neg?-1:1);
    return 1;
}
static void fmt_micro(int64_t v, char *o){
    int n=0;
    if(v<0){ o[n++]='-'; v=-v; }
    uint32_t fr; uint64_t ip=udiv64((uint64_t)v,MICRO,&fr);
    char t[24]; int k=0;
    do{ uint32_t r; ip=udiv64(ip,10,&r); t[k++]=(char)('0'+r); }while(ip);
    while(k) o[n++]=t[--k];
    /* up to six decimals, trailing zeros dropped */
    char f[7]; for(int i=5;i>=0;i--){ f[i]=(char)('0'+fr%10); fr/=10; } f[6]=0;
    int last=5; while(last>=0 && f[last]=='0') last--;
    if(last>=0){ o[n++]='.'; for(int i=0;i<=last;i++) o[n++]=f[i]; }
    o[n]=0;
}

static int64_t to_base(const cat_t *c, int u, int64_t v){
    if(c->u==u_temp){            /* to Celsius */
        if(u==1) return sdiv64((v-32*(int64_t)MICRO)*5,9);
        if(u==2) return v-273150000LL;
        return v;
    }
    return sdiv64(v*(int64_t)c->u[u].num, c->u[u].den);
}
static int64_t from_base(const cat_t *c, int u, int64_t v){
    if(c->u==u_temp){
        if(u==1) return sdiv64(v*9,5)+32*(int64_t)MICRO;
        if(u==2) return v+273150000LL;
        return v;
    }
    return sdiv64(v*(int64_t)c->u[u].den, c->u[u].num);
}

/* v0.9.20: the Classic look only; the desktop has it in the Calculator
   (shell/convert.c) */
void app_convert(void){
    int cat=0, from=0, field=0;            /* field: 0 category 1 from 2 value */
    char in[20]="1"; int inl=1;
    vga_color_t sf,sb; ui_sel_colors(&sf,&sb);
    for(;;){
        const cat_t *c=&cats[cat];
        if(from>=c->n) from=0;
        vga_begin_frame();
        ui_kit_begin("Converter","Tab next field   Up/Down change   type a number   Q or ESC quit");
        ui_kit_heading(4,2,"Convert");
        /* category tabs */
        int x=4;
        for(int i=0;i<NCATS;i++){
            int on=(i==cat);
            vga_color_t bg = on ? (field==0?sb:VGA_DARK_GREY) : VGA_BLACK;
            vga_color_t fg = on ? (field==0?sf:VGA_WHITE) : VGA_LIGHT_GREY;
            ap_put(x,4," ",fg,bg); ap_put(x+1,4,cats[i].name,fg,bg);
            ap_put(x+1+(int)strlen(cats[i].name),4," ",fg,bg);
            x += (int)strlen(cats[i].name)+3;
        }
        ap_put(4,7,"From",VGA_DARK_GREY,VGA_BLACK);
        ap_fill(12,7,24,1,field==1?sb:VGA_BLACK);
        ap_put(13,7,c->u[from].name,field==1?sf:VGA_WHITE,field==1?sb:VGA_BLACK);
        ap_put(4,9,"Value",VGA_DARK_GREY,VGA_BLACK);
        ap_fill(12,9,24,1,field==2?sb:VGA_BLACK);
        ap_put(13,9,in,field==2?sf:VGA_WHITE,field==2?sb:VGA_BLACK);
        if(field==2) ap_put(13+inl,9,"_",sf,sb);

        int64_t v;
        if(!parse_micro(in,&v)){
            ap_put(4,12,"Type a number, like 12 or 3.75 or -40.",VGA_YELLOW,VGA_BLACK);
        } else {
            int64_t b=to_base(c,from,v);
            ui_kit_heading(4,12,"Is the same as");
            for(int i=0;i<c->n;i++){
                if(i==from) continue;
                char o[40]; fmt_micro(from_base(c,i,b),o);
                int y=14+(i>from?i-1:i);
                ap_put(6,y,o,VGA_WHITE,VGA_BLACK);
                ap_put(6+(int)strlen(o)+1,y,c->u[i].name,VGA_LIGHT_GREY,VGA_BLACK);
            }
        }
        vga_end_frame();

        int k=keyboard_waitchar();
        if(k==27||((k=='q'||k=='Q')&&field!=2)) return;
        if(k=='\t'||k=='\n'||k=='\r'){ field=(field+1)%3; continue; }
        if(field==0){
            if(k==KEY_RIGHT||k==KEY_DOWN) cat=(cat+1)%NCATS;
            if(k==KEY_LEFT ||k==KEY_UP)   cat=(cat+NCATS-1)%NCATS;
        } else if(field==1){
            if(k==KEY_DOWN||k==KEY_RIGHT) from=(from+1)%c->n;
            if(k==KEY_UP  ||k==KEY_LEFT)  from=(from+c->n-1)%c->n;
        } else {
            if(k=='\b'){ if(inl) in[--inl]=0; }
            else if(((k>='0'&&k<='9')||k=='.'||(k=='-'&&inl==0)) && inl<16){ in[inl++]=(char)k; in[inl]=0; }
            else if(k=='q'||k=='Q') return;
        }
    }
}

/* ================================================================
   NOTES
   ================================================================ */
#define NOTES_MAX 100                   /* v0.9.21.2: was 18, of 63 letters */
#define NOTE_LEN  200
static char notes[NOTES_MAX][NOTE_LEN];
static int  nnotes;
#define NOTES_FULL "That is a hundred notes. Delete one first."

static void notes_path(char *p){
    const char *u=current_username(); int n=0;
    const char *h="HOME/"; while(*h) p[n++]=*h++;
    while(*u && n<40) p[n++]=*u++;
    p[n]=0;
    vfs_mkdir(p);
    h="/NOTES.TXT"; while(*h) p[n++]=*h++;
    p[n]=0;
}
static void notes_load(void){
    static char buf[NOTES_MAX*(NOTE_LEN+1)+1];
    char p[64]; notes_path(p);
    nnotes=0;
    int r=vfs_read(p,buf,sizeof buf-1);
    if(r<=0) return;
    buf[r]=0;
    for(char *s=buf; *s && nnotes<NOTES_MAX; ){
        char *e=s; while(*e && *e!='\n') e++;
        int l=(int)(e-s);
        if(l && s[l-1]=='\r') l--;          /* the welcome file, and one from Windows, end a line in CR LF */
        if(l>NOTE_LEN-1) l=NOTE_LEN-1;
        if(l>0){ memcpy(notes[nnotes],s,(size_t)l); notes[nnotes][l]=0; nnotes++; }
        s = *e ? e+1 : e;
    }
}
static int notes_save(void){
    static char buf[NOTES_MAX*(NOTE_LEN+1)+1];
    int n=0;
    for(int i=0;i<nnotes;i++){
        for(const char *c=notes[i];*c;c++) buf[n++]=*c;
        buf[n++]='\n';
    }
    char p[64]; notes_path(p);
    return vfs_write(p,buf,(uint32_t)n) >= 0;
}

/* One line of input on row y; returns 1 on Enter. Starts from `buf`. */
static int notes_edit(int y, char *buf){
    int n=(int)strlen(buf);
    vga_color_t sf,sb; ui_sel_colors(&sf,&sb);
    for(;;){
        ap_fill(3,y,74,1,sb);
        ap_put(4,y,buf,sf,sb);
        ap_put(4+n,y,"_",sf,sb);
        ui_kit_footer("Type the note   Enter keeps it   ESC cancels");
        vga_flush();
        int k=keyboard_waitchar();
        if(k==27) return 0;
        if(k=='\n'||k=='\r') return n>0;
        if(k=='\b'){ if(n) buf[--n]=0; continue; }
        if(k>=32 && k<127 && n<NOTE_LEN-1 && n<70){ buf[n++]=(char)k; buf[n]=0; }
    }
}

void app_notes(void){
    if(app_notes_px()) return;   /* v0.9.19.2: in pixels when it has a window */
    notes_load();
    int sel=0, top=0;                   /* eighteen of them fit */
    const char *msg=0;
    for(;;){
        if(sel>=nnotes) sel = nnotes ? nnotes-1 : 0;
        if(sel<top) top=sel;
        if(sel>top+17) top=sel-17;
        vga_begin_frame();
        ui_kit_begin("Notes","A add   Enter edit   D delete   Up/Down choose   Q quit");
        {
            char p[64]; notes_path(p);
            ap_put(3,2,"Saved in",VGA_DARK_GREY,VGA_BLACK);
            ap_put(12,2,p,VGA_LIGHT_GREY,VGA_BLACK);
        }
        if(!nnotes){
            ap_put(3,5,"No notes yet.",VGA_WHITE,VGA_BLACK);
            ap_put(3,6,"Press A to write one.",VGA_DARK_GREY,VGA_BLACK);
        }
        for(int i=top;i<nnotes&&i<top+18;i++){
            char t[80]; int n=0;
            t[n++]=' ';
            for(const char *c=notes[i];*c&&n<72;c++) t[n++]=*c;
            t[n]=0;
            ui_kit_row(3,4+i-top,74,i==sel,t);
            if(i!=sel) vga_putchar_at(' ',3,4+i-top,VGA_BLACK,ui_theme()->accent&7?(vga_color_t)(ui_theme()->accent&7):VGA_LIGHT_GREY);
        }
        if(msg) ap_put(3,23,msg,VGA_YELLOW,VGA_BLACK);
        vga_end_frame();
        msg=0;

        int k=keyboard_waitchar();
        if(k=='q'||k=='Q'||k==27) return;
        if(k==KEY_UP && sel>0) sel--;
        if(k==KEY_DOWN && sel<nnotes-1) sel++;
        if(k=='a'||k=='A'){
            if(nnotes>=NOTES_MAX){ msg=NOTES_FULL; continue; }
            char b[NOTE_LEN]="";
            if(notes_edit(4+(nnotes<17?nnotes:17),b)){
                memcpy(notes[nnotes],b,NOTE_LEN); nnotes++; sel=nnotes-1;
                msg = notes_save() ? 0 : "Could not save -- is this a live session?";
            }
        }
        if((k=='\n'||k=='\r') && nnotes){
            char b[NOTE_LEN]; memcpy(b,notes[sel],NOTE_LEN);
            if(notes_edit(4+sel-top,b)){ memcpy(notes[sel],b,NOTE_LEN); msg = notes_save()?0:"Could not save."; }
        }
        if((k=='d'||k=='D'||k==KEY_DEL) && nnotes){
            for(int i=sel;i<nnotes-1;i++) memcpy(notes[i],notes[i+1],NOTE_LEN);
            nnotes--;
            msg = notes_save()?0:"Could not save.";
        }
    }
}

#ifndef HD_NO_PX
/* ================================================================
   v0.9.19.2: CLOCK, STOPWATCH, TIMER, CONVERTER AND NOTES IN PIXELS

   Kyan, 21 Dec: the small apps "still use the old style". The same
   apps, drawn in the window's pixels in the 0.9.19 look (include/
   pxgx.h). Each *_px() returns 0 with no window and the text app above
   runs as before.
   ================================================================ */
#include "pxgx.h"
#include "wm.h"
#include "rtc.h"
#include "chrome.h"
#include "ring3app.h"
#include "reminders.h"
#include "toast.h"
extern int  clip_set(const char *s, int n);
extern int  vfs_is_dir(const char *p);

static const int16_t sin60[60] = { 0,105,208,309,407,500,588,669,743,809,866,914,951,978,995,1000,995,978,951,914,
    866,809,743,669,588,500,407,309,208,105,0,-105,-208,-309,-407,-500,-588,-669,-743,-809,-866,-914,-951,-978,-995,
    -1000,-995,-978,-951,-914,-866,-809,-743,-669,-588,-500,-407,-309,-208,-105 };
static void hand(int cx, int cy, int pos60, int len, int th, uint32_t c, uint32_t bg){
    int x = cx + sin60[pos60 % 60] * len / 1000, y = cy - sin60[(pos60 + 15) % 60] * len / 1000;
    px_line(cx, cy, x, y, th, c, bg);
}
static void two_px(char *o, uint32_t v){ o[0] = (char)('0' + (v / 10) % 10); o[1] = (char)('0' + v % 10); }

/* ── the Alarms page, v0.9.21 (shell/alarms.c rings them) ──────────── */
#include "alarms.h"
#include "sound.h"
static alarm_t A_e; static int A_edit = -1, A_new, A_part, A_typed, A_focus, A_sel = -1, A_top;   /* A_edit: the one being changed */
static const char *A_msg;
static void alarm_open(int i){
    alarm_t *a = alarms_get(i);
    A_new = !a; A_edit = a ? i : 99; A_part = 0; A_typed = 0; A_focus = 0; A_msg = 0;
    if(a) A_e = *a;
    else { uint8_t h, m, s; rtc_get_time(&h, &m, &s); memset(&A_e, 0, sizeof A_e); A_e.h = (uint8_t)((h + 1) % 24); A_e.on = 1; }
}
static void alarm_step(int d){
    A_typed = 0;
    if(A_part) A_e.m = (uint8_t)((A_e.m + 60 + d) % 60); else A_e.h = (uint8_t)((A_e.h + 24 + d) % 24);
}
static void alarm_keep(void){
    A_e.on = 1;
    if(alarms_put(A_new ? -1 : A_edit, &A_e)) A_msg = 0;
    else A_msg = "It rings, but could not be saved for after a restart.";
    A_edit = -1; A_sel = -1;
}
static int alarm_switch(gx_t *g, int x, int y, int h, int on, uint32_t under, const pxui_in_t *in){
    int w = h * 7 / 4; uint32_t c = on ? 0x34c759 : gx_mix(g->card2, g->mu, 90);
    prect_t r = { x - 6, y - 6, w + 12, h + 12 };
    px_round(x, y, w, h, h / 2, c, under);
    px_round(on ? x + w - h + 2 : x + 2, y + 2, h - 4, h - 4, (h - 4) / 2, 0xffffff, c);
    return pxui_hit(r, in) && in->released;
}
/* one frame of it, input and all; 1: again at once */
static int alarms_page(gx_t *g, pxui_in_t *in){
    int fh = px_text_h(g->fp, 0), top = g->top + fh + 34, bh = px_text_h(g->fp, 1) + 14, again = 0, k = in->key;
    if(A_edit < 0){
        int n = alarms_count(), y = top, rh = 64, cw = g->W - 36 > 620 ? 620 : g->W - 36, x = (g->W - cw) / 2;
        char nx[16], line[96] = "";
        if(alarms_next(nx)){ strcat(line, "Next: "); strcat(line, nx); }
        else strcat(line, n ? "All alarms are off." : "No alarms yet.");
        if(snd_ready() && (snd_muted() || !snd_volume())) strcat(line, "   The sound is off: alarms only show on the screen.");
        px_text(x, y + 7, line, g->fp, 0, g->mu, g->bg, cw - gx_button_w(g, "New alarm") - 12);
        if(n < ALARMS_MAX && gx_button(g, x + cw - gx_button_w(g, "New alarm"), y, "New alarm", 1, in)){ alarm_open(-1); return 1; }
        y += bh + 14;
        int fit = (g->bot - y - (A_msg ? fh + 6 : 0)) / (rh + 10); if(fit < 1) fit = 1;
        if(k == KEY_DOWN && A_sel < n - 1) A_sel++;
        if(k == KEY_UP && A_sel > 0) A_sel--;
        if(A_sel >= n) A_sel = n - 1;
        if(A_sel >= 0 && A_sel < A_top) A_top = A_sel;
        if(A_sel >= A_top + fit) A_top = A_sel - fit + 1;
        if(in->wheel) A_top -= in->wheel;
        if(A_top > n - fit) A_top = n - fit;
        if(A_top < 0) A_top = 0;
        for(int i = A_top; i < n && i < A_top + fit; i++, y += rh + 10){
            alarm_t *a = alarms_get(i); prect_t r = { x, y, cw, rh };
            int ov = pxui_hit(r, in); uint32_t c = i == A_sel ? gx_mix(g->card, g->acc, 40) : ov ? gx_mix(g->card, g->tx, 10) : g->card;
            px_round(x, y, cw, rh, 14, c, g->bg);
            char t[8]; two_px(t, a->h); t[2] = ':'; two_px(t + 3, a->m); t[5] = 0;
            px_text(x + 18, y + (rh - px_text_h(30, 1)) / 2, t, 30, 1, a->on ? g->tx : g->mu, c, 0);
            char d[40]; alarm_days_text(a, d);
            int tx = x + 18 + px_text_w("00:00", 30, 1) + 22, tw = cw - (tx - x) - 80;
            if(a->name[0]){ px_text(tx, y + rh / 2 - fh - 1, a->name, g->fp, 1, a->on ? g->tx : g->mu, c, tw); px_text(tx, y + rh / 2 + 3, d, g->fp, 0, g->mu, c, tw); }
            else px_text(tx, y + (rh - fh) / 2, d, g->fp, 0, g->mu, c, tw);
            int sw = alarm_switch(g, x + cw - 18 - 42, y + (rh - 24) / 2, 24, a->on, c, in);
            if(sw || (k == ' ' && i == A_sel)){ alarm_t e = *a; e.on = !e.on; alarms_put(i, &e); again = 1; break; }
            if((ov && in->released) || (i == A_sel && (k == '\n' || k == '\r'))){ A_sel = i; alarm_open(i); return 1; }
        }
        if(A_msg) px_text(x, g->bot - fh, A_msg, g->fp, 0, 0xff9f0a, g->bg, cw);
        if(A_sel >= 0 && (k == KEY_DEL || k == 127 || k == '\b')){ alarms_remove(A_sel); again = 1; }
        if(k == 'n' || k == 'N'){ if(n < ALARMS_MAX) alarm_open(-1); again = 1; }
        return again;
    }
    /* changing one: the time, the days, the name */
    int big = 56, cy = top + 4, tw = px_text_w("00", big, 1), gap = px_text_w(":", big, 1) + 24, x0 = g->W / 2 - gap / 2 - tw, th = px_text_h(big, 1);
    if(!A_focus && k >= '0' && k <= '9'){
        int v = k - '0', max = A_part ? 59 : 23, cur = A_part ? A_e.m : A_e.h;
        if(A_typed && cur * 10 + v <= max) v += cur * 10;
        if(A_part) A_e.m = (uint8_t)v; else A_e.h = (uint8_t)v;
        if(A_typed || v * 10 > max){ A_typed = 0; if(!A_part) A_part = 1; } else A_typed = 1;
    }
    if(!A_focus && (k == KEY_LEFT || k == KEY_RIGHT || k == ':')){ A_part = k != KEY_LEFT; A_typed = 0; }
    if(!A_focus && (k == KEY_UP || k == KEY_DOWN)) alarm_step(k == KEY_UP ? 1 : -1);
    if(k == '\t'){ A_focus = !A_focus; in->key = -1; }
    for(int p = 0; p < 2; p++){
        int x = p ? g->W / 2 + gap / 2 : x0; char t[3]; two_px(t, p ? A_e.m : A_e.h); t[2] = 0;
        prect_t up = { x - 8, cy, tw + 16, 26 }, dn = { x - 8, cy + 34 + th, tw + 16, 26 }, mid = { x - 8, cy + 28, tw + 16, th + 4 };
        int ou = pxui_hit(up, in), od = pxui_hit(dn, in);
        if(in->pressed && (ou || od)){ A_part = p; A_focus = 0; alarm_step(ou ? 1 : -1); two_px(t, p ? A_e.m : A_e.h); }
        if(in->pressed && pxui_hit(mid, in)){ A_part = p; A_typed = 0; A_focus = 0; }
        if(in->wheel && pxui_hit(mid, in)){ A_part = p; alarm_step(in->wheel > 0 ? 1 : -1); two_px(t, p ? A_e.m : A_e.h); }
        uint32_t cu = ou ? g->card2 : g->bg, cd = od ? g->card2 : g->bg;
        px_round(up.x, up.y, up.w, up.h, 13, cu, g->bg); px_round(dn.x, dn.y, dn.w, dn.h, 13, cd, g->bg);
        int ax = x + tw / 2;
        px_line(ax - 7, up.y + 16, ax, up.y + 9, 3, g->mu, cu); px_line(ax, up.y + 9, ax + 7, up.y + 16, 3, g->mu, cu);
        px_line(ax - 7, dn.y + 10, ax, dn.y + 17, 3, g->mu, cd); px_line(ax, dn.y + 17, ax + 7, dn.y + 10, 3, g->mu, cd);
        uint32_t cm = !A_focus && A_part == p ? gx_mix(g->bg, g->acc, 50) : g->bg;
        if(cm != g->bg) px_round(mid.x, mid.y, mid.w, mid.h, 12, cm, g->bg);
        px_text(x, cy + 30, t, big, 1, g->tx, cm, 0);
    }
    px_text(g->W / 2 - px_text_w(":", big, 1) / 2, cy + 28, ":", big, 1, g->mu, g->bg, 0);
    cy += th + 34 + 26 + 18;
    static const char *const dn2[7] = { "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su" };
    int ds = 38, dx = (g->W - 7 * ds - 6 * 8) / 2;
    for(int i = 0; i < 7; i++, dx += ds + 8){
        prect_t r = { dx, cy, ds, ds }; int on = A_e.days >> i & 1;
        if(pxui_hit(r, in) && in->released){ A_e.days ^= (uint8_t)(1 << i); on = !on; }
        uint32_t c = on ? g->acc : pxui_hit(r, in) ? gx_mix(g->card2, g->tx, 20) : g->card2;
        px_round(dx, cy, ds, ds, ds / 2, c, g->bg);
        px_text(dx + (ds - px_text_w(dn2[i], g->fp, on)) / 2, cy + (ds - fh) / 2, dn2[i], g->fp, on, on ? 0xffffff : g->mu, c, 0);
    }
    cy += ds + 6;
    char d[40]; alarm_days_text(&A_e, d); if(!A_e.days) strcpy(d, "Rings once. Choose days to repeat it.");
    px_text((g->W - px_text_w(d, g->fp, 0)) / 2, cy, d, g->fp, 0, g->mu, g->bg, g->W);
    cy += fh + 14;
    int fw = g->W - 36 > 340 ? 340 : g->W - 36; prect_t f = { (g->W - fw) / 2, cy, fw, fh + 16 };
    if(pxui_textfield(f, A_e.name, ALARM_NAME, &A_focus, "Name (School, Tea, ...)", in)) k = '\n';
    cy += fh + 16 + 18;
    if(cy + bh > g->bot) cy = g->bot - bh;
    int w1 = gx_button_w(g, "Save"), w2 = gx_button_w(g, "Cancel"), w3 = A_new ? -12 : gx_button_w(g, "Delete");
    int bx = (g->W - w1 - w2 - w3 - 24) / 2;
    if(!A_new){ if(gx_button(g, bx, cy, "Delete", 0, in)){ alarms_remove(A_edit); A_edit = -1; A_sel = -1; return 1; } bx += w3 + 12; }
    if(gx_button(g, bx, cy, "Cancel", 0, in)){ A_edit = -1; return 1; }
    if(gx_button(g, bx + w2 + 12, cy, "Save", 1, in) || k == '\n' || k == '\r'){ alarm_keep(); return 1; }
    return again;
}

#define LAPS 60
#define LAP(i) (laps[i] - ((i) ? laps[(i) - 1] : 0))
static void lap_str(uint32_t t, char *o){                /* 02:07.45, and 1:02:07.45 from an hour on */
    uint32_t s = t / 100; int n = 0;
    if(s >= 3600){ gx_u2s(s / 3600, o); n = (int)strlen(o); o[n++] = ':'; }
    two_px(o + n, s / 60 % 60); o[n + 2] = ':'; two_px(o + n + 3, s % 60); o[n + 5] = '.'; two_px(o + n + 6, t % 100); o[n + 8] = 0;
}
/* the first tab: 0 Clock, 1 Stopwatch, 3 Alarms (the Timer is 2) */
int app_clock_px(int tab){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    /* the stopwatch goes on with the app closed */
    KEEP static int running, rang; KEEP static uint32_t base, acc, laps[LAPS], tset = 5 * 60 * 100, tleft = 5 * 60 * 100; KEEP static int nlaps;
    static const char *const tabs[4] = { "Clock", "Alarms", "Stopwatch", "Timer" };
    static const uint8_t shown[4] = { 0, 3, 1, 2 };
    KEEP static int was; uint8_t last_s = 99;
    int dirty = 1, ltop = 0;              /* ltop: laps scrolled past */
    for(;;){
        uint32_t now = get_ticks();
        /* the timer counts and rings in shell/alarms.c, this app open or not */
        int trun = timer_running();
        if(trun){ tleft = timer_left(); if(tab == 2) dirty = 1; was = 1; }
        else if(was){ was = 0; rang = 1; tleft = 0; dirty = 1; }
        uint8_t h, m, s; rtc_get_time(&h, &m, &s);
        if(s != last_s){ last_s = s; dirty = 1; }
        if(running && tab == 1) dirty = 1;
        if(dirty){
            dirty = 0;
            const char *hint = tab == 0 ? "Tab goes to the next page   Esc closes"
                             : tab == 3 ? (A_edit >= 0 ? "Type the time or use the arrows   Tab name   Enter saves   Esc back"
                                                       : "N new   Up/Down choose   Space on or off   Enter changes   Delete removes   Esc closes")
                             : tab == 1 ? "Space starts and stops   L lap   Up/Down older laps   R resets   Tab next   Esc closes"
                                        : "Space starts and stops   Up/Down a minute, Left/Right ten seconds   R resets   Esc closes";
            int at = tab == 0 ? 0 : tab == 3 ? 1 : tab + 1;
            if(!gx_begin(&g, tabs[at], hint)) break;
            pxui_hover_hits();
            int tw = 0; for(int i = 0; i < 4; i++) tw += px_text_w(tabs[i], g.fp, 1) + 28;
            if(gx_tabs(&g, (g.W - tw - 8) / 2, g.top - 4, tabs, 4, &at, &in)){ tab = shown[at]; dirty = 1; A_edit = -1; memset(&in, 0, sizeof in); in.key = -1; }
            int top = g.top + px_text_h(g.fp, 0) + 34, avail = g.bot - top;
            if(tab == 0){
                int R = (avail - 70) / 2; if(R > (g.W - 40) / 2) R = (g.W - 40) / 2; if(R > 180) R = 180; if(R < 40) R = 40;
                int cx = g.W / 2, cy = top + R + 4;
                px_round(cx - R, cy - R, R * 2, R * 2, R, g.card, g.bg);
                for(int i = 0; i < 60; i += 5){
                    int x = cx + sin60[i] * (R - 14) / 1000, y = cy - sin60[(i + 15) % 60] * (R - 14) / 1000;
                    px_round(x - 3, y - 3, 6, 6, 3, i % 15 ? g.mu : g.tx, g.card);
                }
                hand(cx, cy, (h % 12) * 5 + m / 12, R * 5 / 10, 6, g.tx, g.card);
                hand(cx, cy, m, R * 8 / 10, 4, g.tx, g.card);
                hand(cx, cy, s, R * 85 / 100, 2, 0xff9500, g.card);
                px_round(cx - 6, cy - 6, 12, 12, 6, 0xff9500, g.card);
                char t[9]; two_px(t, h); t[2] = ':'; two_px(t + 3, m); t[5] = ':'; two_px(t + 6, s); t[8] = 0;
                char d[16]; rtc_date_str(d);
                int y = cy + R + 14;
                px_text(cx - px_text_w(t, 32, 1) / 2, y, t, 32, 1, g.tx, g.bg, g.W);
                y += px_text_h(32, 1) + 2;
                char up[40] = "Up for "; uint32_t u = get_ticks() / 100; char b[12];
                gx_u2s(u / 3600, b); strcat(up, b); strcat(up, " h "); gx_u2s(u / 60 % 60, b); strcat(up, b); strcat(up, " min   ");
                strcat(up, d);
                if(y + px_text_h(g.fp, 0) < g.bot) px_text(cx - px_text_w(up, g.fp, 0) / 2, y, up, g.fp, 0, g.mu, g.bg, g.W);
            } else if(tab == 3){
                if(alarms_page(&g, &in)) dirty = 1;
                in.pressed = in.released = in.wheel = in.dbl = 0;
                if(A_edit >= 0){                /* Esc goes back to the list, the X closes */
                    if(in.key == 0x1B && !chrome_take_close()){ A_edit = -1; dirty = 1; in.key = -1; }
                    else if(in.key != 0x1B) in.key = -1;
                } else if(in.key != 0x1B && in.key != '\t' && in.key != 'q' && in.key != 'Q') in.key = -1;
            } else {
                int going = tab == 1 ? running : trun;
                uint32_t el = tab == 1 ? acc + (running ? now - base : 0) : tleft;
                char t[16]; uint32_t sec = el / 100; int n = 0;
                if(sec >= 3600){ gx_u2s(sec / 3600, t); n = (int)strlen(t); t[n++] = ':'; }
                two_px(t + n, sec / 60 % 60); n += 2; t[n++] = ':'; two_px(t + n, sec % 60); n += 2;
                t[n++] = '.'; two_px(t + n, el % 100); n += 2; t[n] = 0;
                int big = 48;
                int cy = top + 30;
                uint32_t col = tab == 2 && rang ? 0xff3b30 : g.tx;
                px_text((g.W - px_text_w(t, big, 1)) / 2, cy, t, big, 1, col, g.bg, g.W);
                cy += px_text_h(big, 1) + 30;
                const char *l1 = going ? "Stop" : (tab == 2 && rang ? "OK" : "Start");
                const char *l2 = tab == 1 ? (going ? "Lap" : "Reset") : "Reset";
                int w1 = gx_button_w(&g, l1), w2 = gx_button_w(&g, l2);
                int bx = (g.W - w1 - w2 - 16) / 2;
                int k1 = gx_button(&g, bx, cy, l2, 0, &in), k2 = gx_button(&g, bx + w2 + 16, cy, l1, 1, &in);
                if(k2) in.key = ' ';
                if(k1) in.key = (tab == 1 && running) ? 'l' : 'r';
                cy += px_text_h(g.fp, 1) + 40;
                if(tab == 1){
                    /* the newest first; the fastest green and the slowest red, from three on */
                    int lh = px_text_h(g.fp, 0) + 14, x0 = g.W / 2 - 190, fast = -1, slow = -1, copy = 0;
                    if(nlaps && !running){
                        int w = gx_button_w(&g, "Copy laps");
                        copy = gx_button(&g, (g.W - w) / 2, g.bot - px_text_h(g.fp, 1) - 14, "Copy laps", 0, &in);
                    }
                    for(int i = 0; i < nlaps && nlaps > 2; i++){
                        uint32_t t = LAP(i);
                        if(fast < 0 || t < LAP(fast)) fast = i;
                        if(slow < 0 || t > LAP(slow)) slow = i;
                    }
                    if(fast >= 0 && LAP(fast) == LAP(slow)) fast = slow = -1;
                    int fit = (g.bot - cy - (nlaps && !running ? px_text_h(g.fp, 1) + 24 : 0)) / lh;
                    if(fit < 0) fit = 0;
                    if(ltop > nlaps - fit) ltop = nlaps - fit;
                    if(ltop < 0) ltop = 0;
                    for(int i = nlaps - 1 - ltop, y = cy; i >= 0 && i > nlaps - 1 - ltop - fit; i--, y += lh){
                        char l[12] = "Lap "; char b[8]; gx_u2s((uint32_t)i + 1, b); strcat(l, b);
                        uint32_t c = i == fast ? 0x34c759 : i == slow ? 0xff453a : g.tx;
                        char lb[16], tb[16]; lap_str(LAP(i), lb); lap_str(laps[i], tb);
                        px_text(x0, y, l, g.fp, 0, g.mu, g.bg, 90);
                        if(i == fast || i == slow) px_text(x0 + 80, y, i == fast ? "fastest" : "slowest", g.fp, 0, c, g.bg, 90);
                        px_text(x0 + 250 - px_text_w(lb, g.fp, 1), y, lb, g.fp, 1, c, g.bg, 150);
                        px_text(x0 + 380 - px_text_w(tb, g.fp, 0), y, tb, g.fp, 0, g.mu, g.bg, 150);
                        px_fill(x0, y + lh - 8, 380, 1, g.card2);
                    }
                    if(fit > 0 && nlaps > fit){ prect_t sb = { x0 + 392, cy, 4, fit * lh }; int was_top = ltop; pxui_scrollbar(sb, nlaps, fit, &ltop, &in); if(ltop != was_top) dirty = 1; }
                    if(copy){
                        char all[LAPS * 36]; all[0] = 0;
                        for(int i = 0; i < nlaps; i++){ char b[16]; strcat(all, "Lap "); gx_u2s((uint32_t)i + 1, b); strcat(all, b); strcat(all, "\t"); lap_str(LAP(i), b); strcat(all, b); strcat(all, "\t"); lap_str(laps[i], b); strcat(all, b); strcat(all, "\n"); }
                        clip_set(all, (int)strlen(all)); toast_success("Laps copied");
                    }
                } else {
                    char st[40] = "Set to "; char b[8]; gx_u2s(tset / 6000, b); strcat(st, b); strcat(st, " min");
                    if(tset / 100 % 60){ strcat(st, " "); gx_u2s(tset / 100 % 60, b); strcat(st, b); strcat(st, " s"); }
                    px_text((g.W - px_text_w(st, g.fp, 0)) / 2, cy, st, g.fp, 0, g.mu, g.bg, g.W);
                    /* the times that are asked for most */
                    static const uint8_t pre[8] = { 1, 3, 5, 10, 15, 25, 45, 60 };
                    int pw = 0, py = cy + px_text_h(g.fp, 0) + 18; char pl[8];
                    for(int i = 0; i < 8; i++){ gx_u2s(pre[i], pl); strcat(pl, " min"); pw += gx_button_w(&g, pl) + 8; }
                    int per = pw - 8 <= g.W - 36 ? 8 : 4;
                    for(int r = 0; r * per < 8 && !trun; r++){
                        int w = -8; for(int i = 0; i < per; i++){ gx_u2s(pre[r * per + i], pl); strcat(pl, " min"); w += gx_button_w(&g, pl) + 8; }
                        int x = (g.W - w) / 2, yy = py + r * (px_text_h(g.fp, 1) + 22);
                        if(yy + px_text_h(g.fp, 1) + 14 > g.bot) break;
                        for(int i = 0; i < per; i++){
                            uint32_t v = pre[r * per + i]; gx_u2s(v, pl); strcat(pl, " min");
                            if(gx_button(&g, x, yy, pl, tset == v * 6000, &in)){ if(rang) alarms_silence(0); rang = 0; tset = tleft = v * 6000; dirty = 1; }
                            x += gx_button_w(&g, pl) + 8;
                        }
                    }
                }
            }
            gx_end();
        }
        task_set_policy(running ? TP_RUN : TP_PAUSE);
        int k = in.key;
        if(k < 0){
            pxui_poll(&in); k = in.key;
            if(k < 0 && !in.pressed && !in.released){
                if(pxui_hover_news(&in)) dirty = 1;
                else kpoll_sleep_ms(30);
                continue;
            }
            dirty = 1;
            if(k < 0) continue;     /* a click: drawn and handled in the next frame */
            if(tab == 3 && k != KEY_RESIZE) continue;               /* and the Alarms page's keys */
        }
        /* the click too: a button gives a key above, and it was given again in
           every frame, for ever (v0.9.21.2) */
        in.key = -1; in.pressed = in.released = in.dbl = 0; dirty = 1;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == '\t'){ static const uint8_t next[4] = { 3, 2, 0, 1 }; tab = next[tab]; continue; }
        if(tab == 0 || tab == 3) continue;
        if(k == ' '){
            if(tab == 1){ if(running){ acc += get_ticks() - base; running = 0; } else { base = get_ticks(); running = 1; } }
            else { if(rang){ rang = 0; tleft = tset; alarms_silence(0); }
                   else if(timer_running()){ tleft = timer_left(); timer_end(); was = 0; }
                   else if(tleft) timer_begin(tleft); }
        }
        if(k == 'l' || k == 'L'){ if(tab == 1 && running && nlaps < LAPS){ laps[nlaps++] = acc + get_ticks() - base; ltop = 0; } }
        if(k == 'r' || k == 'R'){ if(tab == 1){ running = 0; acc = 0; nlaps = 0; } else { timer_end(); was = 0; rang = 0; tleft = tset; } }
        if(tab == 1 && k == KEY_DOWN) ltop++;
        if(tab == 1 && k == KEY_UP && ltop) ltop--;
        if(tab == 2 && !timer_running() && (k == KEY_UP || k == KEY_DOWN || k == KEY_LEFT || k == KEY_RIGHT)){
            uint32_t by = k == KEY_UP || k == KEY_DOWN ? 6000 : 1000;
            if((k == KEY_UP || k == KEY_RIGHT) && tset + by <= 99 * 6000) tset += by;
            if((k == KEY_DOWN || k == KEY_LEFT) && tset >= by + 1000) tset -= by;
            tleft = tset; rang = 0;
        }
    }
    task_set_policy(running ? TP_RUN : TP_PAUSE);
    return 1;
}

/* v0.9.21.2: a note shows whole, on up to four lines. Where the next line of
   it starts, or 0 at the end; out gets this one. */
static const char *note_line(const char *s, int fp, int w, char *out){
    int n = 0, sp = -1, x = 0; char one[2] = { 0, 0 };
    for(; s[n]; n++){
        one[0] = s[n]; x += px_text_w(one, fp, 0);
        if(x > w && n) break;
        if(s[n] == ' ') sp = n;
    }
    if(!s[n]){ strcpy(out, s); return 0; }
    if(sp > 0) n = sp;                    /* between two words, or in the middle of a long one */
    memcpy(out, s, (size_t)n); out[n] = 0;
    while(s[n] == ' ') n++;
    return s[n] ? s + n : 0;
}
#define NOTE_LINES 4
static int note_rows(const char *s, int fp, int w){
    char l[NOTE_LEN]; int n = 0;
    while(s && n < NOTE_LINES){ s = note_line(s, fp, w, l); n++; }
    return n;
}
static int note_has(const char *s, const char *q){          /* small letters or capitals */
    int l = (int)strlen(q);
    for(; *s; s++){
        int k = 0;
        for(; k < l; k++){ char a = s[k], b = q[k]; if(a >= 'A' && a <= 'Z') a = (char)(a + 32); if(b >= 'A' && b <= 'Z') b = (char)(b + 32); if(a != b) break; }
        if(k == l) return 1;
    }
    return !l;
}
static void note_remove(int i){ for(; i < nnotes - 1; i++) memcpy(notes[i], notes[i + 1], NOTE_LEN); nnotes--; }
static void note_top(int i){
    char t[NOTE_LEN]; memcpy(t, notes[i], NOTE_LEN);
    for(; i > 0; i--) memcpy(notes[i], notes[i - 1], NOTE_LEN);
    memcpy(notes[0], t, NOTE_LEN);
}
int app_notes_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    pxui_take_wheel(1);
    if(!pxui_begin()){ pxui_take_wheel(0); return 0; }
    pxui_end();
    notes_load();
    char nb[NOTE_LEN] = "", fb[40] = ""; int focus = 1, sel = -1, top = 0, find = 0, follow = 0;   /* sel: a note; top: a row of cards */
    static const char NOT_SAVED[] = "Could not save. Is this a live session?";
    const char *msg = 0;
    for(;;){
        if(!gx_begin(&g, "Notes", find ? "Type a word that is in the note   Esc shows all of them again"
                                       : "Enter adds   Double-click changes a note   Ctrl+F finds   Delete removes   Esc closes")) break;
        pxui_hover_hits();
        int th = px_text_h(g.fp, 0), fh = th + 16, bh = px_text_h(g.fp, 1) + 14;
        const char *fl = find ? "Show all" : "Find";
        int fw = gx_button_w(&g, fl) + 10, flip = gx_button(&g, g.W - 18 - fw + 10, g.top + 1, fl, 0, &in);
        prect_t f = { 18, g.top, g.W - 36 - fw, fh };
        int add = find ? (pxui_textfield(f, fb, sizeof fb, &focus, "Find...", &in), 0) : pxui_textfield(f, nb, NOTE_LEN, &focus, "New note...", &in);
        uint8_t ix[NOTES_MAX]; int n = 0, at = -1;       /* the ones that show, now that a letter was typed */
        for(int i = 0; i < nnotes; i++) if(!find || note_has(notes[i], fb)){ if(i == sel) at = n; ix[n++] = (uint8_t)i; }
        if(at < 0) sel = -1;
        char cnt[8]; gx_u2s((uint32_t)n, cnt); gx_chip(&g, find ? "Found" : "Notes", cnt);
        int y = g.top + fh + 14, bot = g.bot - (sel >= 0 || msg ? bh + 8 : 0), cols = g.W > 760 ? 2 : 1;
        int cw = (g.W - 36 - (cols - 1) * 12) / cols, rows = (n + cols - 1) / cols;
        static const uint32_t tint[4] = { 0xffd60a, 0x34c759, 0x0a84ff, 0xff9f0a };
        int open = -1, act = 0, fit = 0;
        if(!n) px_text(18, y + 10, find ? "No note has that in it." : "No notes yet. Type one above.", g.fp, 0, g.mu, g.bg, g.W - 36);
        if(in.wheel) top -= in.wheel;
        if(top >= rows) top = rows - 1;
        if(top < 0) top = 0;
        if(follow && at >= 0 && at / cols < top) top = at / cols;
        for(int r = top; r < rows; r++){
            int hi = 1;
            for(int c = 0; c < cols && r * cols + c < n; c++){ int k = note_rows(notes[ix[r * cols + c]], g.fp, cw - 38); if(k > hi) hi = k; }
            int ch = hi * (th + 3) + 19;
            if(y + ch > bot && r > top) break;
            for(int c = 0; c < cols && r * cols + c < n; c++){
                int i = ix[r * cols + c], x = 18 + c * (cw + 12);
                prect_t q = { x, y, cw, ch };
                int ov = pxui_hit(q, &in);
                uint32_t b = i == sel ? gx_mix(g.card, g.acc, 50) : ov ? gx_mix(g.card, g.tx, 12) : g.card;
                px_round(x, y, cw, ch, 10, b, g.bg);
                px_fill(x + 10, y + 8, 4, ch - 16, tint[i & 3]);
                char l[NOTE_LEN]; const char *s = notes[i];
                for(int k = 0; s && k < NOTE_LINES; k++){ s = note_line(s, g.fp, cw - 38, l); px_text(x + 24, y + 11 + k * (th + 3), l, g.fp, 0, g.tx, b, cw - 30); }
                if(ov && in.pressed){ sel = i; focus = 0; msg = 0; if(in.dbl) open = i; }
            }
            y += ch + 10; fit++;
        }
        if(rows > fit){ prect_t sb = { g.W - 14, g.top + fh + 14, 4, bot - g.top - fh - 14 }; pxui_scrollbar(sb, rows, fit, &top, &in); }
        if(msg) px_text(18, g.bot - th - 4, msg, g.fp, 0, 0xff453a, g.bg, g.W - 36);
        else if(sel >= 0){
            static const char *const what[4] = { "Change", "Copy", "To the top", "Delete" };
            for(int i = 0, x = 18; i < 4; i++){ if(gx_button(&g, x, g.bot - bh, what[i], 0, &in)) act = i + 1; x += gx_button_w(&g, what[i]) + 10; }
        }
        gx_end();
        if(follow && at >= 0 && at / cols >= top + fit && fit){ top++; continue; }          /* down to the chosen one */
        follow = 0;
        if(flip){ find = !find; fb[0] = 0; focus = 1; top = 0; memset(&in, 0, sizeof in); in.key = -1; continue; }
        if(add && nb[0]){
            if(nnotes >= NOTES_MAX) msg = NOTES_FULL;
            else { memcpy(notes[nnotes], nb, NOTE_LEN); nnotes++; nb[0] = 0; msg = notes_save() ? 0 : NOT_SAVED; top = nnotes; }
            memset(&in, 0, sizeof in); in.key = -1; continue;
        }
        if(!focus && sel >= 0 && (in.key == '\n' || in.key == '\r')) open = sel;
        if(act == 1) open = sel;
        if(open >= 0){
            char b[NOTE_LEN]; memcpy(b, notes[open], NOTE_LEN);
            if(pxui_prompt("Change note", "The note:", b, NOTE_LEN, 0)){ memcpy(notes[open], b, NOTE_LEN); msg = notes_save() ? 0 : NOT_SAVED; }
            memset(&in, 0, sizeof in); in.key = -1; continue;
        }
        if(act == 2 || (!focus && sel >= 0 && in.key == 3)){ clip_set(notes[sel], (int)strlen(notes[sel])); toast_success("Copied"); }
        if(act == 3){ note_top(sel); sel = 0; top = 0; msg = notes_save() ? 0 : NOT_SAVED; }
        if(act == 4 || (sel >= 0 && !focus && (in.key == KEY_DEL || in.key == 127 || in.key == '\b'))){ note_remove(sel); if(sel >= nnotes) sel = nnotes - 1; msg = notes_save() ? 0 : NOT_SAVED; act = 4; }
        if(act){ memset(&in, 0, sizeof in); in.key = -1; continue; }
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(k == 0x1B){
            if(chrome_take_close() || !find) break;
            find = 0; fb[0] = 0; focus = 1; in.key = -1; continue;
        }
        if(k == 6){ find = 1; focus = 1; top = 0; sel = -1; in.key = -1; continue; }       /* Ctrl+F */
        int to = !focus && at >= 0 ? k == KEY_UP ? at - cols : k == KEY_DOWN ? at + cols : k == KEY_LEFT ? at - 1 : k == KEY_RIGHT ? at + 1 : at : at;
        if(focus && n && k == KEY_DOWN){ to = 0; focus = 0; at = -1; }
        if(to != at && to >= 0 && to < n){ sel = ix[to]; follow = 1; msg = 0; }
        if(k >= 32 && k < 127 && !focus){ focus = 1; sel = -1; char *e = find ? fb : nb; int cap = find ? (int)sizeof fb : NOTE_LEN, l = (int)strlen(e); if(l < cap - 1){ e[l] = (char)k; e[l + 1] = 0; } in.key = -1; }
    }
    pxui_take_wheel(0);
    return 1;
}

/* Calendar: a month at a time, today marked, Left/Right or the arrows
   on screen for the month before or after, T back to today. v0.9.21.2: the
   number of each week, and the Reminders of a day, with a dot on it. */
static int cal_new(int y, int m, int d){                  /* a reminder on that day; 1: there is one more */
    reminder_t r; memset(&r, 0, sizeof r);
    static const char *const ok[] = { "OK" };
    if(rem_count >= REM_MAX){ pxui_dialog("Calendar", "Reminders is full. Delete one there first.", ok, 1); return 0; }
    if(!pxui_prompt("New reminder", "What is it?", r.text, REM_TEXT - 1, 0)) return 0;
    char t[24] = ""; const char *msg = "Like 14:30. Empty is the whole day";
    for(;;){
        if(!pxui_prompt_any("At what time?", msg, t, sizeof t, 0)) return 0;
        reminder_t c = r;
        if(!t[0] || (reminders_parse(t, &c) && !c.rep && strchr(t, ':'))){ r.due_h = t[0] ? c.due_h : 0; r.due_min = t[0] ? c.due_min : 0; break; }
        msg = "That is not a time. Like 14:30, or leave it empty";
    }
    if(rem_count >= REM_MAX) return 0;
    r.due_y = y; r.due_mo = m; r.due_d = d;
    reminders[rem_count] = r; rem_alerted[rem_count] = 0; rem_count++;
    reminders_save();
    return 1;
}
int app_calendar_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    pxui_take_wheel(1);
    if(!pxui_begin()){ pxui_take_wheel(0); return 0; }
    pxui_end();
    static const char *const mn[12] = { "January", "February", "March", "April", "May", "June", "July",
                                        "August", "September", "October", "November", "December" };
    static const char *const dn[7] = { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" };
    uint8_t td, tm; uint16_t ty; rtc_get_date(&td, &tm, &ty);
    int y = ty, m = tm, pick = td;
    for(;;){
        if(!gx_begin(&g, "Calendar", "Left/Right a month   Up/Down a year   T today   N new reminder   Esc closes")) break;
        pxui_hover_hits();
        char title[24]; strcpy(title, mn[m - 1]); strcat(title, " "); char yb[8]; gx_u2s((uint32_t)y, yb); strcat(title, yb);
        int ty0 = g.top, side = g.W > 640 ? (g.W > 1000 ? 320 : g.W / 3) : 0, mw = g.W - side;     /* the day's list on the right, when there is room */
        px_text(18, ty0, title, 32, 1, g.tx, g.bg, mw - 200);
        int bw = gx_button_w(&g, "Today"), bx = mw - 18 - bw;
        int go_today = gx_button(&g, bx, ty0 + 4, "Today", 0, &in);
        int nx = gx_button(&g, bx - 8 - gx_button_w(&g, ">"), ty0 + 4, ">", 0, &in);
        int pv = gx_button(&g, bx - 16 - gx_button_w(&g, ">") - gx_button_w(&g, "<"), ty0 + 4, "<", 0, &in);
        int gy = ty0 + px_text_h(32, 1) + 18, sp = g.fp > 12 ? g.fp - 2 : g.fp, wkw = px_text_w("00", sp, 0) + 14, x0 = 18 + wkw;
        int cw = (mw - 18 - x0) / 7, rh0 = px_text_h(g.fp, 1) + 10, first = (cal_dow(y, m, 1) + 6) % 7, nd = cal_mdays(y, m);
        int rows = (first + nd + 6) / 7;
        int ch = (g.bot - gy - rh0) / (rows < 5 ? 5 : rows); if(ch > cw) ch = cw; if(ch < px_text_h(g.fp, 0) + 8) ch = px_text_h(g.fp, 0) + 8;
        for(int i = 0; i < 7; i++) px_text(x0 + i * cw + (cw - px_text_w(dn[i], g.fp, 1)) / 2, gy, dn[i], g.fp, 1, i >= 5 ? g.mu : g.tx, g.bg, cw);
        for(int r = 0; r < rows; r++){
            char s[4]; int d = r * 7 - first + 1; gx_u2s((uint32_t)cal_week(y, m, d < 1 ? 1 : d), s);
            px_text(18 + wkw - 10 - px_text_w(s, sp, 0), gy + rh0 + r * ch + (ch - px_text_h(sp, 0)) / 2, s, sp, 0, gx_mix(g.bg, g.mu, 150), g.bg, wkw);
        }
        for(int d = 1; d <= nd; d++){
            int cell = first + d - 1, x = x0 + (cell % 7) * cw, yy = gy + rh0 + (cell / 7) * ch;
            prect_t r = { x + 3, yy + 3, cw - 6, ch - 6 };
            int ov = pxui_hit(r, &in);
            if(ov && in.released) pick = d;
            int today = d == td && m == tm && y == ty;
            uint32_t b = today ? 0xff3b30 : d == pick ? g.card2 : ov ? g.card : g.bg;
            if(today && d == pick) px_round(r.x - 2, r.y - 2, r.w + 4, r.h + 4, 12, g.tx, g.bg);
            if(b != g.bg) px_round(r.x, r.y, r.w, r.h, 10, b, g.bg);
            char s[4]; gx_u2s((uint32_t)d, s);
            int fs = ch > 50 ? g.fp + 4 : g.fp, sh = px_text_h(fs, today), sy = yy + (ch - sh) / 2, n = 0;
            px_text(x + (cw - px_text_w(s, fs, today)) / 2, sy, s, fs, today, today ? 0xffffff : (cell % 7 >= 5 ? g.mu : g.tx), b, cw);
            for(int i = 0; i < rem_count && n < 3; i++) if(!reminders[i].done && reminders_on(&reminders[i], y, m, d)) n++;
            for(int i = 0; i < n && sy + sh + 5 < yy + ch - 3; i++) px_round(x + cw / 2 - n * 4 + i * 8 + 1, sy + sh, 5, 5, 2, today ? 0xffffff : 0xff9f0a, b);
        }
        int make = 0;
        if(side){
            int px0 = mw, pw = side - 18, py = ty0, lh = px_text_h(g.fp, 0), bh = px_text_h(g.fp, 1) + 14, n = 0;
            px_round(px0, py, pw, g.bot - py, 14, g.card, g.bg);
            static const char *const full[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
            char t[40]; gx_u2s((uint32_t)pick, yb); strcpy(t, full[cal_dow(y, m, pick)]); strcat(t, " "); strcat(t, yb); strcat(t, " "); strcat(t, mn[m - 1]);
            px_text(px0 + 16, py + 14, t, g.fp + 2, 1, g.tx, g.card, pw - 32);
            strcpy(t, "Week "); gx_u2s((uint32_t)cal_week(y, m, pick), yb); strcat(t, yb);
            px_text(px0 + 16, py + 18 + px_text_h(g.fp + 2, 1), t, g.fp, 0, g.mu, g.card, pw - 32);
            int ly = py + 34 + px_text_h(g.fp + 2, 1) + lh, end = g.bot - bh - 24, more = 0;
            for(int pass = 0; pass < 1441; ){                          /* by time: the earliest that was not shown yet */
                int next = 1441;
                for(int i = 0; i < rem_count; i++){
                    reminder_t *r = &reminders[i]; int at = r->due_h * 60 + r->due_min;
                    if(!reminders_on(r, y, m, pick) || at < pass) continue;
                    if(at > pass){ if(at < next) next = at; continue; }
                    n++;
                    if(ly + lh * 2 + 8 > end){ more++; continue; }
                    px_fill(px0 + 16, ly + 2, 3, lh * 2, r->done ? g.mu : 0xff9f0a);
                    char when[24] = "All day";
                    if(at){ two_px(when, (uint32_t)r->due_h); when[2] = ':'; two_px(when + 3, (uint32_t)r->due_min); when[5] = 0; }
                    if(r->done) strcat(when, ", done"); else if(r->rep) strcat(when, ", repeats");
                    px_text(px0 + 28, ly, r->text, g.fp, 1, r->done ? g.mu : g.tx, g.card, pw - 44);
                    px_text(px0 + 28, ly + lh + 2, when, g.fp, 0, g.mu, g.card, pw - 44);
                    ly += lh * 2 + 14;
                }
                pass = next;
            }
            if(!n) px_text(px0 + 16, ly, "Nothing on this day", g.fp, 0, g.mu, g.card, pw - 32);
            if(more){ strcpy(t, "and "); gx_u2s((uint32_t)more, yb); strcat(t, yb); strcat(t, " more in Reminders"); px_text(px0 + 16, end - lh + 2, t, g.fp, 0, g.mu, g.card, pw - 32); }
            make = gx_button(&g, px0 + 16, g.bot - bh - 14, "New reminder", 1, &in);
        }
        gx_end();
        if(make || in.key == 'n' || in.key == 'N'){ cal_new(y, m, pick); memset(&in, 0, sizeof in); in.key = -1; continue; }
        if(go_today){ y = ty; m = tm; pick = td; in.key = -1; in.released = 0; continue; }
        if(nx){ if(++m > 12){ m = 1; y++; } if(pick > cal_mdays(y, m)) pick = cal_mdays(y, m); in.released = 0; continue; }
        if(pv){ if(--m < 1){ m = 12; y--; } if(pick > cal_mdays(y, m)) pick = cal_mdays(y, m); in.released = 0; continue; }
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == KEY_RIGHT || in.wheel < 0){ if(++m > 12){ m = 1; y++; } }
        if(k == KEY_LEFT || in.wheel > 0){ if(--m < 1){ m = 12; y--; } }
        if(k == KEY_UP && y > 1970) y--;
        if(k == KEY_DOWN && y < 9998) y++;
        if(k == 't' || k == 'T'){ y = ty; m = tm; pick = td; }
        if(pick > cal_mdays(y, m)) pick = cal_mdays(y, m);
    }
    pxui_take_wheel(0);
    return 1;
}
#endif /* HD_NO_PX */
