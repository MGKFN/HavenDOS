/* ════════════════════════════════════════════════════════════════════
   emu/pcbios.c -- the PC around emu/cpu86.c.  v0.9.7.

   include/pcbios.h has the overview. This file is the BIOS -- written
   as C behind a real interrupt vector table, so guest code that hooks
   INT 9 or INT 1Ch and chains to the old vector works the way it did
   on the hardware -- and the handful of chips an old boot sector
   expects to find: the 8259 (IRQ 0 and 1), the 8253's channel 0, the
   8042's data and status ports and the 6845's cursor registers.

   THE ROM. Every vector points into segment F000 at a stub:

       0F FF nn  CF          most services: the trap, then IRET
       FB 0F FF 16 CF        INT 16h: STI first, because the wait for a
                             key is satisfied by IRQ 1, and an INT has
                             just cleared IF -- without the STI a guest
                             waiting for a key would wait for ever
       0F FF 08 CD 1C CF     INT 08h: the tick, then the user hook 1Ch
       INT 09h               reads the key and offers it to INT 15h AH=4Fh
                             first, where a game may listen (kbd_isr)

   A service that has to wait (a key not pressed yet) returns BIOS_WAIT
   and the CPU re-runs the same trap later, so nothing here blocks:
   the window keeps drawing and HavenDOS keeps multitasking.

   GRAPHICS (1.1.0). INT 10h sets every standard mode up to 13h on the
   VGA of emu/vgacard.c, writes text and pixels into them, and loads
   the palette. Text in a graphics mode is drawn with the two fonts in
   this ROM, which a program can also ask for the address of.

   WHAT IS NOT HERE. VESA modes, loading a font of one's own into text
   mode, the printer ports, a speaker, DOS (INT 21h): a system that is a
   DOS brings its own. Each one that a guest asks for is named in
   the notice line rather than ignored silently.
   ════════════════════════════════════════════════════════════════════ */
#include "pcbios.h"

#define ROM_SEG    0xF000
#define STUB_BASE  0x1000          /* F000:1000 + vector * 8 */
#define DPT_OFF    0x0F00          /* the floppy parameter table */
#define KBD_OFF    0x0F20          /* INT 9 */
#define BDA        0x400
#define FONT8_OFF  0xA000          /* F000: the 8x8 font, 256 characters */
#define FONT14_OFF 0xA800          /* the 8x14 one: the next, less two lines */
#define FONT16_OFF 0xB800          /* and the 8x16 one */
#define FONT8_OLD  0xFA6E          /* where the 1981 PC had the first 128 */

/* the BDA fields used here */
#define BDA_EQUIP    0x10
#define BDA_MEMKB    0x13
#define BDA_SHIFT    0x17
#define BDA_KHEAD    0x1A
#define BDA_KTAIL    0x1C
#define BDA_KBUF     0x1E          /* 16 words, 0x1E..0x3D */
#define BDA_KEND     0x3E
#define BDA_MODE     0x49
#define BDA_COLS     0x4A
#define BDA_PAGESZ   0x4C
#define BDA_PAGEOFF  0x4E
#define BDA_CURPOS   0x50          /* 8 pages, col then row */
#define BDA_CURSHAPE 0x60
#define BDA_PAGE     0x62
#define BDA_CRTC     0x63
#define BDA_TICKS    0x6C
#define BDA_MIDNIGHT 0x70
#define BDA_NHD      0x75
#define BDA_KSTART   0x80
#define BDA_KSTOP    0x82
#define BDA_ROWS     0x84
#define BDA_CHARH    0x85

#define TICKS_PER_DAY 0x1800B0u

static void copy(uint8_t *d, const uint8_t *s, uint32_t n){ while(n--) *d++ = *s++; }
static void fill(uint8_t *d, uint8_t v, uint32_t n){ while(n--) *d++ = v; }

static void say(pc_t *p, const char *a, int n, const char *b){
    /* "a" + two hex digits (if n >= 0) + "b", into the notice line */
    int i = 0;
    static const char hx[] = "0123456789ABCDEF";
    while(a && *a && i < PC_NOTICE_LEN - 1) p->notice[i++] = *a++;
    if(n >= 0 && i < PC_NOTICE_LEN - 3){
        p->notice[i++] = hx[(n >> 4) & 15]; p->notice[i++] = hx[n & 15];
    }
    while(b && *b && i < PC_NOTICE_LEN - 1) p->notice[i++] = *b++;
    p->notice[i] = 0;
    p->notices++;
}

static uint8_t  b8 (pc_t *p, uint32_t o){ return emu86_rd8(&p->cpu, BDA + o); }
static uint16_t b16(pc_t *p, uint32_t o){ return emu86_rd16(&p->cpu, BDA + o); }
static void wb8 (pc_t *p, uint32_t o, uint8_t v){ emu86_wr8(&p->cpu, BDA + o, v); }
static void wb16(pc_t *p, uint32_t o, uint16_t v){ emu86_wr16(&p->cpu, BDA + o, v); }

static uint8_t bcd(int v){ return (uint8_t)(((v / 10) << 4) | (v % 10)); }

/* ── disks ────────────────────────────────────────────────────────── */
void pc_geometry(uint32_t bytes, int floppy, int *c, int *h, int *s){
    if(floppy){
        /* the standard formats by size; anything else -- a bare boot
           image like K-DOS's 25 KB -- is put on a 1.44 MB disk, which
           is what it was copied onto to boot it */
        if(bytes == 368640)       { *c = 40; *h = 2; *s = 9;  }
        else if(bytes == 737280)  { *c = 80; *h = 2; *s = 9;  }
        else if(bytes == 1228800) { *c = 80; *h = 2; *s = 15; }
        else if(bytes == 2949120) { *c = 80; *h = 2; *s = 36; }
        else                      { *c = 80; *h = 2; *s = 18; }
        return;
    }
    *h = 16; *s = 63;
    *c = (int)(bytes / (16u * 63u * 512u));
    if(*c < 1) *c = 1;
}

/* drive -> its buffer and geometry, or 0 if there is no such drive */
static uint8_t *drive(pc_t *p, uint8_t dl, uint32_t *size, int *c, int *h, int *s){
    if(dl == 0x00 && p->fd){ *size = p->fd_size; *c = p->fd_c; *h = p->fd_h; *s = p->fd_s; return p->fd; }
    if(dl == 0x80 && p->hd){ *size = p->hd_size; *c = p->hd_c; *h = p->hd_h; *s = p->hd_s; return p->hd; }
    return 0;
}

static void ret_cf(pc_t *p, int err){ emu86_ret_flag(&p->cpu, F_CF, err); }

