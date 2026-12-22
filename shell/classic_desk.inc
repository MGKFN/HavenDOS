/* ================================================================
   shell/classic_desk.inc -- the Classic look's desktop (v0.9.19.7)

   v0.9.4.1's own drawing of the icons, the info strip and the menus:
   dashed rules, the grey marks, the name under each. Part of
   shell/desktop.c: the same grid, menus and clicks as the character
   desktop there, so only the drawing is here. Kyan's photo of 22 Dec
   shows what it should look like.
   ================================================================ */
static void classic_icons(int sel, int menu_open){
    theme_t *th=ui_theme();

    int rows_vis=ICON_ROWS_VIS;
    int ncols=icon_cols();
    int field_w=ncols*ICON_PITCH;      /* the icon area, in cells */

    /* Keep the selection in view */
    int sel_approw = sel / ncols;
    if(sel_approw < icon_scroll_row) icon_scroll_row = sel_approw;
    if(sel_approw >= icon_scroll_row + rows_vis)
        icon_scroll_row = sel_approw - rows_vis + 1;
    if(icon_scroll_row<0) icon_scroll_row=0;

    /* Clear exactly the field: plain, the wallpaper stops at the icons */
    for(int sy=ICON_TOP; sy<=ICON_BOT; sy++)
        for(int sx=0; sx<=field_w && sx<D_COLS; sx++)
            vga_putchar_at(' ', sx, sy, th->desk_bg, th->desk_bg);

    if(!icon_count){
        vga_puts_at("No desktop shortcuts.",2,3,th->bar_fg,th->desk_bg);
        vga_puts_at("Windows key or ESC opens",2,5,th->bar_fg,th->desk_bg);
        vga_puts_at("the start menu;",2,6,th->bar_fg,th->desk_bg);
        vga_puts_at("press D on an app there",2,7,th->bar_fg,th->desk_bg);
        vga_puts_at("to put it here.",2,8,th->bar_fg,th->desk_bg);
        return;
    }

    for(int i=0; i<icon_count; i++){
        int approw = i / ncols;
        int col    = i % ncols;

        if(approw < icon_scroll_row) continue;
        int vis_row = approw - icon_scroll_row;
        if(vis_row >= rows_vis) break;

        const appreg_t *a=desk_item(icon_items[i]);
        int x = 1 + col * ICON_PITCH;
        int y = 2 + vis_row * ICON_TILE_STEP;

        int s=(i==sel&&!menu_open);
        vga_color_t ibg=s?th->accent:th->icon_bg;
        vga_color_t ifg=s?th->icon_bg:th->icon_fg;
        vga_color_t nfg=s?th->accent:th->bar_fg;

        vga_puts_at("---------------",x,y,th->bar_fg,th->desk_bg);
        vga_putchar_at('-',x,y,th->accent,th->desk_bg);
        vga_putchar_at(a->icon[0],x+1,y,ifg,ibg);
        vga_putchar_at(a->icon[1],x+2,y,ifg,ibg);
        vga_putchar_at('-',x+3,y,th->accent,th->desk_bg);

        char nm[15]; int nl=(int)strlen(a->name);
        for(int j=0;j<14;j++) nm[j]=(j<nl)?a->name[j]:' ';
        nm[14]=0;
        vga_puts_at(nm,x,y+1,nfg,th->desk_bg);

        vga_putchar_at('.',x+6,y+2,th->icon_bg,th->desk_bg);
    }

    int total_rows = (icon_count + ncols - 1)/ncols;
    if(total_rows > rows_vis){
        int bar_x = field_w < D_COLS ? field_w : D_COLS-1;
        vga_putchar_at(icon_scroll_row>0?'^':' ', bar_x, 2,
                       th->bar_fg, th->desk_bg);
        vga_putchar_at((icon_scroll_row+rows_vis)<total_rows?'v':' ',
                       bar_x, 2+rows_vis*ICON_TILE_STEP-1,
                       th->bar_fg, th->desk_bg);
    }
}

