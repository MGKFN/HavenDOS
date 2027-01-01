#include "window.h"
#include "renderer.h"
#include <haven.h>
#include <string.h>
#include <stdio.h>
static hb_rect rect(int x,int y,int w,int h){return (hb_rect){x,y,w,h};}
static void button(hb_rect r,const char *label,hv_theme t,int active) {
    if(r.w<1 || r.h<1)return;
    unsigned bg=active?t.sel:t.raised,fg=active?t.sel_text:t.text;
    hv_round(r.x,r.y,r.w,r.h,8,bg);
    hv_text_center(r.x,r.y+(r.h-hv_text_h(15))/2,r.w,label,15,1,fg,bg);
}
/* Toolbar symbols are drawn on a 16 by 16 grid using the SDK canvas. */
static void icon(hb_rect r,int tool,hv_theme t,int focused,int active) {
    if(r.w<=0)return;
    unsigned bg=focused?t.sel:t.raised,fg=focused?t.sel_text:active?t.accent:t.text;
    hv_round(r.x,r.y,r.w,r.h,8,bg);
    int x=r.x+(r.w-16)/2,y=r.y+(r.h-16)/2;
#define L(a,b,c,d) hv_line(x+(a),y+(b),x+(c),y+(d),fg)
    switch(tool) {
    case HB_TOOL_BACK: L(12,8,3,8);L(3,8,8,3);L(3,8,8,13);break;
    case HB_TOOL_FORWARD: L(3,8,12,8);L(12,8,7,3);L(12,8,7,13);break;
    case HB_TOOL_RELOAD:
        L(13,6,11,3);L(11,3,6,2);L(6,2,3,5);L(3,5,2,10);
        L(2,10,5,14);L(5,14,10,14);L(10,14,13,11);
        L(13,2,13,6);L(13,6,9,6);break;
    case HB_TOOL_HOME:
        L(1,8,8,2);L(8,2,15,8);L(4,7,4,14);L(4,14,12,14);L(12,14,12,7);
        L(7,14,7,10);L(7,10,9,10);L(9,10,9,14);break;
    case HB_TOOL_MARK:
        L(8,1,10,6);L(10,6,15,6);L(15,6,11,10);L(11,10,13,15);
        L(13,15,8,12);L(8,12,3,15);L(3,15,5,10);L(5,10,1,6);
        L(1,6,6,6);L(6,6,8,1);break;
    case HB_TOOL_SETTINGS:
        hv_circle(x+8,y+8,6,fg);hv_circle(x+8,y+8,4,bg);hv_circle(x+8,y+8,2,fg);
        L(8,0,8,3);L(8,13,8,16);L(0,8,3,8);L(13,8,16,8);
        L(2,2,4,4);L(12,12,14,14);L(2,14,4,12);L(12,4,14,2);break;
    case HB_TOOL_MENU:
        hv_circle(x+3,y+8,1,fg);hv_circle(x+8,y+8,1,fg);hv_circle(x+13,y+8,1,fg);break;
    case HB_TOOL_SHIELD:
        L(8,1,14,4);L(14,4,13,10);L(13,10,8,15);L(8,15,3,10);
        L(3,10,2,4);L(2,4,8,1);L(5,8,7,10);L(7,10,11,6);break;
    case HB_TOOL_DOWNLOADS:
        L(8,1,8,11);L(4,7,8,11);L(8,11,12,7);
        L(2,12,2,15);L(2,15,14,15);L(14,15,14,12);break;
    }
#undef L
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
    if(b->view==HB_VIEW_MARKS)button(rect(p.w-116,p.y+10,100,30),"Add page",t,0);
    int y=p.y+50;
    if(b->view==HB_VIEW_SETTINGS) {
        const char *providers[]={"DuckDuckGo","Google","Bing","Custom"};
        char row[128];snprintf(row,sizeof row,"Search provider: %s",providers[b->prefs.provider]);
        for(int i=b->list_top;i<15 && y+32<p.y+p.h;++i,y+=38) {
            const char *s=i==0?row:i==1?(b->shield.enabled?"Haven Shield: On":"Haven Shield: Off"):
              i==2?(b->shield.third_party?"Block third-party hosts: On":"Block third-party hosts: Off"):
              i==3?(b->prefs.history?"Save history: On":"Save history: Off"):
              i==4?"Set current page as home":i==5?"Clear history":
              i==6?"Add a custom filter rule":i==7?"Add or update filter list":i==8?"Update saved filter list":
              i==9?(b->prefs.images?"Load images: On":"Load images: Off"):
              i==10?(b->prefs.javascript?"JavaScript: On":"JavaScript: Off"):
              i==11?"Clear resource cache":i==12?"Clear history and cache":
              i==13?"JavaScript diagnostics":(b->prefs.cache?"Resource cache: On":"Resource cache: Off");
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
        if(b->pages[i].title[0])title=b->pages[i].title;
        if(b->nav.tabs[i].private_mode)title="Private tab";
        hb_rect tab=g.tabs[i];unsigned bg=i==b->nav.active?t.sel:t.raised;
        hv_round(tab.x,tab.y,tab.w,tab.h,8,bg);
        if(tab.w>12)hv_text_max(tab.x+6,tab.y+5,title,15,1,i==b->nav.active?t.sel_text:t.text,bg,tab.w-12);
    }
    button(g.add,"+",t,0);
    for(int i=0;i<HB_TOOLS;++i) {
        hb_rect r=hb_tool_rect(&g,i);
        int focused=b->toolbar_focus==i+1 && !b->address.focus;
        if(i==HB_TOOL_GO)button(r,"Go",t,focused);
        else if(i!=HB_TOOL_ADDRESS)icon(r,i,t,focused,i==HB_TOOL_SHIELD && b->shield.enabled);
    }
    if(g.address.w>0) {
        hv_round(g.address.x,g.address.y,g.address.w,g.address.h,12,b->address.focus?t.accent:t.field);
        const char *s=b->address.text[0]?b->address.text:"Search or enter a website";
        int room=g.address.w-22;
        if(b->address.focus && b->address.text[0] && !b->address.selected)
            while(*s && hv_text_w(s,15,0)>room)++s;      /* keep what is being typed in sight */
        hv_text_max(g.address.x+9,g.address.y+7,s,15,0,b->address.focus?t.on_accent:t.text,b->address.focus?t.accent:t.field,g.address.w-18);
        if(b->address.focus && !b->address.selected) {
            int caret=g.address.x+9+(b->address.text[0]?hv_text_w(s,15,0):0);
            if(caret<g.address.x+g.address.w-4)hv_fill(caret,g.address.y+8,2,18,t.on_accent);
        }
    }
    hv_fill(g.page.x,g.page.y,g.page.w,g.page.h,t.field);
    if(b->view!=HB_VIEW_PAGE)panel(b,g.page,t);
    else {
        hb_response *r=&b->pages[b->nav.active];
        if(!*hb_nav_url(&b->nav.tabs[b->nav.active]))dashboard(b,g.page,t);
        else if(r->error[0]) {
            hv_text(24,g.page.y+22,!strcmp(r->error,"Connecting...")?"Loading page":"Page unavailable",22,1,t.text,t.field);
            hv_text_max(24,g.page.y+57,r->error,15,0,t.muted,t.field,w-48);
        } else if(!b->layout.count && !b->dirty) {
            hv_text(24,g.page.y+22,"Nothing to show",22,1,t.text,t.field);
            hv_text_max(24,g.page.y+57,"This page is empty, or it is built by scripts that Haven Browser can't run.",15,0,t.muted,t.field,w-48);
        } else hb_render(&b->layout,12,g.page.y+8,w-24,g.page.h-16,b->nav.tabs[b->nav.active].scroll,t,
                         &b->dom,&b->forms[b->nav.active]);
    }
    hv_fill(0,g.status.y,w,24,t.panel);
    hb_url current;
    int valid=hb_url_parse(hb_nav_url(&b->nav.tabs[b->nav.active]),&current);
    const char *state=b->nav.tabs[b->nav.active].private_mode?"Private browsing":
        valid && b->pages[b->nav.active].length ? (current.secure?"HTTPS  |  Haven Shield":"HTTP  |  Connection not encrypted") :
        b->shield.enabled?"Haven Shield on":"Haven Shield off";
    if(b->view==HB_VIEW_PAGE && valid && b->pages[b->nav.active].length && !b->pages[b->nav.active].error[0] &&
       !b->dirty && (b->dom.truncated || b->layout.truncated))state="A long page: only the first part is shown";
    hv_text(9,g.status.y+3,state,13,0,t.muted,t.panel);
    hv_textf(w>230?w-115:110,g.status.y+3,13,0,t.muted,t.panel,"Blocked: %d",b->shield.blocked);
}
