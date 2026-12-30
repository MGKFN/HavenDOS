#ifndef HB_IMAGES_H
#define HB_IMAGES_H
#include "dom.h"
#include "adblock.h"
#include <haven.h>
void hb_images_attach(hb_dom *d,const hb_url *base,hb_shield *shield,int fetch);
const hv_image *hb_image_at(int index);
void hb_images_clear(void);
#endif