static void classic_infopanel(void){
    theme_t *th=ui_theme();
    uint32_t f=pmm_free_blocks(),t=pmm_total_blocks();
    (void)t;
    char rb[8]; utoa((f*4)/1024,rb,10); strcat(rb,"M");
    uint32_t up=get_ticks()/100;
    char us[12];
    us[0]='0'+(up/3600/10)%10; us[1]='0'+(up/3600)%10; us[2]=':';
    us[3]='0'+((up%3600)/60/10)%10; us[4]='0'+((up%3600)/60)%10; us[5]=':';
    us[6]='0'+((up%60)/10)%10; us[7]='0'+(up%60)%10; us[8]=0;
    /* Separator line */
    for(int x=0;x<D_COLS;x++) vga_putchar_at('-',x,INFO_SEP_Y,th->icon_bg,th->desk_bg);
    /* Info row */
    for(int x=0;x<D_COLS;x++) vga_putchar_at(' ',x,INFO_Y,th->desk_bg,th->desk_bg);
    vga_puts_at("RAM:",1,INFO_Y,th->bar_fg,th->desk_bg);
    vga_puts_at(rb,5,INFO_Y,VGA_LIGHT_GREEN,th->desk_bg);
    vga_puts_at("Up:",11,INFO_Y,th->bar_fg,th->desk_bg);
    vga_puts_at(us,14,INFO_Y,VGA_LIGHT_GREY,th->desk_bg);
    /* Right side hint, right-anchored so it lands correctly in any width.
       A live session says so here instead: someone who pins an app to the
       desktop and finds it gone after a reboot should have been told why
       before they did it, not after. */
    {
        extern int boot_is_live(void);
        const char *hint = boot_is_live()
            ? "LIVE - no disk is touched, nothing is saved"
            : "Tap icon to open  Right-tap for menu";
        int hx=D_COLS-(int)strlen(hint)-1; if(hx<20) hx=20;
        vga_puts_at(hint,hx,INFO_Y,
                    boot_is_live()?VGA_YELLOW:th->icon_bg, th->desk_bg);
    }
}

static void classic_topmenu(void){
    theme_t *th=ui_theme();
    const char *uname=current_username();

    /* Left panel background */
    for(int y=MENU_TOP;y<=MENU_BOT;y++)
        for(int x=0;x<MENU_W;x++)
            vga_putchar_at(' ',x,y,th->win_fg,th->win_bg);

    /* Top border */
    vga_putchar_at('.',0,MENU_TOP,th->accent,th->win_bg);
    for(int x=1;x<MENU_W-1;x++) vga_putchar_at('-',x,MENU_TOP,th->accent,th->win_bg);
    vga_putchar_at('.',MENU_W-1,MENU_TOP,th->accent,th->win_bg);

    /* User header */
    vga_puts_at(uname,1,MENU_TOP+1,th->accent,th->win_bg);
    if(current_user_admin())
        vga_puts_at(".admin",1+(int)strlen(uname),MENU_TOP+1,th->bar_fg,th->win_bg);
    vga_puts_at("Logged in",1,MENU_TOP+2,th->bar_fg,th->win_bg);

    /* Separator after header */
    for(int x=0;x<MENU_W;x++)
        vga_putchar_at('-',x,MENU_TOP+3,th->icon_bg,th->win_bg);

    /* Category rows */
    for(int i=0;i<NTOP;i++){
        int iy=MENU_ITEM_Y+i;
        int s=(i==top_sel);
        vga_color_t bg=s?th->accent:th->win_bg;
        vga_color_t fg=s?th->win_bg:th->win_fg;
        vga_putchar_at(s?'>':' ',0,iy,fg,bg);
        char row[MENU_W]; int j=0;
        const char *n=topmenu[i].name;
        while(*n&&j<MENU_W-4) row[j++]=*n++;
        while(j<MENU_W-4) row[j++]=' ';
        row[j]=0;
        vga_puts_at(row,1,iy,fg,bg);
        vga_putchar_at('>',MENU_W-2,iy,s?th->win_bg:th->icon_bg,bg);
        vga_putchar_at(' ',MENU_W-1,iy,fg,bg);
    }

    /* Separator before lock */
    for(int x=0;x<MENU_W;x++)
        vga_putchar_at('-',x,MENU_SEP_Y,th->icon_bg,th->win_bg);

    /* Lock row */
    int ls=(menu_state==4);
    vga_color_t lbg=ls?th->accent:th->win_bg;
    vga_color_t lfg=ls?th->win_bg:th->win_fg;
    vga_putchar_at(ls?'>':' ',0,MENU_LOCK_Y,lfg,lbg);
    { char row[MENU_W]; int j=0;
      const char *n="Lock";
      while(*n&&j<MENU_W-2) row[j++]=*n++;
      while(j<MENU_W-2) row[j++]=' ';
      row[j]=0;
      vga_puts_at(row,1,MENU_LOCK_Y,lfg,lbg); }

    /* Bottom border */
    vga_putchar_at('.',0,MENU_BOT,th->accent,th->win_bg);
    for(int x=1;x<MENU_W-1;x++) vga_putchar_at('-',x,MENU_BOT,th->accent,th->win_bg);
    vga_putchar_at('.',MENU_W-1,MENU_BOT,th->accent,th->win_bg);
}

