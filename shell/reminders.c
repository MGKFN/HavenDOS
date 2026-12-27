/* shell/reminders.c -- the Reminders: the list, its file, the warnings, and the
   app in pixels. Its text version is in shell/desktop.c. Also built for ring
   3 (ring3/builtin.c), where the app has a list of its own and the file is
   what the two share. */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "vga.h"
#include "wm.h"
#include "pxgx.h"
#include "rtc.h"
#include "toast.h"
#include "chrome.h"
#include "reminders.h"

extern int     vfs_read(const char *, char *, uint32_t);
extern int     vfs_write(const char *, const char *, uint32_t);
extern int32_t vfs_file_size(const char *);
extern void    notif_push(const char *);

/* ═══════════════════════════════════════════════════════════════
   REMINDERS — persistent, due-date aware, past-due alerts
   File format (.reminders): one line per reminder:
     STATUS|DUE_YYYY-MM-DD HH:MM|TEXT
   STATUS: 0=pending 1=done
   DUE: "0000-00-00 00:00" = no due date
   A TEXT that ends in "|daily", "|weekly", "|monthly 31" or "|yearly" comes
   back (v0.9.21.2). An older HavenDOS shows those words as part of the text.
   ═══════════════════════════════════════════════════════════════ */
reminder_t reminders[REM_MAX];
int        rem_count;
int        rem_alerted[REM_MAX];

#define REM_FILE ".reminders"
#define REM_LINE 96                      /* the longest line, with its repeat */

/* ── days ── */
int cal_dow(int y, int m, int d){          /* 0 Sunday (Sakamoto) */
    static const int t[12]={0,3,2,5,0,3,5,1,4,6,2,4};
    if(m<3) y--;
    return (y+y/4-y/100+y/400+t[m-1]+d)%7;
}
int cal_mdays(int y, int m){
    static const int n[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    return m==2&&((y%4==0&&y%100)||y%400==0)?29:n[m-1];
}
void cal_add(int *y, int *m, int *d, int days){
    *d+=days;
    while(*d>cal_mdays(*y,*m)){ *d-=cal_mdays(*y,*m); if(++*m>12){ *m=1; ++*y; } }
}
static int yday(int y, int m, int d){ for(int i=1;i<m;i++) d+=cal_mdays(y,i); return d; }
int cal_week(int y, int m, int d){
    int w=(yday(y,m,d)-(cal_dow(y,m,d)+6)%7+9)/7;               /* the week its Thursday is in */
    if(w<1) return cal_week(y-1,12,31);
    if(w==53&&(cal_dow(y,12,31)+6)%7<3) return 1;
    return w;
}

static const char *const REP_FILE[5]={"","|daily","|weekly","|monthly","|yearly"};
static const char *const REP_SAY[5]={"","every day","every week","every month","every year"};

/* the repeat at the end of a line's text, taken off it */
static void rep_take(reminder_t *r){
    char *bar=0;
    for(char *p=r->text;*p;p++) if(*p=='|') bar=p;
    if(!bar) return;
    for(int i=1;i<5;i++){
        int l=(int)strlen(REP_FILE[i]);
        if(strncmp(bar,REP_FILE[i],(size_t)l)) continue;
        if(i==REP_MONTH&&bar[l]==' '){ int v=atoi(bar+l+1); if(v<1||v>31) return; r->rep_d=(uint8_t)v; }
        else if(bar[l]) return;
        r->rep=(uint8_t)i; *bar=0;
        return;
    }
}

void reminders_save(void){
    /* Format each reminder as one text line */
    char buf[REM_MAX * REM_LINE + 4];
    int  bp = 0;
    for(int i = 0; i < rem_count; i++){
        reminder_t *r = &reminders[i];
        /* STATUS */
        buf[bp++] = r->done ? '1' : '0';
        buf[bp++] = '|';
        /* DUE: YYYY-MM-DD HH:MM */
        char tmp[6];
        /* year */
        utoa((uint32_t)(r->due_y), tmp, 10);
        if(r->due_y < 1000){ buf[bp++]='0'; }
        if(r->due_y < 100 ) { buf[bp++]='0'; }
        if(r->due_y < 10  ) { buf[bp++]='0'; }
        for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]='-';
        if(r->due_mo<10) buf[bp++]='0';
        utoa((uint32_t)r->due_mo,tmp,10); for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]='-';
        if(r->due_d<10) buf[bp++]='0';
        utoa((uint32_t)r->due_d,tmp,10);  for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]=' ';
        if(r->due_h<10) buf[bp++]='0';
        utoa((uint32_t)r->due_h,tmp,10);  for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]=':';
        if(r->due_min<10) buf[bp++]='0';
        utoa((uint32_t)r->due_min,tmp,10);for(int j=0;tmp[j];j++) buf[bp++]=tmp[j];
        buf[bp++]='|';
        /* TEXT */
        for(int j=0;r->text[j]&&j<REM_TEXT-1;j++) buf[bp++]=r->text[j];
        if(r->rep&&r->due_y>0){
            for(const char *q=REP_FILE[r->rep];*q;q++) buf[bp++]=*q;
            if(r->rep==REP_MONTH&&r->rep_d){ buf[bp++]=' '; utoa(r->rep_d,tmp,10); for(int j=0;tmp[j];j++) buf[bp++]=tmp[j]; }
        }
        buf[bp++]='\n';
    }
    buf[bp]=0;
    vfs_write(REM_FILE, buf, (uint32_t)bp);
}

