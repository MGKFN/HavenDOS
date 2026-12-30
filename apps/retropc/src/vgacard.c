/* ════════════════════════════════════════════════════════════════════
   emu/vgacard.c -- the VGA in Retro PC's two PCs.  1.1.0.
   include/vgacard.h says what it is and what it leaves out.
   ════════════════════════════════════════════════════════════════════ */
#include "vgacard.h"

/* ── the modes, as the BIOS sets them ─────────────────────────────── */
typedef struct {
    uint8_t mode, misc, seq[4], crtc[25], attr[20], gc[9];
} vmode_t;

#define ATTR_EGA  0x00,0x01,0x02,0x03,0x04,0x05,0x14,0x07,0x38,0x39,0x3A,0x3B,0x3C,0x3D,0x3E,0x3F
#define ATTR_CGA  0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17

static const vmode_t modes[] = {
    { 0x01, 0x67, {0x08,0x03,0x00,0x02},
      {0x2D,0x27,0x28,0x90,0x2B,0xA0,0xBF,0x1F,0x00,0x4F,0x0D,0x0E,0,0,0,0,0x9C,0x8E,0x8F,0x14,0x1F,0x96,0xB9,0xA3,0xFF},
      {ATTR_EGA,0x0C,0x00,0x0F,0x08}, {0,0,0,0,0,0x10,0x0E,0x0F,0xFF} },
    { 0x03, 0x67, {0x00,0x03,0x00,0x02},
      {0x5F,0x4F,0x50,0x82,0x55,0x81,0xBF,0x1F,0x00,0x4F,0x0D,0x0E,0,0,0,0,0x9C,0x8E,0x8F,0x28,0x1F,0x96,0xB9,0xA3,0xFF},
      {ATTR_EGA,0x0C,0x00,0x0F,0x08}, {0,0,0,0,0,0x10,0x0E,0x0F,0xFF} },
    { 0x07, 0x66, {0x00,0x03,0x00,0x02},
      {0x5F,0x4F,0x50,0x82,0x55,0x81,0xBF,0x1F,0x00,0x4F,0x0D,0x0E,0,0,0,0,0x9C,0x8E,0x8F,0x28,0x0F,0x96,0xB9,0xA3,0xFF},
      {0x00,0x08,0x08,0x08,0x08,0x08,0x08,0x08,0x10,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x0E,0x00,0x0F,0x08},
      {0,0,0,0,0,0x10,0x0A,0x0F,0xFF} },
    { 0x04, 0x63, {0x09,0x03,0x00,0x02},
      {0x2D,0x27,0x28,0x90,0x2B,0x80,0xBF,0x1F,0x00,0xC1,0,0,0,0,0,0,0x9C,0x8E,0x8F,0x14,0x00,0x96,0xB9,0xA2,0xFF},
      {0x00,0x13,0x15,0x17,0x02,0x04,0x06,0x07,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x01,0x00,0x03,0x00},
      {0,0,0,0,0,0x30,0x0F,0x0F,0xFF} },
    { 0x06, 0x63, {0x01,0x01,0x00,0x06},
      {0x5F,0x4F,0x50,0x82,0x54,0x80,0xBF,0x1F,0x00,0xC1,0,0,0,0,0,0,0x9C,0x8E,0x8F,0x28,0x00,0x96,0xB9,0xC2,0xFF},
      {0x00,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x01,0x00,0x01,0x00},
      {0,0,0,0,0,0x00,0x0D,0x0F,0xFF} },
    { 0x0D, 0x63, {0x09,0x0F,0x00,0x06},
      {0x2D,0x27,0x28,0x90,0x2B,0x80,0xBF,0x1F,0x00,0xC0,0,0,0,0,0,0,0x9C,0x8E,0x8F,0x14,0x00,0x96,0xB9,0xE3,0xFF},
      {ATTR_CGA,0x01,0x00,0x0F,0x00}, {0,0,0,0,0,0x00,0x05,0x0F,0xFF} },
    { 0x0E, 0x63, {0x01,0x0F,0x00,0x06},
      {0x5F,0x4F,0x50,0x82,0x54,0x80,0xBF,0x1F,0x00,0xC0,0,0,0,0,0,0,0x9C,0x8E,0x8F,0x28,0x00,0x96,0xB9,0xE3,0xFF},
      {ATTR_CGA,0x01,0x00,0x0F,0x00}, {0,0,0,0,0,0x00,0x05,0x0F,0xFF} },
    { 0x10, 0xA3, {0x01,0x0F,0x00,0x06},
      {0x5F,0x4F,0x50,0x82,0x54,0x80,0xBF,0x1F,0x00,0x40,0,0,0,0,0,0,0x83,0x85,0x5D,0x28,0x0F,0x63,0xBA,0xE3,0xFF},
      {ATTR_EGA,0x01,0x00,0x0F,0x00}, {0,0,0,0,0,0x00,0x05,0x0F,0xFF} },
    { 0x11, 0xE3, {0x01,0x0F,0x00,0x06},
      {0x5F,0x4F,0x50,0x82,0x54,0x80,0x0B,0x3E,0x00,0x40,0,0,0,0,0,0,0xEA,0x8C,0xDF,0x28,0x00,0xE7,0x04,0xE3,0xFF},
      {0x00,0x3F,0x00,0x3F,0x00,0x3F,0x00,0x3F,0x00,0x3F,0x00,0x3F,0x00,0x3F,0x00,0x3F,0x01,0x00,0x0F,0x00},
      {0,0,0,0,0,0x00,0x05,0x0F,0xFF} },
    { 0x12, 0xE3, {0x01,0x0F,0x00,0x06},
      {0x5F,0x4F,0x50,0x82,0x54,0x80,0x0B,0x3E,0x00,0x40,0,0,0,0,0,0,0xEA,0x8C,0xDF,0x28,0x00,0xE7,0x04,0xE3,0xFF},
      {ATTR_EGA,0x01,0x00,0x0F,0x00}, {0,0,0,0,0,0x00,0x05,0x0F,0xFF} },
    { 0x13, 0x63, {0x01,0x0F,0x00,0x0E},
      {0x5F,0x4F,0x50,0x82,0x54,0x80,0xBF,0x1F,0x00,0x41,0,0,0,0,0,0,0x9C,0x8E,0x8F,0x28,0x40,0x96,0xB9,0xA3,0xFF},
      {0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,0x41,0x00,0x0F,0x00},
      {0,0,0,0,0,0x40,0x05,0x0F,0xFF} },
};

