/*
 * ui.c — HavenDOS v0.6.8
 * Modern TUI: taskbar, themes, corner clock, box-drawing windows
 */
#include "../include/theme.h"
#include "../include/uimouse.h"
#include "version.h"
#include "../include/vga.h"
extern int keyboard_waitchar(void);
#include "../include/string.h"
#include "../include/types.h"
#include "../include/rtc.h"

extern uint32_t get_ticks(void);
extern void mouse_get(int*,int*,int*);
extern int  mouse_is_ready(void);
extern const char *current_username(void);
extern int         current_user_admin(void);

/* ================================================================
   THEMES -- redone for v0.9.5

   The set this replaces was ten palettes from 0.6.x that differed in
   the colour of a bar and nothing else: every one of the twenty had a
   BLACK desktop, so switching theme changed the taskbar and left the
   screen looking the same. Kyan's photo of `theme` made the point --
   "themes old, and are never changed since we added them".

   Now each theme is a whole look: a desktop colour, a wallpaper drawn
   from one of nine shapes, and text colours picked to be readable on
   that desktop (desk_fg, a new field -- the desktop used to draw its
   text in bar_fg, which only worked because every desktop was black).

   Backgrounds stay in colours 0-7. In VGA text mode colours 8-15 as a
   background mean "blink" unless the attribute controller is told
   otherwise, and the firmware's text mode is not ours to reprogram on
   every machine; the framebuffer console does not care either way.

   The first twelve are on every install; the last eight come with the
   themes-extra package. The theme is saved by NAME now (".theme"), so
   reordering this table can never silently swap someone's theme again;
   a file from an older release holds a number and goes through
   legacy_map[] once.
   ================================================================ */
/* ── v0.9.7.8: STUDIO, THE DEFAULT ────────────────────────────────────
   The Tech Haven Studios look -- the colours of the website, the printed
   manuals and the boot menu -- as a theme: the 16 attributes remapped onto
   the studio's palette (MGKFN/techhavenstudios, src/styles.css), and black
   a graphite fade from the top of the screen to the foot. First in the
   table, so it is what a new install, and anyone with no .theme file, gets.
   Everyone else keeps the theme they chose: it is saved by name. */
static const uint32_t studio_pal[16] = {
    0x13161c,   /* BLACK         graphite (--background); the fade below   */
    0x2c3a50,   /* BLUE          a steel surface, for bars                 */
    0x5d8a4c,   /* GREEN                                                   */
    0x4f8199,   /* CYAN                                                    */
    0xb83d22,   /* RED           oxide fill (--oxide-fill), carries white  */
    0x75598c,   /* MAGENTA                                                 */
    0xb0782e,   /* BROWN                                                   */
    0x9aa0aa,   /* LIGHT_GREY    --muted-foreground                        */
    0x4c525d,   /* DARK_GREY     a rule you can read                       */
    0x7aa7c7,   /* LIGHT_BLUE    --info                                    */
    0x7fb069,   /* LIGHT_GREEN   --ok                                      */
    0xa6cbd8,   /* LIGHT_CYAN                                              */
    0xe2673f,   /* LIGHT_RED     oxide (--oxide), the one spot colour      */
    0xb39ddb,   /* LIGHT_MAGENTA                                           */
    0xe0a94b,   /* YELLOW        --warn                                    */
    0xe8e4da,   /* WHITE         paper, read in reverse (--foreground)     */
};
/* v0.9.19: Studio Light -- Kyan's "dark/light mode" (roadmap 0.9.19).
   The same 16 roles read the other way round: 0 is the light page and 15
   the ink, so every app, pixels or characters, turns light with it. */
static const uint32_t studio_light_pal[16] = {
    0xf2f2f5,   /* BLACK         the page                                  */
    0xdfe3ea,   /* BLUE          a light steel surface, for bars            */
    0x2f8f46,   /* GREEN                                                   */
    0x2a7f9e,   /* CYAN                                                    */
    0xf6d3c8,   /* RED           a pale oxide fill, carries the ink         */
    0x7d4fa3,   /* MAGENTA                                                 */
    0xa36a1f,   /* BROWN                                                   */
    0x6e6e73,   /* LIGHT_GREY    secondary text                            */
    0xc7c7cc,   /* DARK_GREY     rules and edges                           */
    0x2f6fd6,   /* LIGHT_BLUE                                              */
    0x2f9e4f,   /* LIGHT_GREEN                                             */
    0x237a99,   /* LIGHT_CYAN                                              */
    0xd9502e,   /* LIGHT_RED     oxide, the one spot colour                */
    0x8e5bd0,   /* LIGHT_MAGENTA                                           */
    0xa87000,   /* YELLOW        warnings, dark enough to read on white     */
    0x1c1c1e,   /* WHITE         the ink                                   */
};
static const char studio_story[] =
    "Every Tech Haven Studios manual is printed in two colours: black ink\n"
    "and one oxide red, on cream stock, like a software box on a shop shelf\n"
    "in 1989. The website turns that page over -- paper-white type on the\n"
    "graphite of a monitor's bezel -- and the boot menu wears it too.\n"
    "Studio is that page, booted. The graphite fades down the screen like\n"
    "the glass of an old CRT, the text is the colour of the paper, and the\n"
    "red is kept for one thing: whatever you have chosen.";

