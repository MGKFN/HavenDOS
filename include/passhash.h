/* include/passhash.h -- how a password is kept (shell/passhash.c).
 *
 * PBKDF2-HMAC-SHA256 with 16 random bytes of salt per account: the file
 * says nothing useful about the password, two people with the same one have
 * different lines, and every guess costs as much as a sign-in does. */
#pragma once
#include "types.h"

#define PH_SALT 16
#define PH_KEY  32

void     ph_pbkdf2(const char *pw, const uint8_t *salt, int salt_len, uint32_t rounds, uint8_t out[PH_KEY]);
/* rounds that take about a fifth of a second on this PC (50,000 to 600,000) */
uint32_t ph_rounds(void);
void     ph_salt(uint8_t salt[PH_SALT]);
int      ph_same(const uint8_t *a, const uint8_t *b, int n);      /* takes as long whatever differs */
/* ties a line of .passwd to the account's line in .accounts */
uint32_t ph_tag(const uint8_t salt[PH_SALT], uint32_t legacy);