static void int13(pc_t *p){
    emu86_t *e = &p->cpu;
    uint8_t ah = (uint8_t)(e->r[R_AX] >> 8), al = (uint8_t)e->r[R_AX];
    uint8_t dl = (uint8_t)e->r[R_DX], dh = (uint8_t)(e->r[R_DX] >> 8);
    uint8_t cl = (uint8_t)e->r[R_CX], ch = (uint8_t)(e->r[R_CX] >> 8);
    uint32_t size; int C, H, S;
    uint8_t *d = drive(p, dl, &size, &C, &H, &S);
    uint8_t st = 0;
#ifdef PCBIOS_TRACE
    PCBIOS_TRACE("int13 ah=%02X al=%02X ch=%02X cl=%02X dh=%02X dl=%02X es:bx=%04X:%04X\n",
                 ah, al, ch, cl, dh, dl, e->sr[S_ES], e->r[R_BX]);
#endif

    switch(ah){
    case 0x00:                                         /* reset */
        st = d ? 0 : 0x01; break;
    case 0x01:                                         /* last status */
        e->r[R_AX] = (uint16_t)(p->last_status << 8);
        ret_cf(p, p->last_status != 0);
        return;
    case 0x02: case 0x03: case 0x04: {                 /* read write verify */
        int cyl = ch | ((cl & 0xC0) << 2), sec = cl & 0x3F, head = dh;
        uint32_t lba, n = al, off;
        uint16_t bx = e->r[R_BX];
        if(!d){ st = 0x80; break; }                    /* timeout: no drive */
        if(sec < 1 || sec > S || head >= H || cyl >= C || n == 0){ st = 0x04; break; }
        lba = ((uint32_t)cyl * (uint32_t)H + (uint32_t)head) * (uint32_t)S + (uint32_t)(sec - 1);
        if((lba + n) * 512u > size){ st = 0x04; break; }
        if(ah != 0x04){
            for(uint32_t i = 0; i < n * 512u; i++){
                off = lba * 512u + i;
                uint32_t a = emu86_lin(e->sr[S_ES], (uint16_t)(bx + i));
                if(ah == 0x02) emu86_wr8(e, a, d[off]);
                else           d[off] = emu86_rd8(e, a);
            }
            if(ah == 0x03 && dl == 0x80) p->hd_dirty = 1;
        }
        e->r[R_AX] = (uint16_t)(n);                    /* AH=0, AL=count */
        p->last_status = 0;
        ret_cf(p, 0);
        return; }
    case 0x08:                                         /* parameters */
        if(!d){ st = 0x01; break; }
        e->r[R_CX] = (uint16_t)((((C - 1) & 0xFF) << 8) | (((C - 1) >> 2) & 0xC0) | S);
        e->r[R_DX] = (uint16_t)(((H - 1) << 8) | (dl & 0x80 ? 1 : 1));
        if(!(dl & 0x80)){
            e->r[R_BX] = (uint16_t)((e->r[R_BX] & 0xFF00) | (S == 36 ? 5 : S == 18 ? 4 : S == 15 ? 2 : 3));
            e->sr[S_ES] = ROM_SEG; e->r[R_DI] = DPT_OFF;
        }
        e->r[R_AX] = 0; p->last_status = 0; ret_cf(p, 0);
        return;
    case 0x15:                                         /* drive type */
        if(!d){ e->r[R_AX] = 0; ret_cf(p, 0); return; }
        if(dl & 0x80){
            uint32_t sectors = size / 512u;
            e->r[R_AX] = 0x0300;
            e->r[R_CX] = (uint16_t)(sectors >> 16); e->r[R_DX] = (uint16_t)sectors;
        } else e->r[R_AX] = 0x0100;                    /* no change line */
        ret_cf(p, 0);
        return;
    case 0x16: st = 0; break;                          /* not changed */
    case 0x41: st = 0x01; break;                       /* no extensions */
    default:
        say(p, "INT 13h AH=", ah, "h is not provided");
        st = 0x01;
    }
    p->last_status = st;
    e->r[R_AX] = (uint16_t)((st << 8) | (st ? 0 : al));
    ret_cf(p, st != 0);
}

/* ── video ────────────────────────────────────────────────────────── */
static int cols(pc_t *p){ int c = b16(p, BDA_COLS); return c && c <= 132 ? c : 80; }   /* the guest can write it */
static int rows(pc_t *p){ int r = b8(p, BDA_ROWS) + 1; return r > 1 ? r : 25; }
static uint32_t vram(pc_t *p){ return p->mode == 7 ? 0xB0000u : 0xB8000u; }
static uint32_t cell(pc_t *p, int page, int x, int y){
    return vram(p) + (uint32_t)page * b16(p, BDA_PAGESZ) + (uint32_t)(y * cols(p) + x) * 2u;
}
/* ── text in a graphics mode: drawn, pixel by pixel ─ (1.1.0) ─────── */
static int gfx(const pc_t *p){ return p->mode > 3 && p->mode != 7; }
static int charh(pc_t *p){ int h = b16(p, BDA_CHARH); return h == 8 || h == 14 ? h : 16; }
static uint8_t *b8000(pc_t *p){ return p->mem + 0xB8000u; }
static uint8_t glyph(const pc_t *p, int ch, int h, int row){
    return p->mem[0xF0000 + (h == 8 ? FONT8_OFF + ch * 8 : FONT16_OFF + ch * 16 + (h == 14 ? 1 : 0)) + row];
}
/* where a page of a graphics mode begins. Mode 13h and the CGA's have one */
static uint32_t gpage(pc_t *p, int page){ return p->mode >= 0x0D && p->mode <= 0x10 ? (uint32_t)page * b16(p, BDA_PAGESZ) : 0; }

static void gfx_char(pc_t *p, int page, int x, int y, uint8_t ch, uint8_t at){
    int h = charh(p), x0 = x * 8, y0 = y * h;
    for(int r = 0; r < h; r++){
        uint8_t bits = glyph(p, ch, h, r);
        for(int i = 0; i < 8; i++){
            int on = bits & (0x80 >> i);
            /* bit 7 of the colour draws the letter over what is there */
            if((at & 0x80) && p->mode != 0x13){ if(on) vga_pset(&p->vga, b8000(p), gpage(p, page), x0 + i, y0 + r, at); }
            else vga_pset(&p->vga, b8000(p), gpage(p, page), x0 + i, y0 + r, on ? at : 0);
        }
    }
}
static uint8_t gfx_read(pc_t *p, int page, int x, int y){
    int h = charh(p);
    uint8_t rows_[16];
    for(int r = 0; r < h; r++){
        rows_[r] = 0;
        for(int i = 0; i < 8; i++)
            if(vga_pget(&p->vga, b8000(p), gpage(p, page), x * 8 + i, y * h + r)) rows_[r] |= (uint8_t)(0x80 >> i);
    }
    for(int c = 32; c < 288; c++){                     /* a space first, not the empty NUL */
        int r = 0;
        while(r < h && glyph(p, c & 255, h, r) == rows_[r]) r++;
        if(r == h) return (uint8_t)c;
    }
    return 0;
}

static void cursor_get(pc_t *p, int page, int *x, int *y){
    *x = b8(p, BDA_CURPOS + page * 2); *y = b8(p, BDA_CURPOS + page * 2 + 1);
}
static void cursor_set(pc_t *p, int page, int x, int y){
    wb8(p, BDA_CURPOS + page * 2, (uint8_t)x); wb8(p, BDA_CURPOS + page * 2 + 1, (uint8_t)y);
    if(page == b8(p, BDA_PAGE)){
        uint16_t pos = (uint16_t)(y * cols(p) + x);
        p->vga.crtc[0x0E] = (uint8_t)(pos >> 8); p->vga.crtc[0x0F] = (uint8_t)pos;
    }
}

