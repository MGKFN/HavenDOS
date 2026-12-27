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
   ═══════════════════════════════════════════════════════════════ */
reminder_t reminders[REM_MAX];
int        rem_count;
int        rem_alerted[REM_MAX];

#define REM_FILE ".reminders"

void reminders_save(void){
    /* Format each reminder as one text line */
    char buf[REM_MAX * 80 + 4];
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
        buf[bp++]='\n';
    }
    buf[bp]=0;
    vfs_write(REM_FILE, buf, (uint32_t)bp);
}

void reminders_load(void){
    char buf[REM_MAX * 80 + 4];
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
        /* TEXT */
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

/* Check for past-due reminders -- called every real second from desktop loop */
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

/* Parse "YYYY-MM-DD HH:MM" from input string */
int parse_due(const char *s, int *y, int *mo, int *d, int *h, int *mi){
    /* Accept: YYYY-MM-DD or YYYY-MM-DD HH:MM */
    if(strlen(s) < 10) return 0;
    *y  = atoi(s);
    *mo = atoi(s+5);
    *d  = atoi(s+8);
    *h  = 0; *mi = 0;
    if(strlen(s) >= 16){
        *h  = atoi(s+11);
        *mi = atoi(s+14);
    }
    if(*y < 2024 || *mo < 1 || *mo > 12 || *d < 1 || *d > 31) return 0;
    return 1;
}

/* v0.9.19.3: Reminders in the 0.9.19 look -- a field to add one, a
   round check to tick it off, the due date on the right (red once it has
   passed), the same .reminders file as before. */
static void rem_due_str(const reminder_t *r, char *due){
    char tmp[8]; due[0]=0;
    if(r->due_y<=0) return;
    utoa((uint32_t)r->due_y,tmp,10); strcpy(due,tmp); strcat(due,"-");
    if(r->due_mo<10) strcat(due,"0");
    utoa((uint32_t)r->due_mo,tmp,10); strcat(due,tmp); strcat(due,"-");
    if(r->due_d<10) strcat(due,"0");
    utoa((uint32_t)r->due_d,tmp,10); strcat(due,tmp);
    if(r->due_h||r->due_min){
        strcat(due,"  "); if(r->due_h<10) strcat(due,"0");
        utoa((uint32_t)r->due_h,tmp,10); strcat(due,tmp); strcat(due,":");
        if(r->due_min<10) strcat(due,"0");
        utoa((uint32_t)r->due_min,tmp,10); strcat(due,tmp);
    }
}
int app_todo_px(void){
    gx_t g; pxui_in_t in; memset(&in,0,sizeof in); in.key=-1;
    if(!pxui_begin()) return 0;
    pxui_end();
    char nb[REM_TEXT]=""; int focus=1, sel=-1, top=0;
    for(;;){
        if(!gx_begin(&g,"Reminders","Type and press Enter to add   Click the circle to tick it off   Delete removes   Esc closes")) break;
        pxui_hover_hits();
        int open=0; for(int i=0;i<rem_count;i++) if(!reminders[i].done) open++;
        gx_chipn(&g,"To do",(uint32_t)open);
        int fh=px_text_h(g.fp,0)+16;
        prect_t f={18,g.top,g.W-36,fh};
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
            char due[24]; rem_due_str(m,due);
            int dw=due[0]?px_text_w(due,g.fp-2>10?g.fp-2:10,0)+16:0;
            px_text(tx,yy+11,m->text,g.fp,0,m->done?g.mu:g.tx,b,g.W-36-(tx-18)-dw-12);
            if(due[0]){
                uint32_t dc=m->done?g.mu:(rem_past(m)?0xff453a:0xff9f0a);
                px_text(g.W-18-dw,yy+13,due,g.fp-2>10?g.fp-2:10,0,dc,b,dw);
            }
            if(in.pressed&&pxui_hit(cb,&in)) tick=i;
            else if(ov&&in.pressed){ sel=i; focus=0; }
        }
        if(rem_count>rows){ prect_t sb={g.W-14,y0,4,g.bot-y0}; pxui_scrollbar(sb,rem_count,rows,&top,&in); }
        gx_end();
        if(tick>=0){
            reminders[tick].done=!reminders[tick].done;
            if(reminders[tick].done) rem_alerted[tick]=1;
            reminders_save(); memset(&in,0,sizeof in); in.key=-1; continue;
        }
        if(add&&nb[0]){
            if(rem_count>=REM_MAX){ static const char *const ok[]={"OK"}; pxui_dialog("Reminders","That is the most it holds. Delete one first.",ok,1); }
            else {
                char d[20]="";
                pxui_prompt("When is it due?","Date and time, like 2027-01-15 09:30 -- or leave it empty:",d,19,0);
                reminder_t *r=&reminders[rem_count];
                memset(r,0,sizeof(*r));
                strncpy(r->text,nb,REM_TEXT-1);
                parse_due(d,&r->due_y,&r->due_mo,&r->due_d,&r->due_h,&r->due_min);
                rem_alerted[rem_count]=0; rem_count++;
                reminders_save(); nb[0]=0;
            }
            memset(&in,0,sizeof in); in.key=-1; continue;
        }
        pxui_wait(&in);
        int k=in.key;
        if(k==KEY_RESIZE) continue;
        if(k==0x1B){ chrome_take_close(); reminders_save(); break; }
        if(!focus&&sel>=0&&(k==KEY_DEL||k==127||k=='\b')){
            for(int i=sel;i<rem_count-1;i++){ reminders[i]=reminders[i+1]; rem_alerted[i]=rem_alerted[i+1]; }
            rem_count--; if(sel>=rem_count) sel=rem_count-1;
            reminders_save(); in.key=-1;
        }
        if(!focus&&k==' '&&sel>=0){ reminders[sel].done=!reminders[sel].done; if(reminders[sel].done) rem_alerted[sel]=1; reminders_save(); }
        if(!focus&&k==KEY_UP&&sel>0) sel--;
        if(!focus&&k==KEY_DOWN&&sel<rem_count-1) sel++;
        if(k>32&&k<127&&!focus){ focus=1; sel=-1; int l=(int)strlen(nb); if(l<REM_TEXT-2){ nb[l]=(char)k; nb[l+1]=0; } in.key=-1; }
    }
    return 1;
}