#define C(x) VGA_##x
static theme_t themes[]={
 {C(BLUE), C(WHITE),       C(BLACK),  C(BLACK),C(LIGHT_GREY), C(RED),    C(WHITE),       C(LIGHT_RED),    C(RED),          C(WHITE),
   "Studio",         C(WHITE),      UI_PAT_NONE,   ' ', C(BLACK),
   studio_pal, 0x1e232c, 0x0c0e12, studio_story},
 /* bar_bg bar_fg  desk_bg  win_bg win_fg  title_bg title_fg  accent  icon_bg icon_fg
      name            desk_fg   wallpaper                         */
 {C(BLACK),C(WHITE),       C(BLUE),   C(BLACK),C(LIGHT_GREY), C(CYAN),   C(LIGHT_CYAN),  C(LIGHT_CYAN),   C(LIGHT_CYAN),   C(WHITE),
   "Haven",          C(WHITE),      UI_PAT_GRID,   '.', C(LIGHT_BLUE)},
 {C(BLACK),C(LIGHT_CYAN),  C(BLACK),  C(BLACK),C(LIGHT_GREY), C(BLACK),  C(LIGHT_CYAN),  C(CYAN),         C(CYAN),         C(LIGHT_CYAN),
   "Midnight",       C(LIGHT_GREY), UI_PAT_GRID,   '.', C(DARK_GREY)},
 {C(BLACK),C(LIGHT_GREEN), C(BLACK),  C(BLACK),C(LIGHT_GREEN),C(BLACK),  C(LIGHT_GREEN), C(GREEN),        C(GREEN),        C(LIGHT_GREEN),
   "Terminal",       C(LIGHT_GREEN),UI_PAT_RAIN,   '.', C(GREEN)},
 {C(BLACK),C(YELLOW),      C(BLACK),  C(BLACK),C(YELLOW),     C(BLACK),  C(YELLOW),      C(YELLOW),       C(BROWN),        C(YELLOW),
   "Amber CRT",      C(YELLOW),     UI_PAT_HATCH,  '.', C(BROWN)},
 {C(BLUE), C(WHITE),       C(CYAN),   C(BLACK),C(LIGHT_GREY), C(BLUE),   C(WHITE),       C(LIGHT_CYAN),   C(BLUE),         C(WHITE),
   "Ocean",          C(BLACK),      UI_PAT_WAVE,   '~', C(LIGHT_CYAN)},
 {C(BLACK),C(LIGHT_GREEN), C(GREEN),  C(BLACK),C(LIGHT_GREY), C(GREEN),  C(LIGHT_GREEN), C(YELLOW),       C(YELLOW),       C(WHITE),
   "Forest",         C(WHITE),      UI_PAT_TREES,  '^', C(LIGHT_GREEN)},
 {C(BLACK),C(YELLOW),      C(RED),    C(BLACK),C(LIGHT_GREY), C(RED),    C(YELLOW),      C(YELLOW),       C(YELLOW),       C(WHITE),
   "Sunset",         C(WHITE),      UI_PAT_BANDS,  '-', C(LIGHT_RED)},
 {C(BLACK),C(LIGHT_MAGENTA),C(MAGENTA),C(BLACK),C(LIGHT_GREY),C(MAGENTA), C(WHITE),       C(LIGHT_MAGENTA),C(LIGHT_MAGENTA),C(WHITE),
   "Grape",          C(WHITE),      UI_PAT_SCATTER,'+', C(LIGHT_MAGENTA)},
 {C(BLACK),C(WHITE),       C(BLACK),  C(BLACK),C(LIGHT_GREY), C(BLACK),  C(LIGHT_BLUE),  C(LIGHT_BLUE),   C(LIGHT_BLUE),   C(WHITE),
   "Slate",          C(LIGHT_GREY), UI_PAT_COLUMNS,'|', C(DARK_GREY)},
 {C(BLACK),C(WHITE),       C(LIGHT_GREY),C(BLACK),C(LIGHT_GREY),C(BLACK), C(LIGHT_RED),   C(RED),          C(BLUE),         C(BLACK),
   "Paper",          C(BLACK),      UI_PAT_GRID,   '.', C(DARK_GREY)},
 {C(BLACK),C(YELLOW),      C(BROWN),  C(BLACK),C(LIGHT_GREY), C(BROWN),  C(YELLOW),      C(YELLOW),       C(YELLOW),       C(WHITE),
   "Retro",          C(WHITE),      UI_PAT_CHECK,  '.', C(YELLOW)},
 {C(BLACK),C(WHITE),       C(BLACK),  C(BLACK),C(WHITE),      C(BLACK),  C(YELLOW),      C(YELLOW),       C(WHITE),        C(WHITE),
   "High Contrast",  C(WHITE),      UI_PAT_NONE,   ' ', C(BLACK)},
 {C(BLUE), C(WHITE),       C(BLACK),  C(BLACK),C(WHITE),      C(RED),    C(WHITE),       C(LIGHT_RED),    C(RED),          C(WHITE),
   "Studio Light",   C(WHITE),      UI_PAT_NONE,   ' ', C(DARK_GREY),
   studio_light_pal, 0xf7f7f9, 0xe4e6eb, 0},
 /* ── themes-extra ── */
 {C(BLACK),C(LIGHT_MAGENTA),C(BLACK), C(BLACK),C(LIGHT_CYAN), C(BLACK),  C(LIGHT_MAGENTA),C(LIGHT_CYAN),  C(MAGENTA),      C(LIGHT_CYAN),
   "Neon",           C(LIGHT_CYAN), UI_PAT_COLUMNS,'|', C(MAGENTA)},
 {C(BLUE), C(WHITE),       C(BLUE),   C(BLACK),C(WHITE),      C(BLUE),   C(WHITE),       C(WHITE),        C(LIGHT_CYAN),   C(WHITE),
   "Arctic",         C(WHITE),      UI_PAT_SCATTER,'*', C(WHITE)},
 {C(BLACK),C(LIGHT_RED),   C(BLACK),  C(BLACK),C(LIGHT_GREY), C(RED),    C(WHITE),       C(LIGHT_RED),    C(RED),          C(YELLOW),
   "Volcano",        C(LIGHT_RED),  UI_PAT_TREES,  '^', C(RED)},
 {C(BLACK),C(YELLOW),      C(BROWN),  C(BLACK),C(YELLOW),     C(BROWN),  C(YELLOW),      C(YELLOW),       C(YELLOW),       C(WHITE),
   "Desert",         C(YELLOW),     UI_PAT_WAVE,   '~', C(YELLOW)},
 {C(BLACK),C(LIGHT_CYAN),  C(CYAN),   C(BLACK),C(LIGHT_GREY), C(CYAN),   C(WHITE),       C(LIGHT_CYAN),   C(BLUE),         C(WHITE),
   "Lagoon",         C(BLACK),      UI_PAT_SCATTER,'o', C(WHITE)},
 {C(BLACK),C(LIGHT_GREY),  C(BLACK),  C(BLACK),C(LIGHT_GREY), C(BLACK),  C(WHITE),       C(WHITE),        C(DARK_GREY),    C(LIGHT_GREY),
   "Mono",           C(LIGHT_GREY), UI_PAT_HATCH,  '.', C(DARK_GREY)},
 {C(BLACK),C(YELLOW),      C(BLUE),   C(BLACK),C(LIGHT_GREY), C(BLUE),   C(YELLOW),      C(YELLOW),       C(YELLOW),       C(WHITE),
   "Royal",          C(YELLOW),     UI_PAT_CHECK,  '+', C(YELLOW)},
 {C(BLACK),C(LIGHT_RED),   C(MAGENTA),C(BLACK),C(LIGHT_GREY), C(MAGENTA),C(WHITE),       C(LIGHT_RED),    C(LIGHT_RED),    C(WHITE),
   "Rose",           C(WHITE),      UI_PAT_GRID,   '.', C(LIGHT_RED)},
};
#undef C
#define NTHEMES_BASE  14   /* v0.9.7.8: Studio first; v0.9.19: Studio Light last */
#define NTHEMES_ALL   ((int)(sizeof(themes)/sizeof(themes[0])))
static int cur_theme    = 0;
#include "classic_ui.inc"
/* v0.9.19.7: the table in use -- today's themes, or the Classic look's */
static theme_t *tab(void){ return classic() ? classic_themes : themes; }
static int g_extra_themes = 0;   /* set to 1 when themes-extra is installed */
static int g_pattern_on   = 1;