static void scroll(pc_t *p, int up, int n, uint8_t attr, int r0, int c0, int r1, int c1){
    int page = b8(p, BDA_PAGE), C = cols(p), R = rows(p);
    if(r1 >= R) r1 = R - 1;
    if(c1 >= C) c1 = C - 1;
    if(r0 > r1 || c0 > c1) return;
    int h = r1 - r0 + 1;
    if(n == 0 || n > h) n = h;
    if(gfx(p)){
        int ch = charh(p), top = r0 * ch, H = h * ch, N = n * ch;
        for(int i = 0; i < H; i++){
            int dst = up ? top + i : top + H - 1 - i, src = up ? dst + N : dst - N;
            int have = up ? src < top + H : src >= top;
            for(int x = c0 * 8; x < (c1 + 1) * 8; x++)
                vga_pset(&p->vga, b8000(p), gpage(p, page), x, dst, have ? vga_pget(&p->vga, b8000(p), gpage(p, page), x, src)
                                                         : p->mode == 0x13 ? attr : attr & 0x7F);
        }
        return;
    }
    for(int i = 0; i < h; i++){
        int dst = up ? r0 + i : r1 - i;
        int src = up ? dst + n : dst - n;
        for(int x = c0; x <= c1; x++){
            uint32_t a = cell(p, page, x, dst);
            if((up && src <= r1) || (!up && src >= r0)){
                uint32_t b = cell(p, page, x, src);
                emu86_wr16(&p->cpu, a, emu86_rd16(&p->cpu, b));
            } else emu86_wr16(&p->cpu, a, (uint16_t)((attr << 8) | ' '));
        }
    }
}

static void teletype(pc_t *p, int page, uint8_t ch, int attr){
    int x, y, C = cols(p), R = rows(p);
    cursor_get(p, page, &x, &y);
    switch(ch){
    case 7:  break;                                    /* no speaker */
    case 8:  if(x > 0) x--; break;
    case 10: y++; break;
    case 13: x = 0; break;
    default: {
        uint32_t a = cell(p, page, x, y);
        if(gfx(p)) gfx_char(p, page, x, y, ch, (uint8_t)attr);
        else {
            emu86_wr8(&p->cpu, a, ch);
            if(attr >= 0) emu86_wr8(&p->cpu, a + 1, (uint8_t)attr);
        }
        if(++x >= C){ x = 0; y++; }
    } }
    if(y >= R){
        /* the new line takes the attribute of the cell at the cursor */
        uint8_t at = gfx(p) ? 0 : emu86_rd8(&p->cpu, cell(p, page, x < C ? x : 0, R - 1) + 1);
        scroll(p, 1, 1, at, 0, 0, R - 1, C - 1);
        y = R - 1;
    }
    cursor_set(p, page, x, y);
}

static void set_vec(pc_t *p, int v, uint16_t off){
    p->mem[v * 4] = (uint8_t)off; p->mem[v * 4 + 1] = (uint8_t)(off >> 8);
    p->mem[v * 4 + 2] = 0x00;     p->mem[v * 4 + 3] = 0xF0;
}

static void set_mode(pc_t *p, int mode, int keep){
    int text = mode <= 3 || mode == 7, w = 640, h = 400, ch = 16;
    if(vga_set_mode(&p->vga, mode) < 0){
        say(p, "the program asked for video mode ", mode, "h, which a VGA does not have");
        mode = 3; text = 1;
        vga_set_mode(&p->vga, 3);
    }
    p->mode = mode;
    if(!text){
        vga_size(&p->vga, &w, &h);
        ch = h <= 200 ? 8 : h == 350 ? 14 : 16;
        if(!keep){
            /* a CGA mode is at B8000h, the others in the card */
            if(mode <= 6) fill(b8000(p), 0, 0x4000);
            else fill(p->vga.vram, 0, VGA_VRAM);
        }
    }
    wb8(p, BDA_MODE, (uint8_t)p->mode);
    wb16(p, BDA_COLS, (uint16_t)(text ? (p->mode <= 1 ? 40 : 80) : w / 8));
    wb16(p, BDA_PAGESZ, (uint16_t)(text ? (p->mode <= 1 ? 2048 : 4096) : mode <= 6 ? 0x4000 : mode == 0x0D ? 0x2000 :
                                   mode == 0x0E ? 0x4000 : mode == 0x10 ? 0x8000 : 0xA000));
    wb16(p, BDA_PAGEOFF, 0);
    wb8(p, BDA_PAGE, 0);
    wb8(p, BDA_ROWS, (uint8_t)(text ? 24 : h / ch - 1));
    wb16(p, BDA_CHARH, (uint16_t)ch);
    wb16(p, BDA_CURSHAPE, 0x0607);
    set_vec(p, 0x43, ch == 8 ? FONT8_OFF : ch == 14 ? FONT14_OFF : FONT16_OFF);
    if(text){ p->vga.crtc[0x0A] = 0x06; p->vga.crtc[0x0B] = 0x07; }
    for(int i = 0; i < 8; i++) cursor_set(p, i, 0, 0);
    if(text && !keep)
        for(uint32_t a = 0; a < 0x8000u; a += 2)
            emu86_wr16(&p->cpu, vram(p) + a, 0x0720);
}

/* INT 10h AH=10h: the palette and the 256 colours */
static void int10_palette(pc_t *p){
    emu86_t *e = &p->cpu;
    vga_t *v = &p->vga;
    uint8_t al = (uint8_t)e->r[R_AX], bh = (uint8_t)(e->r[R_BX] >> 8), bl = (uint8_t)e->r[R_BX];
    uint16_t cx = e->r[R_CX], dx = e->r[R_DX];
    uint32_t n = cx;
    switch(al){
    case 0x00: v->attr[bl & 31] = bh; break;
    case 0x01: v->attr[0x11] = bh; break;
    case 0x02: for(int i = 0; i < 17; i++) v->attr[i < 16 ? i : 0x11] = emu86_rd8(e, emu86_lin(e->sr[S_ES], (uint16_t)(dx + i))); break;
    case 0x03: v->attr[0x10] = (uint8_t)((v->attr[0x10] & ~8) | (bl & 1 ? 8 : 0)); break;
    case 0x07: e->r[R_BX] = (uint16_t)((v->attr[bl & 31] << 8) | bl); break;
    case 0x08: e->r[R_BX] = (uint16_t)((v->attr[0x11] << 8) | bl); break;
    case 0x09: for(int i = 0; i < 17; i++) emu86_wr8(e, emu86_lin(e->sr[S_ES], (uint16_t)(dx + i)), v->attr[i < 16 ? i : 0x11]); break;
    case 0x10:
        v->dac[bl * 3] = (dx >> 8) & 0x3F; v->dac[bl * 3 + 1] = (cx >> 8) & 0x3F; v->dac[bl * 3 + 2] = cx & 0x3F;
        break;
    case 0x12: case 0x17:
        if(n > 256) n = 256;
        for(uint32_t i = 0; i < n * 3; i++){
            uint32_t a = emu86_lin(e->sr[S_ES], (uint16_t)(dx + i)), d = (bl * 3u + i) % 768u;
            if(al == 0x12) v->dac[d] = emu86_rd8(e, a) & 0x3F; else emu86_wr8(e, a, v->dac[d]);
        }
        break;
    case 0x13:
        if(bl == 0) v->attr[0x10] = (uint8_t)((v->attr[0x10] & 0x7F) | (bh & 1 ? 0x80 : 0));
        else v->attr[0x14] = (v->attr[0x10] & 0x80) ? bh & 15 : (bh & 3) << 2;
        break;
    case 0x15:
        e->r[R_DX] = (uint16_t)((v->dac[bl * 3] << 8) | (dx & 0xFF));
        e->r[R_CX] = (uint16_t)((v->dac[bl * 3 + 1] << 8) | v->dac[bl * 3 + 2]);
        break;
    case 0x18: v->dac_mask = bl; break;
    case 0x19: e->r[R_BX] = (uint16_t)((bh << 8) | v->dac_mask); break;
    case 0x1A: e->r[R_BX] = (uint16_t)((v->attr[0x14] << 8) | (v->attr[0x10] >> 7)); break;
    case 0x1B:                                         /* to greys */
        for(uint32_t i = 0; i < n && i < 256; i++){
            uint8_t *d = v->dac + ((bl + i) & 255) * 3;
            d[0] = d[1] = d[2] = (uint8_t)((d[0] * 77u + d[1] * 151u + d[2] * 28u) >> 8);
        }
        break;
    }
}

