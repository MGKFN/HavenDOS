#ifndef HB_RESOURCES_H
#define HB_RESOURCES_H
#include "css_parser.h"
#include "network.h"
enum { HB_RESOURCE_PENDING, HB_RESOURCE_LOADING, HB_RESOURCE_LOADED,
       HB_RESOURCE_FAILED, HB_RESOURCE_CANCELLED };
/* Stylesheets belong to one document. Reset on navigation or reload. */
void hb_sheets_load(hb_sheets *s,const hb_dom *d,const hb_url *base,hb_shield *shield);
#endif