static void classic_submenu(void){
    theme_t *th=ui_theme();

    /* Keep the selection in view */
    if(sub_sel<sub_scroll) sub_scroll=sub_sel;
    if(sub_sel>=sub_scroll+SUB_VIS) sub_scroll=sub_sel-SUB_VIS+1;
    if(sub_scroll<0) sub_scroll=0;

    for(int y=SUB_TOP;y<=MENU_BOT;y++)
        for(int x=SUB_X;x<SUB_X+SUB_W;x++)
            vga_putchar_at(' ',x,y,th->win_fg,th->win_bg);

    /* Top border */
    vga_putchar_at('.',SUB_X,SUB_TOP,th->accent,th->win_bg);
    for(int x=SUB_X+1;x<SUB_X+SUB_W-1;x++)
        vga_putchar_at('-',x,SUB_TOP,th->accent,th->win_bg);
    vga_putchar_at('.',SUB_X+SUB_W-1,SUB_TOP,th->accent,th->win_bg);

    /* Category label, with a count so an empty Favorites reads as
       empty rather than broken */
    vga_puts_at(topmenu[top_sel].name,SUB_X+1,SUB_TOP+1,th->accent,th->win_bg);
    { char cnt[8]; int v=sub_count,j=0;
      if(!v) cnt[j++]='0';
      else { char t[8]; int k=0; while(v){t[k++]=(char)('0'+v%10);v/=10;}
             while(k) cnt[j++]=t[--k]; }
      cnt[j]=0;
      vga_puts_at(cnt,SUB_X+SUB_W-2-(int)strlen(cnt),SUB_TOP+1,
                  th->bar_fg,th->win_bg); }
    for(int x=SUB_X;x<SUB_X+SUB_W;x++)
        vga_putchar_at('-',x,SUB_TOP+2,th->icon_bg,th->win_bg);

    if(!sub_count){
        vga_puts_at("Nothing pinned yet.",SUB_X+2,SUB_ITEM_Y+1,
                    th->bar_fg,th->win_bg);
        vga_puts_at("Press F on any app to",SUB_X+2,SUB_ITEM_Y+3,
                    th->bar_fg,th->win_bg);
        vga_puts_at("add it here.",SUB_X+2,SUB_ITEM_Y+4,
                    th->bar_fg,th->win_bg);
    }

    /* Items.  Two marker columns on the right: D = on the desktop,
       F = a favorite.  Favorites itself does not show F, which would
       be true of every row there and carry no information. */
    for(int i=0;i<SUB_VIS;i++){
        int idx=i+sub_scroll;
        if(idx>=sub_count) break;
        int r=sub_items[idx];
        int iy=SUB_ITEM_Y+i;
        int s=(idx==sub_sel);
        vga_color_t bg=s?th->accent:th->win_bg;
        vga_color_t fg=s?th->win_bg:th->win_fg;
        vga_putchar_at(s?'>':' ',SUB_X,iy,fg,bg);
        /* A leading space: the '>' cursor sits at SUB_X and the name began
           at SUB_X+1, so a selected row read ">Paint".  The left panel gets
           away without this only because its own labels are written with a
           leading space in topmenu[]. */
        char row[SUB_W]; int j=0;
        const char *n=appreg[r].name;
        row[j++]=' ';
        while(*n&&j<SUB_W-5) row[j++]=*n++;
        while(j<SUB_W-5) row[j++]=' ';
        row[j]=0;
        vga_puts_at(row,SUB_X+1,iy,fg,bg);

        int on_desk=pin_index(desk_ids,desk_n,appreg[r].id)>=0;
        int is_fav =pin_index(fav_ids,fav_n,appreg[r].id)>=0;
        vga_putchar_at(on_desk?'D':' ',SUB_X+SUB_W-4,iy,
                       s?th->win_bg:th->accent,bg);
        vga_putchar_at((is_fav&&topmenu[top_sel].kind!=TOP_FAV)?'F':' ',
                       SUB_X+SUB_W-3,iy,s?th->win_bg:th->accent,bg);
        vga_putchar_at(' ',SUB_X+SUB_W-2,iy,fg,bg);
        vga_putchar_at(' ',SUB_X+SUB_W-1,iy,fg,bg);
    }

    /* Scroll indicators */
    if(sub_scroll>0)
        vga_putchar_at('^',SUB_X+SUB_W-2,SUB_ITEM_Y,th->accent,th->win_bg);
    if(sub_scroll+SUB_VIS<sub_count)
        vga_putchar_at('v',SUB_X+SUB_W-2,SUB_ITEM_Y+SUB_VIS-1,
                       th->accent,th->win_bg);

    /* Bottom border, with the pin keys spelled out on it -- the only
       place the user finds out D and F do anything */
    vga_putchar_at('.',SUB_X,MENU_BOT,th->accent,th->win_bg);
    for(int x=SUB_X+1;x<SUB_X+SUB_W-1;x++)
        vga_putchar_at('-',x,MENU_BOT,th->accent,th->win_bg);
    vga_putchar_at('.',SUB_X+SUB_W-1,MENU_BOT,th->accent,th->win_bg);
    vga_puts_at(" D=desktop F=fav M=menu ",SUB_X+2,MENU_BOT,
                th->bar_fg,th->win_bg);
}