void reminders_load(void){
    char buf[REM_MAX * REM_LINE + 4];
    int n = vfs_read(REM_FILE, buf, sizeof(buf)-1);
    if(n <= 0) return;
    buf[n] = 0;
    rem_count = 0;
    char *line = buf;
    while(*line && rem_count < REM_MAX){
        /* Find end of line */
        char *end = line;
        while(*end && *end != '\n') end++;
        char saved = *end; *end = 0;

        reminder_t *r = &reminders[rem_count];
        memset(r, 0, sizeof(*r));
        rem_alerted[rem_count] = 0;

        /* Parse: STATUS|DUE|TEXT */
        char *p = line;
        r->done = (*p == '1') ? 1 : 0;
        p++;
        if(*p == '|') p++;
        /* DUE: YYYY-MM-DD HH-MM */
        r->due_y   = atoi(p); p+=5;
        r->due_mo  = atoi(p); p+=3;
        r->due_d   = atoi(p); p+=3;
        r->due_h   = atoi(p); p+=3;
        r->due_min = atoi(p); p+=3;
        if(*p == '|') p++;
        /* TEXT, and how often */
        {
            char *bar=0; for(char *q=p;*q;q++) if(*q=='|') bar=q;
            reminder_t t; memset(&t,0,sizeof t);
            if(bar){ strncpy(t.text,bar,REM_TEXT-1); rep_take(&t); }
            if(t.rep&&r->due_y>0&&r->due_mo>=1&&r->due_mo<=12&&r->due_d>=1){ r->rep=t.rep; r->rep_d=t.rep_d; *bar=0; }
        }
        int j=0;
        while(*p && j < REM_TEXT-1) r->text[j++] = *p++;
        r->text[j] = 0;

        if(r->text[0]) rem_count++;

        *end = saved;
        line = end;
        if(*line == '\n') line++;
    }
}

/* The file was written by the app in ring 3: the list the desktop warns from
   follows, and nobody is told twice about the same one. */
void reminders_reload(void){
    static reminder_t was[REM_MAX]; static int told[REM_MAX];
    int n=rem_count;
    memcpy(was,reminders,sizeof was); memcpy(told,rem_alerted,sizeof told);
    reminders_load();
    if(!vfs_file_size(REM_FILE)) rem_count=0;                  /* the last one is gone */
    for(int i=0;i<rem_count;i++){
        reminder_t *r=&reminders[i];
        if(r->done) rem_alerted[i]=1;
        for(int k=0;k<n;k++)
            if(told[k]&&!strcmp(was[k].text,r->text)&&was[k].due_y==r->due_y&&was[k].due_mo==r->due_mo&&was[k].due_d==r->due_d&&
               was[k].due_h==r->due_h&&was[k].due_min==r->due_min) rem_alerted[i]=1;
    }
}

static int rem_past(const reminder_t *r){
    uint8_t d,mo,h,m,s; uint16_t y;
    if(r->due_y==0) return 0;                                   /* no due date set */
    rtc_get_date(&d,&mo,&y);
    rtc_get_time(&h,&m,&s);
    int a[5]={y,mo,d,h,m}, b[5]={r->due_y,r->due_mo,r->due_d,r->due_h,r->due_min};
    for(int i=0;i<5;i++) if(a[i]!=b[i]) return a[i]>b[i];
    return 1;
}