/* Old index (0.6 to 0.9.4) to the new theme most like it. */
/* v0.9.7.8: every entry one higher than it was -- Studio took index 0.
   v0.9.19: the extra themes one higher again -- Studio Light is 13. */
static const uint8_t legacy_map[20] = {
    2,  /* Midnight Cyan  -> Midnight      */
    1,  /* Classic Blue   -> Haven         */
    3,  /* Terminal Green -> Terminal      */
    4,  /* Amber          -> Amber CRT     */
    9,  /* Dark           -> Slate         */
    15, /* Arctic         -> Arctic        */
    14, /* Neon           -> Neon          */
    6,  /* Mint           -> Forest        */
    7,  /* Sunset         -> Sunset        */
    11, /* Retro          -> Retro         */
    16, /* Blood          -> Volcano       */
    19, /* Monochrome     -> Mono          */
    5,  /* Ocean          -> Ocean         */
    8,  /* Purple Haze    -> Grape         */
    12, /* Ghost          -> High Contrast */
    17, /* Desert         -> Desert        */
    20, /* Sapphire       -> Royal         */
    3,  /* Matrix Gold    -> Terminal      */
    16, /* Volcano        -> Volcano       */
    15, /* Ice            -> Arctic        */
};

extern int vfs_write(const char*, const char*, uint32_t);
extern int vfs_read(const char*, char*, uint32_t);

#define THEME_FILE ".theme"

theme_t    *ui_theme(void)          { return &tab()[cur_theme]; }
int         ui_theme_base_count(void){ return classic() ? NCLASSIC_BASE : NTHEMES_BASE; }
int         ui_theme_total(void)     { return classic() ? NCLASSIC_ALL : NTHEMES_ALL; }
const theme_t *ui_theme_get(int n)  { return (n>=0&&n<ui_theme_total())?&tab()[n]:&tab()[0]; }
static int nthemes_active(void){ return g_extra_themes ? ui_theme_total() : ui_theme_base_count(); }
/* v0.9.7.8: the current theme's own colours, or the standard ones. */
void ui_theme_apply_palette(void){
    const theme_t *t=ui_theme();
    vga_set_palette(t->pal, t->grad_top, t->grad_bot);
}
void        ui_set_theme(int n)     {
    int max = nthemes_active();
    if(n>=0&&n<max){
        cur_theme=n;
        ui_theme_apply_palette();
        const char *nm=tab()[n].name;
        char buf[32]; int k=0;
        while(nm[k]&&k<30){ buf[k]=nm[k]; k++; }
        buf[k++]='\n';
        vfs_write(classic()?CLASSIC_THEME_FILE:THEME_FILE,buf,(uint32_t)k);
    }
}
int         ui_theme_count(void)    { return nthemes_active(); }
int         ui_current_theme(void)  { return cur_theme; }
const char *ui_theme_name(int n)    { int max=nthemes_active(); return (n>=0&&n<max)?tab()[n].name:"?"; }

