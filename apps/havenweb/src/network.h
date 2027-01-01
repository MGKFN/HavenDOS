#ifndef HB_NETWORK_H
#define HB_NETWORK_H
#include "adblock.h"
#include <haven_abi.h>
#define HB_BODY HV_HTTP_MAX_BODY
typedef struct {
    char body[HB_BODY + 1], url[HB_URL_CAP], type[96], error[192], title[64];
    int length, status;
} hb_response;
int hb_fetch(hb_response *r, const char *url, hb_shield *shield, const hb_url *origin);
int hb_fetch_same_origin(hb_response *r,const char *url,hb_shield *shield,const hb_url *origin);
#endif