/* INT 10h AX=1130h: where a font is */
static void int10_font(pc_t *p){
    emu86_t *e = &p->cpu;
    uint16_t seg = ROM_SEG, off = FONT16_OFF;
    switch(e->r[R_BX] >> 8){
    case 0: off = emu86_rd16(e, 0x1F * 4); seg = emu86_rd16(e, 0x1F * 4 + 2); break;
    case 1: off = emu86_rd16(e, 0x43 * 4); seg = emu86_rd16(e, 0x43 * 4 + 2); break;
    case 2: case 5: off = FONT14_OFF; break;
    case 3: off = FONT8_OFF; break;
    case 4: off = FONT8_OFF + 1024; break;
    }
    e->sr[S_ES] = seg; e->r[R_BP] = off;
    e->r[R_CX] = b16(p, BDA_CHARH);
    e->r[R_DX] = (uint16_t)((e->r[R_DX] & 0xFF00) | b8(p, BDA_ROWS));
}

/* text with letters of h lines: 400 lines of picture hold more of them */
static void text_rows(pc_t *p, int h){
    int n = 400 / h;
    wb8(p, BDA_ROWS, (uint8_t)(n - 1));
    wb16(p, BDA_CHARH, (uint16_t)h);
    wb16(p, BDA_PAGESZ, (uint16_t)((n * cols(p) * 2 + 0xFF) & ~0xFF));
    p->vga.crtc[0x09] = (uint8_t)((p->vga.crtc[0x09] & 0xE0) | (h - 1));
}

static void int10(pc_t *p){
    emu86_t *e = &p->cpu;
    uint8_t ah = (uint8_t)(e->r[R_AX] >> 8), al = (uint8_t)e->r[R_AX];
    uint8_t bh = (uint8_t)(e->r[R_BX] >> 8), bl = (uint8_t)e->r[R_BX];
    int x, y;
    switch(ah){
    case 0x00: set_mode(p, al & 0x7F, al & 0x80); break;
    case 0x01:
        wb16(p, BDA_CURSHAPE, e->r[R_CX]);
        if(gfx(p)) break;
        p->vga.crtc[0x0A] = (uint8_t)(e->r[R_CX] >> 8); p->vga.crtc[0x0B] = (uint8_t)e->r[R_CX];
        break;
    case 0x02: cursor_set(p, bh & 7, e->r[R_DX] & 0xFF, e->r[R_DX] >> 8); break;
    case 0x03:
        cursor_get(p, bh & 7, &x, &y);
        e->r[R_DX] = (uint16_t)((y << 8) | x);
        e->r[R_CX] = b16(p, BDA_CURSHAPE);
        break;
    case 0x05:
        wb8(p, BDA_PAGE, al & 7);
        wb16(p, BDA_PAGEOFF, (uint16_t)((al & 7) * b16(p, BDA_PAGESZ)));
        if(gfx(p)){ p->vga.crtc[0x0C] = b8(p, BDA_PAGEOFF + 1); p->vga.crtc[0x0D] = b8(p, BDA_PAGEOFF); }
        break;
    case 0x06: case 0x07:
        scroll(p, ah == 0x06, al, bh, e->r[R_CX] >> 8, e->r[R_CX] & 0xFF,
               e->r[R_DX] >> 8, e->r[R_DX] & 0xFF);
        break;
    case 0x08: {
        cursor_get(p, bh & 7, &x, &y);
        e->r[R_AX] = gfx(p) ? gfx_read(p, bh & 7, x, y) : emu86_rd16(e, cell(p, bh & 7, x, y));
        break; }
    case 0x09: case 0x0A: {
        int n = e->r[R_CX], C = cols(p), R = rows(p);
        cursor_get(p, bh & 7, &x, &y);
        for(int i = 0; i < n; i++){
            int cx = x + i, cy = y + cx / C; cx %= C;
            if(cy >= R) break;
            if(gfx(p)){ gfx_char(p, bh & 7, cx, cy, al, bl); continue; }
            uint32_t a = cell(p, bh & 7, cx, cy);
            emu86_wr8(e, a, al);
            if(ah == 0x09) emu86_wr8(e, a + 1, bl);
        }
        break; }
    case 0x0B:                                         /* the CGA's palette */
        if(bh == 0){
            p->vga.attr[0x11] = bl & 15;
            if(p->mode == 4 || p->mode == 5) p->vga.attr[0] = (uint8_t)((bl & 7) | ((bl & 8) << 1));
        } else if(p->mode == 4 || p->mode == 5){
            for(int i = 1; i < 4; i++) p->vga.attr[i] = (uint8_t)((i * 2 + (bl & 1)) | 0x10);
        }
        break;
    case 0x0C:
        if(gfx(p)) vga_pset(&p->vga, b8000(p), gpage(p, bh & 7), e->r[R_CX], e->r[R_DX], al);
        break;
    case 0x0D:
        e->r[R_AX] = (uint16_t)((e->r[R_AX] & 0xFF00) | (gfx(p) ? vga_pget(&p->vga, b8000(p), gpage(p, bh & 7), e->r[R_CX], e->r[R_DX]) : 0));
        break;
    case 0x10: int10_palette(p); break;
    case 0x11:
        if(al == 0x30) int10_font(p);
        else if(!gfx(p)) switch(al){                   /* 1.1.0: 28 or 50 lines of text */
            case 0x11: text_rows(p, 14); break;
            case 0x12: text_rows(p, 8); break;
            case 0x14: text_rows(p, 16); break;
        }
        break;                                         /* loading one of its own: not kept */
    case 0x0E: teletype(p, b8(p, BDA_PAGE), al, gfx(p) ? bl : -1); break;
    case 0x0F:
        e->r[R_AX] = (uint16_t)((cols(p) << 8) | p->mode);
        e->r[R_BX] = (uint16_t)((b8(p, BDA_PAGE) << 8) | bl);
        break;
    case 0x12:                                         /* EGA info */
        if(bl == 0x10){ e->r[R_BX] = 0x0003; e->r[R_CX] = 0x0009; }
        break;
    case 0x13: {                                       /* write string */
        int page = bh & 7, cnt = e->r[R_CX];
        uint16_t bp = e->r[R_BP];
        int ox, oy;
        cursor_get(p, page, &ox, &oy);
        cursor_set(p, page, e->r[R_DX] & 0xFF, e->r[R_DX] >> 8);
        for(int i = 0; i < cnt; i++){
            uint8_t ch = emu86_rd8(e, emu86_lin(e->sr[S_ES], bp++));
            int at = bl;
            if(al & 2) at = emu86_rd8(e, emu86_lin(e->sr[S_ES], bp++));
            teletype(p, page, ch, (ch == 7 || ch == 8 || ch == 10 || ch == 13) ? -1 : at);
        }
        if(!(al & 1)) cursor_set(p, page, ox, oy);
        break; }
    case 0x1A:                                         /* display code */
        if(al == 0){ e->r[R_AX] = 0x001A; e->r[R_BX] = 0x0008; }
        break;
    case 0x4F: case 0xFE: case 0xFF: break;            /* VESA and TopView: asked for, not here */
    default:
        say(p, "INT 10h AH=", ah, "h is not provided");
    }
}

