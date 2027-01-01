#include "text.h"
#include <string.h>

/* U+00A0 to U+00FF */
static const char *const latin[96]={
    " ","!","c","GBP ","$","JPY ","|","S","\"","(c)","a","<<","-","","(R)","-",
    " deg ","+/-","2","3","'","u","P","-",",","1","o",">>","1/4","1/2","3/4","?",
    "A","A","A","A","A","A","AE","C","E","E","E","E","I","I","I","I",
    "D","N","O","O","O","O","O","x","O","U","U","U","U","Y","Th","ss",
    "a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i",
    "d","n","o","o","o","o","o","/","o","u","u","u","u","y","th","y"};
/* U+0100 to U+017F, one letter each */
static const char extended[129]=
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlL"
    "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
static const struct { unsigned short code; char out[7]; } signs[]={
    {0x152,"OE"},{0x153,"oe"},{0x192,"f"},{0x2c6,"^"},{0x2dc,"~"},
    {0x2010,"-"},{0x2011,"-"},{0x2012,"-"},{0x2013,"-"},{0x2014,"-"},{0x2015,"-"},
    {0x2018,"'"},{0x2019,"'"},{0x201a,","},{0x201b,"'"},{0x201c,"\""},{0x201d,"\""},{0x201e,"\""},{0x201f,"\""},
    {0x2020,"+"},{0x2021,"++"},{0x2022,"*"},{0x2023,">"},{0x2026,"..."},{0x2030,"%o"},
    {0x2032,"'"},{0x2033,"\""},{0x2039,"<"},{0x203a,">"},{0x2044,"/"},{0x20ac,"EUR "},
    {0x2116,"No."},{0x2122,"(TM)"},{0x2190,"<-"},{0x2191,"^"},{0x2192,"->"},{0x2193,"v"},{0x2194,"<->"},
    {0x21d2,"=>"},{0x2212,"-"},{0x221e,"inf"},{0x2248,"~"},{0x2260,"!="},{0x2264,"<="},{0x2265,">="},
    {0x25a0,"*"},{0x25aa,"*"},{0x25b2,"^"},{0x25b6,">"},{0x25b8,">"},{0x25ba,">"},{0x25bc,"v"},{0x25be,"v"},
    {0x25c0,"<"},{0x25cf,"*"},{0x25cb,"o"},{0x2605,"*"},{0x2606,"*"},{0x2713,"v"},{0x2714,"v"},{0x2715,"x"},{0x2716,"x"},
    {0x3001,","},{0x3002,"."}};
/* Windows-1252 0x80 to 0x9F */
static const unsigned short windows[32]={
    0x20ac,0,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,0x2c6,0x2030,0x160,0x2039,0x152,0,0x17d,0,
    0,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x2dc,0x2122,0x161,0x203a,0x153,0,0x17e,0x178};

static unsigned decode(const char **p) {
    const unsigned char *s=(const unsigned char *)*p;
    unsigned c=*s;
    int more=c>=0xc2 && c<0xe0?1:c>=0xe0 && c<0xf0?2:c>=0xf0 && c<0xf5?3:0;
    if(c>=128 && more) {
        unsigned v=c&(0x3fu>>more);int i=1;
        for(;i<=more && (s[i]&0xc0)==0x80;++i)v=v<<6|(s[i]&63u);
        if(i>more && (more<2 || (v>=(more==2?0x800u:0x10000u) && v<=0x10ffff && (v<0xd800 || v>0xdfff)))){*p+=more+1;return v;}
    }
    ++*p;
    return c>=0x80 && c<0xa0?windows[c-0x80]:c;
}
int hb_fold(const char **p,char out[HB_FOLD]) {
    unsigned v=decode(p);const char *s="?";
    if(v<128){out[0]=(char)v;out[1]=0;return v!=0;}
    if(v>=0xa0 && v<0x100)s=latin[v-0xa0];
    else if((v>=0x300 && v<0x370) || (v>=0x200b && v<=0x200f) || (v>=0x202a && v<=0x202e) ||
            (v>=0x2060 && v<=0x2064) || (v>=0xfe00 && v<=0xfe0f) || v==0xfeff)s="";
    else if((v>=0x2000 && v<=0x200a) || v==0x202f || v==0x3000)s=" ";
    else {
        unsigned i=0;
        for(;i<sizeof signs/sizeof signs[0];++i)if(signs[i].code==v){s=signs[i].out;break;}
        if(i==sizeof signs/sizeof signs[0] && v>=0x100 && v<0x180) {
            out[0]=extended[v-0x100];out[1]=0;return 1;
        }
    }
    int n=(int)strlen(s);memcpy(out,s,(size_t)n+1);return n;
}
void hb_fold_string(const char *s,char *out,int cap) {
    int k=0;char c[HB_FOLD];
    while(*s) {
        int n=hb_fold(&s,c);
        if(k+n>=cap)break;
        memcpy(out+k,c,(size_t)n);k+=n;
    }
    if(cap>0)out[k]=0;
}