/* Check for past-due reminders, about every second */
void reminders_check(void){
    for(int i=0;i<rem_count;i++){
        reminder_t *r=&reminders[i];
        if(r->done||rem_alerted[i]||!rem_past(r)) continue;
        rem_alerted[i]=1;
        char alert[72]; strcpy(alert,"DUE: "); strcat(alert,r->text);
        toast_warning(alert);
        notif_push(alert);
    }
}

#ifndef RING3_APP
/* From the idle waits (shell/powermgr.c), so with any app in front. Up to
   v0.9.21.1 only the desktop looked, and only while no window was open. */
extern int      vga_wm_on(void), wm_idle_ok(void);
extern uint32_t get_ticks(void);
void reminders_service(void){
    static uint32_t last;
    if(!vga_wm_on()||!wm_idle_ok()||get_ticks()-last<100u) return;
    last=get_ticks();
    reminders_check();
}
#endif

/* ── when: what a person types, and what they read ── */
static const char *const DAY[7]={"sunday","monday","tuesday","wednesday","thursday","friday","saturday"};
static const char *const MON[12]={"january","february","march","april","may","june","july","august","september","october","november","december"};

static int later(const reminder_t *r, const int now[5]){       /* due after now */
    int b[5]={r->due_y,r->due_mo,r->due_d,r->due_h,r->due_min};
    for(int i=0;i<5;i++) if(b[i]!=now[i]) return b[i]>now[i];
    return 0;
}
static void now_is(int now[5]){
    uint8_t d,mo,h,m,s; uint16_t y;
    rtc_get_date(&d,&mo,&y); rtc_get_time(&h,&m,&s);
    now[0]=y; now[1]=mo; now[2]=d; now[3]=h; now[4]=m;
}
/* the next time after this one */
static void rep_step(reminder_t *r){
    if(r->rep==REP_DAY) cal_add(&r->due_y,&r->due_mo,&r->due_d,1);
    else if(r->rep==REP_WEEK) cal_add(&r->due_y,&r->due_mo,&r->due_d,7);
    else {
        int want=r->rep_d?r->rep_d:r->due_d;
        if(r->rep==REP_YEAR) r->due_y++;
        else if(++r->due_mo>12){ r->due_mo=1; r->due_y++; }
        int n=cal_mdays(r->due_y,r->due_mo);
        r->rep_d=(uint8_t)want; r->due_d=want<n?want:n;
    }
}
static int is_word(const char *w, const char *full, int least){  /* the start of it, at least so long */
    int n=(int)strlen(w);
    return n>=least&&n<=(int)strlen(full)&&!strncmp(w,full,(size_t)n);
}
static int number(const char **p){                               /* -1: none there */
    if(**p<'0'||**p>'9') return -1;
    int v=0; while(**p>='0'&&**p<='9'){ if(v<100000) v=v*10+(**p-'0'); ++*p; }
    return v;
}
/* "9:30", "9.30", "9am", "9:30pm" */
static int clock_word(const char *w, int *h, int *m){
    const char *p=w; int a=number(&p), b=0, sep=0;
    if(a<0) return 0;
    if(*p==':'||*p=='.'){ p++; const char *q=p; b=number(&p); if(b<0||p-q!=2) return 0; sep=1; }
    if(!strcmp(p,"am")||!strcmp(p,"pm")){ if(a<1||a>12) return 0; a=a%12+(*p=='p'?12:0); }
    else if(*p||!sep) return 0;
    if(a>23||b>59) return 0;
    *h=a; *m=b;
    return 1;
}
/* "2027-01-15", "15-1", "15/1/2027" */
static int date_word(const char *w, const int now[5], int *y, int *mo, int *d, int *has_y){
    const char *p=w; int a=number(&p); char c=*p;
    if(a<0||(c!='-'&&c!='/')) return 0;
    p++; int b=number(&p), e=-1;
    if(b<0) return 0;
    if(*p==c){ p++; e=number(&p); if(e<0) return 0; }
    if(*p) return 0;
    if(a>31){ if(e<0) return 0; *y=a; *mo=b; *d=e; *has_y=1; }
    else { *d=a; *mo=b; *y=e<0?now[0]:e<100?2000+e:e; *has_y=e>=0; }
    return *mo>=1&&*mo<=12&&*y>=2024&&*y<=9999&&*d>=1&&*d<=cal_mdays(*y,*mo);
}
int reminders_parse(const char *s, reminder_t *r){
    char w[10][12]; int n=0, now[5];
    while(*s){
        while(*s==' '||*s==',') s++;
        if(!*s) break;
        if(n==10) return 0;
        int k=0;
        while(*s&&*s!=' '&&*s!=','){ char c=*s++; if(c>='A'&&c<='Z') c=(char)(c+32); if(k>=11) return 0; w[n][k++]=c; }
        w[n++][k]=0;
    }
    reminder_t t=*r;
    t.due_y=t.due_mo=t.due_d=t.due_h=t.due_min=0; t.rep=t.rep_d=0;
    if(!n){ *r=t; return 1; }
    now_is(now);
    int day=0, clock=0, dow=-1, has_y=1;                         /* day: a date was said */
    for(int i=0;i<n;i++){
        const char *a=w[i], *b=i+1<n?w[i+1]:"", *p=a;
        int v;
        if(!strcmp(a,"at")||!strcmp(a,"on")) continue;
        if(!strcmp(a,"daily")){ t.rep=REP_DAY; continue; }
        if(!strcmp(a,"weekly")){ t.rep=REP_WEEK; continue; }
        if(!strcmp(a,"monthly")){ t.rep=REP_MONTH; continue; }
        if(!strcmp(a,"yearly")){ t.rep=REP_YEAR; continue; }
        if(!strcmp(a,"every")||!strcmp(a,"each")){
            static const char *const u[4]={"day","week","month","year"};
            int hit=0;
            for(int k=0;k<4;k++) if(!strcmp(b,u[k])){ t.rep=(uint8_t)(k+1); i++; hit=1; }
            for(int k=0;k<7&&!hit;k++) if(is_word(b,DAY[k],3)){ t.rep=REP_WEEK; hit=1; }          /* the day itself is read next */
            if(!hit) return 0;
            continue;
        }
        if(!strcmp(a,"today")||is_word(a,"tomorrow",3)){
            if(day++) return 0;
            t.due_y=now[0]; t.due_mo=now[1]; t.due_d=now[2];
            if(a[2]=='m') cal_add(&t.due_y,&t.due_mo,&t.due_d,1);
            continue;
        }
        int found=0;
        for(int k=0;k<7;k++) if(is_word(a,DAY[k],3)){ if(day++) return 0; dow=k; found=1; }
        if(found) continue;
        if(!strcmp(a,"in")){
            p=b; v=number(&p);
            if(v<1||day||clock) return 0;
            const char *u=*p?p:i+2<n?w[i+2]:"";
            i+=*p?1:2;
            int min=!strcmp(u,"m")||is_word(u,"minutes",3)?1:!strcmp(u,"h")||is_word(u,"hours",4)?60:0;
            int days=is_word(u,"days",3)?1:is_word(u,"weeks",4)?7:0;
            if((!min&&!days)||v>5000) return 0;
            t.due_y=now[0]; t.due_mo=now[1]; t.due_d=now[2]; day=1;
            if(min){
                int at=now[3]*60+now[4]+v*min;
                cal_add(&t.due_y,&t.due_mo,&t.due_d,at/1440); at%=1440;
                t.due_h=at/60; t.due_min=at%60; clock=1;
            } else cal_add(&t.due_y,&t.due_mo,&t.due_d,v*days);
            continue;
        }
        if(clock_word(a,&t.due_h,&t.due_min)){ if(clock++) return 0; continue; }
        if(date_word(a,now,&t.due_y,&t.due_mo,&t.due_d,&has_y)){ if(day++) return 0; continue; }
        v=number(&p);
        if(v>=1&&v<=31&&!*p){                                    /* "15 jan 2027" */
            int m=0; for(int k=0;k<12;k++) if(is_word(b,MON[k],3)) m=k+1;
            if(!m||day++) return 0;
            t.due_d=v; t.due_mo=m; t.due_y=now[0]; has_y=0; i++;
            if(i+1<n&&strlen(w[i+1])==4){ const char *q=w[i+1]; int yy=number(&q); if(yy>=2024&&!*q){ t.due_y=yy; has_y=1; i++; } }
            if(v>cal_mdays(has_y?t.due_y:2028,m)) return 0;
            continue;
        }
        return 0;
    }
    if(dow>=0){                                                  /* the next one of that name */
        t.due_y=now[0]; t.due_mo=now[1]; t.due_d=now[2];
        cal_add(&t.due_y,&t.due_mo,&t.due_d,(dow-cal_dow(now[0],now[1],now[2])+7)%7);
        if(!later(&t,now)) cal_add(&t.due_y,&t.due_mo,&t.due_d,7);
    } else if(!day){                                             /* only a time, or only "every day" */
        t.due_y=now[0]; t.due_mo=now[1]; t.due_d=now[2];
        if(!later(&t,now)){ if(t.rep) rep_step(&t); else cal_add(&t.due_y,&t.due_mo,&t.due_d,1); }
    } else if(!has_y){                                           /* without a year: this one, or the next */
        int td[5]={now[0],now[1],now[2],-1,0};
        while(!later(&t,td)||t.due_d>cal_mdays(t.due_y,t.due_mo)) t.due_y++;
    }
    if(t.rep==REP_MONTH||t.rep==REP_YEAR) t.rep_d=(uint8_t)(t.rep_d?t.rep_d:t.due_d);
    *r=t;
    return 1;
}
static void two(char *o, int v){ char b[3]={(char)('0'+v/10%10),(char)('0'+v%10),0}; strcat(o,b); }
void reminders_when(const reminder_t *r, char out[48]){
    int now[5]; char t[8];
    out[0]=0;
    if(r->due_y<=0||r->due_mo<1||r->due_mo>12) return;
    now_is(now);
    int y=now[0], m=now[1], d=now[2], near=-1;
    for(int i=0;i<7;i++){ if(y==r->due_y&&m==r->due_mo&&d==r->due_d){ near=i; break; } cal_add(&y,&m,&d,1); }
    if(near==0) strcpy(out,"Today");
    else if(near==1) strcpy(out,"Tomorrow");
    else if(near>1){ strcpy(out,DAY[cal_dow(y,m,d)]); out[0]=(char)(out[0]-32); }
    else {
        utoa((uint32_t)r->due_d,out,10); strcat(out," ");
        int l=(int)strlen(out); strncat(out,MON[r->due_mo-1],3); out[l]=(char)(out[l]-32);
        if(r->due_y!=now[0]){ strcat(out," "); utoa((uint32_t)r->due_y,t,10); strcat(out,t); }
    }
    if(r->due_h||r->due_min){ strcat(out," "); two(out,r->due_h); strcat(out,":"); two(out,r->due_min); }
    if(r->rep){ strcat(out,", "); strcat(out,REP_SAY[r->rep]); }
}
int reminders_on(const reminder_t *r, int y, int mo, int d){
    if(r->due_y<=0) return 0;
    int k=(y-r->due_y)*400+(mo-r->due_mo)*32+d-r->due_d, last=cal_mdays(y,mo), want=r->rep_d?r->rep_d:r->due_d;
    if(!k) return 1;
    if(k<0||r->done) return 0;
    if(want>last) want=last;
    switch(r->rep){
        case REP_DAY:   return 1;
        case REP_WEEK:  return cal_dow(y,mo,d)==cal_dow(r->due_y,r->due_mo,r->due_d);
        case REP_MONTH: return d==want;
        case REP_YEAR:  return mo==r->due_mo&&d==want;
    }
    return 0;
}
int reminders_tick(int i){
    reminder_t *r=&reminders[i];
    if(r->rep&&r->due_y>0&&!r->done){
        int now[5]; now_is(now);
        do rep_step(r); while(!later(r,now));
        rem_alerted[i]=0;
        return 1;
    }
    r->done=!r->done;
    if(r->done) rem_alerted[i]=1;
    return 0;
}
void reminders_remove(int i){
    for(;i<rem_count-1;i++){ reminders[i]=reminders[i+1]; rem_alerted[i]=rem_alerted[i+1]; }
    rem_count--;
}
/* what is next comes first, then what has no date, then what is done */
static int before(const reminder_t *a, const reminder_t *b){
    if(a->done!=b->done) return !a->done;
    if((a->due_y>0)!=(b->due_y>0)) return a->due_y>0;
    int x[5]={a->due_y,a->due_mo,a->due_d,a->due_h,a->due_min}, y[5]={b->due_y,b->due_mo,b->due_d,b->due_h,b->due_min};
    for(int i=0;i<5;i++) if(x[i]!=y[i]) return x[i]<y[i];
    return 0;
}
static int rem_sort(int sel){                                    /* where the chosen one went */
    for(int i=1;i<rem_count;i++){
        reminder_t r=reminders[i]; int al=rem_alerted[i], k=i;
        while(k>0&&before(&r,&reminders[k-1])){ reminders[k]=reminders[k-1]; rem_alerted[k]=rem_alerted[k-1]; k--; }
        reminders[k]=r; rem_alerted[k]=al;
        if(sel==i) sel=k; else if(sel>=k&&sel<i) sel++;
    }
    return sel;
}

