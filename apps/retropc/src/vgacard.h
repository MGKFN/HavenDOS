#pragma once
#include "types.h"

/* ════════════════════════════════════════════════════════════════════
   include/vgacard.h -- the VGA in Retro PC's two PCs.  1.1.0.

   Kyan, 30 December 2026, with a photo of BOOT OS on the HP: "This
   happened with 13H mode". BOOT OS had logged in, set mode 13h and
   drawn its desktop, and Retro PC had nothing that could show it.

   emu/vgacard.c is that card: 256 KB of video memory in four planes,
   the sequencer, the graphics controller with its latches and write
   modes, the attribute controller, the CRTC and the 256-colour DAC.
   Both PCs carry one: pc386's kernels program its registers, and
   pcbios's INT 10h does the same for the programs that ask a BIOS.

   WHAT IT SHOWS. Whatever the registers describe, not a list of modes:
   mode 13h and the unchained modes made from it (320x240, 360x480),
   the 16-colour planar modes 0Dh, 0Eh, 10h, 11h and 12h, and the CGA's
   4, 5 and 6. Text modes stay where they were, at B8000h in the PC's
   own memory; vga_graphics() says which of the two is on.

   WHAT IT DOES NOT. No VESA modes, no text font loading (text is drawn
   with the font of the window around it), no smooth panning by single
   pixels, no light pen.

   The planes are kept interleaved -- byte n of plane p is vram[n*4+p]
   -- so a chain-4 address is an index into it, and a mode 13h screen is
   64,000 bytes in a row.
   ════════════════════════════════════════════════════════════════════ */

#define VGA_VRAM   0x40000u
#define VGA_WIN    0xA0000u           /* where the PC sees it: 64 KB  */
#define VGA_WIN_SZ 0x10000u
#define VGA_MAX_W  720
#define VGA_MAX_H  480

typedef struct {
    uint8_t vram[VGA_VRAM];
    uint8_t latch[4];
    uint8_t misc;
    uint8_t seq_idx, seq[8];
    uint8_t gc_idx, gc[16];
    uint8_t attr_idx, attr_flip, attr[32];   /* attr_idx keeps bit 5: the screen is on */
    uint8_t crtc_idx, crtc[32];
    uint8_t dac[768], dac_mask, dac_rd, dac_wr, dac_sub, dac_reading;
    uint8_t retrace;
    uint32_t vs_last; uint8_t vs_reads;      /* the vertical retrace: see vga_tick() */
} vga_t;

/* What time it is, now and then. 70 times a second the card reports a
   vertical retrace in 3DAh, for a few reads of it: a program that waits
   for one is held to that speed, as it was by a monitor. */
void     vga_tick(vga_t *v, uint32_t now_ms);

/* The registers and the DAC as a VGA BIOS leaves them for a mode, 0-7
   and 0Dh-13h. 0, or -1 for a mode this card does not have. The video
   memory is not touched. */
int      vga_set_mode(vga_t *v, int mode);

/* one port. 1 if it is the card's, 0 if it is not */
int      vga_in(vga_t *v, uint16_t port, uint8_t *val);
int      vga_out(vga_t *v, uint16_t port, uint8_t val);

/* the window at A0000h, off = 0..FFFFh */
uint8_t  vga_rd(vga_t *v, uint32_t off);
void     vga_wr(vga_t *v, uint32_t off, uint8_t val);

/* is a graphics mode on, and its size in pixels */
int      vga_graphics(const vga_t *v);
void     vga_size(const vga_t *v, int *w, int *h);

/* the picture: one byte a pixel, w*h of them (at most VGA_MAX_W x
   VGA_MAX_H), and the 256 colours they stand for as 0x00RRGGBB.
   b8000: the PC's memory at B8000h, where the CGA modes live. */
void     vga_draw(const vga_t *v, const uint8_t *b8000, uint8_t *px, uint32_t pal[256]);

/* one pixel, for the BIOS: past the latches, straight into memory.
   Bit 7 of c XORs, except in the 256-colour modes. */
void     vga_pset(vga_t *v, uint8_t *b8000, uint32_t start, int x, int y, uint8_t c);
uint8_t  vga_pget(const vga_t *v, const uint8_t *b8000, uint32_t start, int x, int y);
