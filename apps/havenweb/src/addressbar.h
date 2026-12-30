#ifndef HB_ADDRESSBAR_H
#define HB_ADDRESSBAR_H
#include "url.h"
typedef struct { char text[HB_URL_CAP]; int focus, selected; } hb_addressbar;
void hb_address_set(hb_addressbar *a,const char *text);
void hb_address_focus(hb_addressbar *a);
/* 1 means submit, -1 means cancel. Clipboard is supplied by the caller. */
int hb_address_key(hb_addressbar *a,int key,const char *clipboard);
#endif
