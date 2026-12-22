/*
 * packages.c -- the `music` and `calendar` commands. Until v0.9.20 this
 * held the text side of every bpkg "package", all of them inside the
 * kernel; the others are downloads in the App Library now (apps/).
 */

#include "../include/vga.h"
#include "../include/task.h"
#include "../include/kpoll.h"
#include "version.h"
#include "../include/string.h"
#include "../include/types.h"
#include "../include/errors.h"

/* 0.9.5.1: the bar across the top is the theme's, as in every other app;
   these drew their own dark-grey strip. */
#include "../include/theme.h"
static void pk_bar(void){
    theme_t *th=ui_theme();
    for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,0,th->bar_fg,th->bar_bg);
}
static vga_color_t pk_fg(vga_color_t c){
    theme_t *th=ui_theme();
    if(c==VGA_WHITE||c==VGA_DARK_GREY||c==th->bar_bg) return th->bar_fg;
    return c;
}
#define PK_BG (ui_theme()->bar_bg)

/* Forward declarations for RTC and PMM */
extern void     rtc_get_time(uint8_t*h,uint8_t*m,uint8_t*s);
extern void     rtc_get_date(uint8_t*day,uint8_t*month,uint16_t*year);
extern uint32_t pmm_total_blocks(void);
extern uint32_t pmm_free_blocks(void);

extern int  vfs_write(const char*, const char*, uint32_t);
extern int  vfs_read (const char*, char*, uint32_t);
extern void sleep_ms(uint32_t);
extern int  keyboard_getchar(void);
extern int  keyboard_waitchar(void);
extern void speaker_beep(uint32_t freq, uint32_t ms);
extern void speaker_tone(uint32_t freq);
extern void speaker_off(void);
extern void utoa(uint32_t n, char *buf, int base);
extern void itoa(int32_t  n, char *buf, int base);
/* rtc seconds via rtc_get_time */

/* ─────────────────────────────────────────────────────────────── */
/* MUSIC (PC speaker)                                               */
/* ─────────────────────────────────────────────────────────────── */

typedef struct { uint32_t freq; uint32_t ms; } note_t;

static const note_t melody_mario[] = {
    {660,100},{660,100},{0,100},{660,100},{0,100},{520,100},{660,100},
    {0,100},{784,100},{0,300},{392,100},{0,300},
    {524,100},{0,200},{392,100},{0,200},{330,100},{0,200},
    {440,100},{0,100},{494,100},{0,100},{466,100},{0,100},{440,100},{0,100},
    {392,130},{660,130},{784,130},{880,100},{0,100},{698,100},{784,100},
    {0,100},{660,100},{0,100},{524,100},{0,100},{330,100},{0,100},{440,100},
    {0,0}
};

static const note_t melody_tetris[] = {
    {659,150},{494,75},{523,75},{587,150},{523,75},{494,75},
    {440,150},{440,75},{523,75},{659,150},{587,75},{523,75},
    {494,150},{494,75},{523,75},{587,150},{659,150},
    {523,150},{440,150},{440,150},{0,150},
    {587,150},{698,75},{880,150},{784,75},{698,75},
    {659,150},{659,75},{523,75},{659,150},{587,75},{523,75},
    {494,150},{494,75},{523,75},{587,150},{659,150},
    {523,150},{440,150},{440,150},{0,0}
};

static const note_t melody_imperial[] = {
    {440,500},{440,500},{440,500},{349,350},{523,150},
    {440,500},{349,350},{523,150},{440,1000},
    {659,500},{659,500},{659,500},{698,350},{523,150},
    {415,500},{349,350},{523,150},{440,1000},
    {880,500},{440,350},{440,150},{880,500},{830,350},{784,150},
    {740,150},{698,150},{740,300},{0,150},{466,300},{622,500},
    {587,350},{554,150},{523,150},{494,150},{523,300},{0,0}
};

typedef struct { const char *name; const note_t *melody; } song_t;
static const song_t songs[] = {
    {"Super Mario Bros Theme", melody_mario},
    {"Tetris Theme (Korobeiniki)", melody_tetris},
    {"Imperial March", melody_imperial},
};
#define SONG_COUNT 3

