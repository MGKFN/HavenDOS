/* Exercise the real interpreter with a simulated SDK and network. */
#include <haven.h>
#include "../apps/havenweb/src/javascript.h"
#include "../apps/havenweb/src/html_parser.h"
#include "../apps/havenweb/src/resources.h"
#include <stdio.h>
#include <string.h>
static int requests;
static void date(haven_date_t *d) { *d=(haven_date_t){2026,12,30,12,0,0}; }
static int32_t request(const char *url,void *buf,uint32_t cap,haven_http_info_t *info) {
    ++requests;memset(info,0,sizeof *info);
    if(!strcmp(url,"https://example.com/redirect.js")) {
        strcpy(info->location,"https://other.test/script.js");return 302;
    }
    const char *body=0,*type=0;
    if(!strcmp(url,"https://example.com/main.js")) {
        body="document.getElementById('x').textContent += ' external';";type="text/javascript";
    } else if(!strcmp(url,"https://example.com/main.css")) {
        body="#x { color: red }";type="text/css; charset=utf-8";
    }
    if(!body || strlen(body)>cap)return -1;
    memcpy(buf,body,strlen(body));info->length=(int)strlen(body);strcpy(info->content_type,type);return 200;
}
static const haven_abi_t sdk={.abi=HAVEN_ABI,.size=sizeof(haven_abi_t),.date=date,.http_once=request};
const haven_abi_t *hv_sys=&sdk;
static hb_dom dom;
static hb_js_state js;
static hb_sheets sheets;
static hb_css css;
static hb_shield shield;
static int passed,total;
#define CHECK(x) do { ++total;if(x)++passed;else printf("FAIL line %d: %s\n",__LINE__,#x); } while(0)
int main(void) {
    const char *html="<link rel='stylesheet' href='/main.css'><p id=x>start</p>"
        "<script>document.getElementById('x').textContent='hello';console.log('ok')</script>"
        "<script src='/main.js'></script><script src='/redirect.js'></script>";
    hb_url base;CHECK(hb_url_parse("https://example.com/",&base));
    hb_shield_init(&shield);shield.third_party=0;
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    hb_js_run(&js,&dom,&base,&shield);
    CHECK(js.scripts==3 && js.failed==1 && !js.timed_out);
    CHECK(!strcmp(js.console,"ok") && js.count==1 && !strcmp(js.changes[0].text,"hello external"));
    CHECK(requests==2);
    hb_sheets_load(&sheets,&dom,&base,&shield);
    CHECK(sheets.count==1 && sheets.item[0].state==HB_RESOURCE_LOADED && requests==3);
    hb_sheets_load(&sheets,&dom,&base,&shield);CHECK(requests==3);
    hb_css_init_sheets(&css,&dom,&sheets);
    int p=0;for(int i=0;i<dom.count;++i)if(!strcmp(dom.nodes[i].id,"x"))p=i;
    hb_style root={0};root.size=16;
    CHECK(hb_css_style(&css,&dom.nodes[p],root).fg==0xff0000);
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    hb_js_run(&js,&dom,&base,&shield);
    char text[256];hb_dom_text_content(&dom,p,text,sizeof text);
    CHECK(!strcmp(text,"hello external") && requests==3);
    memset(&js,0,sizeof js);
    html="<script>while(true){}</script><script>console.log('never')</script>";
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    hb_js_run(&js,&dom,&base,&shield);
    CHECK(js.timed_out && js.failed && js.scripts==1);
    printf("%d/%d passed\n",passed,total);return passed==total?0:1;
}
