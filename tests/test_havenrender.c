/* Host tests for parsing, cascade, layout and clipped native painting. */
#include <haven.h>
#include "../apps/havenweb/src/html_parser.h"
#include "../apps/havenweb/src/renderer.h"
#include "../apps/havenweb/src/images.h"
#include "../apps/havenweb/src/text.h"
#include <stdio.h>
#include <string.h>

static hb_dom dom;
static hb_css css;
static hb_layout layout;
static hb_forms forms;
static int passed,total,draws,escaped;
static char drawn[4096];
#define CHECK(x) do { ++total;if(x)++passed;else printf("FAIL line %d: %s\n",__LINE__,#x); } while(0)
static int node(const char *tag,int occurrence) {
    for(int i=0;i<dom.count;++i)if(!strcmp(dom.nodes[i].tag,tag) && !occurrence--)return i;
    return -1;
}
static int run(const char *text) {
    for(int i=0;i<layout.count;++i)if(!strcmp(layout.runs[i].text,text))return i;
    return -1;
}
static int measure(const char *s,int size,int bold) {(void)bold;return (int)strlen(s)*(size/2);}
static void parse(const char *s) {
    hb_html_parse(&dom,s,(int)strlen(s));hb_css_init(&css,&dom);
}
static void layout_at(int w) { hb_layout_page(&layout,&dom,&css,w,0x123456,measure); }
static void bounds(int x,int y,int w,int h) {
    ++draws;if(x<10 || y<20 || w<0 || h<0 || x+w>90 || y+h>60)++escaped;
}
static void fill(int32_t x,int32_t y,int32_t w,int32_t h,uint32_t c) {(void)c;bounds(x,y,w,h);}
static void round_rect(int32_t x,int32_t y,int32_t w,int32_t h,int32_t r,uint32_t c) {
    (void)r;(void)c;bounds(x,y,w,h);
}
static void text(int32_t x,int32_t y,const char *s,int32_t size,int32_t bold,uint32_t fg,uint32_t bg,int32_t maxw) {
    (void)bold;(void)fg;(void)bg;bounds(x,y,maxw,size+5);
    if(strlen(drawn)+strlen(s)+2<sizeof drawn){strcat(drawn,s);strcat(drawn,"|");}
}
static const haven_abi_t sdk={.abi=HAVEN_ABI,.size=sizeof(haven_abi_t),.fill=fill,.round=round_rect,.text=text};
const haven_abi_t *hv_sys=&sdk;
const hv_image *hb_image_at(int i) {(void)i;return 0;}
void hv_draw_scaled(const hv_image *im,int x,int y,int w,int h) {(void)im;bounds(x,y,w,h);}
int main(void) {
    const char *html="<!doctype html><HTML><head><title>A &amp; B</title></head>"
        "<body><h6>Small</h6><p>One <b>two</b> &#65; &copy; &#x1F642;</p>"
        "<ul><li>first<li>second</ul><table><tr><td>left<td>right</table></body></HTML>";
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    int title=node("title",0),p=node("p",0),li=node("li",0),li2=node("li",1);
    CHECK(title>=0 && p>=0 && li>=0 && li2>=0);
    char out[256];hb_dom_text_content(&dom,title,out,sizeof out);
    CHECK(!strcmp(out,"A & B"));
    hb_dom_text_content(&dom,p,out,sizeof out);
    CHECK(!strcmp(out,"One two A \xc2\xa9 \xf0\x9f\x99\x82"));
    CHECK(dom.nodes[li].parent==dom.nodes[li2].parent);
    int td=node("td",0),td2=node("td",1);
    CHECK(td>=0 && td2>=0 && dom.nodes[td].parent==dom.nodes[td2].parent);
    CHECK(node("h6",0)>=0);
    hb_dom_text_content(&dom,p,out,5);CHECK(!strcmp(out,"One "));
    /* a brace in a string or a comment of a rule that is passed over */
    parse("<style>@font-face{font-family:'{';/* { */src:url(\"a\\\"{\")}p{color:#ff0000}</style><p>red");
    CHECK(hb_css_style(&css,&dom.nodes[node("p",0)],(hb_style){0}).fg==0xff0000);
    /* not UTF-8, however much it looks like it: too long, half a pair */
    hb_fold_string("\xe0\x80\xaf \xed\xa0\x80",out,sizeof out);CHECK(!strchr(out,'/') && strlen(out)>3);
    hb_fold_string("\xe2\x82\xac",out,sizeof out);CHECK(!strcmp(out,"EUR "));
    parse("<div><svg></div><p>after</p><svg><p>in</p></svg><p>last</p>");
    CHECK(node("p",0)>=0);
    parse("<input type=password value=sample disabled>");layout_at(400);hb_forms_init(&forms,&dom);
    drawn[0]=0;hb_render(&layout,0,0,400,200,0,(hv_theme){0},&dom,&forms);draws=escaped=0;
    CHECK(!strstr(drawn,"sample") && strstr(drawn,"******"));
    parse("<p>one<div>two</div><p>three");
    CHECK(dom.nodes[node("p",0)].parent==dom.nodes[node("div",0)].parent);
    parse("<p>2 < 3 &lt; 4 &unknown; &#0;</p>");
    hb_dom_text_content(&dom,node("p",0),out,sizeof out);
    CHECK(!strcmp(out,"2 < 3 < 4 &unknown; \xef\xbf\xbd"));
    parse("<style>/* comment */ p {color:red} .note {color:blue} "
          "p.note {color:#abc; font-size:20px} #main {color:green} "
          "p.note {font-weight:bold} span, h2 {text-align:center}</style>"
          "<p id='main' class='note' style='color: #123456'><span>word</span></p>");
    hb_style root={0};root.size=16;root.fg=0x111111;
    int para=node("p",0),span=node("span",0),txt=node("#text",0);
    hb_style a=hb_css_style(&css,&dom.nodes[para],root);
    CHECK(a.fg==0x123456 && a.size==20 && a.bold);
    hb_style b=hb_css_style(&css,&dom.nodes[span],a);
    CHECK(b.fg==a.fg && b.size==20 && b.bold && b.align==1);
    CHECK(txt>=0 && css.count==7);
    parse("<style>p {color:red} #x {color:green} .a {color:blue} p.a {color:#abc}</style>"
          "<p id='x' class='a'>X</p>");
    a=hb_css_style(&css,&dom.nodes[node("p",0)],root);CHECK(a.fg==0x008000);
    parse("<style>.a {margin: 1px 2px 3px 4px; padding: 5px; margin-left: 9px}"
          ".a {padding-top: 7px; border: 2px solid #f00; width:50%; height:30px}</style>"
          "<div class='a'>X</div>");
    a=hb_css_style(&css,&dom.nodes[node("div",0)],root);
    CHECK(a.margin[HB_TOP]==1 && a.margin[HB_RIGHT]==2 && a.margin[HB_BOTTOM]==3 && a.margin[HB_LEFT]==9);
    CHECK(a.padding[HB_TOP]==7 && a.padding[HB_LEFT]==5);
    CHECK(a.border_width==2 && a.border==0xff0000 && a.width==50 && a.width_percent && a.height==30);
    parse("<style>p {color:red} p {color:blue} .a {display:none}</style>"
          "<p>visible</p><p class='a' style='display:block'>shown</p>");
    a=hb_css_style(&css,&dom.nodes[node("p",0)],root);
    b=hb_css_style(&css,&dom.nodes[node("p",1)],root);
    CHECK(a.fg==0x0000ff && b.display==HB_BLOCK);
    parse("<style>div > p {color:red} div p {font-size:1.5em} "
          "div > section p {color:blue} #x {color:green} "
          "p {width:5rem;min-height:2em;max-width:100px}</style>"
          "<div><section><p id=x>nested</p></section><p>direct</p></div>");
    a=hb_css_style(&css,&dom.nodes[node("p",0)],root);
    b=hb_css_style(&css,&dom.nodes[node("p",1)],root);
    CHECK(a.fg==0x008000 && a.size==24 && a.width==80 && a.min_height==48 && a.max_width==100);
    CHECK(b.fg==0xff0000 && b.size==24);
    parse("<style>div > p {color:red} div section > p {color:blue}</style>"
          "<div><article><p>no direct match</p></article><section><p>yes</p></section></div>");
    a=hb_css_style(&css,&dom.nodes[node("p",0)],root);
    b=hb_css_style(&css,&dom.nodes[node("p",1)],root);
    CHECK(a.fg==root.fg && b.fg==0x0000ff);
    parse("<style>p {font-size:125%;line-height:1.5;text-decoration:underline}</style>"
          "<p>line</p><pre>a  b\nc</pre>");
    a=hb_css_style(&css,&dom.nodes[node("p",0)],root);
    CHECK(a.size==20 && a.line_height==30 && a.underline);
    layout_at(200);
    CHECK(run("line")>=0 && layout.runs[run("line")].h==30 && run("c")>=0);
    parse("<form action='/find'><label for='q'>Query</label><input id=q name=q value=hello>"
          "<input name=c type=checkbox checked><input name=r type=radio value=a checked>"
          "<input name=r type=radio value=b><textarea name=t>hello world</textarea>"
          "<select name=s><option value=a>A</option><option selected value=b>B</option></select>"
          "<button>Send</button></form>");
    hb_forms_init(&forms,&dom);
    CHECK(forms.count==7 && forms.fields[1].checked && forms.fields[2].checked);
    CHECK(!strcmp(forms.fields[4].value,"hello world") && !strcmp(forms.fields[5].value,"b"));
    CHECK(hb_form_label(&forms,&dom,node("label",0))==0);
    hb_form_toggle(&forms,&dom,3);
    CHECK(!forms.fields[2].checked && forms.fields[3].checked);
    CHECK(hb_form_select(&forms,&dom,5,0) && !strcmp(forms.fields[5].value,"a"));
    hb_url base;char target[HB_URL_CAP];
    CHECK(hb_url_parse("https://example.com/",&base));
    CHECK(hb_form_submit(&forms,&dom,node("button",0),&base,target,sizeof target) &&
          !strcmp(target,"https://example.com/find?q=hello&c=on&r=b&t=hello%20world&s=a"));
    parse("<div style='width:100px;height:40px;padding:5px;border:2px solid red;background:#abc'>ab cd</div>");
    layout_at(200);
    CHECK(layout.count>=3 && layout.runs[0].box);
    CHECK(layout.runs[0].w==114 && layout.runs[0].h==54);
    int ab=run("ab");CHECK(ab>=0 && layout.runs[ab].x==7 && layout.runs[ab].y==7);
    CHECK(ab>=0 && layout.runs[ab].style.has_bg && layout.runs[ab].style.bg==0xaabbcc);
    parse("<span style='display:block;width:50%'>one</span><span style='display:none'>hidden</span>"
          "<div style='display:inline'>two</div>");
    layout_at(200);
    CHECK(run("one")>=0 && run("two")>=0 && run("hidden")<0);
    CHECK(layout.runs[run("two")].y>layout.runs[run("one")].y);
    parse("<p>one two three four five abcdefghijklmnop</p>");
    layout_at(48);
    CHECK(!layout.truncated && layout.height>40);
    for(int i=0;i<layout.count;++i)CHECK(layout.runs[i].x>=0 && layout.runs[i].x+layout.runs[i].w<=48);
    parse("<ol><li>first</li><li>second</li></ol><table><tr><td>left</td><td>right</td></tr></table>");
    layout_at(240);
    CHECK(run("1.")>=0 && run("2.")>=0);
    int l=run("left"),r=run("right");
    CHECK(l>=0 && r>=0 && layout.runs[l].y==layout.runs[r].y && layout.runs[l].x<layout.runs[r].x);
    parse("<div style='width:10px;padding:64px;border:8px solid red'>clipped</div>");
    layout_at(48);
    CHECK(run("clipped")<0);
    parse("<div style='width:50%;height:40px;background:blue'>x</div>");
    layout_at(200);
    CHECK(layout.count>0 && layout.runs[0].box && layout.runs[0].w==100 && layout.runs[0].h==40);
    /* letters and signs the font does not have */
    char shown[64];
    hb_fold_string("\xe2\x80\x9cIt\xe2\x80\x99s\xe2\x80\x9d \xc3\xa6\xc3\xb8\xc3\xa5 \xe2\x82\xac""5 \xe2\x80\xa6\xef\xb8\x8f",shown,sizeof shown);
    CHECK(!strcmp(shown,"\"It's\" aeoa EUR 5 ..."));
    hb_fold_string("caf\xe9 \x93hi\x94 \xc3",shown,sizeof shown);CHECK(!strcmp(shown,"cafe \"hi\" A"));
    hb_fold_string("\xe2\x80\xa6",shown,3);CHECK(!shown[0]);
    parse("<p>It&rsquo;s &ldquo;r&eacute;sum&eacute;&rdquo;&nbsp;&raquo; &notanentity;</p>");layout_at(600);
    CHECK(run("It's")>=0 && run("\"resume\" >>")>=0 && run("&notanentity;")>=0);
    /* blocks in a sheet that are not for this browser, and what comes after them */
    parse("<style>@import url(x.css);@media (max-width:600px){p{color:red}.a{color:red}}@media screen{b{color:#00f}}"
          "@font-face{font-family:x}}p{color:#123}</style><p>one</p><b>two</b>");layout_at(300);
    CHECK(run("one")>=0 && layout.runs[run("one")].style.fg==0x112233);
    CHECK(run("two")>=0 && layout.runs[run("two")].style.fg==0x0000ff);
    parse("<ul style='list-style:none'><li style='display:inline-block'>a</li> <li style='display:inline-block'>b</li></ul>"
          "<div hidden>no</div><svg><title>no</title><path d='M0'/></svg><template><p>no</p></template><p>yes</p>");layout_at(300);
    CHECK(run("*")<0 && run("no")<0 && run("yes")>=0);
    CHECK(run("a")>=0 && run("b")>=0 && layout.runs[run("a")].y==layout.runs[run("b")].y);
    parse("<svg>never closed<p>still here</p>");layout_at(300);CHECK(run("still")>=0);
    /* spaces between blocks are no nodes, spaces between words are */
    parse("<div>\n <div>a</div>\n <div><b>b</b> <i>c</i></div>\n</div>");CHECK(dom.count==10);
    /* a page that sets one colour and counts on the other */
    CHECK(hb_readable(0x222222,0x1e1e1e)==0xe8eaed && hb_readable(0xeeeeee,0xffffff)==0x202124);
    CHECK(hb_readable(0x4285dd,0xffffff)==0x4285dd);
    parse("<form><select name=c><option value=1>One</option><option value=2 selected>Two\n  three</select><button type=button>x</button></form>");
    hb_forms_init(&forms,&dom);
    CHECK(hb_form_option_text(&dom,node("select",0),1,shown,sizeof shown) && !strcmp(shown,"Two three"));
    CHECK(!strcmp(forms.fields[0].value,"2") && hb_form_kind(&dom,node("button",0))==HB_FIELD_DISABLED);
    static char deep[1024];int at=0;
    for(int i=0;i<130;++i){memcpy(deep+at,"<div>",5);at+=5;}
    CHECK(!hb_html_parse(&dom,deep,at) && dom.truncated);
    unsigned seed=7;int valid=1;
    for(int test=0;test<500;++test) {
        char sample[128];
        static const char alphabet[]="<>/!&;#'\"= abcdef0123";
        for(int i=0;i<127;++i){seed=seed*1664525u+1013904223u;sample[i]=alphabet[(seed>>16)%(sizeof alphabet-1)];}
        sample[127]=0;hb_html_parse(&dom,sample,127);
        for(int i=1;i<dom.count;++i)
            if(dom.nodes[i].parent<0 || dom.nodes[i].parent>=i ||
               dom.nodes[i].text>=dom.used || dom.nodes[i].href>=dom.used)valid=0;
    }
    CHECK(valid);
    hb_clip c;
    CHECK(hb_clip_rect(-4,3,20,20,8,80,40,&c) && c.x==0 && c.y==0 && c.w==16 && c.h==15);
    CHECK(!hb_clip_rect(80,0,2,2,0,80,40,&c));
    parse("<div style='background:#abc;border:2px solid red;height:80px'>hello world</div>");
    layout_at(80);hb_forms_init(&forms,&dom);
    hb_render(&layout,10,20,80,40,8,(hv_theme){0},&dom,&forms);
    CHECK(draws>0 && escaped==0);
    printf("%d/%d passed\n",passed,total);return passed==total?0:1;
}
