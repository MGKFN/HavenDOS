#ifndef HB_HISTORY_H
#define HB_HISTORY_H
#include "storage.h"
void hb_history_visit(hb_history *h,const char *url,int date);
void hb_history_delete(hb_history *h,int i);
int hb_history_match(const hb_history *h,const char *query,int row);
int hb_date_days(int date);
#endif
