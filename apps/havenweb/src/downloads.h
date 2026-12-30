#ifndef HB_DOWNLOADS_H
#define HB_DOWNLOADS_H
#define HB_DOWNLOADS 32
typedef struct { char name[96]; int bytes, ok; } hb_download;
typedef struct { hb_download items[HB_DOWNLOADS]; int count; } hb_downloads;
void hb_downloads_load(hb_downloads *d);
int hb_download_save(hb_downloads *d,const char *url,const void *data,int n,int private_mode);
#endif
