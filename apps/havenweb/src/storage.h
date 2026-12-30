#ifndef HB_STORAGE_H
#define HB_STORAGE_H
#include "url.h"
#include "adblock.h"
#define HB_MARKS 64
#define HB_VISITS 256
typedef struct { char url[HB_URL_CAP], title[64]; int date; } hb_record;
typedef struct { hb_record item[HB_MARKS]; int count; } hb_bookmarks;
typedef struct { hb_record item[HB_VISITS]; int count; } hb_history;
typedef struct {
    int provider, history, shield, third_party;
    char home[HB_URL_CAP], custom[HB_URL_CAP], filter_url[HB_URL_CAP];
    int javascript, images, cache;
} hb_settings;
void hb_storage_load(hb_settings *s, hb_bookmarks *b, hb_history *h, hb_shield *shield);
int hb_storage_save(const hb_settings *s, const hb_bookmarks *b, const hb_history *h, const hb_shield *shield);
const char *hb_provider(const hb_settings *s);
#endif