/* ── the DAC a BIOS loads ─────────────────────────────────────────── */
static void dac_put(vga_t *v, int i, int r, int g, int b){
    v->dac[i * 3] = (uint8_t)r; v->dac[i * 3 + 1] = (uint8_t)g; v->dac[i * 3 + 2] = (uint8_t)b;
}
static void cga_rgb(int c, int *r, int *g, int *b){      /* 0-15, IRGB */
    int hi = (c & 8) ? 0x15 : 0;
    *r = ((c & 4) ? 0x2A : 0) + hi; *g = ((c & 2) ? 0x2A : 0) + hi; *b = ((c & 1) ? 0x2A : 0) + hi;
    if(c == 6) *g = 0x15;                                /* brown, not dark yellow */
}
static void dac_ega(vga_t *v){                           /* 64 colours, rgbRGB */
    for(int i = 0; i < 64; i++)
        dac_put(v, i, ((i >> 2) & 1) * 0x2A + ((i >> 5) & 1) * 0x15,
                      ((i >> 1) & 1) * 0x2A + ((i >> 4) & 1) * 0x15,
                      (i & 1) * 0x2A + ((i >> 3) & 1) * 0x15);
}
static void dac_cga(vga_t *v){                           /* 00-07 dark, 10-17 bright, and again */
    int r, g, b;
    for(int i = 0; i < 64; i++){ cga_rgb((i & 7) | ((i & 0x10) >> 1), &r, &g, &b); dac_put(v, i, r, g, b); }
}
static void dac_256(vga_t *v){
    static const uint8_t grey[16] = { 0,5,8,11,14,17,20,24,28,32,36,40,45,50,56,63 };
    /* three brightnesses of three saturations of 24 hues: each hue is a
       step along the edge of the colour cube, and these are the steps */
    static const uint8_t lv[9][5] = {
        { 0,16,31,47,63 }, { 31,39,47,55,63 }, { 45,49,54,58,63 },
        { 0, 7,14,21,28 }, { 14,17,21,24,28 }, { 20,22,24,26,28 },
        { 0, 4, 8,12,16 }, {  8,10,12,14,16 }, { 11,12,13,15,16 } };
    int r, g, b, i;
    for(i = 0; i < 16; i++){ cga_rgb(i, &r, &g, &b); dac_put(v, i, r, g, b); }
    for(i = 0; i < 16; i++) dac_put(v, 16 + i, grey[i], grey[i], grey[i]);
    i = 32;
    for(int s = 0; s < 9; s++)
        for(int h = 0; h < 24; h++, i++){
            int k = h & 3;
            const uint8_t *l = lv[s];
            switch(h >> 2){
            case 0:  dac_put(v, i, l[k], l[0], l[4]); break;       /* blue to magenta */
            case 1:  dac_put(v, i, l[4], l[0], l[4 - k]); break;   /* to red */
            case 2:  dac_put(v, i, l[4], l[k], l[0]); break;       /* to yellow */
            case 3:  dac_put(v, i, l[4 - k], l[4], l[0]); break;   /* to green */
            case 4:  dac_put(v, i, l[0], l[4], l[k]); break;       /* to cyan */
            default: dac_put(v, i, l[0], l[4 - k], l[4]); break;   /* back to blue */
            }
        }
    for(; i < 256; i++) dac_put(v, i, 0, 0, 0);
}

