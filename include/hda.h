#pragma once
#include "types.h"
/* drivers/hda.c -- Intel High Definition Audio (v0.9.17). */

#define HDA_NORESP   0xFFFFFFFFu   /* no answer from the codec */

#define HDA_W_OUT       0x0
#define HDA_W_IN        0x1
#define HDA_W_MIXER     0x2
#define HDA_W_SELECTOR  0x3
#define HDA_W_PIN       0x4
#define HDA_W_POWER     0x5
#define HDA_W_KNOB      0x6
#define HDA_W_BEEP      0x7

#define HDA_MAX_W     96
#define HDA_MAX_CONN  16
#define HDA_MAX_PINS  8
#define HDA_MAX_PATH  8

typedef struct {
    uint8_t  nid, type, digital, nconn;
    uint32_t caps, pincaps, config, outamp, inamp;
    uint8_t  conn[HDA_MAX_CONN];
} hda_widget_t;

typedef struct {
    uint8_t nid, dev, jack, sense, assoc, seq, len;
    uint8_t path[HDA_MAX_PATH];   /* pin .. DAC */
    uint8_t idx[HDA_MAX_PATH];    /* the connection used at each hop */
} hda_pin_t;

typedef struct hda_codec hda_codec_t;
struct hda_codec {
    int      cad;                 /* codec address on the link */
    uint32_t vendor;
    int      afg;                 /* the audio function group's node */
    int      nw;
    hda_widget_t w[HDA_MAX_W];
    int      npins;
    hda_pin_t pins[HDA_MAX_PINS];
    uint32_t (*verb)(hda_codec_t *c, int nid, uint32_t verb, uint32_t payload);
    void    *user;                /* for tests */
};

uint32_t hda_verb_word(int cad, int nid, uint32_t verb, uint32_t payload);
int  hda_conn_list(hda_codec_t *c, int nid, uint8_t *out, int cap);
int  hda_find_path(hda_codec_t *c, int pin, uint8_t *path, uint8_t *idx, int cap);
int  hda_codec_scan(hda_codec_t *c);
void hda_path_enable(hda_codec_t *c, const hda_pin_t *p, int stream, uint32_t fmt);
int  hda_hp_present(hda_codec_t *c);
void hda_route(hda_codec_t *c, int hp_in);
const char *hda_device_name(int d);

int  hda_init(void);
int  hda_present(void);
const hda_codec_t *hda_codec(void);
uint32_t hda_timeouts(void);
uint32_t hda_position(void);
uint32_t hda_stream_ctl(void);
const void *hda_pci(void);
int  hda_immediate(void);
uint32_t hda_verb(int nid, uint32_t verb, uint32_t payload);
