/* kernel/mp3.c -- minimp3 (third_party/minimp3, CC0) built into the
   kernel, v0.9.17. x87 floats (no SSE: MINIMP3_NO_SIMD), layer III only.
   The decoder keeps its whole state in the caller's mp3dec_t; one frame
   at a time needs about 16 KB of stack for its scratch, which a task's
   96 KB stack and kernel_poll()'s caller both have. */
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wunused-function"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#define MINIMP3_ONLY_MP3
#include "../third_party/minimp3/minimp3.h"