int vga_set_mode(vga_t *v, int mode){
    const vmode_t *m = 0;
    if(mode == 0) mode = 1;
    if(mode == 2) mode = 3;
    if(mode == 5) mode = 4;
    for(unsigned i = 0; i < sizeof modes / sizeof modes[0]; i++) if(modes[i].mode == mode) m = &modes[i];
    if(!m) return -1;
    v->misc = m->misc;
    v->seq[0] = 3;
    for(int i = 0; i < 4; i++)  v->seq[i + 1] = m->seq[i];
    for(int i = 0; i < 25; i++) v->crtc[i] = m->crtc[i];
    for(int i = 0; i < 20; i++) v->attr[i] = m->attr[i];
    v->attr[20] = 0;
    for(int i = 0; i < 9; i++)  v->gc[i] = m->gc[i];
    v->attr_idx = 0x20; v->attr_flip = 0;
    v->dac_mask = 0xFF; v->dac_sub = 0; v->dac_reading = 0;
    if(mode == 0x13) dac_256(v);
    else if(mode == 4 || mode == 6 || mode == 0x0D || mode == 0x0E) dac_cga(v);
    else dac_ega(v);
    return 0;
}

#define VS_MS    14          /* 70 Hz */
#define VS_READS 32
void vga_tick(vga_t *v, uint32_t now_ms){
    uint32_t d = now_ms - v->vs_last;
    if(d < VS_MS) return;
    v->vs_last = now_ms - d % VS_MS;                     /* one retrace, however many went by */
    v->vs_reads = VS_READS;
}