/* ── The wallpaper ─────────────────────────────────────────────── */
static int pat_cell(const theme_t *t, int x, int y, char *c, vga_color_t *fg){
    int hit=0;
    char ch=t->pat_ch;
    switch(t->pat_kind){
    case UI_PAT_GRID:    hit = (x%8==0 && y%4==0); break;
    case UI_PAT_RAIN:
        if((x*3+y*7)%17==0) hit=1;
        else if((x*7+y*2)%31==0){ *c=(char)('0'+((x+y)%10)); *fg=VGA_DARK_GREY; return 1; }
        break;
    case UI_PAT_HATCH:   hit = ((x+y)%12==0 || (x-y+240)%12==0); break;
    case UI_PAT_WAVE:    hit = ((y*4 + ((x/5)%2)*2) % 10 == 0 && x%5 != 4); break;
    case UI_PAT_TREES:   hit = ((x*7+y*13)%37==0); break;
    case UI_PAT_BANDS:   hit = (y%6==0 && (x/3)%2==0); break;
    case UI_PAT_SCATTER: hit = ((x*5+y*11)%53==0); break;
    case UI_PAT_COLUMNS:
        if(x%16==0){ if(y%5==0){ *c='+'; *fg=t->accent; return 1; } hit=1; }
        break;
    case UI_PAT_CHECK:   hit = ((x/4+y/2)%2==0 && x%4==0 && y%2==0); break;
    default: return 0;
    }
    if(!hit) return 0;
    *c=ch; *fg=t->pat_fg;
    return 1;
}
int ui_pattern_at_theme(int n, int x, int y, char *c, vga_color_t *fg){
    if(classic()) return classic_pat(n, x, y, c, fg);
    return pat_cell(ui_theme_get(n), x, y, c, fg);
}
int ui_pattern_at(int x, int y, char *c, vga_color_t *fg){
    if(!g_pattern_on) return 0;
    return ui_pattern_at_theme(cur_theme, x, y, c, fg);
}
int  ui_desk_pattern(void){ return g_pattern_on; }
void ui_set_desk_pattern(int on){
    extern void cfg_set_desk_pattern(int); extern void cfg_save(void);
    g_pattern_on = on ? 1 : 0;
    cfg_set_desk_pattern(g_pattern_on); cfg_save();
}
void ui_toggle_desk_pattern(void){ ui_set_desk_pattern(!g_pattern_on); }

void ui_unlock_extra_themes(void)  { g_extra_themes=1; }
int  ui_extra_themes_unlocked(void){ return g_extra_themes; }

void ui_load_theme(void){
    extern int bpkg_is_installed(const char*);
    extern int cfg_desk_pattern(void);
    if(bpkg_is_installed("themes-extra")) g_extra_themes=1;
    g_pattern_on = cfg_desk_pattern();
    char buf[40];
    /* v0.9.7.10: the font choice is loaded with the theme */
    { char fb[16]; int fr=vfs_read(".font", fb, sizeof(fb)-1);
      vga_set_font_smooth(!classic() && !(fr>0 && fb[0]=='c')); }   /* the Classic look: the bitmap font */
    int r=vfs_read(classic()?CLASSIC_THEME_FILE:THEME_FILE, buf, sizeof(buf)-1);
    if(r<=0){                       /* no choice made: the default, the first */
        cur_theme=0; ui_theme_apply_palette(); return;
    }
    buf[r]=0;
    while(r>0&&(buf[r-1]=='\n'||buf[r-1]=='\r'||buf[r-1]==' ')) buf[--r]=0;
    int max=nthemes_active();
    if(!classic()&&buf[0]>='0'&&buf[0]<='9'){
        /* A number: written by 0.9.4 or older, indexing the old table. */
        int n=buf[0]-'0';
        if(buf[1]>='0'&&buf[1]<='9') n=n*10+(buf[1]-'0');
        int m=(n>=0&&n<20)?legacy_map[n]:0;
        if(m>=max) m=(n==5)?1:2;   /* an extra the package no longer unlocks: Haven, Midnight */
        ui_set_theme(m);           /* rewrite it by name, once */
        return;
    }
    for(int i=0;i<max;i++)
        if(strcmp(tab()[i].name,buf)==0){ cur_theme=i; break; }
    ui_theme_apply_palette();
}

/* Preview a theme in-memory only — no disk write; used by Settings live preview
 *
 * IT OVERWRITES cur_theme. So after previewing, ui_current_theme() is the
 * PREVIEWED theme, not the one that was active when the picker opened, and
 *
 *     ui_set_theme(ui_current_theme());     // "restore"
 *
 * does not restore anything -- it commits the preview to disk. That was the
 * Settings Themes tab for several releases: ESC and Tab both wrote whichever
 * theme the cursor happened to be resting on. A caller that previews must
 * save the entry value ITSELF, before the first preview, and pass it back to
 * this function (not to ui_set_theme) to cancel.
 *
 * There are three theme pickers in this tree -- shell/setup.c,
 * shell/desktop.c and shell/apps_extra.c -- and before v0.8.5.6 all three
 * handled this differently and two were wrong. If a fourth appears, unify
 * them instead.
 */
void ui_load_preview(int n){
    if(n>=0&&n<nthemes_active()){ cur_theme=n; ui_theme_apply_palette(); }
}

/* ================================================================
   TASKBAR — slim, modern, HavenDOS branding
   ================================================================ */