/* v0.9.19.3: Reminders in the 0.9.19 look -- a field to add one, a
   round check to tick it off, when it is due on the right (red once it has
   passed), the same .reminders file as before. */
#define WHEN_HINT "Like: tomorrow 9:30, fri 14:00, in 20 min, every day 8:00"
static int ask_when(reminder_t *r){                              /* 0: cancelled */
    char d[40]="";
    const char *msg=WHEN_HINT;
    if(r->due_y>0){                                              /* what it is now, in a way it reads back */
        utoa((uint32_t)r->due_y,d,10); strcat(d,"-"); two(d,r->due_mo); strcat(d,"-"); two(d,r->due_d);
        if(r->due_h||r->due_min){ strcat(d," "); two(d,r->due_h); strcat(d,":"); two(d,r->due_min); }
        if(r->rep){ strcat(d," "); strcat(d,REP_SAY[r->rep]); }
    }
    for(;;){
        if(!pxui_prompt_any("When? Empty is no date",msg,d,sizeof d,0)) return 0;
        uint8_t rd=r->rep_d; int dd=r->due_d, mm=r->due_mo;
        if(reminders_parse(d,r)){ if(r->rep>=REP_MONTH&&rd&&r->due_d==dd&&r->due_mo==mm) r->rep_d=rd; return 1; }
        msg="That is not clear. " WHEN_HINT;
    }
}
int app_todo_px(void){
    gx_t g; pxui_in_t in; memset(&in,0,sizeof in); in.key=-1;
    if(!pxui_begin()) return 0;
    pxui_end();
    char nb[REM_TEXT]=""; int focus=1, sel=rem_sort(-1), top=0;
    for(;;){
        if(sel>=rem_count) sel=rem_count-1;
        if(!gx_begin(&g,"Reminders","Enter adds   Click the circle to tick it off   Double-click changes it   Delete removes   Esc closes")) break;
        pxui_hover_hits();
        int open=0; for(int i=0;i<rem_count;i++) if(!reminders[i].done) open++;
        int ndone=rem_count-open, clear=0, change=-1;
        gx_chipn(&g,"To do",(uint32_t)open);
        int fh=px_text_h(g.fp,0)+16;
        int cbw=ndone?gx_button_w(&g,"Clear done")+10:0;
        if(ndone) clear=gx_button(&g,g.W-18-cbw+10,g.top+1,"Clear done",0,&in);
        prect_t f={18,g.top,g.W-36-cbw,fh};
        int add=pxui_textfield(f,nb,REM_TEXT-1,&focus,"New reminder...",&in);
        int y0=g.top+fh+14, rh=px_text_h(g.fp,0)+22;
        int rows=(g.bot-y0)/(rh+8); if(rows<1) rows=1;
        if(sel>=0){ if(sel<top) top=sel; if(sel>=top+rows) top=sel-rows+1; }
        if(top>rem_count-rows) top=rem_count-rows;
        if(top<0) top=0;
        int tick=-1;
        if(!rem_count) px_text(18,y0+10,"Nothing to remember yet. Type one above.",g.fp,0,g.mu,g.bg,g.W-36);
        for(int r=0;r<rows&&top+r<rem_count;r++){
            int i=top+r; reminder_t *m=&reminders[i];
            int yy=y0+r*(rh+8);
            prect_t row={18,yy,g.W-36,rh};
            int ov=pxui_hit(row,&in);
            uint32_t b=i==sel?gx_mix(g.card,g.acc,45):ov?gx_mix(g.card,g.tx,10):g.card;
            px_round(18,yy,g.W-36,rh,10,b,g.bg);
            int cx=34, cy=yy+rh/2, cr=rh/2-6; if(cr<7) cr=7;
            prect_t cb={cx-4,yy,cr*2+12,rh};
            px_round(cx,cy-cr,cr*2,cr*2,cr,m->done?0x30d158:g.mu,b);
            if(!m->done) px_round(cx+2,cy-cr+2,cr*2-4,cr*2-4,cr-2,b,g.mu);
            else px_text(cx+cr-px_text_w("v",g.fp,1)/2,cy-px_text_h(g.fp,1)/2,"v",g.fp,1,0xffffff,0x30d158,cr*2);
            int tx=cx+cr*2+14;
            char due[48]; reminders_when(m,due);
            int dw=due[0]?px_text_w(due,g.fp-2>10?g.fp-2:10,0)+16:0;
            px_text(tx,yy+11,m->text,g.fp,0,m->done?g.mu:g.tx,b,g.W-36-(tx-18)-dw-12);
            if(due[0]){
                uint32_t dc=m->done?g.mu:(rem_past(m)?0xff453a:0xff9f0a);
                px_text(g.W-18-dw,yy+13,due,g.fp-2>10?g.fp-2:10,0,dc,b,dw);
            }
            if(in.pressed&&pxui_hit(cb,&in)) tick=i;
            else if(ov&&in.pressed){ sel=i; focus=0; if(in.dbl) change=i; }
        }
        if(rem_count>rows){ prect_t sb={g.W-14,y0,4,g.bot-y0}; pxui_scrollbar(sb,rem_count,rows,&top,&in); }
        gx_end();
        if(tick>=0){
            if(reminders_tick(tick)){ char w[48], t[64]="Next time: "; reminders_when(&reminders[tick],w); char *c=strchr(w,','); if(c) *c=0; strcat(t,w); toast_success(t); }
            sel=rem_sort(sel); reminders_save(); memset(&in,0,sizeof in); in.key=-1; continue;
        }
        if(clear){
            for(int i=rem_count-1;i>=0;i--) if(reminders[i].done) reminders_remove(i);
            sel=-1; reminders_save(); memset(&in,0,sizeof in); in.key=-1; continue;
        }
        if(!focus&&sel>=0&&(in.key=='\n'||in.key=='\r')) change=sel;
        if(change>=0){
            reminder_t r=reminders[change];
            if(pxui_prompt("Change reminder","What is it?",r.text,REM_TEXT-1,0)&&ask_when(&r)&&change<rem_count){
                reminders[change]=r; rem_alerted[change]=r.done; sel=rem_sort(change); reminders_save();
            }
            memset(&in,0,sizeof in); in.key=-1; continue;
        }
        if(add&&nb[0]){
            if(rem_count>=REM_MAX){ static const char *const ok[]={"OK"}; pxui_dialog("Reminders","That is the most it holds. Delete one first.",ok,1); }
            else {
                reminder_t r; memset(&r,0,sizeof r);
                strncpy(r.text,nb,REM_TEXT-1);
                if(ask_when(&r)&&rem_count<REM_MAX){
                    reminders[rem_count]=r; rem_alerted[rem_count]=0; rem_count++;
                    sel=rem_sort(sel); reminders_save(); nb[0]=0;
                }
            }
            memset(&in,0,sizeof in); in.key=-1; continue;
        }
        pxui_wait_max(&in,5000);                 /* one can come due while this is open */
        int k=in.key;
        if(k==KEY_RESIZE) continue;
        if(k==0x1B){ chrome_take_close(); reminders_save(); break; }
        if(!focus&&sel>=0&&(k==KEY_DEL||k==127||k=='\b')){
            reminders_remove(sel); if(sel>=rem_count) sel=rem_count-1;
            reminders_save(); in.key=-1;
        }
        if(!focus&&k==' '&&sel>=0){ reminders_tick(sel); sel=rem_sort(sel); reminders_save(); }
        if(!focus&&k==KEY_UP&&sel>0) sel--;
        if(!focus&&k==KEY_DOWN&&sel<rem_count-1) sel++;
        if(k>32&&k<127&&!focus){ focus=1; sel=-1; int l=(int)strlen(nb); if(l<REM_TEXT-2){ nb[l]=(char)k; nb[l+1]=0; } in.key=-1; }
    }
    return 1;
}