/* ── keyboard ─────────────────────────────────────────────────────── */
static int kbuf_put(pc_t *p, uint16_t v){
    uint16_t head = b16(p, BDA_KHEAD), tail = b16(p, BDA_KTAIL);
    uint16_t next = (uint16_t)(tail + 2);
    if(next >= b16(p, BDA_KSTOP)) next = b16(p, BDA_KSTART);
    if(next == head) return 0;                         /* full: beep, drop */
    wb16(p, tail, v);
    wb16(p, BDA_KTAIL, next);
    return 1;
}

static void int16(pc_t *p, int *wait){
    emu86_t *e = &p->cpu;
    uint8_t ah = (uint8_t)(e->r[R_AX] >> 8);
    uint16_t head = b16(p, BDA_KHEAD), tail = b16(p, BDA_KTAIL);
    switch(ah){
    case 0x00: case 0x10:
        if(head == tail){ *wait = 1; return; }
        e->r[R_AX] = b16(p, head);
        head = (uint16_t)(head + 2);
        if(head >= b16(p, BDA_KSTOP)) head = b16(p, BDA_KSTART);
        wb16(p, BDA_KHEAD, head);
        return;
    case 0x01: case 0x11:
        if(head == tail){ emu86_ret_flag(e, F_ZF, 1); return; }
        e->r[R_AX] = b16(p, head);
        emu86_ret_flag(e, F_ZF, 0);
        return;
    case 0x02: case 0x12:
        e->r[R_AX] = (uint16_t)((e->r[R_AX] & 0xFF00) | b8(p, BDA_SHIFT));
        return;
    case 0x05:                                         /* stuff a key */
        e->r[R_AX] = (uint16_t)(kbuf_put(p, e->r[R_CX]) ? 0 : 1);
        return;
    default:
        say(p, "INT 16h AH=", ah, "h is not provided");
    }
}

/* the default IRQ 1 handler: what the 8042 holds, into the buffer */
/* US layout. Index = scancode; unshifted and shifted. */
static const char k_low[] =
    "\0\x1b" "1234567890-=\b\t" "qwertyuiop[]\r\0" "asdfghjkl;'`\0\\" "zxcvbnm,./\0*\0 ";
static const char k_up[] =
    "\0\x1b" "!@#$%^&*()_+\b\t" "QWERTYUIOP{}\r\0" "ASDFGHJKL:\"~\0|" "ZXCVBNM<>?\0*\0 ";

static void int09(pc_t *p){
    uint8_t sc = (uint8_t)p->cpu.r[R_AX], bit = 0;     /* as INT 15h left it */
    if(sc != p->port60)                                /* another key than the one pressed */
        p->key_ascii = sc < sizeof(k_low) - 1 ? (uint8_t)k_low[sc] : 0;
    switch(sc & 0x7F){                                 /* 0040:0017, what is held */
    case 0x36: bit = 1; break;
    case 0x2A: bit = 2; break;
    case 0x1D: bit = 4; break;
    case 0x38: bit = 8; break;
    }
    if(bit) wb8(p, BDA_SHIFT, (uint8_t)(sc & 0x80 ? b8(p, BDA_SHIFT) & ~bit : b8(p, BDA_SHIFT) | bit));
    else if(!(sc & 0x80)) kbuf_put(p, (uint16_t)((sc << 8) | p->key_ascii));
    p->obf = 0;
    emu86_eoi(&p->cpu);
}

static int scan_of(int ascii, uint8_t *sc){
    for(int i = 1; i < (int)sizeof(k_low) - 1; i++)
        if(k_low[i] == ascii || k_up[i] == ascii){ *sc = (uint8_t)i; return 1; }
    return 0;
}

static void kq(pc_t *p, uint8_t sc, uint8_t ascii){
    int next = (p->kq_tail + 1) % PC_KEYQ;
    if(next == p->kq_head) return;
    p->keyq[p->kq_tail] = (uint16_t)((sc << 8) | ascii);
    p->kq_tail = next;
}

/* 1.1.0: Shift and Ctrl go down before the key and up after it. The BIOS
   never needed them, it is handed the character; a system that reads the
   keyboard itself, as ELKS does, saw every capital as a small letter. */
void pc_key(pc_t *p, int key){
    uint8_t sc = 0, ascii = 0, shift = 0, ctrl = 0;
    /* HavenDOS's Enter is '\n'; a PC's is CR, scancode 1Ch. Taken as
       Ctrl+J by the line below, it reached K-DOS as a line feed and
       the login never ended -- found by harness/retro_boot.py, since
       the native suite had been typing 13. Ctrl+J itself is the price. */
    if(key == '\n') key = '\r';
    if(key >= 0x100){                                  /* extended: 0x100|scancode */
        sc = (uint8_t)key;
        if(sc >= 0x80) return;                         /* HavenDOS-only codes */
    } else if(key >= 1 && key <= 26 && key != 8 && key != 9 && key != 13){
        ascii = (uint8_t)key; ctrl = 0x1D;             /* Ctrl+letter */
        scan_of('a' + key - 1, &sc);
    } else {
        ascii = (uint8_t)key;
        if(!scan_of(key, &sc)) return;
        if(k_low[sc] != key) shift = 0x2A;
    }
    if((p->kq_head - p->kq_tail - 1 + PC_KEYQ) % PC_KEYQ < 8) return;    /* all of it or none */
    /* the person holds one down (pc_scan): it stays down. A character that
       needs no Shift on this keyboard gets it let go, and down again. */
    int held = key < 0x100 && !ctrl && !shift ? p->kmods & 9 : 0;
    if(shift && (p->kmods & 9)) shift = 0;
    if(ctrl && (p->kmods & 2)) ctrl = 0;
    if(held & 1) kq(p, 0xAA, 0);
    if(held & 8) kq(p, 0xB6, 0);
    if(ctrl) kq(p, ctrl, 0);
    if(shift) kq(p, shift, 0);
    kq(p, sc, ascii);
    kq(p, sc | 0x80, 0);
    if(shift) kq(p, shift | 0x80, 0);
    if(ctrl) kq(p, ctrl | 0x80, 0);
    if(held & 1) kq(p, 0x2A, 0);
    if(held & 8) kq(p, 0x36, 0);
}

/* The key itself, down and up: set 1 codes, 0x80 added for the ones with
   an E0 in front. For a host that knows them: a game sees a key held. The
   character is the US keyboard's, as this PC's BIOS would have it. */
void pc_scan(pc_t *p, int code, int down){
    uint8_t sc = (uint8_t)(code & 0x7F), a = 0;
    int mod = sc == 0x2A ? 1 : sc == 0x36 ? 8 : sc == 0x1D ? 2 : sc == 0x38 ? 4 : 0;
    int room = (p->kq_head - p->kq_tail - 1 + PC_KEYQ) % PC_KEYQ;
    if(!sc || room < (down ? 32 : 1)) return;          /* always room to let a key go */
    if(mod){ if(down) p->kmods |= mod; else p->kmods &= ~mod; }
    else if(down && code == 0x9C) a = '\r';
    else if(down && code < 0x80 && sc < (int)sizeof(k_low) - 1){
        a = (uint8_t)((p->kmods & 9) ? k_up[sc] : k_low[sc]);
        if(p->kmods & 4) a = 0;
        else if(p->kmods & 2) a = a == '\r' ? 10 : a == 8 ? 127 : (a | 32) >= 'a' && (a | 32) <= 'z' ? a & 31 : 0;
    }
    kq(p, (uint8_t)(down ? sc : sc | 0x80), a);
}

int pc_keys_waiting(const pc_t *p){ return p->kq_head != p->kq_tail; }