/* ── App taskbar (top bar only) — used by all apps ────────────── */
/* ================================================================
   THE 0.9.5.1 LOOK
   Kyan, after 0.9.5: "the settings app is fire same for system ... apply
   the modern looks everywhere every app every screen". What made those
   two read as modern was not a feature, it was a handful of rules, and
   they are written down here so every screen can follow them:

     * no dashed boxes -- a panel is a filled title band and a plain body;
     * the app's name sits left in the top bar, the time right;
     * one selection colour, the theme accent as a background (never a
       blinking 8-15 colour), with black or white text on it;
     * keys go in a footer strip on the bottom row, not on a border;
     * headings in the accent, labels dim, values bright.

   ui_draw_taskbar() and ui_draw_window() are what most apps call, so
   restyling those two restyles them; the ui_kit_* helpers below are for
   code that draws its own.
   ================================================================ */
void ui_sel_colors(vga_color_t *fg, vga_color_t *bg){
    int a = ui_theme()->accent & 7;
    if(a==0) a=VGA_LIGHT_GREY;
    *bg=(vga_color_t)a;
    *fg=(a==VGA_BLUE||a==VGA_RED||a==VGA_MAGENTA)?VGA_WHITE:VGA_BLACK;
}

static void put_clip(const char *s, int x, int y, int maxx, vga_color_t fg, vga_color_t bg){
    for(; *s && x<maxx; s++, x++) vga_putchar_at(*s,x,y,fg,bg);
}

/* The bar across the top of a full-screen app. */
void ui_draw_taskbar(const char *title){
    theme_t *th=ui_theme();
    /* v0.9.9: the window's title bar says it (weak: suites without shell/chrome.c) */
    { extern void chrome_note_header(void) __attribute__((weak)); if(chrome_note_header) chrome_note_header(); }
    if(classic()){ classic_taskbar(title); return; }
    const int W=vga_cols();
    for(int x=0;x<W;x++) vga_putchar_at(' ',x,0,th->bar_fg,th->bar_bg);
    if(title&&title[0]) put_clip(title,1,0,W-20,th->bar_fg,th->bar_bg);
    uint8_t h,m,s2; rtc_get_time(&h,&m,&s2);
    char tb[6];
    tb[0]='0'+h/10;tb[1]='0'+h%10;tb[2]=':';
    tb[3]='0'+m/10;tb[4]='0'+m%10;tb[5]=0;
    if(W>=40) vga_puts_at("ESC close",W-17,0,th->bar_fg,th->bar_bg);
    vga_puts_at(tb,W-6,0,th->accent,th->bar_bg);
}

/* A footer strip of keys on the bottom row (or row y). */
void ui_kit_footer_at(int y, const char *keys){
    const int W=vga_cols();
    vga_fill_row(y,' ',VGA_WHITE,VGA_DARK_GREY);
    if(keys) put_clip(keys,1,y,W-1,VGA_WHITE,VGA_DARK_GREY);
}
void ui_kit_footer(const char *keys){ ui_kit_footer_at(vga_rows()-1, keys); }

/* A full-screen app frame: black body, top bar, optional footer. */
void ui_kit_begin(const char *title, const char *keys){
    um_frame();   /* v0.9.6.3: a new screen, new clickable rows */
    const int H=vga_rows();
    for(int y=0;y<H;y++) vga_fill_row(y,' ',VGA_LIGHT_GREY,VGA_BLACK);
    ui_draw_taskbar(title);
    if(keys) ui_kit_footer(keys);
}

/* A panel: a filled title band and a plain body. Same geometry as the
   old dashed window, so callers' coordinates still land inside it. */
void ui_kit_panel(int x,int y,int w,int h,const char *title){
    theme_t *th=ui_theme();
    if(classic()){ classic_window(x,y,w,h,title); return; }
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);
    /* v0.9.15: in a window whose title bar already names the app, the
       panel's own bar saying the same thing again is left out */
    { extern const char *chrome_title(void) __attribute__((weak));
      const char *wt = chrome_title ? chrome_title() : 0;
      int same = 0;
      if(wt && title){
          int i=0; same=1;
          for(;title[i]||wt[i];i++){
              char a=title[i], b=wt[i];
              if(a>='A'&&a<='Z') a=(char)(a+32);
              if(b>='A'&&b<='Z') b=(char)(b+32);
              if(a!=b){ same=0; break; }
          }
      }
      if(same){ sf=th->win_fg; sb=th->win_bg; title=0; } }
    for(int i=0;i<w;i++) vga_putchar_at(' ',x+i,y,sf,sb);
    if(title&&title[0]) put_clip(title,x+1,y,x+w-1,sf,sb);
    for(int r=1;r<h;r++)
        for(int i=0;i<w;i++) vga_putchar_at(' ',x+i,y+r,th->win_fg,th->win_bg);
}

void ui_kit_heading(int x,int y,const char *s){ vga_puts_at(s,x,y,ui_theme()->accent,VGA_BLACK); }

/* label (dim) then value (bright), value at column vx. */
void ui_kit_kv(int x,int y,int vx,const char *label,const char *value){
    vga_puts_at(label,x,y,VGA_DARK_GREY,VGA_BLACK);
    if(value) vga_puts_at(value,vx,y,VGA_WHITE,VGA_BLACK);
}