void pkg_music(void)
{
    for(int y=0;y<25;y++) for(int x=0;x<80;x++)
        vga_putchar_at(' ',x,y,VGA_BLACK,VGA_BLACK);

    pk_bar();
    vga_puts_at(" Music Player",0,0,pk_fg(VGA_WHITE),PK_BG);
    vga_puts_at("PC Speaker",69,0,pk_fg(VGA_LIGHT_CYAN),PK_BG);

    vga_puts_at("Select a song:",32,4,VGA_LIGHT_CYAN,VGA_BLACK);
    for(int i=0;i<SONG_COUNT;i++) {
        vga_putchar_at('0'+i+1,30,6+i,VGA_YELLOW,VGA_BLACK);
        vga_puts_at(". ",31,6+i,VGA_DARK_GREY,VGA_BLACK);
        vga_puts_at(songs[i].name,33,6+i,VGA_LIGHT_GREY,VGA_BLACK);
    }
    vga_puts_at("Q. Quit",30,6+SONG_COUNT+1,VGA_DARK_GREY,VGA_BLACK);

    ui_kit_footer("1-9 play a song   any key stops it   Q quit");

    while(1) {
        /* v0.9.6: in the song list there is nothing to do behind the
           front, so it PAUSES there like any app, and only runs behind
           while a song is playing -- otherwise it spins in this wait
           against whatever is in front, a switch per turn of each loop. */
        task_set_policy(TP_PAUSE);
        int k=keyboard_waitchar();
        if(k=='q'||k=='Q'||k==27) break;
        int si=k-'1';
        if(si<0||si>=SONG_COUNT) continue;
        task_set_policy(TP_RUN);

        /* Clear status area */
        for(int x=0;x<80;x++) vga_putchar_at(' ',x,16,VGA_BLACK,VGA_BLACK);
        vga_puts_at("Now playing: ",10,16,VGA_LIGHT_GREY,VGA_BLACK);
        vga_puts_at(songs[si].name,23,16,VGA_LIGHT_CYAN,VGA_BLACK);
        vga_puts_at("Press any key to stop",29,18,VGA_DARK_GREY,VGA_BLACK);

        /* v0.9.6: TWO FIXES.

           It never played. "Any key stops it" was written as
           `keyboard_getchar()!=0`, and "no key" is -1, not 0 -- so the
           loop stopped before its first note, every time, on every
           machine. The status line said "Now playing" over silence.

           And it now plays BEHIND the front. Each note is started with
           speaker_tone() and timed with kpoll_sleep_ms(), which follows
           the clock and lets the other tasks run while the note sounds
           -- so the song carries on while you Alt+Tab to something
           else. Behind the front this task never gets a key (getchar
           says "no key" to it), so only you, in front of it, can stop
           the song. A gap between notes keeps repeated ones apart. */
        const note_t *m=songs[si].melody;
        task_set_cleanup(speaker_off);   /* `kill` stops the sound   */
        for(int ni=0;m[ni].ms;ni++) {
            if(keyboard_getchar()!=-1) break;
            speaker_tone(m[ni].freq);
            kpoll_sleep_ms(m[ni].ms);
            speaker_off();
            kpoll_sleep_ms(m[ni].freq ? 15 : 0);
        }
        speaker_off();
        task_set_cleanup(0);

        for(int x=0;x<80;x++) vga_putchar_at(' ',x,16,VGA_BLACK,VGA_BLACK);
        for(int x=0;x<80;x++) vga_putchar_at(' ',x,18,VGA_BLACK,VGA_BLACK);
        vga_puts_at("Done.",37,16,VGA_DARK_GREY,VGA_BLACK);
    }

    for(int y=0;y<25;y++) for(int x=0;x<80;x++)
        vga_putchar_at(' ',x,y,VGA_BLACK,VGA_BLACK);
}

