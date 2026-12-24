/* sbc.h -- v0.9.20.4: SBC, the Bluetooth headphones' codec (usb/sbc.c) */
#ifndef SBC_H
#define SBC_H
#include <stdint.h>

#define SBC_16K 0
#define SBC_32K 1
#define SBC_44K 2
#define SBC_48K 3

#define SBC_STEREO 2
#define SBC_JOINT  3

#define SBC_FRAME_SAMPLES 128      /* per channel: 16 blocks of 8 subbands */

typedef struct {
    float x[2][80];                /* the analysis filters' history */
    int   freq, mode, bitpool;
} sbc_enc_t;

void sbc_enc_init(sbc_enc_t *e, int freq, int mode, int bitpool);
/* 128 stereo frames (L, R interleaved) in, one SBC frame out; its length */
int  sbc_encode(sbc_enc_t *e, const int16_t *pcm, uint8_t *out);
int  sbc_frame_bytes(const sbc_enc_t *e);
#endif
