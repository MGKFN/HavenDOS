#include "window.h"
#include "renderer.h"
#include <haven.h>
#include <string.h>
#include <stdio.h>
static hb_rect rect(int x,int y,int w,int h){return (hb_rect){x,y,w,h};}
int hb_hit(hb_rect r,int x,int y){return x>=r.x && y>=r.y && x<r.x+r.w && y<r.y+r.h;}
hb_geometry hb_geometry_make(int w,int h,int count) {
    hb_geometry g;memset(&g,0,sizeof g);
    int tw=(w-50)/count;if(tw>190)tw=190;if(tw<28)tw=28;
    for(int i=0;i<count;++i)g.tabs[i]=rect(6+i*tw,4,tw-3,29);
    g.add=rect(8+count*tw,4,32,29);
    int y=39, bw=w<500?27:34, x=6;
    g.back=rect(x,y,bw,34);x+=bw+3;g.forward=rect(x,y,bw,34);x+=bw+3;
    g.reload=rect(x,y,bw,34);x+=bw+3;g.home=rect(x,y,bw,34);x+=bw+3;
    int right=w-5;
    g.menu=rect(right-bw,y,bw,34);right-=bw+3;
    g.downloads=rect(right-bw,y,bw,34);right-=bw+3;
    g.mark=rect(right-bw,y,bw,34);right-=bw+3;
    g.shield=rect(x,y,bw,34);x+=bw+3;
    g.address=rect(x,y,right-x,34);
    g.page=rect(0,79,w,h>103?h-103:0);g.status=rect(0,h-24,w,24);
    return g;
}
static void button(hb_rect r,const char *label,hv_theme t,int active) {
    if(r.w<1 || r.h<1)return;
    unsigned bg=active?t.sel:t.raised,fg=active?t.sel_text:t.text;
    hv_round(r.x,r.y,r.w,r.h,8,bg);
    hv_text_center(r.x,r.y+(r.h-hv_text_h(15))/2,r.w,label,15,1,fg,bg);
}
static void dashboard(hb_browser *b,hb_rect p,hv_theme t) {
    int cx=p.w/2, top=p.y+25;
    if(p.h<100)return;
    hv_round(cx-25,top,50,50,15,t.accent);
    hv_text_center(cx-25,top+9,50,"H",28,1,t.on_accent,t.accent);
    hv_text_center(0,top+59,p.w,"Haven Browser",26,1,t.text,t.field);
    hv_text_center(0,top+94,p.w,"Your Internet. Your Privacy. Your Haven.",15,0,t.muted,t.field);
    hv_date d=hv_now();char date[80];snprintf(date,sizeof date,"%04d-%02d-%02d   %02d:%02d",d.year,d.month,d.day,d.hour,d.minute);
    hv_text_center(0,top+119,p.w,date,15,0,t.muted,t.field);
    int ww=p.w<460?p.w-24:420;
    if(ww>80) {
        hv_round(cx-ww/2,top+150,ww,36,12,t.bg);
        hv_text(cx-ww/2+12,top+158,"Search or enter a website",15,0,t.muted,t.bg);
    }
    int y=top+204;
    if(y+20<p.y+p.h) {
        int left=cx-ww/2;
        hv_text(left,y,"Bookmarks",16,1,t.text,t.field);y+=25;
        for(int i=0;i<b->marks.count && i<4 && y+20<p.y+p.h;++i,y+=22)
            hv_text_max(left,y,b->marks.item[i].title,15,0,t.accent,t.field,ww);
        if(!b->marks.count) {hv_text(left,y,"No bookmarks yet",14,0,t.muted,t.field);y+=22;}
        if(!b->nav.tabs[b->nav.active].private_mode && b->history.count && y+45<p.y+p.h) {
            hv_text(left,y+5,"Recently visited",16,1,t.text,t.field);y+=30;
            for(int i=b->history.count-1;i>=0 && i>=b->history.count-3 && y+20<p.y+p.h;--i,y+=22)
                hv_text_max(left,y,b->history.item[i].title,15,0,t.accent,t.field,ww);
        }
    }
}
static void panel(hb_browser *b,hb_rect p,hv_theme t) {
    const char *name=b->view==HB_VIEW_MARKS?"Bookmarks":b->view==HB_VIEW_HISTORY?"History":b->view==HB_VIEW_DOWNLOADS?"Downloads":"Settings";
    hv_text(18,p.y+14,name,22,1,t.text,t.field);
    if(b->view==HB_VIEW_HISTORY)button(rect(p.w-96,p.y+10,80,30),"Search",t,0);
    int y=p.y+50;
    if(b->view==HB_VIEW_SETTINGS) {
        const char *providers[]={"DuckDuckGo","Google","Bing","Custom"};
        char row[128];snprintf(row,sizeof row,"Search provider: %s",providers[b->prefs.provider]);
        for(int i=b->list_top;i<9 && y+32<p.y+p.h;++i,y+=38) {
            const char *s=i==0?row:i==1?(b->shield.enabled?"Haven Shield: On":"Haven Shield: Off"):
              i==2?(b->shield.third_party?"Block third-party hosts: On":"Block third-party hosts: Off"):
              i==3?(b->prefs.history?"Save history: On":"Save history: Off"):
              i==4?"Set current page as home":i==5?"Clear history":
              i==6?"Add a custom filter rule":i==7?"Add or update filter list":"Update saved filter list";
            button(rect(18,y,p.w>360?320:p.w-36,32),s,t,0);
        }
        return;
    }
    int count=b->view==HB_VIEW_MARKS?b->marks.count:b->view==HB_VIEW_HISTORY?b->history.count:b->downloads.count;
    if(!count)hv_text(18,y,"Nothing here yet.",15,0,t.muted,t.field);
    for(int j=b->list_top;j<count && y+28<p.y+p.h;j++,y+=34) {
        int i=b->view==HB_VIEW_HISTORY?hb_history_match(&b->history,b->history_query,j):j;
        if(i<0)break;
        const char *s=b->view==HB_VIEW_MARKS?b->marks.item[i].title:
          b->view==HB_VIEW_HISTORY?b->history.item[i].title:b->downloads.items[i].name;
        hv_round(14,y,p.w-28,29,6,t.bg);
        hv_text_max(24,y+5,s,15,0,t.text,t.bg,p.w-78);
        if(b->view!=HB_VIEW_DOWNLOADS)hv_text(p.w-42,y+5,"X",15,1,t.muted,t.bg);
    }
}
void hb_window_draw(hb_browser *b,int w,int h) {
    hv_theme t=hv_get_theme();hb_geometry g=hb_geometry_make(w,h,b->nav.count);
    hv_clear(t.bg);hv_fill(0,0,w,79,t.panel);
    for(int i=0;i<b->nav.count;++i) {
        const char *url=hb_nav_url(&b->nav.tabs[i]);hb_url u;
        const char *title=*url && hb_url_parse(url,&u)?u.host:"New tab";
        if(b->nav.tabs[i].private_mode)title="Private tab";
        button(g.tabs[i],title,t,i==b->nav.active);
    }
    button(g.add,"+",t,0);button(g.back,"<",t,0);button(g.forward,">",t,0);
    button(g.reload,"R",t,0);button(g.home,"H",t,0);
    button(g.shield,b->shield.enabled?"S":"!",t,b->shield.enabled);
    button(g.mark,"*",t,0);button(g.downloads,"D",t,0);button(g.menu,"...",t,0);
    if(g.address.w>0) {
        hv_round(g.address.x,g.address.y,g.address.w,g.address.h,12,b->address.focus?t.accent:t.field);
        const char *s=b->address.text[0]?b->address.text:"Search or enter a website";
        hv_text_max(g.address.x+9,g.address.y+7,s,15,0,b->address.focus?t.on_accent:t.text,b->address.focus?t.accent:t.field,g.address.w-18);
    }
    hv_fill(g.page.x,g.page.y,g.page.w,g.page.h,t.field);
    if(b->view!=HB_VIEW_PAGE)panel(b,g.page,t);
    else {
        hb_response *r=&b->pages[b->nav.active];
        if(!*hb_nav_url(&b->nav.tabs[b->nav.active]))dashboard(b,g.page,t);
        else if(r->error[0]) {
            hv_text(24,g.page.y+22,"Page unavailable",22,1,t.text,t.field);
            hv_text_max(24,g.page.y+57,r->error,15,0,t.muted,t.field,w-48);
        } else hb_render(&b->layout,12,g.page.y+8,w-24,g.page.h-16,b->nav.tabs[b->nav.active].scroll,t,
                         &b->dom,&b->forms[b->nav.active]);
    }
    hv_fill(0,g.status.y,w,24,t.panel);
    hb_url current;
    int valid=hb_url_parse(hb_nav_url(&b->nav.tabs[b->nav.active]),&current);
    const char *state=b->nav.tabs[b->nav.active].private_mode?"Private browsing":
        valid && b->pages[b->nav.active].length ? (current.secure?"HTTPS  |  Haven Shield":"HTTP  |  Connection not encrypted") :
        b->shield.enabled?"Haven Shield on":"Haven Shield off";
    hv_text(9,g.status.y+3,state,13,0,t.muted,t.panel);
    hv_textf(w>230?w-115:110,g.status.y+3,13,0,t.muted,t.panel,"Blocked: %d",b->shield.blocked);
}
