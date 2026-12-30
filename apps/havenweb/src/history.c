#include "history.h"
#include <string.h>
static int contains(const char *s,const char *q) {
    if(!*q)return 1;
    for(;*s;++s) {
        const char *a=s,*b=q;
        while(*a && *b) {
            char x=*a>='A'&&*a<='Z'?*a+32:*a;
            char y=*b>='A'&&*b<='Z'?*b+32:*b;
            if(x!=y)break;
            ++a;++b;
        }
        if(!*b)return 1;
    }
    return 0;
}
int hb_history_match(const hb_history *h,const char *query,int row) {
    for(int i=h->count-1;i>=0;--i)
        if(contains(h->item[i].title,query) || contains(h->item[i].url,query))
            if(!row--)return i;
    return -1;
}
int hb_date_days(int date) {
    int y=date/10000,m=date/100%100,d=date%100;
    if(y<1 || y>9999 || m<1 || m>12 || d<1 || d>31)return -1;
    static const int before[]={0,31,59,90,120,151,181,212,243,273,304,334};
    int prev=y-1;
    return 365*prev+prev/4-prev/100+prev/400+before[m-1]+d+
        (m>2 && y%4==0 && (y%100!=0 || y%400==0));
}
void hb_history_visit(hb_history *h,const char *url,int date) {
    hb_url u; if(!hb_url_parse(url,&u))return;
    if(h->count>=HB_VISITS) { memmove(h->item,h->item+1,(HB_VISITS-1)*sizeof h->item[0]); --h->count; }
    hb_record *r=&h->item[h->count++];memset(r,0,sizeof *r);
    strcpy(r->url,u.full);strncpy(r->title,u.host,sizeof r->title-1);r->date=date;
}
void hb_history_delete(hb_history *h,int i) {
    if(i<0 || i>=h->count)return;
    for(;i+1<h->count;++i)h->item[i]=h->item[i+1];
    --h->count;
}
