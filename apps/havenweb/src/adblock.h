#ifndef HB_ADBLOCK_H
#define HB_ADBLOCK_H
#include "url.h"
#define HB_RULES 512
typedef struct { char pattern[160]; unsigned char allow, domain, third; } hb_rule;
typedef struct {
    hb_rule rules[HB_RULES];
    int count, enabled, third_party, blocked;
    char exempt[32][128];
    int nexempt;
} hb_shield;
void hb_shield_init(hb_shield *s);
int hb_rule_add(hb_shield *s, const char *line);
int hb_site_exempt(hb_shield *s, const char *host, int exempt);
const char *hb_block(hb_shield *s, const hb_url *request, const hb_url *page);
#endif