/* ── ports ────────────────────────────────────────────────────────── */
int vga_in(vga_t *v, uint16_t port, uint8_t *val){
    switch(port){
    case 0x3C0: *val = v->attr_idx; return 1;
    case 0x3C1: *val = v->attr[v->attr_idx & 31]; return 1;
    case 0x3C2: *val = 0x10; return 1;                   /* a colour monitor answers */
    case 0x3C4: *val = v->seq_idx; return 1;
    case 0x3C5: *val = v->seq[v->seq_idx & 7]; return 1;
    case 0x3C6: *val = v->dac_mask; return 1;
    case 0x3C7: *val = v->dac_reading ? 3 : 0; return 1;
    case 0x3C8: *val = v->dac_wr; return 1;
    case 0x3C9:
        *val = v->dac[v->dac_rd * 3 + v->dac_sub];
        if(++v->dac_sub == 3){ v->dac_sub = 0; v->dac_rd++; }
        return 1;
    case 0x3CC: *val = v->misc; return 1;
    case 0x3CE: *val = v->gc_idx; return 1;
    case 0x3CF: *val = v->gc[v->gc_idx & 15]; return 1;
    case 0x3B4: case 0x3D4: *val = v->crtc_idx; return 1;
    case 0x3B5: case 0x3D5: *val = v->crtc[v->crtc_idx & 31]; return 1;
    case 0x3BA: case 0x3DA: 
        v->retrace ^= 0x01; v->attr_flip = 0;
        *val = v->retrace;
        if(v->vs_reads){ v->vs_reads--; *val |= 0x09; }
        return 1;
    }
    return 0;
}
int vga_out(vga_t *v, uint16_t port, uint8_t b){
    switch(port){
    case 0x3C0:
        if(!v->attr_flip) v->attr_idx = b & 0x3F; else v->attr[v->attr_idx & 31] = b;
        v->attr_flip ^= 1;
        return 1;
    case 0x3C2: v->misc = b; return 1;
    case 0x3C4: v->seq_idx = b; return 1;
    case 0x3C5: v->seq[v->seq_idx & 7] = b; return 1;
    case 0x3C6: v->dac_mask = b; return 1;
    case 0x3C7: v->dac_rd = b; v->dac_sub = 0; v->dac_reading = 1; return 1;
    case 0x3C8: v->dac_wr = b; v->dac_sub = 0; v->dac_reading = 0; return 1;
    case 0x3C9:
        v->dac[v->dac_wr * 3 + v->dac_sub] = b & 0x3F;
        if(++v->dac_sub == 3){ v->dac_sub = 0; v->dac_wr++; }
        return 1;
    case 0x3CE: v->gc_idx = b; return 1;
    case 0x3CF: v->gc[v->gc_idx & 15] = b; return 1;
    case 0x3B4: case 0x3D4: v->crtc_idx = b; return 1;
    case 0x3B5: case 0x3D5:
        if((v->crtc[0x11] & 0x80) && (v->crtc_idx & 31) < 8){   /* 0-7 are locked, but for one bit */
            if((v->crtc_idx & 31) == 7) v->crtc[7] = (uint8_t)((v->crtc[7] & ~0x10) | (b & 0x10));
            return 1;
        }
        v->crtc[v->crtc_idx & 31] = b;
        return 1;
    case 0x3BA: case 0x3DA: return 1;
    }
    return 0;
}

/* ── the window at A0000h ─────────────────────────────────────────── */
/* memory map select: 0 and 1 put the card at A0000h; 2 and 3 put it at
   B0000h or B8000h, and then nothing answers here */
static int mapped(const vga_t *v){ return !(v->gc[6] & 8); }

uint8_t vga_rd(vga_t *v, uint32_t off){
    const uint8_t *p;
    off &= 0xFFFF;
    if(!mapped(v)) return 0xFF;
    if(v->seq[4] & 8) return v->vram[off];               /* chain-4 */
    p = v->vram + off * 4;
    for(int i = 0; i < 4; i++) v->latch[i] = p[i];
    if(v->gc[5] & 8){                                    /* read mode 1: which pixels are this colour */
        uint8_t r = 0xFF;
        for(int i = 0; i < 4; i++)
            if(v->gc[7] & (1 << i)) r &= (uint8_t)~(p[i] ^ ((v->gc[2] & (1 << i)) ? 0xFF : 0));
        return r;
    }
    return p[v->gc[4] & 3];
}

void vga_wr(vga_t *v, uint32_t off, uint8_t b){
    uint8_t *p, mask = v->seq[2] & 15, bits = v->gc[8];
    int wm = v->gc[5] & 3, rot = v->gc[3] & 7, fn = (v->gc[3] >> 3) & 3;
    off &= 0xFFFF;
    if(!mapped(v)) return;
    if(v->seq[4] & 8){                                   /* chain-4: two address bits pick the plane */
        if(mask & (1 << (off & 3))) v->vram[off] = b;
        return;
    }
    p = v->vram + off * 4;
    if(wm == 1){                                         /* the latches, as they are */
        for(int i = 0; i < 4; i++) if(mask & (1 << i)) p[i] = v->latch[i];
        return;
    }
    if(wm != 2 && rot) b = (uint8_t)((b >> rot) | (b << (8 - rot)));
    if(wm == 3) bits &= b;
    for(int i = 0; i < 4; i++){
        uint8_t d, l = v->latch[i];
        if(!(mask & (1 << i))) continue;
        if(wm == 0)      d = (v->gc[1] & (1 << i)) ? ((v->gc[0] & (1 << i)) ? 0xFF : 0) : b;
        else if(wm == 2) d = (b & (1 << i)) ? 0xFF : 0;
        else             d = (v->gc[0] & (1 << i)) ? 0xFF : 0;
        if(fn == 1) d &= l; else if(fn == 2) d |= l; else if(fn == 3) d ^= l;
        p[i] = (uint8_t)((d & bits) | (l & ~bits));
    }
}

