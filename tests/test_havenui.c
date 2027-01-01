/* Host integration test. The SDK table is simulated; no guest is booted. */
#include <haven.h>
#include "../apps/havenweb/src/window.h"
#include "../apps/havenweb/src/renderer.h"
#include "../apps/havenweb/src/images.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int requests, menu_choice=-1, writes;
static char last_url[HB_URL_CAP];
static struct { char name[16]; void *data; unsigned size; } files[8];
static int file_index(const char *name) {
    for(int i=0;i<8;i++)if(!strcmp(files[i].name,name))return i;
    return -1;
}
static int32_t file_size(const char *name) {
    int i=file_index(name);return i<0?-1:(int32_t)files[i].size;
}
static int32_t file_read(const char *name,void *buf,uint32_t cap) {
    int i=file_index(name);if(i<0 || cap<files[i].size)return -1;
    memcpy(buf,files[i].data,files[i].size);return (int32_t)files[i].size;
}
static int32_t file_write(const char *name,const void *buf,uint32_t size) {
    int i=file_index(name);
    if(i<0)for(int j=0;j<8;j++)if(!files[j].name[0]){i=j;break;}
    if(i<0 || strlen(name)>=sizeof files[i].name)return -1;
    void *p=realloc(files[i].data,size);if(!p)return -1;
    files[i].data=p;files[i].size=size;strcpy(files[i].name,name);memcpy(p,buf,size);
    ++writes;return (int32_t)size;
}
static int32_t file_remove(const char *name) {
    int i=file_index(name);if(i<0)return -1;
    free(files[i].data);memset(&files[i],0,sizeof files[i]);return 0;
}
static int32_t request(const char *url,void *buf,uint32_t cap,haven_http_info_t *info) {
    ++requests;strncpy(last_url,url,sizeof last_url-1);
    memset(info,0,sizeof *info);
    if(!strcmp(url,"https://example.com/redirect")) {
        strcpy(info->location,"http://example.com/insecure");return 302;
    }
    if(!strcmp(url,"https://example.com/large")) {
        if(cap<700*1024)return -8;
        const char head[]="<html><head><script>";
        const char tail[]="</script></head><body><p>Large page works</p></body></html>";
        memcpy(buf,head,sizeof head-1);
        memset((char*)buf+sizeof head-1,'x',700*1024-sizeof head-sizeof tail+2);
        memcpy((char*)buf+700*1024-sizeof tail+1,tail,sizeof tail-1);
        info->length=700*1024;strcpy(info->content_type,"text/html");return 200;
    }
    if(!strcmp(url,"https://example.com/forbidden"))return 403;
    if(!strcmp(url,"https://example.com/long") || !strcmp(url,"https://example.com/long.txt")) {
        int n=0,text=url[strlen(url)-1]=='t';
        while(n<900*1024)n+=sprintf((char*)buf+n,text?"Line %d of a long file\n":"<p>Paragraph <b>%d</b></p>",n);
        info->length=n;strcpy(info->content_type,text?"text/plain":"text/html");return 200;
    }
    const char html[]="<html><head><title>Test title</title></head><body><p id='section'>Test page</p></body></html>";
    if(cap<sizeof html)return -1;
    memcpy(buf,html,sizeof html);info->length=sizeof html-1;
    strcpy(info->content_type,"text/html");return 200;
}
static uint32_t *canvas(int32_t *w,int32_t *h) { *w=640;*h=480;return 0; }
static void present(void) {}
static void theme(haven_theme_t *t) { memset(t,0,sizeof *t);t->text=0x123456; }
static int32_t text_width(const char *s,int32_t size,int32_t bold) {
    (void)bold;return (int32_t)strlen(s)*(size/2);
}
static void date(haven_date_t *d) { *d=(haven_date_t){2026,12,30,12,0,0}; }
static int32_t menu(int32_t x,int32_t y,const char *const *items,int32_t n) {
    (void)x;(void)y;(void)items;return menu_choice<n?menu_choice:-1;
}
static void toast(const char *s,int32_t kind) { (void)s;(void)kind; }
static const haven_abi_t sdk={
    .abi=HAVEN_ABI,.size=sizeof(haven_abi_t),.canvas=canvas,.present=present,
    .date=date,.menu=menu,.toast=toast,.http_once=request,.theme=theme,.text_w=text_width,
    .file_size=file_size,.file_read=file_read,.file_write=file_write,.file_remove=file_remove
};
const haven_abi_t *hv_sys=&sdk;
/* Rendering and image decoding are outside this state integration test. */
void hb_window_draw(hb_browser *b,int w,int h) { (void)b;(void)w;(void)h; }
void hb_images_clear(void) {}
void hb_js_run(hb_js_state *s,hb_dom *d,const hb_url *u,hb_shield *shield) {
    (void)s;(void)d;(void)u;(void)shield;
}
void hb_images_attach(hb_dom *d,const hb_url *u,hb_shield *s,int fetch) {
    (void)d;(void)u;(void)s;(void)fetch;
}
int hb_render_link(const hb_layout *l,int x,int y,int scroll) {
    (void)l;(void)x;(void)y;(void)scroll;return 0;
}
int hb_render_control(const hb_layout *l,int x,int y,int scroll) {
    (void)l;(void)x;(void)y;(void)scroll;return 0;
}
int hb_render_label(const hb_layout *l,int x,int y,int scroll) {
    (void)l;(void)x;(void)y;(void)scroll;return 0;
}
static hb_browser browser,restored;
static int passed,total;
#define CHECK(x) do { ++total;if(x)++passed;else printf("FAIL line %d: %s\n",__LINE__,#x); } while(0)
static void click(hb_rect r) { hb_browser_click(&browser,r.x+r.w/2,r.y+r.h/2,640,480); }
static void type_address(const char *s) {
    hb_browser_key(&browser,'l',HV_MOD_CTRL);
    while(*s)hb_browser_key(&browser,*s++,0);
}
int main(void) {
    hb_browser_init(&browser);
    hb_geometry g=hb_geometry_make(640,480,1);
    CHECK(browser.nav.count==1 && browser.view==HB_VIEW_PAGE);
    type_address("https://example.com/one");
    CHECK(requests==0 && browser.address.focus);
    click(g.go);
    CHECK(requests==1 && !strcmp(last_url,"https://example.com/one"));
    CHECK(!strcmp(hb_nav_url(&browser.nav.tabs[0]),last_url));
    hb_browser_draw(&browser);
    CHECK(!strcmp(browser.pages[0].title,"Test title"));
    CHECK(browser.layout.count>0 && browser.layout.height>0);
    CHECK(!strcmp(browser.history.item[browser.history.count-1].title,"Test title"));
    type_address("https://example.com/two");
    hb_browser_key(&browser,HV_KEY_TAB,0);
    CHECK(browser.toolbar_focus==HB_TOOL_GO+1 && !browser.address.focus);
    hb_browser_key(&browser,HV_KEY_ENTER,0);
    CHECK(requests==2 && !strcmp(last_url,"https://example.com/two"));
    click(g.back);CHECK(requests==3 && !strcmp(last_url,"https://example.com/one"));
    click(g.forward);CHECK(requests==4 && !strcmp(last_url,"https://example.com/two"));
    click(g.reload);CHECK(requests==5);
    click(g.mark);CHECK(browser.view==HB_VIEW_MARKS);
    hb_browser_click(&browser,590,105,640,480);
    CHECK(browser.marks.count==1 && writes>0);
    hb_browser_key(&browser,'d',HV_MOD_CTRL);CHECK(browser.marks.count==1);
    click(g.settings);CHECK(browser.view==HB_VIEW_SETTINGS);
    hb_browser_click(&browser,50,180,640,480);
    CHECK(!browser.shield.enabled);
    hb_browser_init(&restored);
    CHECK(restored.marks.count==1 && !restored.shield.enabled);
    click(g.home);CHECK(!*hb_nav_url(&browser.nav.tabs[0]));
    menu_choice=1;click(g.menu);
    CHECK(browser.nav.count==2 && browser.nav.tabs[1].private_mode);
    int visits=browser.history.count, before=writes;
    type_address("https://example.com/private");hb_browser_key(&browser,HV_KEY_ENTER,0);
    CHECK(browser.history.count==visits && writes==before);
    hb_browser_key(&browser,'w',HV_MOD_CTRL);
    CHECK(browser.nav.count==1);
    type_address("https://example.com/redirect");hb_browser_key(&browser,HV_KEY_ENTER,0);
    CHECK(!strcmp(last_url,"https://example.com/redirect"));
    CHECK(strstr(browser.pages[0].error,"Insecure redirect")!=0);
    type_address("https://example.com/anchors");hb_browser_key(&browser,HV_KEY_ENTER,0);
    hb_browser_draw(&browser);int before_fragment=requests;
    type_address("https://example.com/anchors#section");hb_browser_key(&browser,HV_KEY_ENTER,0);
    hb_browser_draw(&browser);
    CHECK(requests==before_fragment && !strcmp(browser.pages[0].url,"https://example.com/anchors#section"));
    click(g.back);hb_browser_draw(&browser);
    CHECK(requests==before_fragment && !strcmp(browser.pages[0].url,"https://example.com/anchors"));
    type_address("https://example.com/large");hb_browser_key(&browser,HV_KEY_ENTER,0);
    CHECK(browser.pages[browser.nav.active].length==700*1024);
    hb_browser_draw(&browser);
    CHECK(!browser.pages[browser.nav.active].error[0] && browser.layout.count>0);
    type_address("https://example.com/forbidden");hb_browser_key(&browser,HV_KEY_ENTER,0);
    CHECK(strstr(browser.pages[browser.nav.active].error,"403")!=0);
    const char *const longs[]={"https://example.com/long","https://example.com/long.txt"};
    for(int i=0;i<2;++i) {
        type_address(longs[i]);hb_browser_key(&browser,HV_KEY_ENTER,0);hb_browser_draw(&browser);
        CHECK(!browser.pages[browser.nav.active].error[0] && browser.layout.count>1000 && browser.dom.truncated);
        hb_browser_key(&browser,HV_KEY_END,0);CHECK(browser.nav.tabs[browser.nav.active].scroll>10000);
        hb_browser_key(&browser,HV_KEY_HOME,0);CHECK(!browser.nav.tabs[browser.nav.active].scroll);
    }
    /* the start page opens what was visited last */
    click(g.home);before=requests;
    hb_browser_click(&browser,320,79+25+229+22+30+5,640,480);
    CHECK(requests==before+1 && !strcmp(last_url,"https://example.com/long.txt"));
    for(int i=0;i<8;i++)free(files[i].data);
    printf("%d/%d passed\n",passed,total);
    return passed==total?0:1;
}
