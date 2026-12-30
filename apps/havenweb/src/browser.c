#include "browser.h"
#include "window.h"
#include "renderer.h"
#include "images.h"
#include <haven.h>
#include <string.h>
#include <stdio.h>
static hb_response incoming;
static hb_shield updated_shield;
static int starts(const char *s,const char *p) {
    while(*p) {
        char a=*s++, b=*p++;
        if(a>='A'&&a<='Z')a+=32;
        if(a!=b)return 0;
    }
    return 1;
}
static void save(hb_browser *b) { hb_storage_save(&b->prefs,&b->marks,&b->history,&b->shield); }
static void edit_address(hb_browser *b,int mode,const char *value) {
    b->custom_edit=mode;b->toolbar_focus=HB_TOOL_ADDRESS+1;
    hb_address_set(&b->address,value);hb_address_focus(&b->address);
}
static void update_filters(hb_browser *b,const char *url) {
    hb_url u;
    if(!hb_url_parse(url,&u) || !u.secure){hv_toast("Use an HTTPS filter-list URL.");return;}
    static const char *const buttons[]={"Download list","Cancel"};
    if(hv_dialog("Update filter list","Download and replace the current filter rules from this address?",buttons,2)!=0)return;
    if(!hb_fetch(&incoming,u.full,&b->shield,0) || !starts(incoming.type,"text/plain")) {
        hv_message("Filter update failed","The list must be a successful HTTPS text/plain response.");return;
    }
    hb_shield_init(&updated_shield);
    updated_shield.enabled=b->shield.enabled;updated_shield.third_party=b->shield.third_party;
    updated_shield.nexempt=b->shield.nexempt;
    memcpy(updated_shield.exempt,b->shield.exempt,sizeof updated_shield.exempt);
    int added=0;char line[256];
    for(int i=0;i<incoming.length;) {
        int a=i;while(i<incoming.length && incoming.body[i]!='\n')++i;
        int n=i-a;if(i<incoming.length)++i;
        if(n>0 && n<(int)sizeof line) {
            memcpy(line,incoming.body+a,(size_t)n);line[n]=0;
            if(hb_rule_add(&updated_shield,line))++added;
        }
    }
    if(!added){hv_message("Filter update failed","No supported rules were found. Existing rules were kept.");return;}
    b->shield=updated_shield;strcpy(b->prefs.filter_url,u.full);save(b);
    hv_toast("Filter list updated.");
}
static void rebuild(hb_browser *b,int w,unsigned fg) {
    hb_response *r=&b->pages[b->nav.active];
    if(r->length && !r->error[0]) {
        if(starts(r->type,"text/plain")) {
            hb_dom_init(&b->dom);
            int n=hb_dom_add(&b->dom,0,"#text");
            if(n>=0)b->dom.nodes[n].text=hb_dom_string(&b->dom,r->body,r->length);
            if(b->dom.truncated) {
                strcpy(r->error,"Document exceeds the browser's parsing limits.");
                b->layout.count=b->layout.height=0;
                b->layout_width=w;b->layout_fg=fg;b->dirty=0;b->fetch_images=0;
                return;
            }
        } else {
            if(!hb_html_parse(&b->dom,r->body,r->length)) {
                strcpy(r->error,"Document exceeds the browser's parsing limits.");
                b->layout.count=b->layout.height=0;
                b->layout_width=w;b->layout_fg=fg;b->dirty=0;b->fetch_images=0;
                return;
            }
            r->title[0]=0;
            for(int i=0;i<b->dom.count;++i)if(!strcmp(b->dom.nodes[i].tag,"title")) {
                char raw[128];hb_dom_text_content(&b->dom,i,raw,sizeof raw);
                int k=0,space=0;
                for(int j=0;raw[j] && k<(int)sizeof r->title-1;++j) {
                    unsigned char c=(unsigned char)raw[j];
                    if(c<=32){space=k>0;continue;}
                    if(space && k<(int)sizeof r->title-1){r->title[k++]=' ';space=0;}
                    if(c>=128){while(((unsigned char)raw[j+1]&0xc0)==0x80)++j;c='?';}
                    if(k<(int)sizeof r->title-1)r->title[k++]=(char)c;
                }
                r->title[k]=0;break;
            }
            if(!b->forms[b->nav.active].initialized)hb_forms_init(&b->forms[b->nav.active],&b->dom);
            hb_url base;
            if(hb_url_parse(r->url,&base))hb_images_attach(&b->dom,&base,&b->shield,b->fetch_images);
        }
        hb_css_init(&b->css,&b->dom);
        hb_layout_page(&b->layout,&b->dom,&b->css,w,fg,hv_text_w);
        if(b->layout.truncated) {
            strcpy(r->error,"Document exceeds the browser's layout limits.");
            b->layout.count=b->layout.height=0;
        }
    } else b->layout.count=b->layout.height=0;
    b->layout_width=w;b->layout_fg=fg;b->dirty=0;b->fetch_images=0;
}
static void load(hb_browser *b,int record) {
    int i=b->nav.active;hb_tab *tab=&b->nav.tabs[i];const char *url=hb_nav_url(tab);
    memset(&b->forms[i],0,sizeof b->forms[i]);b->forms[i].focus=-1;
    b->view=HB_VIEW_PAGE;hb_address_set(&b->address,url);b->dirty=1;
    if(!*url){memset(&b->pages[i],0,sizeof b->pages[i]);return;}
    hb_response *r=&b->pages[i];
    r->length=0;r->title[0]=0;strcpy(r->error,"Connecting...");
    int w=hv_width(),h=hv_height();
    hb_window_draw(b,w,h);hv_sys->present();
    if(!hb_fetch(&incoming,url,&b->shield,0)) {
        strcpy(r->error,incoming.error);r->status=incoming.status;return;
    }
    if(!starts(incoming.type,"text/html") && !starts(incoming.type,"application/xhtml+xml") &&
       !starts(incoming.type,"text/plain") && incoming.type[0]) {
        static const char *const buttons[]={"Save as","Cancel"};
        if(hv_dialog("Download file","Save this file to a location you choose? Files are never opened automatically.",buttons,2)==0)
            hb_download_save(&b->downloads,incoming.url,incoming.body,incoming.length,tab->private_mode);
        hb_nav_move(tab,-1);
        hb_address_set(&b->address,hb_nav_url(tab));
        /* The previous page remains in the tab only when it was retained. */
        r->length=0;r->error[0]=0;
        if(*hb_nav_url(tab))load(b,0);
        return;
    }
    *r=incoming;r->error[0]=0;b->fetch_images=1;
    if(tab->count)strcpy(tab->trail[tab->pos],r->url);
    hb_address_set(&b->address,r->url);
    if(record && !tab->private_mode && b->prefs.history) {
        hv_date d=hv_now();
        hb_history_visit(&b->history,r->url,d.year*10000+d.month*100+d.day);save(b);
    }
}
static void go(hb_browser *b,const char *input) {
    char url[HB_URL_CAP];
    if(!hb_address(input,hb_provider(&b->prefs),url,sizeof url)) {
        hv_toast("Enter a valid web address or search.");return;
    }
    if(hb_nav_go(&b->nav.tabs[b->nav.active],url))load(b,1);
}
static void switch_tab(hb_browser *b,int i) {
    if(i<0 || i>=b->nav.count)return;
    b->nav.active=i;b->view=HB_VIEW_PAGE;b->dirty=1;b->toolbar_focus=0;b->custom_edit=0;
    hb_address_set(&b->address,hb_nav_url(&b->nav.tabs[i]));
}
static void add_tab(hb_browser *b,int priv) {
    if(!hb_tab_new(&b->nav,priv)){hv_toast("Tab limit reached.");return;}
    memset(&b->pages[b->nav.active],0,sizeof b->pages[0]);switch_tab(b,b->nav.active);
    memset(&b->forms[b->nav.active],0,sizeof b->forms[0]);b->forms[b->nav.active].focus=-1;
}
static void close_tab(hb_browser *b) {
    int i=b->nav.active,old=b->nav.count;
    if(b->nav.tabs[i].pinned){hv_toast("Unpin this tab before closing it.");return;}
    if(!b->nav.tabs[i].private_mode)b->closed_page=b->pages[i];
    else {hb_images_clear();memset(&incoming,0,sizeof incoming);}
    if(!hb_tab_close(&b->nav,i))return;
    if(old>1)for(int j=i;j+1<old;++j){b->pages[j]=b->pages[j+1];b->forms[j]=b->forms[j+1];}
    memset(&b->pages[old-1],0,sizeof b->pages[0]);switch_tab(b,b->nav.active);
    memset(&b->forms[old-1],0,sizeof b->forms[0]);
}
static void restore_tab(hb_browser *b) {
    if(hb_tab_restore(&b->nav)) {
        b->pages[b->nav.active]=b->closed_page;
        memset(&b->forms[b->nav.active],0,sizeof b->forms[0]);
        b->forms[b->nav.active].focus=-1;
        memset(&b->closed_page,0,sizeof b->closed_page);switch_tab(b,b->nav.active);
    }
}
static void move(hb_browser *b,int delta) {
    if(hb_nav_move(&b->nav.tabs[b->nav.active],delta))load(b,0);
}
static void home(hb_browser *b) {
    if(b->prefs.home[0]){go(b,b->prefs.home);return;}
    hb_tab *t=&b->nav.tabs[b->nav.active];
    if(t->pos || *hb_nav_url(t)) {
        if(t->pos+1>=HB_TRAIL){memmove(t->trail,t->trail+1,(HB_TRAIL-1)*HB_URL_CAP);--t->pos;}
        t->count=t->pos+1; t->trail[t->count++][0]=0;t->pos=t->count-1;
    }
    load(b,0);
}
void hb_browser_init(hb_browser *b) {
    memset(b,0,sizeof *b);hb_nav_init(&b->nav);
    hb_storage_load(&b->prefs,&b->marks,&b->history,&b->shield);
    hb_downloads_load(&b->downloads);b->dirty=1;
}
static void bookmark_page(hb_browser *b) {
    hb_url u;
    if(!hb_url_parse(hb_nav_url(&b->nav.tabs[b->nav.active]),&u)) {
        hv_toast("Open a page to bookmark it.");return;
    }
    if(hb_bookmark_find(&b->marks,u.full)>=0){hv_toast("Page is already bookmarked.");return;}
    if(hb_bookmark_add(&b->marks,u.full,u.host)){save(b);hv_toast("Bookmark added.");}
    else hv_toast("Bookmark limit reached.");
}
static void shield_menu(hb_browser *b,int x,int y) {
    hb_url u;const char *cur=hb_nav_url(&b->nav.tabs[b->nav.active]);
    if(hb_url_parse(cur,&u)) {
        static const char *const choices[]={"Toggle protection for this site","Shield settings"};
        int n=hv_menu(x,y,choices,2);
        if(n==0) {
            int exists=0;
            for(int i=0;i<b->shield.nexempt;++i)if(!strcmp(b->shield.exempt[i],u.host))exists=1;
            hb_site_exempt(&b->shield,u.host,!exists);save(b);
        } else if(n==1){b->view=HB_VIEW_SETTINGS;b->list_top=0;}
    } else {b->view=HB_VIEW_SETTINGS;b->list_top=0;}
}
static void menu(hb_browser *b,int x,int y) {
    static const char *const items[]={"New tab","New private tab","Duplicate tab","Pin / unpin tab","Close tab","Restore closed tab","Bookmarks","History","Downloads","Settings","Site protection"};
    int n=hv_menu(x,y,items,11);
    if(n==0 || n==1)add_tab(b,n==1);
    else if(n==2) {
        int old=b->nav.active;
        if(hb_tab_duplicate(&b->nav)){b->pages[b->nav.active]=b->pages[old];b->forms[b->nav.active]=b->forms[old];switch_tab(b,b->nav.active);}
    } else if(n==3)b->nav.tabs[b->nav.active].pinned^=1;
    else if(n==4)close_tab(b);
    else if(n==5)restore_tab(b);
    else if(n>=6 && n<=9){b->view=n-5;b->list_top=0;b->address.focus=0;}
    else if(n==10)shield_menu(b,x,y);
}
static void submit_address(hb_browser *b) {
    b->address.focus=1;
    hb_browser_key(b,HV_KEY_ENTER,0);
}
void hb_browser_key(hb_browser *b,int key,int mods) {
    int ctrl=(mods&HV_MOD_CTRL)!=0,alt=(mods&HV_MOD_ALT)!=0,shift=(mods&HV_MOD_SHIFT)!=0;
    int k=key;
    if(ctrl && k>=1 && k<=26)k+='a'-1;
    if(ctrl && (k=='l' || k=='L')){b->custom_edit=0;b->toolbar_focus=HB_TOOL_ADDRESS+1;hb_address_focus(&b->address);return;}
    if(ctrl && (k=='d' || k=='D')){bookmark_page(b);return;}
    if(ctrl && (k=='t' || k=='T')){if(shift)restore_tab(b);else add_tab(b,0);return;}
    if(ctrl && (k=='w' || k=='W')){close_tab(b);return;}
    if(ctrl && key==HV_KEY_TAB){switch_tab(b,(b->nav.active+1)%b->nav.count);return;}
    if(ctrl && (k=='r' || k=='R')){load(b,0);return;}
    if(alt && key==HV_KEY_LEFT){move(b,-1);return;}
    if(alt && key==HV_KEY_RIGHT){move(b,1);return;}
    hb_forms *focused_form=&b->forms[b->nav.active];
    if(key==HV_KEY_TAB && (b->address.focus || b->toolbar_focus ||
       b->view!=HB_VIEW_PAGE || !focused_form->initialized || focused_form->focus<0)) {
        hb_geometry g=hb_geometry_make(hv_width(),hv_height(),b->nav.count);
        int i=b->toolbar_focus?b->toolbar_focus-1:(shift?0:-1);
        do {
            i=(i+(shift?HB_TOOLS-1:1))%HB_TOOLS;
        } while(hb_tool_rect(&g,i).w<=0);
        b->toolbar_focus=i+1;b->address.focus=0;
        if(i==HB_TOOL_ADDRESS)hb_address_focus(&b->address);
        return;
    }
    if((key==HV_KEY_ENTER || key=='\r') && b->toolbar_focus && !b->address.focus) {
        int i=b->toolbar_focus-1;
        if(i==HB_TOOL_GO){submit_address(b);return;}
        hb_geometry g=hb_geometry_make(hv_width(),hv_height(),b->nav.count);
        hb_rect r=hb_tool_rect(&g,i);
        if(r.w>0)hb_browser_click(b,r.x+r.w/2,r.y+r.h/2,hv_width(),hv_height());
        return;
    }
    if(b->address.focus) {
        char clip[2048];const char *p=0;
        if(key==22){int n=hv_paste(clip,sizeof clip);if(n>=0 && n<(int)sizeof clip){clip[n]=0;p=clip;}}
        if(key==3 && b->address.selected) {hv_copy(b->address.text,(int)strlen(b->address.text));return;}
        int action=hb_address_key(&b->address,key,p);
        if(action==1 && b->custom_edit) {
            int mode=b->custom_edit;b->custom_edit=0;
            if(mode==1) {
                hb_url u;
                if(hb_url_parse(b->address.text,&u) && u.secure) {
                    strcpy(b->prefs.custom,u.full);b->prefs.provider=3;save(b);
                } else hv_toast("Enter an HTTPS search URL ending in its query prefix.");
            } else if(mode==2)update_filters(b,b->address.text);
            else if(mode==3) {
                if(hb_rule_add(&b->shield,b->address.text)){save(b);hv_toast("Filter rule added.");}
                else hv_toast("Unsupported rule or rule limit reached.");
            } else if(mode==4) {
                strncpy(b->history_query,b->address.text,sizeof b->history_query-1);
                b->history_query[sizeof b->history_query-1]=0;b->list_top=0;
            } else if((mode==5 || mode==6) && b->edit_index>=0 && b->edit_index<b->marks.count) {
                hb_record *r=&b->marks.item[b->edit_index];
                if(mode==5 && b->address.text[0]) {
                    strncpy(r->title,b->address.text,sizeof r->title-1);r->title[sizeof r->title-1]=0;save(b);
                } else if(mode==6) {
                    hb_url u;
                    if(hb_url_parse(b->address.text,&u) && (hb_bookmark_find(&b->marks,u.full)<0 ||
                       !strcmp(r->url,u.full))){strcpy(r->url,u.full);save(b);}
                    else hv_toast("Invalid or duplicate bookmark URL.");
                }
            }
            hb_address_set(&b->address,hb_nav_url(&b->nav.tabs[b->nav.active]));
        } else if(action==1)go(b,b->address.text);
        else if(action<0){b->custom_edit=0;hb_address_set(&b->address,hb_nav_url(&b->nav.tabs[b->nav.active]));}
        if(action)b->toolbar_focus=0;
        return;
    }
    hb_forms *f=&b->forms[b->nav.active];
    if(b->view==HB_VIEW_PAGE && f->initialized && f->focus>=0 && f->focus<f->count) {
        int idx=f->focus,node=f->fields[idx].node;
        if(key==HV_KEY_ENTER || key=='\r') {
            hb_url base;char target[HB_URL_CAP];
            if(hb_url_parse(hb_nav_url(&b->nav.tabs[b->nav.active]),&base) &&
               hb_form_submit(f,&b->dom,node,&base,target,sizeof target))go(b,target);
            else hv_toast("Only same-site GET forms are supported.");
        } else if(key==27)f->focus=-1;
        else if(key==HV_KEY_TAB)f->focus=(idx+1)%f->count;
        else {
            char *v=f->fields[idx].value;size_t n=strlen(v);
            if(key==8 && n)v[n-1]=0;
            else if(key>=32 && key<127 && n+1<sizeof f->fields[idx].value){v[n]=(char)key;v[n+1]=0;}
        }
        return;
    }
    if(key==HV_KEY_PGDN || key==HV_KEY_DOWN)hb_browser_scroll(b,-(key==HV_KEY_PGDN?8:1),hv_width(),hv_height());
    if(key==HV_KEY_PGUP || key==HV_KEY_UP)hb_browser_scroll(b,key==HV_KEY_PGUP?8:1,hv_width(),hv_height());
}
static void settings_click(hb_browser *b,int row) {
    if(row==0) {
        static const char *const names[]={"DuckDuckGo","Google","Bing","Custom"};
        int n=hv_menu(18,130,names,4);
        if(n>=0 && n<3)b->prefs.provider=n;
        else if(n==3){edit_address(b,1,b->prefs.custom[0]?b->prefs.custom:"https://example.com/search?q=");return;}
    } else if(row==1){b->shield.enabled^=1;b->prefs.shield=b->shield.enabled;}
    else if(row==2){b->shield.third_party^=1;b->prefs.third_party=b->shield.third_party;}
    else if(row==3){
        b->prefs.history^=1;
        if(!b->prefs.history)memset(&b->history,0,sizeof b->history);
    } else if(row==4) {
        const char *u=hb_nav_url(&b->nav.tabs[b->nav.active]);
        if(*u && !b->nav.tabs[b->nav.active].private_mode)strcpy(b->prefs.home,u);
        else hv_toast("Open a public page first.");
    } else if(row==5) {
        static const char *const buttons[]={"Today","Last 7 days","All","Cancel"};
        int n=hv_dialog("Clear history","Choose the time range to remove.",buttons,4);
        if(n==2)memset(&b->history,0,sizeof b->history);
        else if(n==0 || n==1) {
            hv_date d=hv_now();
            int today=hb_date_days(d.year*10000+d.month*100+d.day);
            for(int i=b->history.count-1;i>=0;--i) {
                int date=hb_date_days(b->history.item[i].date);
                if((n==0 && date==today) || (n==1 && date>=today-6 && date<=today))
                    hb_history_delete(&b->history,i);
            }
        }
    } else if(row==6){edit_address(b,3,"");return;}
    else if(row==7){edit_address(b,2,b->prefs.filter_url);return;}
    else if(row==8) {
        if(b->prefs.filter_url[0])update_filters(b,b->prefs.filter_url);
        else hv_toast("Add a filter list URL first.");
    }
    save(b);
}
void hb_browser_click(hb_browser *b,int x,int y,int w,int h) {
    hb_geometry g=hb_geometry_make(w,h,b->nav.count);
    b->toolbar_focus=0;
    for(int i=0;i<b->nav.count;++i)if(hb_hit(g.tabs[i],x,y)){switch_tab(b,i);return;}
    if(hb_hit(g.add,x,y)){add_tab(b,0);return;}
    if(hb_hit(g.back,x,y)){move(b,-1);return;}
    if(hb_hit(g.forward,x,y)){move(b,1);return;}
    if(hb_hit(g.reload,x,y)){load(b,0);return;}
    if(hb_hit(g.home,x,y)){home(b);return;}
    if(hb_hit(g.address,x,y)){b->custom_edit=0;b->toolbar_focus=HB_TOOL_ADDRESS+1;hb_address_set(&b->address,hb_nav_url(&b->nav.tabs[b->nav.active]));hb_address_focus(&b->address);return;}
    if(hb_hit(g.go,x,y)){submit_address(b);return;}
    if(hb_hit(g.menu,x,y)){menu(b,x,y);return;}
    if(hb_hit(g.settings,x,y)){b->view=HB_VIEW_SETTINGS;b->list_top=0;b->address.focus=0;return;}
    if(hb_hit(g.downloads,x,y)){b->view=HB_VIEW_DOWNLOADS;b->list_top=0;return;}
    if(hb_hit(g.shield,x,y)){shield_menu(b,x,y);return;}
    if(hb_hit(g.mark,x,y)) {
        b->view=HB_VIEW_MARKS;b->list_top=0;b->address.focus=0;return;
    }
    if(!hb_hit(g.page,x,y))return;
    b->address.focus=0;
    if(b->view==HB_VIEW_MARKS && y<g.page.y+45 && x>w-125){bookmark_page(b);return;}
    if(b->view==HB_VIEW_HISTORY && y<g.page.y+45 && x>w-110) {
        edit_address(b,4,b->history_query);return;
    }
    if(b->view==HB_VIEW_SETTINGS){if(y>=g.page.y+50)settings_click(b,b->list_top+(y-g.page.y-50)/38);return;}
    if(b->view==HB_VIEW_MARKS || b->view==HB_VIEW_HISTORY) {
        int row=(y-g.page.y-50)/34;
        if(y<g.page.y+50 || row<0)return;
        int i=b->view==HB_VIEW_MARKS?b->list_top+row:hb_history_match(&b->history,b->history_query,b->list_top+row);
        int count=b->view==HB_VIEW_MARKS?b->marks.count:b->history.count;
        if(i<0 || i>=count)return;
        if(x>w-55){if(b->view==HB_VIEW_MARKS)hb_bookmark_remove(&b->marks,i);else hb_history_delete(&b->history,i);save(b);}
        else go(b,b->view==HB_VIEW_MARKS?b->marks.item[i].url:b->history.item[i].url);
        return;
    }
    if(b->view!=HB_VIEW_PAGE)return;
    if(!*hb_nav_url(&b->nav.tabs[b->nav.active])) {
        int top=g.page.y+25,ww=w<460?w-24:420;
        if(y>=top+150 && y<top+190){hb_address_focus(&b->address);return;}
        int row=(y-(top+229))/22;
        if(x>=w/2-ww/2 && x<w/2+ww/2 && y>=top+229 && row>=0 && row<b->marks.count && row<4)
            go(b,b->marks.item[row].url);
        return;
    }
    int link=hb_render_link(&b->layout,x-12,y-g.page.y-8,b->nav.tabs[b->nav.active].scroll);
    hb_url base;char target[HB_URL_CAP];
    int control=hb_render_control(&b->layout,x-12,y-g.page.y-8,b->nav.tabs[b->nav.active].scroll);
    if(control) {
        int node=control-1;hb_node *n=&b->dom.nodes[node];hb_forms *f=&b->forms[b->nav.active];
        int idx=hb_form_index(f,node);
        if(idx<0)return;
        if(!strcmp(n->tag,"button") || !strcmp(n->type,"submit")) {
            if(hb_url_parse(hb_nav_url(&b->nav.tabs[b->nav.active]),&base) &&
               hb_form_submit(f,&b->dom,node,&base,target,sizeof target))go(b,target);
            else hv_toast("Only same-site GET forms are supported.");
        } else if(!strcmp(n->type,"password"))hv_toast("Password fields are disabled.");
        else f->focus=idx;
        return;
    }
    b->forms[b->nav.active].focus=-1;
    if(link>0 && link<b->dom.used && hb_url_parse(hb_nav_url(&b->nav.tabs[b->nav.active]),&base) &&
       hb_url_resolve(&base,b->dom.text+link,target,sizeof target))go(b,target);
}
void hb_browser_context(hb_browser *b,int x,int y,int w,int h) {
    hb_geometry g=hb_geometry_make(w,h,b->nav.count);
    if(b->view!=HB_VIEW_MARKS || !hb_hit(g.page,x,y) || y<g.page.y+50)return;
    int i=b->list_top+(y-g.page.y-50)/34;
    if(i<0 || i>=b->marks.count)return;
    static const char *const choices[]={"Open","Edit title","Edit URL","Move up","Move down","Remove"};
    int n=hv_menu(x,y,choices,6);
    if(n==0)go(b,b->marks.item[i].url);
    else if(n==1 || n==2) {
        b->edit_index=i;edit_address(b,n==1?5:6,n==1?b->marks.item[i].title:b->marks.item[i].url);
    } else if(n==3 && i>0) {
        hb_record tmp=b->marks.item[i];b->marks.item[i]=b->marks.item[i-1];b->marks.item[i-1]=tmp;save(b);
    } else if(n==4 && i+1<b->marks.count) {
        hb_record tmp=b->marks.item[i];b->marks.item[i]=b->marks.item[i+1];b->marks.item[i+1]=tmp;save(b);
    } else if(n==5){hb_bookmark_remove(&b->marks,i);save(b);}
}
void hb_browser_scroll(hb_browser *b,int wheel,int w,int h) {
    (void)w;
    if(b->view!=HB_VIEW_PAGE){b->list_top-=wheel*2;if(b->list_top<0)b->list_top=0;
        int n=b->view==HB_VIEW_SETTINGS?9:b->view==HB_VIEW_MARKS?b->marks.count:b->view==HB_VIEW_HISTORY?b->history.count:b->downloads.count;
        if(b->list_top>=n)b->list_top=n>0?n-1:0;return;}
    hb_tab *t=&b->nav.tabs[b->nav.active];t->scroll-=wheel*36;
    int max=b->layout.height-(h-119);if(max<0)max=0;
    if(t->scroll<0)t->scroll=0;if(t->scroll>max)t->scroll=max;
}
void hb_browser_draw(hb_browser *b) {
    int w=hv_width(),h=hv_height();hv_theme t=hv_get_theme();
    if(b->view==HB_VIEW_PAGE && (b->dirty || b->layout_width!=w-24 || b->layout_fg!=t.text))
        rebuild(b,w-24,t.text);
    hb_window_draw(b,w,h);
}
