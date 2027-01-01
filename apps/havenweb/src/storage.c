#include "storage.h"
#include <haven.h>
#include <string.h>
typedef struct { unsigned magic,version; hb_settings prefs; } prefs_file;
typedef struct {
    unsigned magic,version;
    int provider,history,shield,third_party;
    char home[HB_URL_CAP],custom[HB_URL_CAP],filter_url[HB_URL_CAP];
} prefs_v1;
static prefs_v1 old_prefs;
typedef struct { unsigned magic,version; hb_bookmarks data; } marks_file;
typedef struct { unsigned magic,version; hb_history data; } visits_file;
typedef struct { unsigned magic,version; hb_shield data; } shield_file;
static prefs_file pf;
static marks_file mf;
static visits_file vf;
static shield_file sf;
#define MAGIC 0x48425631u
static int read_file(const char *name,void *p,int n) {
    return hv_file_size(name)==n && hv_read(name,p,(uint32_t)n)==n;
}
static void clean_records(hb_record *r,int *count,int max) {
    if(*count<0 || *count>max){*count=0;return;}
    int n=0; hb_url u;
    for(int i=0;i<*count;++i) {
        r[i].url[HB_URL_CAP-1]=0;r[i].title[63]=0;
        if(hb_url_parse(r[i].url,&u))r[n++]=r[i];
    }
    *count=n;
}
const char *hb_provider(const hb_settings *s) {
    static const char *const urls[]={"https://html.duckduckgo.com/html/?q=","https://www.google.com/search?q=","https://www.bing.com/search?q="};
    if(s->provider>=0 && s->provider<3)return urls[s->provider];
    return s->custom[0]?s->custom:urls[0];
}
void hb_storage_load(hb_settings *s,hb_bookmarks *b,hb_history *h,hb_shield *shield) {
    memset(s,0,sizeof *s);s->history=1;s->shield=1;s->third_party=1;s->images=1;s->cache=1;
    memset(b,0,sizeof *b);memset(h,0,sizeof *h);hb_shield_init(shield);
    int valid=0;
    if(read_file("prefs.dat",&pf,sizeof pf) && pf.magic==MAGIC && pf.version==2) {
        *s=pf.prefs;valid=1;
    } else if(read_file("prefs.dat",&old_prefs,sizeof old_prefs) && old_prefs.magic==MAGIC && old_prefs.version==1) {
        s->provider=old_prefs.provider;s->history=old_prefs.history;s->shield=old_prefs.shield;
        s->third_party=old_prefs.third_party;
        memcpy(s->home,old_prefs.home,sizeof s->home);memcpy(s->custom,old_prefs.custom,sizeof s->custom);
        memcpy(s->filter_url,old_prefs.filter_url,sizeof s->filter_url);valid=1;
    }
    if(valid) {
        s->javascript=!!s->javascript;s->images=!!s->images;s->cache=!!s->cache;
        s->history=!!s->history;s->shield=!!s->shield;s->third_party=!!s->third_party;
        s->home[HB_URL_CAP-1]=s->custom[HB_URL_CAP-1]=s->filter_url[HB_URL_CAP-1]=0;
        if(s->provider<0 || s->provider>3)s->provider=0;
        hb_url u;
        if(s->home[0] && !hb_url_parse(s->home,&u))s->home[0]=0;
        if(s->custom[0] && !hb_url_parse(s->custom,&u)){s->custom[0]=0;s->provider=0;}
        if(s->filter_url[0] && (!hb_url_parse(s->filter_url,&u) || !u.secure))s->filter_url[0]=0;
    }
    if(read_file("marks.dat",&mf,sizeof mf) && mf.magic==MAGIC && mf.version==1) {
        *b=mf.data;clean_records(b->item,&b->count,HB_MARKS);
    }
    if(s->history && read_file("visits.dat",&vf,sizeof vf) && vf.magic==MAGIC && vf.version==1) {
        *h=vf.data;clean_records(h->item,&h->count,HB_VISITS);
    }
    if(read_file("shield.dat",&sf,sizeof sf) && sf.magic==MAGIC && sf.version==1 &&
       sf.data.count>=0 && sf.data.count<=HB_RULES && sf.data.nexempt>=0 && sf.data.nexempt<=32) {
        for(int i=0;i<sf.data.count;++i)sf.data.rules[i].pattern[159]=0;
        for(int i=0;i<sf.data.nexempt;++i)sf.data.exempt[i][127]=0;
        *shield=sf.data;
    }
    shield->enabled=!!s->shield;shield->third_party=!!s->third_party;
}
int hb_storage_save(const hb_settings *s,const hb_bookmarks *b,const hb_history *h,const hb_shield *shield) {
    pf.magic=mf.magic=vf.magic=sf.magic=MAGIC;
    pf.version=2;mf.version=vf.version=sf.version=1;
    pf.prefs=*s;mf.data=*b;vf.data=*h;sf.data=*shield;
    int ok=hv_write("prefs.dat",&pf,sizeof pf)==sizeof pf;
    if(hv_write("marks.dat",&mf,sizeof mf)!=sizeof mf)ok=0;
    if(s->history) {if(hv_write("visits.dat",&vf,sizeof vf)!=sizeof vf)ok=0;}
    else if(hv_file_size("visits.dat")>=0 && hv_delete("visits.dat")<0)ok=0;
    if(hv_write("shield.dat",&sf,sizeof sf)!=sizeof sf)ok=0;
    return ok;
}
