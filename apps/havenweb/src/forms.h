#ifndef HB_FORMS_H
#define HB_FORMS_H
#include "dom.h"
#include "url.h"
#define HB_FIELDS 16
typedef struct { int node, checked, selected; char value[256]; } hb_field;
typedef struct { hb_field fields[HB_FIELDS]; int count,focus,initialized; } hb_forms;
enum { HB_FIELD_TEXT, HB_FIELD_PASSWORD, HB_FIELD_SUBMIT, HB_FIELD_CHECK,
       HB_FIELD_RADIO, HB_FIELD_TEXTAREA, HB_FIELD_SELECT, HB_FIELD_DISABLED, HB_FIELD_HIDDEN };
void hb_forms_init(hb_forms *f,const hb_dom *d);
int hb_form_index(const hb_forms *f,int node);
int hb_form_kind(const hb_dom *d,int node);
void hb_form_toggle(hb_forms *f,const hb_dom *d,int field);
int hb_form_option(const hb_dom *d,int select,int ordinal,char *out,int cap);
/* What an option is called on the screen, where hb_form_option() is its value. */
int hb_form_option_text(const hb_dom *d,int select,int ordinal,char *out,int cap);
int hb_form_select(hb_forms *f,const hb_dom *d,int field,int ordinal);
int hb_form_label(const hb_forms *f,const hb_dom *d,int label);
int hb_form_submit(const hb_forms *f,const hb_dom *d,int node,const hb_url *base,char *out,int cap);
#endif
