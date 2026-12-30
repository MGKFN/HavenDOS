#include "downloads.h"
#include "url.h"
#include <haven.h>
#include <string.h>
typedef struct { unsigned magic; hb_downloads data; } download_file;
static download_file f;
void hb_downloads_load(hb_downloads *d) {
    memset(d,0,sizeof *d);
    if(hv_file_size("down.dat")==sizeof f && hv_read("down.dat",&f,sizeof f)==sizeof f &&
       f.magic==0x48424431u && f.data.count>=0 && f.data.count<=HB_DOWNLOADS) {
        *d=f.data;
        for(int i=0;i<d->count;++i)d->items[i].name[95]=0;
    }
}
int hb_download_save(hb_downloads *d,const char *url,const void *data,int n,int private_mode) {
    if(n<0 || n>512*1024)return 0;
    char path[256]="download.bin";
    const char *p=strrchr(url,'/'); p=p?p+1:url;
    int k=0;
    while(*p && *p!='?' && k<80) {
        char c=*p++;
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_')path[k++]=c;
        else path[k++]='_';
    }
    path[k]=0; if(!k || path[0]=='.')strcpy(path,"download.bin");
    if(!hv_pick_save("Save download","",path,sizeof path))return 0;
    int ok=hv_path_write(path,data,(unsigned)n)==n;
    if(private_mode) {
        if(!ok)hv_message("Download failed","The file could not be saved.");
        return ok;
    }
    if(d->count==HB_DOWNLOADS) { memmove(d->items,d->items+1,(HB_DOWNLOADS-1)*sizeof d->items[0]);--d->count; }
    hb_download *r=&d->items[d->count++];memset(r,0,sizeof *r);
    p=strrchr(path,'/');p=p?p+1:path;
    strncpy(r->name,p,sizeof r->name-1);r->bytes=n;r->ok=ok;
    f.magic=0x48424431u;f.data=*d;hv_write("down.dat",&f,sizeof f);
    if(!ok)hv_message("Download failed","The file could not be saved.");
    return ok;
}
