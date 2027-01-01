/* Host-side tests for the platform-independent browser modules. */
#include <stdio.h>
#include <string.h>
#include "../apps/havenweb/src/url.h"
#include "../apps/havenweb/src/adblock.h"
#include "../apps/havenweb/src/navigation.h"
#include "../apps/havenweb/src/html_parser.h"
#include "../apps/havenweb/src/css_parser.h"
#include "../apps/havenweb/src/layout.h"
#include "../apps/havenweb/src/forms.h"
#include "../apps/havenweb/src/bookmarks.h"
#include "../apps/havenweb/src/history.h"
#include "../apps/havenweb/src/window.h"
#include "../apps/havenweb/src/addressbar.h"
static hb_dom dom;
static hb_css css;
static hb_layout layout;
static hb_navigation nav;
static hb_shield shield;
static hb_forms forms;
static hb_history history;
static hb_bookmarks marks;
static int passed, total;
#define CHECK(expr) do { ++total; if(expr)++passed; else printf("FAIL line %d: %s\n",__LINE__,#expr); } while(0)
static int measure(const char *s,int size,int bold) { (void)bold;return (int)strlen(s)*(size/2); }
int main(void) {
    hb_url u,base;char out[HB_URL_CAP];
    hb_geometry narrow=hb_geometry_make(320,480,HB_TABS);
    hb_geometry wide=hb_geometry_make(1024,768,1);
    CHECK(narrow.address.w>40 && narrow.go.w>0);
    CHECK(narrow.shield.w==0 && narrow.downloads.w==0);
    CHECK(wide.shield.w>0 && wide.downloads.w>0 && wide.settings.w>0);
    CHECK(narrow.address.x+narrow.address.w<narrow.go.x);
    CHECK(wide.go.x+wide.go.w<wide.mark.x);
    CHECK(hb_hit(wide.settings,wide.settings.x+1,wide.settings.y+1));
    CHECK(!hb_hit(narrow.shield,0,0));
    CHECK(hb_tool_rect(&wide,HB_TOOL_GO).x==wide.go.x);
    CHECK(narrow.tabs[HB_TABS-1].x+narrow.tabs[HB_TABS-1].w<narrow.add.x);
    hb_addressbar address={0};
    hb_address_set(&address,"old");hb_address_focus(&address);
    CHECK(hb_address_key(&address,'n',0)==0 && !strcmp(address.text,"n"));
    CHECK(hb_address_key(&address,'e',0)==0 && !strcmp(address.text,"ne"));
    CHECK(hb_address_key(&address,10,0)==1 && !address.focus);
    CHECK(hb_url_parse("HTTPS://Example.COM:443/a?q=1#frag",&u));
    CHECK(!strcmp(u.full,"https://example.com/a?q=1#frag"));
    CHECK(hb_url_parse("https://example.com/a/../b/./c?x=1#part",&u) &&
          !strcmp(u.full,"https://example.com/b/c?x=1#part"));
    CHECK(hb_url_parse("http://localhost:8080",&u) && u.port==8080);
    CHECK(!hb_url_parse("https://user@host/",&u));
    CHECK(!hb_url_parse("file:///etc/passwd",&u));
    CHECK(!hb_url_parse("https://host:99999/",&u));
    CHECK(!hb_url_parse("https://host/\r\nInjected:yes",&u));
    CHECK(!hb_url_parse("https://bad..host/",&u));
    CHECK(hb_url_parse("https://example.com/a/b?x=1",&base));
    CHECK(hb_url_resolve(&base,"next",out,sizeof out) && !strcmp(out,"https://example.com/a/next"));
    CHECK(hb_url_resolve(&base,"//other.test/x",out,sizeof out) && !strcmp(out,"https://other.test/x"));
    CHECK(hb_url_resolve(&base,"?q=2",out,sizeof out) && !strcmp(out,"https://example.com/a/b?q=2"));
    CHECK(hb_url_resolve(&base,"#section",out,sizeof out) && !strcmp(out,"https://example.com/a/b?x=1#section"));
    CHECK(!hb_url_resolve(&base,"javascript:alert(1)",out,sizeof out));
    CHECK(hb_address("hello world",0,out,sizeof out) && strstr(out,"hello%20world"));
    CHECK(hb_address("Example.com",0,out,sizeof out) && !strcmp(out,"https://example.com/"));
    CHECK(hb_domain_match("ads.example.com","example.com"));
    CHECK(!hb_domain_match("notexample.com","example.com"));
    hb_shield_init(&shield);
    CHECK(hb_rule_add(&shield,"||example.com^"));
    CHECK(hb_rule_add(&shield,"@@||safe.example.com^"));
    CHECK(hb_url_parse("https://ads.example.com/x",&u) && hb_block(&shield,&u,&base));
    CHECK(hb_url_parse("https://safe.example.com/x",&u) && !hb_block(&shield,&u,&base));
    CHECK(hb_site_exempt(&shield,base.host,1));
    CHECK(hb_url_parse("https://ads.example.com/x",&u) && !hb_block(&shield,&u,&base));
    CHECK(!hb_rule_add(&shield,"example*$unsupported"));
    hb_nav_init(&nav);
    CHECK(hb_nav_go(&nav.tabs[0],"https://example.com/"));
    CHECK(hb_nav_move(&nav.tabs[0],-1) && !*hb_nav_url(&nav.tabs[0]));
    CHECK(hb_nav_move(&nav.tabs[0],1));
    CHECK(hb_tab_new(&nav,1) && nav.tabs[nav.active].private_mode);
    CHECK(hb_tab_close(&nav,nav.active) && !nav.has_closed);
    CHECK(hb_tab_duplicate(&nav) && nav.count==2);
    CHECK(hb_tab_close(&nav,nav.active) && nav.has_closed);
    CHECK(hb_tab_restore(&nav) && nav.count==2);
    const char *html="<html><head><style>p { color: #abc; font-size: 20px }</style></head><body><h1>Title</h1><p>Hello &amp; world <a href='/next'>link</a></p><form action='/find'><input name='q' value='hello world'><input type='submit'></form></body></html>";
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    hb_css_init(&css,&dom);
    CHECK(css.count==1);
    int para=-1,submit=-1;
    for(int i=0;i<dom.count;++i){if(!strcmp(dom.nodes[i].tag,"p"))para=i;if(!strcmp(dom.nodes[i].type,"submit"))submit=i;}
    hb_style root={0};root.size=16;
    hb_style st=hb_css_style(&css,&dom.nodes[para],root);
    CHECK(st.fg==0xaabbcc && st.size==20);
    hb_layout_page(&layout,&dom,&css,300,0,measure);
    CHECK(layout.count>0 && layout.height>0 && !layout.truncated);
    hb_forms_init(&forms,&dom);
    CHECK(forms.count==2 && submit>=0);
    CHECK(hb_form_submit(&forms,&dom,submit,&base,out,sizeof out) && !strcmp(out,"https://example.com/find?q=hello%20world"));
    const char *bad="<div><a href='unterminated";
    CHECK(hb_html_parse(&dom,bad,(int)strlen(bad)));
    static char large[HB_TEXT+100];
    memset(large,'x',sizeof large-1);large[sizeof large-1]=0;
    CHECK(!hb_html_parse(&dom,large,(int)strlen(large)) && dom.truncated);
    static char raw_large[600*1024];
    const char prefix[]="<html><head><script>";
    const char suffix[]="</script></head><body><p id='after'>Still here</p></body></html>";
    memcpy(raw_large,prefix,sizeof prefix-1);
    memset(raw_large+sizeof prefix-1,'x',sizeof raw_large-sizeof prefix-sizeof suffix+1);
    memcpy(raw_large+sizeof raw_large-sizeof suffix,suffix,sizeof suffix);
    CHECK(hb_html_parse(&dom,raw_large,sizeof raw_large-1) && !dom.truncated);
    int after=-1,script=-1;
    for(int i=0;i<dom.count;++i){if(!strcmp(dom.nodes[i].id,"after"))after=i;if(!strcmp(dom.nodes[i].tag,"script"))script=i;}
    CHECK(after>=0 && script>=0 && !dom.nodes[script].text);
    CHECK(hb_bookmark_add(&marks,"https://example.com/","Example"));
    CHECK(!hb_bookmark_add(&marks,"https://example.com/","Duplicate"));
    CHECK(hb_bookmark_remove(&marks,0) && marks.count==0);
    hb_history_visit(&history,"https://example.com/",20261230);
    CHECK(history.count==1);
    hb_history_delete(&history,0);CHECK(history.count==0);
    /* addresses as they stand in real pages */
    CHECK(hb_url_escape(" /wiki/K\xc3\xb6ln a\n",16,out,sizeof out)>0 && !strcmp(out,"/wiki/K%C3%B6ln%20a"));
    CHECK(hb_url_escape("abcdef",6,out,7)==6 && hb_url_escape("abcdef",6,out,6)==-1);
    CHECK(hb_url_escape("abc ",4,out,7)==3 && hb_url_escape("ab c",4,out,6)==-1 && hb_url_escape("ab c",4,out,7)==6);
    const char *links="<a href='/wiki/K\xc3\xb6ln'>K</a><a href=' /a b '>x</a>";
    CHECK(hb_html_parse(&dom,links,(int)strlen(links)));
    CHECK(!strcmp(dom.text+dom.nodes[1].href,"/wiki/K%C3%B6ln") && !strcmp(dom.text+dom.nodes[3].href,"/a%20b"));
    /* a search engine's counting links go to the page itself */
    hb_url wrapped;
    CHECK(hb_url_parse("https://duckduckgo.com/l/?uddg=https%3A%2F%2Fen.wikipedia.org%2Fwiki%2FOS%3Fa%3D1&rut=9",&wrapped));
    CHECK(hb_url_unwrap(&wrapped,out,sizeof out) && !strcmp(out,"https://en.wikipedia.org/wiki/OS?a=1"));
    CHECK(hb_url_parse("https://duckduckgo.com/l/?uddg=javascript%3Aalert(1)",&wrapped) && !hb_url_unwrap(&wrapped,out,sizeof out));
    CHECK(hb_url_parse("https://notduckduckgo.com/l/?uddg=https%3A%2F%2Fa.com",&wrapped) && !hb_url_unwrap(&wrapped,out,sizeof out));
    CHECK(hb_url_parse("https://duckduckgo.com/l/?uddg=https%3A%2F%2Fa.com%",&wrapped) && !hb_url_unwrap(&wrapped,out,sizeof out));
    CHECK(hb_url_parse("https://www.google.com/url?x=1#part&q=https%3A%2F%2Fa.com",&wrapped) && !hb_url_unwrap(&wrapped,out,sizeof out));
    CHECK(hb_address("haven os",0,out,sizeof out) && !strcmp(out,"https://html.duckduckgo.com/html/?q=haven%20os"));
    printf("%d/%d passed\n",passed,total);
    return passed==total?0:1;
}
