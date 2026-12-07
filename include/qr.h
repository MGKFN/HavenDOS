#pragma once
#include "types.h"

/* v0.9.15.2 -- QR codes (shell/qr.c): byte mode, level M, versions 1-10 */
#define QR_MAX 57      /* version 10 is 57 modules square */

/* text into out[size*size] (1 = dark); the version, or -1 if too long */
int qr_encode(const char *text, uint8_t *out, int *size);
