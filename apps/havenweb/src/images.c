#include "images.h"
#include "network.h"
#include <string.h>
#include <stdlib.h>
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS            /* a HavenDOS app has none: every picture ended the browser */
#define STBI_MAX_DIMENSIONS 1024
#define STB_IMAGE_IMPLEMENTATION
#include "../../../third_party/stb/stb_image.h"

#define CACHE 8
typedef struct { char url[HB_URL_CAP]; hv_image image; unsigned age,bytes; } entry;
static entry cache[CACHE];
static unsigned clock_age,total;
static hb_response response;
static void drop(int i) {
    if(cache[i].image.px)free(cache[i].image.px);
    total-=cache[i].bytes;memset(&cache[i],0,sizeof cache[i]);
}
void hb_images_clear(void) {
    for(int i=0;i<CACHE;++i)drop(i);
    memset(&response,0,sizeof response);
}
const hv_image *hb_image_at(int i) {
    return i>0 && i<=CACHE && cache[i-1].image.px ? &cache[i-1].image : 0;
}
static int lookup(const char *url) {
    for(int i=0;i<CACHE;++i)if(cache[i].image.px && !strcmp(cache[i].url,url))return i;
    return -1;
}
static int image_type(const char *type,const unsigned char *data,int n) {
    if(!strncmp(type,"image/png",9) && (!type[9] || type[9]==';'))
        return n>=8 && !memcmp(data,"\x89PNG\r\n\x1a\n",8);
    if(!strncmp(type,"image/jpeg",10) && (!type[10] || type[10]==';'))
        return n>=3 && data[0]==0xff && data[1]==0xd8 && data[2]==0xff;
    if(!strncmp(type,"image/bmp",9) && (!type[9] || type[9]==';'))
        return n>=2 && data[0]=='B' && data[1]=='M';
    return 0;
}
static int fetch_image(const char *url,const hb_url *base,hb_shield *shield) {
    if(!hb_fetch(&response,url,shield,base)) {memset(&response,0,sizeof response);return -1;}
    if(!image_type(response.type,(const unsigned char *)response.body,response.length)) {
        memset(&response,0,sizeof response);return -1;
    }
    char final_url[HB_URL_CAP];strcpy(final_url,response.url);
    int w,h,channels;
    if(!stbi_info_from_memory((const unsigned char *)response.body,response.length,&w,&h,&channels) ||
       w<1 || h<1 || w>1024 || h>1024) {memset(&response,0,sizeof response);return -1;}
    unsigned bytes=(unsigned)w*(unsigned)h*4u;
    unsigned char *pixels=stbi_load_from_memory((const unsigned char *)response.body,response.length,&w,&h,&channels,4);
    memset(&response,0,sizeof response);
    if(!pixels)return -1;
    if(w<1 || h<1 || w>1024 || h>1024){stbi_image_free(pixels);return -1;}
    bytes=(unsigned)w*(unsigned)h*4u;
    while(total+bytes>16u*1024u*1024u) {
        int oldest=-1;
        for(int i=0;i<CACHE;++i)if(cache[i].image.px && (oldest<0 || cache[i].age<cache[oldest].age))oldest=i;
        if(oldest<0)break;
        drop(oldest);
    }
    int slot=-1;
    for(int i=0;i<CACHE;++i)if(!cache[i].image.px){slot=i;break;}
    if(slot<0) {
        slot=0;for(int i=1;i<CACHE;++i)if(cache[i].age<cache[slot].age)slot=i;
        drop(slot);
    }
    uint32_t *out=(uint32_t *)(void *)pixels;
    for(unsigned i=0;i<(unsigned)w*(unsigned)h;++i) {
        unsigned char *p=pixels+i*4u;
        unsigned v=(unsigned)p[3]<<24 | (unsigned)p[0]<<16 | (unsigned)p[1]<<8 | p[2];
        out[i]=v;
    }
    /* Redirects are revalidated on the next request through the original URL. */
    entry *e=&cache[slot];strcpy(e->url,final_url);e->image=(hv_image){w,h,out};
    e->bytes=bytes;e->age=++clock_age;total+=bytes;return slot;
}
void hb_images_attach(hb_dom *d,const hb_url *base,hb_shield *shield,int fetch) {
    int attempts=0,attached=0;
    for(int i=0;i<d->count;++i) {
        hb_node *n=&d->nodes[i];char url[HB_URL_CAP];
        if(attached>=4 || strcmp(n->tag,"img") || !n->href || !hb_url_resolve(base,d->text+n->href,url,sizeof url))continue;
        hb_url target;
        if(!hb_url_parse(url,&target) || (base->secure && !target.secure) || hb_block(shield,&target,base))continue;
        int slot=lookup(url);
        if(slot<0 && fetch && attempts<4){++attempts;slot=fetch_image(url,base,shield);}
        if(slot>=0) {
            cache[slot].age=++clock_age;
            n->image=slot+1;n->image_w=cache[slot].image.w;n->image_h=cache[slot].image.h;++attached;
        }
    }
}
