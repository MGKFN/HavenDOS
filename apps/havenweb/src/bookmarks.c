#include "storage.h"
#include <string.h>
int hb_bookmark_find(const hb_bookmarks *b, const char *url) {
    for (int i=0;i<b->count;++i) if (!strcmp(b->item[i].url,url)) return i;
    return -1;
}
int hb_bookmark_add(hb_bookmarks *b, const char *url, const char *title) {
    hb_url u;
    if (!hb_url_parse(url,&u) || hb_bookmark_find(b,u.full)>=0 || b->count>=HB_MARKS) return 0;
    hb_record *r=&b->item[b->count++]; memset(r,0,sizeof *r);
    strcpy(r->url,u.full); strncpy(r->title,title && *title ? title : u.host,sizeof r->title-1); return 1;
}
int hb_bookmark_remove(hb_bookmarks *b,int i) {
    if(i<0 || i>=b->count)return 0;
    for(;i+1<b->count;++i)b->item[i]=b->item[i+1];
    --b->count;return 1;
}