/* A list row, highlighted when selected. */
void ui_kit_row(int x,int y,int w,int sel,const char *text){
    um_row(0, x, y, w, sel);   /* v0.9.6.3 */
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);
    vga_color_t fg = sel?sf:VGA_LIGHT_GREY, bg = sel?sb:VGA_BLACK;
    for(int i=0;i<w;i++) vga_putchar_at(' ',x+i,y,fg,bg);
    if(text) put_clip(text,x+1,y,x+w,fg,bg);
}

/* A 2-cell solid block: the modern pixel, for games. */
void ui_kit_cell(int x,int y,vga_color_t c){
    vga_putchar_at(' ',x,y,c,c); vga_putchar_at(' ',x+1,y,c,c);
}

/* A horizontal meter `w` wide. */
void ui_kit_bar(int x,int y,int w,int filled,vga_color_t c){
    for(int i=0;i<w;i++){
        if(i<filled) vga_putchar_at(' ',x+i,y,c,c);
        else vga_putchar_at('.',x+i,y,VGA_DARK_GREY,VGA_BLACK);
    }
}

/* ── The desktop's two bars ──────────────────────────────────────
   Row 0:  HavenDOS <version>                         <date>
   Row H-1: [ HavenDOS ]  user (admin)        [!] n   HH:MM:SS
   The start pill keeps the old hit box (columns 0-13), and the
   notification cluster keeps ui_taskbar_notif_hit()'s.                */
/* v0.9.7 (E-4): where the desktop bar's pinned apps start -- after the
   user's name -- from ONE function, so drawing and clicking agree (the
   lesson of ui_taskbar_notif_hit() below). Four cells each. */
extern int         desktop_tbpin_count(void);
extern const char *desktop_tbpin_icon(int i);
static int tbpin_x0(void){
    int x = 15 + (int)strlen(current_username()) + 2;
    if(current_user_admin()) x += 8;
    return x;
}
static int tbpin_fits(int i){ return tbpin_x0() + (i + 1) * 4 < vga_cols() - 26; }
int ui_taskbar_pin_hit(int x, int y)
{
    int i;
    if(y != vga_rows() - 1 || classic()) return -1;
    for(i = 0; i < desktop_tbpin_count() && tbpin_fits(i); i++)
        if(x >= tbpin_x0() + i * 4 && x < tbpin_x0() + i * 4 + 4) return i;
    return -1;
}

/* drawn outside ui_draw_desktop_bars() so tests/bars.inc, which lifts
   that function out for test_chrome, needs only this one name */
void ui_draw_tbpins(int bar_y)
{
    theme_t *th = ui_theme();
    for(int i=0;i<desktop_tbpin_count() && tbpin_fits(i);i++){
        int px=tbpin_x0()+i*4;
        const char *ic=desktop_tbpin_icon(i);
        vga_putchar_at(' ',px,bar_y,th->bar_fg,th->bar_bg);
        vga_putchar_at(ic[0],px+1,bar_y,VGA_BLACK,VGA_LIGHT_GREY);
        vga_putchar_at(ic[1],px+2,bar_y,VGA_BLACK,VGA_LIGHT_GREY);
        vga_putchar_at(' ',px+3,bar_y,th->bar_fg,th->bar_bg);
    }
}

void ui_draw_desktop_bars(void){
    /* v0.9.19.7: weak, for tests/bars.inc again */
    { extern int  boot_is_classic(void) __attribute__((weak));
      extern void classic_desktop_bars(void) __attribute__((weak));
      if(boot_is_classic && boot_is_classic()){ classic_desktop_bars(); return; } }
    theme_t *th=ui_theme();
    const int W=vga_cols();
    const int BAR_Y=vga_rows()-1;
    vga_color_t sf, sb; ui_sel_colors(&sf,&sb);

    /* v0.9.15: no top bar on the pixel desktop (Kyan: "top bar needs to
       go"). The version is in Settings and `ver`, the date in the clock's
       calendar; the row is wallpaper like the rest. */
    extern int vga_wm_on(void) __attribute__((weak));
    if(vga_wm_on && vga_wm_on()){
        for(int x=0;x<W;x++){
            char c=' '; vga_color_t fg=th->desk_bg;
            ui_pattern_at(x,0,&c,&fg);
            vga_putchar_at(c,x,0,fg,th->desk_bg);
        }
    } else {
    for(int x=0;x<W;x++) vga_putchar_at(' ',x,0,th->bar_fg,th->bar_bg);
    vga_puts_at("HavenDOS",1,0,th->bar_fg,th->bar_bg);
    vga_puts_at(HAVENDOS_VER,10,0,th->accent,th->bar_bg);
    {
        static const char *mon[12]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        uint8_t d,mo; uint16_t yr; rtc_get_date(&d,&mo,&yr);
        char db[16]; int n=0;
        if(d>=10) db[n++]=(char)('0'+d/10);
        db[n++]=(char)('0'+d%10); db[n++]=' ';
        const char *mm=(mo>=1&&mo<=12)?mon[mo-1]:"???";
        while(*mm) db[n++]=*mm++;
        db[n++]=' ';
        db[n++]=(char)('0'+(yr/1000)%10); db[n++]=(char)('0'+(yr/100)%10);
        db[n++]=(char)('0'+(yr/10)%10);   db[n++]=(char)('0'+yr%10);
        db[n]=0;
        vga_puts_at(db,W-1-n,0,th->bar_fg,th->bar_bg);
    }
    }   /* v0.9.15: the character desktop's top bar */

    uint8_t h,m,s2; rtc_get_time(&h,&m,&s2);
    char tb[9];
    tb[0]='0'+h/10;tb[1]='0'+h%10;tb[2]=':';
    tb[3]='0'+m/10;tb[4]='0'+m%10;tb[5]=':';
    tb[6]='0'+s2/10;tb[7]='0'+s2%10;tb[8]=0;

    for(int x=0;x<W;x++) vga_putchar_at(' ',x,BAR_Y,th->bar_fg,th->bar_bg);
    vga_puts_at("  HavenDOS  ",0,BAR_Y,sf,sb);
    const char *un=current_username();
    int ulen=(int)strlen(un);
    vga_puts_at(un,15,BAR_Y,th->bar_fg,th->bar_bg);
    if(current_user_admin()) vga_puts_at("(admin)",16+ulen,BAR_Y,VGA_DARK_GREY,th->bar_bg);
    ui_draw_tbpins(BAR_Y);          /* v0.9.7 (E-4), beside the user's name */

    const int CLOCK_X=W-9, BELL_X=W-25;
    extern int notif_get_unread(void);
    int nunu = notif_get_unread();
    if(nunu>0){
        char nc[16]; int n=0;
        const char *p=" ! ";
        while(*p) nc[n++]=*p++;
        if(nunu>9){ nc[n++]='9'; nc[n++]='+'; } else nc[n++]=(char)('0'+nunu);
        p=" new ";
        while(*p) nc[n++]=*p++;
        nc[n]=0;
        vga_puts_at(nc,BELL_X,BAR_Y,sf,sb);
    } else {
        vga_puts_at("no alerts",BELL_X+1,BAR_Y,VGA_DARK_GREY,th->bar_bg);
    }
    vga_puts_at(tb,CLOCK_X,BAR_Y,th->accent,th->bar_bg);
}

