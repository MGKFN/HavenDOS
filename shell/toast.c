/*
 * toast.c — BOOT OS v0.5.9.3 Notification Bar (fixed)
 * Shows a coloured single-line bar at row 23.
 * Does NOT try to restore the row — just blanks on expire.
 * Row 23 is semi-reserved for notifications in shell context.
 * Desktop redraws naturally cover it on next frame.
 */
#include "../include/vga.h"
#include "../include/string.h"
#include "../include/types.h"

extern uint32_t get_ticks(void);

/* v0.9.5: the real declaration. This file used to carry its own copy of
   theme_t with the fields in a different order (accent fourth, where the
   real struct has win_bg) -- harmless only because the two it read were
   in the same place in both. */
#include "../include/theme.h"

typedef enum {
    TOAST_INFO    = 0,
    TOAST_SUCCESS = 1,
    TOAST_WARNING = 2,
    TOAST_ERROR   = 3,
} toast_type_t;

/* v0.7.18: was a fixed row 22. The toast shares the desktop's info row, so
   it follows the same derivation and lands correctly in every text mode. */
#define TOAST_ROW    (vga_rows()-3)
#define TOAST_EXPIRE 250         /* ~2.5s at 100Hz */

/* v0.9.21.1: one for each task, in its own console, with the row that was
   under it. There was one for all, taken away only by the shell's prompt and
   the desktop: in any other app the "Full screen -- F11 ..." row stayed until
   the app happened to draw there (Kyan, 25 Dec). Now the task it belongs to
   puts its row back, wherever it waits for a key (shell/chrome.c). */
extern int task_current(void) __attribute__((weak));
#define TCOLS 240
static struct {
    uint8_t      active, expired;
    toast_type_t type;
    uint32_t     born;
    int          cols, row;
    char         msg[72];
    uint16_t     under[TCOLS], drawn[TCOLS];
} g_t[8];
static int slot(void){ int s = task_current ? task_current() : 0; return s > 0 && s < 8 ? s : 0; }
#define toast_active (g_t[slot()].active)
#define toast_type   (g_t[slot()].type)
#define toast_msg    (g_t[slot()].msg)

static vga_color_t tbg(toast_type_t t){
    switch(t){
        case TOAST_SUCCESS: return VGA_LIGHT_GREEN;
        case TOAST_WARNING: return VGA_YELLOW;
        case TOAST_ERROR:   return VGA_RED;
        default:            return VGA_CYAN;
    }
}
static vga_color_t tfg(toast_type_t t){
    switch(t){
        case TOAST_SUCCESS: return VGA_BLACK;
        case TOAST_WARNING: return VGA_BLACK;
        case TOAST_ERROR:   return VGA_WHITE;
        default:            return VGA_BLACK;
    }
}
static const char *tpfx(toast_type_t t){
    switch(t){
        case TOAST_SUCCESS: return " [ OK ]  ";
        case TOAST_WARNING: return " [WARN]  ";
        case TOAST_ERROR:   return " [ERR]   ";
        default:            return " [INFO]  ";
    }
}

static void toast_draw(void){
    vga_color_t fg=tfg(toast_type), bg=tbg(toast_type);
    const char *pre=tpfx(toast_type);
    int me=slot(), n=vga_cols() < TCOLS ? vga_cols() : TCOLS;
    /* what it covers -- not what an earlier one, still there, looks like */
    if(!(g_t[me].active && g_t[me].cols==vga_cols() && g_t[me].row==TOAST_ROW))
        for(int i=0;i<n;i++) g_t[me].drawn[i]=0xFFFF;
    for(int i=0;i<n;i++){ uint16_t c=vga_shadow_read(i,TOAST_ROW); if(c!=g_t[me].drawn[i]) g_t[me].under[i]=c; }
    g_t[me].cols=vga_cols(); g_t[me].row=TOAST_ROW;
    /* Fill row */
    for(int x=0;x<vga_cols();x++) vga_putchar_at(' ',x,TOAST_ROW,fg,bg);
    /* Write prefix */
    int x=0;
    for(;pre[x]&&x<79;x++) vga_putchar_at(pre[x],x,TOAST_ROW,fg,bg);
    /* Write message */
    for(int i=0;toast_msg[i]&&x<79;i++,x++)
        vga_putchar_at(toast_msg[i],x,TOAST_ROW,fg,bg);
    for(int i=0;i<n;i++) g_t[me].drawn[i]=vga_shadow_read(i,TOAST_ROW);
    /* Flush shadow → VGA so the toast appears atomically, not mid-frame */
    extern void vga_flush(void);
    vga_flush();
}

/* v0.9.21.1: the row as it was, cell by cell, where the toast is still what
   is there: what the app has drawn over it since stays. (It was blanked: a
   black stripe through whatever app it was in.) */
static void toast_restore(void){
    int me=slot();
    if(g_t[me].cols!=vga_cols()||g_t[me].row!=TOAST_ROW) return;   /* another grid: the app draws itself again */
    for(int x=0;x<g_t[me].cols&&x<TCOLS;x++){
        uint16_t u=g_t[me].under[x];
        if(vga_shadow_read(x,TOAST_ROW)==g_t[me].drawn[x])
            vga_putchar_at((char)(u&0xFF),x,TOAST_ROW,(vga_color_t)(u>>8&15),(vga_color_t)(u>>12&15));
    }
    extern void vga_flush(void);
    vga_flush();
}

void toast_push(toast_type_t type, const char *msg){
    { extern int pxui_toast(int, const char *) __attribute__((weak)); if (pxui_toast && pxui_toast((int)type, msg)) return; }   /* v0.9.21 */
    toast_type=type;
    strncpy(toast_msg,msg,71); toast_msg[71]=0;
    toast_draw();
    toast_active=1;
    g_t[slot()].born=get_ticks();
}

void toast_info   (const char *m){ toast_push(TOAST_INFO,   m); }
void toast_success(const char *m){ toast_push(TOAST_SUCCESS,m); }
void toast_warning(const char *m){ toast_push(TOAST_WARNING,m); }
void toast_error  (const char *m){ toast_push(TOAST_ERROR,  m);
    { extern int snd_system(int which) __attribute__((weak)); if(snd_system) snd_system(2); } }   /* v0.9.17: SND_SYS_ERROR */

void toast_tick(void){
    if(!toast_active) return;
    if((get_ticks()-g_t[slot()].born)>=TOAST_EXPIRE){
        toast_active=0;
        toast_restore();
        g_t[slot()].expired=1;
    }
}

/* v0.7.6: same as toast_tick(), but reports whether a toast just expired so
   the caller can repaint the row underneath.  Blanking row 22 and walking
   away left a dead stripe across the desktop until the next unrelated
   redraw. */
int toast_tick_expired(void){
    toast_tick();
    int e=g_t[slot()].expired;
    g_t[slot()].expired=0;
    return e;
}

/* Now, with the row it covered put back: before a command scrolls the
   Terminal, which left the toast behind in its text for good. */
void toast_dismiss(void){
    if(!toast_active) return;
    toast_active=0;
    toast_restore();
}

void toast_clear(void){
    if(toast_active){ toast_active=0; }
    /* Don't blank — let the screen redraw handle it */
}