/* ── the picture ──────────────────────────────────────────────────── */
#define K_256 0          /* a byte a pixel                            */
#define K_16  1          /* a bit in each of four planes              */
#define K_4   2          /* the CGA's two bits a pixel, at B8000h     */
#define K_2   3          /* the CGA's one, at B8000h                  */

static int kind(const vga_t *v){
    if(v->gc[5] & 0x40) return K_256;
    if((v->gc[6] & 0x0C) == 0x0C) return (v->gc[5] & 0x20) ? K_4 : K_2;
    return K_16;
}

int vga_graphics(const vga_t *v){ return v->gc[6] & 1; }

void vga_size(const vga_t *v, int *w, int *h){
    int W = (v->crtc[1] + 1) * 8, k = kind(v);
    int H = v->crtc[0x12] + ((v->crtc[7] & 2) ? 256 : 0) + ((v->crtc[7] & 0x40) ? 512 : 0) + 1;
    if(k == K_256) W /= 2;
    if(v->crtc[9] & 0x80) H /= 2;                        /* every line twice */
    if(k == K_256 || k == K_16) H /= (v->crtc[9] & 31) + 1;
    if(W < 8) W = 8;
    if(H < 1) H = 1;
    *w = W > VGA_MAX_W ? VGA_MAX_W : W;
    *h = H > VGA_MAX_H ? VGA_MAX_H : H;
}

/* a 4-bit colour through the attribute controller, to the DAC */
static int attr_dac(const vga_t *v, int c){
    int a = v->attr[c & v->attr[0x12] & 15];
    if(v->attr[0x10] & 0x80) return (a & 0x0F) | ((v->attr[0x14] & 0x0F) << 4);
    return (a & 0x3F) | ((v->attr[0x14] & 0x0C) << 4);
}

void vga_draw(const vga_t *v, const uint8_t *b8000, uint8_t *px, uint32_t pal[256]){
    int w, h, k = kind(v);
    uint32_t start = ((uint32_t)v->crtc[0x0C] << 8) | v->crtc[0x0D], pitch = v->crtc[0x13] * 8u, row;
    int split = v->crtc[0x18] | ((v->crtc[7] & 0x10) << 4) | ((v->crtc[9] & 0x40) << 3), per = 1;
    vga_size(v, &w, &h);
    for(int i = 0; i < 256; i++){
        const uint8_t *d = v->dac + ((k == K_256 ? i : attr_dac(v, i & 15)) & v->dac_mask) * 3;
        #define UP(c) (((uint32_t)(c) << 2) | ((c) >> 4))
        pal[i] = (UP(d[0]) << 16) | (UP(d[1]) << 8) | UP(d[2]);
        #undef UP
    }
    if(!(v->attr_idx & 0x20) || (v->seq[1] & 0x20)){     /* the screen is switched off */
        for(int i = 0; i < 256; i++) pal[i] = 0;
        for(int i = 0; i < w * h; i++) px[i] = 0;
        return;
    }
    if(k == K_4 || k == K_2){
        for(int y = 0; y < h; y++){
            const uint8_t *s = b8000 + ((y & 1) ? 0x2000 : 0);
            uint32_t o = start * 2 + (uint32_t)(y >> 1) * 80u;
            for(int x = 0; x < w; x++, px++){
                uint8_t b;
                if(k == K_4){ b = s[(o + (uint32_t)(x >> 2)) & 0x1FFF]; *px = (b >> (6 - 2 * (x & 3))) & 3; }
                else        { b = s[(o + (uint32_t)(x >> 3)) & 0x1FFF]; *px = (b >> (7 - (x & 7))) & 1; }
            }
        }
        return;
    }
    /* the split is counted in the monitor's lines, not in ours */
    per = ((v->crtc[9] & 31) + 1) * ((v->crtc[9] & 0x80) ? 2 : 1);
    row = start * 4;
    for(int y = 0; y < h; y++){
        if(k == K_256){
            for(int x = 0; x < w; x++) *px++ = v->vram[(row + (uint32_t)x) & (VGA_VRAM - 1)];
        } else {
            for(int x = 0; x < w; x += 8){
                const uint8_t *p = v->vram + ((row + (uint32_t)x / 2) & (VGA_VRAM - 1) & ~3u);
                uint8_t a = p[0], b = p[1], c = p[2], d = p[3];
                for(int i = 7; i >= 0; i--)
                    *px++ = (uint8_t)(((a >> i) & 1) | (((b >> i) & 1) << 1) | (((c >> i) & 1) << 2) | (((d >> i) & 1) << 3));
            }
        }
        row += pitch;
        if((y + 1) * per > split && y * per <= split) row = 0;
    }
}

