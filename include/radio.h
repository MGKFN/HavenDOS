#pragma once
#include "types.h"
/* shell/radio.c -- internet radio, v0.9.18.9: radio-browser.info's
   station list, and the connection that feeds the player. */

#define RADIO_MAX 64
typedef struct {
    char name[64];
    char url[256];
    char info[64];          /* "NL  128 kb/s  metal, rock" */
    int  kbps;
    int  fav;               /* one of the favourites of who is signed in */
} radio_station_t;

/* kind: 0 a genre (radio-browser's tag), 1 a name, 2 a country code.
   Blocks while it asks (a second or two). The number found, or -1.
   v0.9.21.3: RADIO_FAVS puts the favourites in the list; no network. */
#define RADIO_FAVS 3
int  radio_search(int kind, const char *what);
int  radio_count(void);
const radio_station_t *radio_get(int i);
const char *radio_error(void);
/* station i becomes a favourite, or stops being one: 1, 0, or -1 (radio_error) */
int  radio_fav(int i);

/* connect (blocks: DNS, TCP, TLS, headers) and start playing. 0 or -1 */
int  radio_play(int i);
int  radio_play_url(const char *name, const char *url);
int  radio_connected(void);
uint32_t radio_bytes(void);
const char *radio_stream_title(void);

/* for tests */
int  radio_parse(const char *json, int len);
int  radio_json_str(const char *o, const char *e, const char *key, char *out, int cap);