static void classic_contextmenu(void){
    theme_t *th=ui_theme();
    int x=ctx_x, y=ctx_y;

    /* Top border */
    vga_putchar_at('.',x,y,th->accent,th->win_bg);
    for(int i=1;i<CTXM_W-1;i++) vga_putchar_at('-',x+i,y,th->accent,th->win_bg);
    vga_putchar_at('.',x+CTXM_W-1,y,th->accent,th->win_bg);

    /* Items */
    for(int i=0;i<ctx_nitems;i++){
        int s=(i==ctx_sel);
        vga_color_t bg=s?th->accent:th->win_bg;
        vga_color_t fg=s?th->win_bg:th->win_fg;
        vga_putchar_at('|',x,y+1+i,th->accent,th->win_bg);
        vga_putchar_at(s?'>':' ',x+1,y+1+i,fg,bg);
        char row[CTXM_W-3]; int j=0;
        const char *n=ctx_labels[i];
        while(*n&&j<CTXM_W-4) row[j++]=*n++;
        while(j<CTXM_W-4) row[j++]=' ';
        row[j]=0;
        vga_puts_at(row,x+2,y+1+i,fg,bg);
        vga_putchar_at('|',x+CTXM_W-1,y+1+i,th->accent,th->win_bg);
    }

    /* Bottom border */
    vga_putchar_at('.',x,y+1+ctx_nitems,th->accent,th->win_bg);
    for(int i=1;i<CTXM_W-1;i++) vga_putchar_at('-',x+i,y+1+ctx_nitems,th->accent,th->win_bg);
    vga_putchar_at('.',x+CTXM_W-1,y+1+ctx_nitems,th->accent,th->win_bg);
}