/* ── a pixel, for INT 10h ─────────────────────────────────────────── */
/* start: where the page begins, in bytes of a plane. Not the one that is
   shown: a program draws on a page before it shows it. */
static uint8_t put_bits(uint8_t old, uint8_t c, int sh, uint8_t m){
    if(c & 0x80) return (uint8_t)(old ^ ((c & m) << sh));
    return (uint8_t)((old & ~(m << sh)) | ((c & m) << sh));
}
void vga_pset(vga_t *v, uint8_t *b8000, uint32_t start, int x, int y, uint8_t c){
    int w, h, k = kind(v);
    uint32_t at;
    vga_size(v, &w, &h);
    if(x < 0 || y < 0 || x >= w || y >= h) return;
    at = start * 4 + (uint32_t)y * v->crtc[0x13] * 8u;
    if(k == K_256){ v->vram[(at + (uint32_t)x) & (VGA_VRAM - 1)] = c; return; }
    if(k == K_16){
        uint8_t *p = v->vram + ((at + (uint32_t)(x >> 3) * 4) & (VGA_VRAM - 1)), b = (uint8_t)(0x80 >> (x & 7));
        for(int i = 0; i < 4; i++){
            if(c & 0x80){ if(c & (1 << i)) p[i] ^= b; }
            else if(c & (1 << i)) p[i] |= b; else p[i] &= (uint8_t)~b;
        }
        return;
    }
    b8000 += ((y & 1) ? 0x2000 : 0) + (y >> 1) * 80;
    if(k == K_4) b8000[x >> 2] = put_bits(b8000[x >> 2], c, 6 - 2 * (x & 3), 3);
    else         b8000[x >> 3] = put_bits(b8000[x >> 3], c, 7 - (x & 7), 1);
}
uint8_t vga_pget(const vga_t *v, const uint8_t *b8000, uint32_t start, int x, int y){
    int w, h, k = kind(v);
    uint32_t at;
    vga_size(v, &w, &h);
    if(x < 0 || y < 0 || x >= w || y >= h) return 0;
    at = start * 4 + (uint32_t)y * v->crtc[0x13] * 8u;
    if(k == K_256) return v->vram[(at + (uint32_t)x) & (VGA_VRAM - 1)];
    if(k == K_16){
        const uint8_t *p = v->vram + ((at + (uint32_t)(x >> 3) * 4) & (VGA_VRAM - 1));
        int s = 7 - (x & 7);
        return (uint8_t)(((p[0] >> s) & 1) | (((p[1] >> s) & 1) << 1) | (((p[2] >> s) & 1) << 2) | (((p[3] >> s) & 1) << 3));
    }
    b8000 += ((y & 1) ? 0x2000 : 0) + (y >> 1) * 80;
    if(k == K_4) return (b8000[x >> 2] >> (6 - 2 * (x & 3))) & 3;
    return (b8000[x >> 3] >> (7 - (x & 7))) & 1;
}