/* ─────────────────────────────────────────────────────────────── */
/* CALENDAR                                                         */
/* ─────────────────────────────────────────────────────────────── */

extern void rtc_get_time(uint8_t*h,uint8_t*m,uint8_t*s);
extern void rtc_get_date(uint8_t*day,uint8_t*month,uint16_t*year);

static int days_in_month(int m, int y){
    static const int days[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    if(m==2&&((y%4==0&&y%100!=0)||y%400==0)) return 29;
    return days[m];
}
static int day_of_week(int y,int m,int d){ /* Zeller-ish, returns 0=Sun */
    if(m<3){m+=12;y--;}
    int k=y%100,j=y/100;
    int h2=( d + (13*(m+1))/5 + k + k/4 + j/4 - 2*j )%7;
    return ((h2+5)%7+1)%7;  /* 0=Sun */
}

void pkg_calendar(void)
{
    uint8_t _h=0,_mi=0,_se=0,_dy=1,_mo=1; uint16_t _yr=2024;
    rtc_get_time(&_h,&_mi,&_se);
    rtc_get_date(&_dy,&_mo,&_yr);
    int yr=(int)_yr,mo=(int)_mo,dy=(int)_dy,hr=(int)_h,mi=(int)_mi; (void)_se;

    for(int y=0;y<25;y++) for(int x=0;x<80;x++)
        vga_putchar_at(' ',x,y,VGA_BLACK,VGA_BLACK);

    static const char *months[]={"","January","February","March","April","May",
                                  "June","July","August","September",
                                  "October","November","December"};
    static const char *dow="Su Mo Tu We Th Fr Sa";

    /* Header */
    pk_bar();
    char hdr[32]="   "; int hi=3;
    const char *mn=months[mo];
    while(*mn) hdr[hi++]=*mn++;
    hdr[hi++]=' ';
    char ys[8]; utoa((uint32_t)yr,ys,10);
    for(int i=0;ys[i];i++) hdr[hi++]=ys[i];
    hdr[hi]=0;
    vga_puts_at(" Calendar",0,0,pk_fg(VGA_WHITE),PK_BG);
    vga_puts_at(hdr,30,0,pk_fg(VGA_LIGHT_CYAN),PK_BG);

    /* Day-of-week row */
    vga_puts_at(dow, 28, 3, VGA_DARK_GREY, VGA_BLACK);

    /* Grid */
    int dow_start = day_of_week(yr,mo,1);
    int dim = days_in_month(mo,yr);
    int col=dow_start, row=0;

    for(int d=1;d<=dim;d++){
        int cx = 28 + col*3;
        int cy = 4 + row;
        char ds[4]; ds[0]=' ';
        utoa((uint32_t)d, ds+(d<10?1:0), 10);
        ds[2]=0;
        vga_color_t fc = (d==dy) ? VGA_BLACK : (col==0||col==6) ? VGA_LIGHT_RED : VGA_LIGHT_GREY;
        vga_color_t sf_, sb_; ui_sel_colors(&sf_,&sb_);
        if(d==dy) fc = sf_;
        vga_color_t bc = (d==dy) ? sb_ : VGA_BLACK;
        vga_puts_at(ds, cx, cy, fc, bc);
        col++;
        if(col==7){col=0;row++;}
    }

    /* Time */
    char ts[16]; int thi=0;
    char tmp[8];
    utoa((uint32_t)hr,tmp,10); if(hr<10){ts[thi++]='0';} for(int i=0;tmp[i];i++) ts[thi++]=tmp[i];
    ts[thi++]=':';
    utoa((uint32_t)mi,tmp,10); if(mi<10){ts[thi++]='0';} for(int i=0;tmp[i];i++) ts[thi++]=tmp[i];
    ts[thi]=0;
    vga_puts_at(ts,55,0,pk_fg(VGA_YELLOW),PK_BG);

    ui_kit_footer("Any key closes");
    keyboard_waitchar();

    for(int y=0;y<25;y++) for(int x=0;x<80;x++)
        vga_putchar_at(' ',x,y,VGA_BLACK,VGA_BLACK);
}

