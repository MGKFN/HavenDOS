/* ================================================================
   shell/classic_ui.inc -- the Classic look's colours, bars and windows
   (v0.9.19.7). Part of shell/ui.c.

   Kyan, 22 Dec, with a photo of v0.9.4.1's desktop: "the legacy i kinda
   ment this". So the boot menu's Classic look is that release's desktop
   again: its twenty themes, its wallpapers, the grey bars, the dashed
   windows. This is v0.9.4.1's own code, on the console's real size.
   What the system can do underneath is today's.
   ================================================================ */
#define C(x) VGA_##x
static theme_t classic_themes[]={
 /* bar_bg, bar_fg, desk_bg, win_bg, win_fg,
    title_bg, title_fg, accent, icon_bg, icon_fg, name, desk_fg */
 {C(DARK_GREY),C(CYAN),C(BLACK),C(BLACK),C(LIGHT_GREY),C(DARK_GREY),C(CYAN),C(CYAN),C(DARK_GREY),C(CYAN),"Midnight Cyan",C(CYAN),0,' ',0,0,0,0,0},
 {C(BLUE),C(WHITE),C(BLACK),C(BLACK),C(LIGHT_GREY),C(BLUE),C(WHITE),C(LIGHT_CYAN),C(BLUE),C(WHITE),"Classic Blue",C(WHITE),0,' ',0,0,0,0,0},
 {C(BLACK),C(LIGHT_GREEN),C(BLACK),C(BLACK),C(LIGHT_GREEN),C(BLACK),C(LIGHT_GREEN),C(GREEN),C(BLACK),C(LIGHT_GREEN),"Terminal Green",C(LIGHT_GREEN),0,' ',0,0,0,0,0},
 {C(BLACK),C(YELLOW),C(BLACK),C(BLACK),C(YELLOW),C(BLACK),C(YELLOW),C(YELLOW),C(BLACK),C(YELLOW),"Amber",C(YELLOW),0,' ',0,0,0,0,0},
 {C(DARK_GREY),C(WHITE),C(BLACK),C(BLACK),C(LIGHT_GREY),C(DARK_GREY),C(WHITE),C(LIGHT_GREY),C(DARK_GREY),C(WHITE),"Dark",C(WHITE),0,' ',0,0,0,0,0},
 {C(LIGHT_BLUE),C(WHITE),C(BLACK),C(BLACK),C(WHITE),C(LIGHT_BLUE),C(WHITE),C(LIGHT_CYAN),C(LIGHT_BLUE),C(WHITE),"Arctic",C(WHITE),0,' ',0,0,0,0,0},
 {C(BLACK),C(MAGENTA),C(BLACK),C(BLACK),C(LIGHT_CYAN),C(BLACK),C(MAGENTA),C(MAGENTA),C(BLACK),C(CYAN),"Neon",C(MAGENTA),0,' ',0,0,0,0,0},
 {C(GREEN),C(BLACK),C(BLACK),C(BLACK),C(LIGHT_GREY),C(GREEN),C(BLACK),C(LIGHT_GREEN),C(GREEN),C(BLACK),"Mint",C(LIGHT_GREY),0,' ',0,0,0,0,0},
 {C(RED),C(WHITE),C(BLACK),C(BLACK),C(LIGHT_GREY),C(RED),C(WHITE),C(LIGHT_RED),C(RED),C(WHITE),"Sunset",C(WHITE),0,' ',0,0,0,0,0},
 {C(BROWN),C(WHITE),C(BLACK),C(BLACK),C(LIGHT_GREY),C(RED),C(WHITE),C(RED),C(BROWN),C(WHITE),"Retro",C(WHITE),0,' ',0,0,0,0,0},
 /* the ten of the themes-extra package */
 {C(BLACK),C(LIGHT_RED),C(BLACK),C(BLACK),C(LIGHT_RED),C(BLACK),C(LIGHT_RED),C(RED),C(BLACK),C(LIGHT_RED),"Blood",C(LIGHT_RED),0,' ',0,0,0,0,0},
 {C(LIGHT_GREY),C(BLACK),C(BLACK),C(DARK_GREY),C(BLACK),C(LIGHT_GREY),C(BLACK),C(DARK_GREY),C(LIGHT_GREY),C(BLACK),"Monochrome",C(LIGHT_GREY),0,' ',0,0,0,0,0},
 {C(CYAN),C(BLACK),C(BLACK),C(BLACK),C(CYAN),C(CYAN),C(BLACK),C(LIGHT_CYAN),C(CYAN),C(BLACK),"Ocean",C(LIGHT_GREY),0,' ',0,0,0,0,0},
 {C(DARK_GREY),C(MAGENTA),C(BLACK),C(BLACK),C(MAGENTA),C(DARK_GREY),C(MAGENTA),C(LIGHT_MAGENTA),C(DARK_GREY),C(MAGENTA),"Purple Haze",C(MAGENTA),0,' ',0,0,0,0,0},
 {C(BLACK),C(WHITE),C(BLACK),C(BLACK),C(WHITE),C(BLACK),C(WHITE),C(WHITE),C(DARK_GREY),C(WHITE),"Ghost",C(WHITE),0,' ',0,0,0,0,0},
 {C(BROWN),C(YELLOW),C(BLACK),C(BLACK),C(YELLOW),C(BROWN),C(YELLOW),C(YELLOW),C(BROWN),C(YELLOW),"Desert",C(YELLOW),0,' ',0,0,0,0,0},
 {C(BLUE),C(CYAN),C(BLACK),C(BLACK),C(CYAN),C(BLUE),C(CYAN),C(LIGHT_CYAN),C(BLUE),C(CYAN),"Sapphire",C(CYAN),0,' ',0,0,0,0,0},
 {C(GREEN),C(YELLOW),C(BLACK),C(BLACK),C(YELLOW),C(GREEN),C(YELLOW),C(LIGHT_GREEN),C(GREEN),C(YELLOW),"Matrix Gold",C(YELLOW),0,' ',0,0,0,0,0},
 {C(DARK_GREY),C(LIGHT_RED),C(BLACK),C(BLACK),C(LIGHT_RED),C(RED),C(WHITE),C(LIGHT_RED),C(DARK_GREY),C(LIGHT_RED),"Volcano",C(LIGHT_RED),0,' ',0,0,0,0,0},
 {C(LIGHT_BLUE),C(BLACK),C(BLACK),C(BLACK),C(LIGHT_BLUE),C(LIGHT_BLUE),C(BLACK),C(CYAN),C(LIGHT_BLUE),C(BLACK),"Ice",C(LIGHT_GREY),0,' ',0,0,0,0,0},
};
#undef C
#define NCLASSIC_BASE 10
#define NCLASSIC_ALL  ((int)(sizeof(classic_themes)/sizeof(classic_themes[0])))
/* Its own file: choosing a theme here leaves the desktop's choice alone. */
#define CLASSIC_THEME_FILE "CLASSIC.CFG"