/* one scancode into the 8042 and IRQ 1, if the last one was taken */
static void kbd_feed(pc_t *p){
    if(p->obf || (p->cpu.irq_pending & 2) || (p->cpu.irq_service & 2)) return;
    if(p->kq_head != p->kq_tail){
        uint16_t k = p->keyq[p->kq_head];
        p->kq_head = (p->kq_head + 1) % PC_KEYQ;
        p->port60 = (uint8_t)(k >> 8); p->key_ascii = (uint8_t)k;
    } else return;
    p->obf = 1;
    emu86_irq(&p->cpu, 1);
}

/* ── time ─────────────────────────────────────────────────────────── */
static void int1a(pc_t *p){
    emu86_t *e = &p->cpu;
    uint8_t ah = (uint8_t)(e->r[R_AX] >> 8);
    int y, mo, d, h, mi, s;
    switch(ah){
    case 0x00: {
        uint32_t t = emu86_rd16(e, BDA + BDA_TICKS) | ((uint32_t)emu86_rd16(e, BDA + BDA_TICKS + 2) << 16);
        e->r[R_CX] = (uint16_t)(t >> 16); e->r[R_DX] = (uint16_t)t;
        e->r[R_AX] = b8(p, BDA_MIDNIGHT);
        wb8(p, BDA_MIDNIGHT, 0);
        return; }
    case 0x01:
        wb16(p, BDA_TICKS, e->r[R_DX]); wb16(p, BDA_TICKS + 2, e->r[R_CX]);
        return;
    case 0x02:
        p->host->rtc(p->hctx, &y, &mo, &d, &h, &mi, &s);
        e->r[R_CX] = (uint16_t)((bcd(h) << 8) | bcd(mi));
        e->r[R_DX] = (uint16_t)(bcd(s) << 8);
        ret_cf(p, 0);
        return;
    case 0x04:
        p->host->rtc(p->hctx, &y, &mo, &d, &h, &mi, &s);
        e->r[R_CX] = (uint16_t)((bcd(y / 100) << 8) | bcd(y % 100));
        e->r[R_DX] = (uint16_t)((bcd(mo) << 8) | bcd(d));
        ret_cf(p, 0);
        return;
    case 0x03: case 0x05: ret_cf(p, 0); return;        /* set: accepted, kept by the host's clock */
    default:
        say(p, "INT 1Ah AH=", ah, "h is not provided");
        ret_cf(p, 1);
    }
}

static void int08(pc_t *p){
    uint32_t t = emu86_rd16(&p->cpu, BDA + BDA_TICKS) |
                 ((uint32_t)emu86_rd16(&p->cpu, BDA + BDA_TICKS + 2) << 16);
    if(++t >= TICKS_PER_DAY){ t = 0; wb8(p, BDA_MIDNIGHT, 1); }
    wb16(p, BDA_TICKS, (uint16_t)t); wb16(p, BDA_TICKS + 2, (uint16_t)(t >> 16));
    emu86_eoi(&p->cpu);
}

/* ── the trap ─────────────────────────────────────────────────────── */
static int bios(void *ctx, emu86_t *e, uint8_t v){
    pc_t *p = (pc_t *)ctx;
    uint8_t ah = (uint8_t)(e->r[R_AX] >> 8);
    int wait = 0;
    switch(v){
    case 0x00: say(p, "the program divided by zero", -1, ""); break;
    case 0x08: int08(p); break;
    case 0x09: int09(p); break;
    case 0x10: int10(p); break;
    case 0x11: e->r[R_AX] = b16(p, BDA_EQUIP); break;
    case 0x12: e->r[R_AX] = b16(p, BDA_MEMKB); break;
    case 0x13: int13(p); break;
    case 0x15:
        if(ah == 0x4F){ ret_cf(p, 1); break; }         /* nobody took the key */
        if(ah == 0x86){                                /* wait CX:DX microseconds (1.1.0) */
            uint32_t now = p->host->now_ms(p->hctx);
            if(!p->waiting){
                p->waiting = 1;
                p->wait_end = now + (((uint32_t)e->r[R_CX] << 16) | e->r[R_DX]) / 1000u;
            }
            e->flags |= F_IF;                          /* the clock runs on meanwhile */
            if((int32_t)(p->wait_end - now) > 0) return BIOS_WAIT;
            p->waiting = 0;
            ret_cf(p, 0);
            break;
        }
        if(ah == 0x88){ e->r[R_AX] = 0; ret_cf(p, 0); break; }   /* no extended memory */
        e->r[R_AX] = (uint16_t)((e->r[R_AX] & 0x00FF) | 0x8600);
        ret_cf(p, 1);
        break;
    case 0x16: int16(p, &wait); if(wait) return BIOS_WAIT; break;
    case 0x17: e->r[R_AX] = (uint16_t)((e->r[R_AX] & 0xFF) | 0x3000); break;  /* no printer */
    case 0x14: e->r[R_AX] = (uint16_t)((e->r[R_AX] & 0xFF) | 0x8000); break;  /* no serial  */
    case 0x18:
        say(p, "nothing left to boot (INT 18h)", -1, "");
        p->stop = 1;
        break;
    case 0x19: return BIOS_REBOOT;
    case 0x1A: int1a(p); break;
    case 0x1C: case 0x1B: case 0x05: case 0x01: case 0x03: case 0x04:
        break;                                         /* nobody listening */
    case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x0E: case 0x0F:
        emu86_eoi(e); break;                           /* spurious IRQs */
    case 0x21:
        say(p, "the program called DOS (INT 21h AH=", ah, "h); there is no DOS here");
        ret_cf(p, 1);
        break;
    default:
        say(p, "INT ", v, "h is not provided");
        ret_cf(p, 1);
    }
    return BIOS_DONE;
}

/* ── COM1 and its mouse ─ (1.1.0) ──────────────────────────────────── */
#define SER_IO 0x3F8
static void ser_push(pc_t *p, uint8_t b){
    int next = (p->ser_tail + 1) % 16;
    if(next == p->ser_head) return;
    p->ser_q[p->ser_tail] = b; p->ser_tail = next;
}
/* the next byte into the UART, and IRQ 4 if the guest asked for it */
static void ser_feed(pc_t *p){
    if(!p->ser_full && p->ser_head == p->ser_tail && (p->ser_dx || p->ser_dy || (p->ser_buttons & 0x80)) && p->ser_used){
        int dx = p->ser_dx, dy = p->ser_dy;
        if(dx > 127) dx = 127;
        if(dx < -128) dx = -128;
        if(dy > 127) dy = 127;
        if(dy < -128) dy = -128;
        p->ser_dx -= dx; p->ser_dy -= dy; p->ser_buttons &= 0x7F;
        ser_push(p, (uint8_t)(0x40 | ((p->ser_buttons & 1) << 5) | ((p->ser_buttons & 2) << 3) |
                              (((uint8_t)dy >> 6) << 2) | ((uint8_t)dx >> 6)));
        ser_push(p, (uint8_t)(dx & 0x3F));
        ser_push(p, (uint8_t)(dy & 0x3F));
    }
    if(!p->ser_full && p->ser_head != p->ser_tail){
        p->ser_rbr = p->ser_q[p->ser_head]; p->ser_head = (p->ser_head + 1) % 16;
        p->ser_full = 1;
        if((p->ser_ier & 1) && (p->ser_mcr & 8)) emu86_irq(&p->cpu, 4);
    }
}
static uint8_t ser_in(pc_t *p, int r){
    switch(r){
    case 0:
        if(p->ser_lcr & 0x80) return p->ser_dll;
        p->ser_full = 0;
        return p->ser_rbr;
    case 1: return p->ser_lcr & 0x80 ? p->ser_dlm : p->ser_ier;
    case 2: return (p->ser_full && (p->ser_ier & 1)) ? 4 : 1;
    case 3: return p->ser_lcr;
    case 4: return p->ser_mcr;
    case 5: return (uint8_t)(0x60 | p->ser_full);      /* always ready to send, to nobody */
    case 6: return 0xB0;                               /* carrier, ready, clear to send */
    default: return p->ser_scr;
    }
}
static void ser_out(pc_t *p, int r, uint8_t v){
    switch(r){
    case 0: if(p->ser_lcr & 0x80) p->ser_dll = v; break;
    case 1:
        if(p->ser_lcr & 0x80){ p->ser_dlm = v; break; }
        p->ser_ier = v & 15;
        if((v & 1) && p->ser_full && (p->ser_mcr & 8)) emu86_irq(&p->cpu, 4);
        break;
    case 3: p->ser_lcr = v; break;
    case 4:
        /* power comes from RTS and DTR: raised, the mouse wakes and says M */
        if((v & 3) == 3 && (p->ser_mcr & 3) != 3){
            p->ser_head = p->ser_tail = 0; p->ser_dx = p->ser_dy = 0;
            p->ser_used = 1;
            /* only to a driver that waits for it: one that has the interrupt
               on already, as ELKS, would read it as the start of a movement
               and be a byte off from then on */
            if(!(p->ser_ier & 1)) ser_push(p, 'M');
        }
        if((v & 3) != 3) p->ser_used = 0;
        p->ser_mcr = v & 31;
        break;
    case 7: p->ser_scr = v; break;
    }
}
void pc_mouse(pc_t *p, int dx, int dy, int buttons){
    if(!pc_mouse_on(p)) return;
    p->ser_dx += dx; p->ser_dy += dy;
    if((p->ser_buttons & 3) != (buttons & 3)) p->ser_buttons = (uint8_t)((buttons & 3) | 0x80);
}
int pc_mouse_on(const pc_t *p){ return p->ser_used && (p->ser_ier & 1); }

