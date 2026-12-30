#include "resources.h"
#include <string.h>

static hb_response response;
static int css_type(const char *p) {
    const char *type="text/css";
    for(int i=0;type[i];++i) {
        char c=p[i];if(c>='A' && c<='Z')c+=32;
        if(c!=type[i])return 0;
    }
    return !p[8] || p[8]==';' || p[8]==' ' || p[8]=='\t';
}
void hb_sheets_load(hb_sheets *s,const hb_dom *d,const hb_url *base,hb_shield *shield) {
    if(s->initialized)return;
    s->count=0;s->initialized=1;
    for(int i=0;i<d->count && s->count<HB_SHEETS;++i) {
        const hb_node *n=&d->nodes[i];
        if(strcmp(n->tag,"link") || !(n->flags&HB_STYLESHEET) || !n->href)continue;
        int slot=s->count++;s->item[slot].node=i;s->item[slot].state=HB_RESOURCE_PENDING;
        char url[HB_URL_CAP];
        if(!hb_url_resolve(base,d->text+n->href,url,sizeof url)) {
            s->item[slot].state=HB_RESOURCE_FAILED;continue;
        }
        s->item[slot].state=HB_RESOURCE_LOADING;
        if(!hb_fetch(&response,url,shield,base) || !css_type(response.type) ||
           response.length>HB_SHEET_BYTES || memchr(response.body,0,(size_t)response.length)) {
            s->item[slot].state=HB_RESOURCE_FAILED;continue;
        }
        memcpy(s->item[slot].text,response.body,(size_t)response.length);
        s->item[slot].text[response.length]=0;s->item[slot].state=HB_RESOURCE_LOADED;
    }
    /* Do not retain private document responses in the shared scratch buffer. */
    memset(&response,0,sizeof response);
}
