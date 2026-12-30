#include <haven.h>
#include "../apps/havenweb/src/images.h"
#include "../apps/havenweb/src/html_parser.h"
#include "haven_image_fixtures.h"
#include <stdio.h>
#include <string.h>
static int requests;
static int32_t request(const char *url,void *buf,uint32_t cap,haven_http_info_t *info) {
    ++requests;memset(info,0,sizeof *info);
    const unsigned char *data=0;size_t n=0;const char *type=0;
    if(strstr(url,"/png")){data=fixture_png;n=sizeof fixture_png;type="image/png";}
    else if(strstr(url,"/jpeg")){data=fixture_jpeg;n=sizeof fixture_jpeg;type="image/jpeg";}
    else if(strstr(url,"/bmp")){data=fixture_bmp;n=sizeof fixture_bmp;type="image/bmp";}
    else if(strstr(url,"/bad")){data=fixture_png;n=12;type="image/png";}
    else if(strstr(url,"/wrong")){data=fixture_png;n=sizeof fixture_png;type="image/jpeg";}
    else if(strstr(url,"/large")) {
        if(cap<sizeof fixture_bmp)return -1;
        memcpy(buf,fixture_bmp,sizeof fixture_bmp);
        unsigned char *b=buf;b[18]=1;b[19]=8;
        info->length=sizeof fixture_bmp;strcpy(info->content_type,"image/bmp");return 200;
    }
    if(!data || n>cap)return -1;
    memcpy(buf,data,n);info->length=(int)n;strcpy(info->content_type,type);return 200;
}
static const haven_abi_t sdk={.abi=HAVEN_ABI,.size=sizeof(haven_abi_t),.http_once=request};
const haven_abi_t *hv_sys=&sdk;
static hb_dom dom;
static hb_shield shield;
static int passed,total;
#define CHECK(x) do { ++total;if(x)++passed;else printf("FAIL line %d: %s\n",__LINE__,#x); } while(0)
int main(void) {
    const char *html="<img src='/png'><img src='/jpeg'><img src='/bmp'><img src='/bad'>"
        "<img src='/wrong'><img src='/large'>";
    hb_url base;CHECK(hb_url_parse("https://example.com/",&base));
    hb_shield_init(&shield);shield.third_party=0;
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    hb_images_attach(&dom,&base,&shield,1);
    int count=0;
    for(int i=0;i<dom.count;++i)if(dom.nodes[i].image) {
        const hv_image *im=hb_image_at(dom.nodes[i].image);
        CHECK(im && im->w==2 && im->h==2);++count;
    }
    CHECK(count==3 && requests==4);
    html="<img src='/wrong'><img src='/large'>";
    CHECK(hb_html_parse(&dom,html,(int)strlen(html)));
    hb_images_attach(&dom,&base,&shield,1);
    CHECK(!dom.nodes[1].image && !dom.nodes[2].image);
    hb_images_clear();CHECK(!hb_image_at(1));
    printf("%d/%d passed\n",passed,total);return passed==total?0:1;
}