/* weak: the test suites build ui.c without kernel/main.c */
static int classic(void){
    extern int boot_is_classic(void) __attribute__((weak));
    return boot_is_classic && boot_is_classic();
}

/* The wallpaper of theme n, one small pattern each. */
static int classic_pat(int n, int x, int y, char *c, vga_color_t *fg){
#define HIT(ch,col) do{ *c=(ch); *fg=(col); return 1; }while(0)
    switch(n){
    case 0: if(x%8==0&&y%4==0) HIT('.',VGA_DARK_GREY); break;
    case 1: if(y%6==0) HIT('-',VGA_BLUE); break;
    case 2:
        if((x*3+y*7)%17==0) HIT('.',VGA_GREEN);
        if((x*7+y*2)%31==0) HIT((char)('0'+(x+y)%10),VGA_DARK_GREY);
        break;
    case 3: if((x+y)%12==0||(x-y+240)%12==0) HIT('.',VGA_BROWN); break;
    case 4: if((x%20<2&&y%10==0)||(x%20==0&&y%10==1)) HIT('.',VGA_DARK_GREY); break;
    case 5:
        if((x*5+y*11)%53==0) HIT('*',VGA_LIGHT_BLUE);
        if((x*11+y*3)%47==0) HIT('.',VGA_DARK_GREY);
        break;
    case 6:
        if(x%16==0&&y%5==0) HIT('+',VGA_MAGENTA);
        if(x%16==0) HIT('|',VGA_DARK_GREY);
        break;
    case 7: if((y+(x%16<8?0:1))%6==0) HIT('-',VGA_GREEN); break;
    case 8: if((x+y*2)%19==0) HIT('/',VGA_RED); break;
    case 9: if((x/4+y/2)%2==0&&x%4==0&&y%2==0) HIT('.',VGA_BROWN); break;
    }
#undef HIT
    return 0;
}