/* The notification cluster's hit box, from the SAME arithmetic that
   paints it above. It is a function and not a pair of constants
   because the two copies had already drifted: desktop.c tested
   columns 55..63 while this paints 55..66 at W=80, so clicking the
   unread count did nothing even on the console both were written for.
   v0.8.8.7. */
int ui_taskbar_notif_hit(int x, int y)
{
    const int W = vga_cols();
    if(y != vga_rows() - 1) return 0;
    return x >= W - 25 && x <= W - 13;
}

/* ── Corner clock — updates top status bar clock only ────────── */
   /* NOTE: nothing calls this. The desktop repaints in full every
      second (see the v0.7.6 note in desktop.c) precisely because
      partial updates left stale cells. The column is derived anyway
      rather than left at a literal 71, so that a future caller does
      not reintroduce the bug this release is fixing. */
void ui_draw_corner_clock(void){
    uint8_t h,m,s2; rtc_get_time(&h,&m,&s2);
    char tb[9];
    tb[0]='0'+h/10;tb[1]='0'+h%10;tb[2]=':';
    tb[3]='0'+m/10;tb[4]='0'+m%10;tb[5]=':';
    tb[6]='0'+s2/10;tb[7]='0'+s2%10;tb[8]=0;
    theme_t *th=ui_theme();
    vga_puts_at(tb,vga_cols()-9,0,th->accent,th->bar_bg);
    /* Row 24 taskbar time is updated on full redraw only — no duplicate here */
}

/* ================================================================
   DESKTOP BACKGROUND -- the theme's colour and wallpaper
   ================================================================ */
void ui_draw_desktop(void){
    theme_t *th=ui_theme();
    int W=vga_cols(), H=vga_rows();
    for(int y=1;y<H-1;y++){
        for(int x=0;x<W;x++){
            char c=' ';
            vga_color_t fg=th->desk_bg;
            ui_pattern_at(x,y,&c,&fg);
            vga_putchar_at(c,x,y,fg,th->desk_bg);
        }
    }
}

/* ================================================================
   WINDOW -- a panel since 0.9.5.1 (see THE 0.9.5.1 LOOK above). The
   old one was a dashed border with the title set into it.
   ================================================================ */
void ui_draw_window(int x,int y,int w,int h,const char *title){
    ui_kit_panel(x,y,w,h,title);
}

/* ================================================================
   MOUSE CURSOR
   ================================================================ */
static int last_mx=-1,last_my=-1;
static uint16_t saved_char=0;

void ui_draw_cursor(void){
    if(!mouse_is_ready())return;
    { extern int vga_wm_on(void); extern void wm_pointer_update(void);
      if(vga_wm_on()){ wm_pointer_update(); return; } }   /* v0.9.8: one pointer */
    /* v0.9.7.10: on a framebuffer the pointer is an arrow in pixels, on the
       whole screen, over whatever is there -- nothing is written into the
       console's cells, so there is nothing to restore. The cell pointer
       below stays for a real VGA text mode. */
    if(vga_pointer_pixels()){
        extern void mouse_get_phys(int*,int*);
        extern void mouse_get_frac(int*,int*);
        extern int  mouse_pointer_wanted(void);
        int px,py,fx,fy,mx2,my2,mb2;
        if(!mouse_pointer_wanted()){ vga_pointer_hide(); return; }   /* typing, or never moved */
        if(last_mx>=0){ vga_shadow_write(last_mx,last_my,saved_char); last_mx=-1; last_my=-1; }
        mouse_get(&mx2,&my2,&mb2);
        mouse_get_phys(&px,&py); mouse_get_frac(&fx,&fy);
        if(vga_pointer_show(px,py,fx,fy,mb2!=0)) return;
    }
    { extern int mouse_outside(void);
      if(mouse_outside()){ ui_erase_cursor(); return; } }   /* v0.9.6.5: the window's */
    int mx,my,mb; mouse_get(&mx,&my,&mb);
    /* Keep cursor glyph in content area only: below the menu bar on
       row 0 and above the taskbar on the bottom row.
       v0.8.9.6: the bottom was `23` written out -- row 23 of an 80x25
       screen. On a high-resolution grid of 50 or 67 rows that is
       halfway down the glass, and the pointer stopped there however
       far the mouse moved. Reported on the HP as a cursor that would
       not go past the middle of the screen. */
    {
        int bottom = vga_rows() - 2;
        if(bottom < 1) bottom = 1;
        if(my<1) my=1;
        if(my>bottom) my=bottom;
    }
    if(mx==last_mx&&my==last_my)return;
    /* Restore old cell from shadow (ground truth), then save new
       cell from shadow and draw cursor to both shadow+VGA directly
       so it's immediately visible without waiting for vga_flush(). */
    if(last_mx>=0&&last_my>=0)
        vga_shadow_write(last_mx,last_my,saved_char);
    saved_char=vga_shadow_read(mx,my);
    uint8_t bg=mb?VGA_RED:VGA_LIGHT_CYAN;
    vga_shadow_write(mx,my,(uint16_t)'.'|((uint16_t)((bg<<4)|VGA_WHITE)<<8));
    last_mx=mx; last_my=my;
}

