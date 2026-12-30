#ifndef HB_FORMS_H
#define HB_FORMS_H
#include "dom.h"
#include "url.h"
#define HB_FIELDS 16
typedef struct { int node; char value[256]; } hb_field;
typedef struct { hb_field fields[HB_FIELDS]; int count,focus,initialized; } hb_forms;
void hb_forms_init(hb_forms *f,const hb_dom *d);
int hb_form_index(const hb_forms *f,int node);
int hb_form_submit(const hb_forms *f,const hb_dom *d,int node,const hb_url *base,char *out,int cap);
#endif