/* the clock chip an AT has, as pc386.c's */
static uint8_t cmos(pc_t *p){
    int y, mo, d, h, mi, s;
    p->host->rtc(p->hctx, &y, &mo, &d, &h, &mi, &s);
    switch(p->cmos_idx & 0x7F){
    case 0x00: return bcd(s);
    case 0x02: return bcd(mi);
    case 0x04: return bcd(h);
    case 0x06: return 1;
    case 0x07: return bcd(d);
    case 0x08: return bcd(mo);
    case 0x09: return bcd(y % 100);
    case 0x0A: return 0x26;
    case 0x0B: return 0x02;
    case 0x0D: return 0x80;
    case 0x10: return 0x40;                            /* A: is a 1.44 MB drive */
    case 0x15: return 0x80; case 0x16: return 0x02;    /* 640 KB */
    case 0x32: return bcd(y / 100);
    }
    return 0;
}

/* ── ports ────────────────────────────────────────────────────────── */
static uint8_t in8(void *ctx, uint16_t port){
    pc_t *p = (pc_t *)ctx;
    uint8_t v;
    if((port & 0xFFF8) == SER_IO) return ser_in(p, port & 7);
    if(vga_in(&p->vga, port, &v)) return v;
    switch(port){
    case 0x71: return cmos(p);
    case 0x20: return 0;
    case 0x21: return p->cpu.irq_mask;
    case 0x40: {                                       /* channel 0, counting down */
        uint16_t c = p->pit_latch;
        uint8_t r = (p->pit_lohi & 1) ? (uint8_t)(c >> 8) : (uint8_t)c;
        p->pit_lohi ^= 1;
        if(!(p->pit_lohi & 1)) p->pit_latch = (uint16_t)(p->pit_latch - 37);
        return r; }
    case 0x60: p->obf = 0; return p->port60;
    case 0x61: p->port61 ^= 0x10; return p->port61;   /* refresh toggles */
    case 0x64: return (uint8_t)(p->obf ? 0x1D : 0x1C);
    default: return 0xFF;                              /* nothing there */
    }
}

static void out8(void *ctx, uint16_t port, uint8_t v){
    pc_t *p = (pc_t *)ctx;
    if((port & 0xFFF8) == SER_IO){ ser_out(p, port & 7, v); return; }
    if(vga_out(&p->vga, port, v)) return;
    switch(port){
    case 0x70: p->cmos_idx = v; break;
    case 0x20: if(v == 0x20) emu86_eoi(&p->cpu); break;
    case 0x21: p->cpu.irq_mask = v; break;
    case 0x43: p->pit_cmd = v; p->pit_lohi = 0; break;
    case 0x40: {
        /* a new divisor for the tick: games speed the timer up */
        static uint16_t lo;
        if(!(p->pit_lohi & 1)){ lo = v; p->pit_lohi |= 1; break; }
        p->pit_lohi &= (uint8_t)~1;
        uint32_t div = (uint32_t)lo | ((uint32_t)v << 8);
        if(div == 0) div = 65536;
        p->tick_us = div * 1000000u / 1193182u;
        if(p->tick_us < 1000) p->tick_us = 1000;      /* at most 1000 a second */
        break; }
    case 0x61: p->port61 = v; break;
    default: break;
    }
}

static const emu86_host_t cpu_host = { in8, out8, bios };

/* ── bring-up ─────────────────────────────────────────────────────── */
static void rom_put(pc_t *p, uint32_t off, const uint8_t *b, int n){
    copy(p->mem + 0xF0000u + off, b, (uint32_t)n);   /* the ROM: direct */
}

static void build_rom(pc_t *p){
    static const uint8_t dpt[11] = { 0xAF, 0x02, 0x25, 0x02, 0x12, 0x1B, 0xFF, 0x6C, 0xF6, 0x0F, 0x08 };
    fill(p->mem + 0xF0000u, 0xCF, 0x10000u);         /* IRET everywhere */
    for(int v = 0; v < 256; v++){
        uint32_t off = STUB_BASE + (uint32_t)v * 8u;
        uint8_t s[8]; int n = 0;
        if(v == 0x16) s[n++] = 0xFB;                   /* STI: see the header */
        s[n++] = 0x0F; s[n++] = 0xFF; s[n++] = (uint8_t)v;
        if(v == 0x08){ s[n++] = 0xCD; s[n++] = 0x1C; }
        s[n++] = 0xCF;
        rom_put(p, off, s, n);
        p->mem[v * 4 + 0] = (uint8_t)off; p->mem[v * 4 + 1] = (uint8_t)(off >> 8);
        p->mem[v * 4 + 2] = 0x00;         p->mem[v * 4 + 3] = 0xF0;
    }
    {   /* 1.1.0: INT 9 as the AT has it. PUSH AX; IN AL,60h; MOV AH,4Fh; STC;
           INT 15h; JNC taken; the trap; POP AX; IRET; taken: EOI, the same */
        static const uint8_t kbd_isr[] = {
            0x50, 0xE4, 0x60, 0xB4, 0x4F, 0xF9, 0xCD, 0x15, 0x73, 0x05,
            0x0F, 0xFF, 0x09, 0x58, 0xCF, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF };
        rom_put(p, KBD_OFF, kbd_isr, sizeof kbd_isr);
        set_vec(p, 0x09, KBD_OFF);
    }
    /* INT 1Eh is a pointer to the floppy parameters, not code */
    rom_put(p, DPT_OFF, dpt, 11);
    p->mem[0x1E * 4 + 0] = (uint8_t)DPT_OFF; p->mem[0x1E * 4 + 1] = (uint8_t)(DPT_OFF >> 8);
    /* the reset vector, the BIOS date, and the model byte (AT) */
    { static const uint8_t rv[5] = { 0xCD, 0x19, 0xF4, 0xEB, 0xFD };   /* INT 19h; HLT; JMP $-1 */
      rom_put(p, 0xFFF0, rv, 5); }
    rom_put(p, 0xFFF5, (const uint8_t *)"11/17/26", 8);
    {   uint8_t *rom = p->mem + 0xF0000u;
        rp_font_build(rom + FONT16_OFF);
        rp_font8_build(rom + FONT8_OFF, rom + FONT16_OFF);
        rom_put(p, FONT8_OLD, rom + FONT8_OFF, 1024);
        for(uint32_t c = 0; c < 256; c++) rom_put(p, FONT14_OFF + c * 14, rom + FONT16_OFF + c * 16 + 1, 14);
    }
    set_vec(p, 0x1F, FONT8_OFF + 1024);
    p->mem[0xFFFFE] = 0xFC;
}