void ui_erase_cursor(void){
    { extern int vga_wm_on(void); if(vga_wm_on()) return; }   /* v0.9.8 */
    vga_pointer_hide();                       /* v0.9.7.10: the arrow */
    if(last_mx<0||last_my<0)return;
    vga_shadow_write(last_mx,last_my,saved_char);
    last_mx=-1; last_my=-1;
}

void ui_force_cursor_redraw(void){ last_mx=-1; last_my=-1; }

/* ── v0.8.9.6: AN IDLE WAIT THAT KEEPS LISTENING TO THE MOUSE ─────────
   The desktop's idle was `sleep_ms(20)`, and a USB or I2C pointer is
   only read when somebody asks where it is -- so it was read once per
   pass and its reports queued behind the sleep. A boot-protocol report
   holds at most 127 counts per axis, so a fast movement that piled up
   for a whole slow pass was clipped, and the pointer lagged the hand.

   This waits the same total time in 4 ms slices, pumping the pointer
   in each, and returns early the moment something happened -- the
   pointer moved, a button changed, a key arrived -- so the caller
   redraws now rather than at the end of the wait. The same 50 passes
   a second when nothing is happening; far fewer missed reports when
   something is. */
extern int  keyboard_haschar(void);
extern void sleep_ms(uint32_t);
extern void kpoll_sleep_ms(uint32_t);
static int (*g_ui_yield)(void);
void ui_set_yield(int (*fn)(void)){ g_ui_yield = fn; }
void ui_idle(uint32_t ms)
{
    int x0, y0, b0, x, y, b;
    uint32_t done = 0;
    if(!mouse_is_ready()){ kpoll_sleep_ms(ms); return; }
    mouse_get(&x0, &y0, &b0);
    while(done < ms){
        uint32_t step = (ms - done) < 4u ? (ms - done) : 4u;
        /* v0.9.6: the desktop's idle wait gives an app running behind
           it -- a song, a timer -- its turn between slices. A pointer
           set by kernel/task.c, so ui.c does not need the task layer
           to link (four suites compile this file). */
        if(g_ui_yield) g_ui_yield();
        /* v0.9.18: lid, power key and Start > Sleep are acted on here. Weak,
           so the test suites that build ui.c without the power code link. */
        { extern void powermgr_service(void) __attribute__((weak)); if (powermgr_service) powermgr_service(); }
        sleep_ms(step);
        done += step;
        mouse_get(&x, &y, &b);      /* pumps USB and I2C */
        if(x != x0 || y != y0 || b != b0) return;
        if(keyboard_haschar()) return;
    }
}

/* ── a pager, for output longer than the screen ──────────────────────
 *
 * v0.8.5. Added because `lspci -vv` on the test laptop prints 17
 * devices with their BARs -- about sixty lines -- and scrolled the top
 * of it off a screen that could not be scrolled back. The only way to
 * read it was to photograph the display mid-scroll, which is not a
 * diagnostic tool.
 *
 * The page height comes from vga_rows() rather than a constant. The
 * pager in shell/help.c is hardcoded to 20 lines, which is already
 * wrong on the 90x60 modes this kernel has had since v0.7.12 and will
 * be wrong on every grid 0.8.8 adds. Deriving it is the same rule the
 * desktop chrome has followed since v0.7.18.
 *
 * SPACE continues and Q stops. Both are named on the prompt, because a
 * pager that says "press any key" eats the first character of whatever
 * the reader types next -- which is how scripted runs of this shell
 * have lost commands before.
 */
static int g_page_lines;

void ui_page_reset(void){ g_page_lines = 0; }

int ui_page_line(void)
{
    int rows = vga_rows();
    if (rows < 6) rows = 25;              /* a grid too small to page */
    { extern int vga_captured(void) __attribute__((weak)); if (vga_captured && vga_captured()) return 1; }
    if (++g_page_lines < rows - 2) return 1;

    g_page_lines = 0;
    vga_set_color(VGA_BLACK, VGA_DARK_GREY);
    vga_puts(" -- more -- SPACE continues, Q stops -- ");
    vga_set_color(VGA_WHITE, VGA_BLACK);
    {
        int c = keyboard_waitchar();
        vga_puts("\r                                         \r");
        if (c == 'q' || c == 'Q' || c == 27) return 0;
    }
    return 1;
}