static void classic_clock(char *tb){
    uint8_t h,m,s; rtc_get_time(&h,&m,&s);
    tb[0]='0'+h/10;tb[1]='0'+h%10;tb[2]=':';
    tb[3]='0'+m/10;tb[4]='0'+m%10;tb[5]=':';
    tb[6]='0'+s/10;tb[7]='0'+s%10;tb[8]=0;
}

/* The bar over an app: ESC=Close, its name in the middle, the time. */
static void classic_taskbar(const char *title){
    const theme_t *th=ui_theme();
    const int W=vga_cols();
    char tb[9]; classic_clock(tb); tb[5]=0;
    for(int x=0;x<W;x++) vga_putchar_at(' ',x,0,th->bar_fg,th->bar_bg);
    vga_puts_at(" ESC=Close",0,0,th->bar_fg,th->bar_bg);
    if(title&&title[0]){
        while(*title==' ') title++;
        int tx=(W-(int)strlen(title))/2; if(tx<12) tx=12;
        for(;*title&&tx<W-7;title++,tx++) vga_putchar_at(*title,tx,0,th->accent,th->bar_bg);
    }
    vga_puts_at(tb,W-6,0,th->accent,th->bar_bg);
}

/* The desktop's two bars. The Start button and the bell cover the same
   columns as in ui_draw_desktop_bars(), so clicks need nothing new. */
void classic_desktop_bars(void){
    const theme_t *th=ui_theme();
    const int W=vga_cols(), Y=vga_rows()-1;
    char tb[9]; classic_clock(tb);
    for(int x=0;x<W;x++){
        vga_putchar_at(' ',x,0,th->bar_fg,th->bar_bg);
        vga_putchar_at(' ',x,Y,th->bar_fg,th->bar_bg);
    }
    vga_puts_at("HavenDOS " HAVENDOS_VER,1,0,th->bar_fg,th->bar_bg);
    vga_puts_at("  HAVENDOS    ",0,Y,th->bar_bg,th->accent);
    vga_putchar_at('.',14,Y,th->accent,th->bar_bg);
    const char *un=current_username();
    vga_puts_at(un,17,Y,th->accent,th->bar_bg);
    if(current_user_admin()) vga_puts_at(".admin",17+(int)strlen(un),Y,th->bar_fg,th->bar_bg);
    extern int notif_get_unread(void);
    int n=notif_get_unread();
    vga_puts_at("[!]",W-25,Y,n>0?th->accent:th->bar_fg,th->bar_bg);
    vga_puts_at("NOTIF",W-21,Y,n>0?th->accent:th->bar_fg,th->bar_bg);
    if(n>0){
        char nc[5]="(9+)";
        if(n<=9){ nc[1]=(char)('0'+n); nc[2]=')'; nc[3]=0; }
        vga_puts_at(nc,W-15,Y,th->accent,th->bar_bg);
    }
    vga_puts_at(tb,W-9,Y,th->accent,th->bar_bg);
}

/* A window: a dashed border with the title set into it. */
static void classic_window(int x,int y,int w,int h,const char *title){
    const theme_t *th=ui_theme();
    for(int r=0;r<h;r++) for(int i=0;i<w;i++){
        int tb=(r==0||r==h-1), lr=(i==0||i==w-1);
        char c = tb ? (lr?'.':'-') : lr ? '|' : ' ';
        vga_putchar_at(c,x+i,y+r,tb||lr?th->accent:th->win_fg,th->win_bg);
    }
    if(title&&title[0]){
        while(*title==' ') title++;
        int n=(int)strlen(title), tx=x+(w-n-2)/2;
        if(tx<x+2) tx=x+2;
        vga_putchar_at(' ',tx-1,y,th->title_fg,th->win_bg);
        for(;*title&&tx<x+w-2;title++,tx++) vga_putchar_at(*title,tx,y,th->title_fg,th->win_bg);
        vga_putchar_at(' ',tx,y,th->title_fg,th->win_bg);
    }
}