static void build_bda(pc_t *p){
    int y, mo, d, h, mi, s;
    fill(p->mem + BDA, 0, 256);
    wb16(p, 0x00, SER_IO);              /* COM1 */
    wb16(p, BDA_EQUIP, 0x0221);         /* one floppy, 80x25 colour, one serial port */
    wb16(p, BDA_MEMKB, 640);
    /* offsets within segment 40h, as the real BDA keeps them */
    wb16(p, BDA_KSTART, BDA_KBUF);
    wb16(p, BDA_KSTOP,  BDA_KEND);
    wb16(p, BDA_KHEAD,  BDA_KBUF);
    wb16(p, BDA_KTAIL,  BDA_KBUF);
    wb16(p, BDA_CRTC, 0x3D4);
    wb8(p, BDA_NHD, (uint8_t)(p->hd ? 1 : 0));
    p->host->rtc(p->hctx, &y, &mo, &d, &h, &mi, &s);
    {   /* the tick count since midnight, as the BIOS would have it */
        uint32_t secs = (uint32_t)(h * 3600 + mi * 60 + s);
        uint32_t t = secs * 18u + secs * 2065u / 10000u;
        wb16(p, BDA_TICKS, (uint16_t)t); wb16(p, BDA_TICKS + 2, (uint16_t)(t >> 16));
    }
}

int pc_init(pc_t *p, uint8_t *mem, const pc_host_t *host, void *hctx,
            uint8_t *fd, uint32_t fd_size, uint32_t fd_used,
            uint8_t *hd, uint32_t hd_size){
    fill((uint8_t *)p, 0, sizeof *p);
    p->mem = mem; p->host = host; p->hctx = hctx;
    p->fd = fd; p->fd_size = fd_size;
    p->hd = hd; p->hd_size = hd_size;
    if(fd) pc_geometry(fd_used, 1, &p->fd_c, &p->fd_h, &p->fd_s);
    if(hd) pc_geometry(hd_size, 0, &p->hd_c, &p->hd_h, &p->hd_s);
    /* a floppy's geometry must fit the buffer it is given */
    if(fd && (uint32_t)p->fd_c * (uint32_t)p->fd_h * (uint32_t)p->fd_s * 512u > fd_size)
        p->fd_c = (int)(fd_size / ((uint32_t)p->fd_h * (uint32_t)p->fd_s * 512u));
    return 0;
}

int pc_boot(pc_t *p){
    emu86_t *e = &p->cpu;
    fill(p->mem, 0, EMU86_MEM);
    emu86_reset(e, p->mem, &cpu_host, p);
    e->vga = &p->vga;
    fill((uint8_t *)&p->vga, 0, sizeof p->vga);
    p->ser_ier = p->ser_lcr = p->ser_mcr = p->ser_full = p->ser_buttons = 0;
    p->ser_head = p->ser_tail = p->ser_dx = p->ser_dy = p->ser_used = 0;
    build_rom(p);
    build_bda(p);
    set_mode(p, 3, 0);
    p->tick_us = 54925; p->tick_acc_us = 0;
    p->last_ms = p->host->now_ms(p->hctx);
    p->kq_head = p->kq_tail = 0; p->obf = 0; p->kmods = 0;
    p->stop = 0; p->waiting = 0;

    if(!p->fd || p->fd_size < 512){
        say(p, "there is no disk to boot from", -1, "");
        return -1;
    }
    if(p->fd[510] != 0x55 || p->fd[511] != 0xAA){
        say(p, "the disk has no boot signature (55 AA at offset 510)", -1, "");
        return -1;
    }
    copy(p->mem + 0x7C00, p->fd, 512);
    e->sr[S_CS] = 0; e->ip = 0x7C00;
    e->sr[S_DS] = e->sr[S_ES] = e->sr[S_SS] = 0;
    e->r[R_SP] = 0x7C00;
    e->r[R_DX] = 0x0000;                               /* booted from A: */
    e->flags = F_FIXED | F_IF;
    return 0;
}

int pc_run(pc_t *p, uint32_t budget){
    uint32_t now = p->host->now_ms(p->hctx);
    int r;

    /* the timer: as many ticks as the time that passed, but never a
       backlog -- after a pause behind another window the guest gets
       the last fifth of a second's, not a storm of them */
    if(now - p->last_ms > 200) p->last_ms = now - 200;
    p->tick_acc_us += (now - p->last_ms) * 1000u;
    p->last_ms = now;
    if(p->tick_acc_us > p->tick_us * 64u) p->tick_acc_us = p->tick_us * 64u;

    vga_tick(&p->vga, now);
    kbd_feed(p);
    ser_feed(p);
    /* 1.1.0: in slices, with one owed tick before each, once the last
       has been taken. ELKS runs the timer at 100 Hz: with one tick a
       call its clock went slow whenever the window drew. */
    for(;;){
        uint32_t slice = budget < 20000u ? budget : 20000u;
        if(p->tick_acc_us >= p->tick_us && !((p->cpu.irq_pending | p->cpu.irq_service) & 1)){
            p->tick_acc_us -= p->tick_us; emu86_irq(&p->cpu, 0);
        }
        ser_feed(p);
        r = emu86_run(&p->cpu, slice);
        budget -= slice;
        if(r == EMU_IDLE && p->tick_acc_us >= p->tick_us && budget && !((p->cpu.irq_pending | p->cpu.irq_service | p->cpu.irq_mask) & 1)) continue;
        if(r != EMU_BUDGET || !budget || p->stop) break;
    }
    if(r == EMU_REBOOT){
        say(p, "the program restarted the PC (INT 19h)", -1, "");
        return pc_boot(p) == 0 ? EMU_BUDGET : PC_STOPPED;
    }
    if(p->stop) return PC_STOPPED;
    /* after a key went in, offer the next one straight away */
    kbd_feed(p);
    return r;
}

void pc_screen(const pc_t *p, pc_screen_t *s){
    pc_t *q = (pc_t *)p;
    const uint8_t *crtc = p->vga.crtc;
    uint16_t pos = (uint16_t)((crtc[0x0E] << 8) | crtc[0x0F]);
    s->cols = cols(q); s->rows = rows(q); s->charh = charh(q);
    s->cells = p->mem + vram(q) + b16(q, BDA_PAGEOFF);
    s->cx = pos % s->cols; s->cy = pos / s->cols;
    /* CRTC register 0Ah bit 5, or a start line below the end line, hides it */
    s->cursor_on = !(crtc[0x0A] & 0x20) && (crtc[0x0A] & 0x1F) <= (crtc[0x0B] & 0x1F);
    s->text = !vga_graphics(&p->vga);
    if(!s->text) s->cursor_on = 0;
}
