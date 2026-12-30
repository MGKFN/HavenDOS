#ifndef HB_BOOKMARKS_H
#define HB_BOOKMARKS_H
#include "storage.h"
int hb_bookmark_find(const hb_bookmarks *b,const char *url);
int hb_bookmark_add(hb_bookmarks *b,const char *url,const char *title);
int hb_bookmark_remove(hb_bookmarks *b,int i);
#endif
