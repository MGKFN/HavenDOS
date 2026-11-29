/* tests/test_updsig.c -- v0.9.11: signed updates (fs/upd_sig.c).
   version-literal-file-ok: the versions here are signed test messages.
   Vectors from tools/ed25519_sign.py with a test key; the check is
   Monocypher's, so this is Python's Ed25519 and Monocypher agreeing. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "updsig_fixtures.inc"
#define upd_pubkey fix_pub_unused
#include "../include/update_key.h"
#undef upd_pubkey
#define upd_pubkey fix_pub
#define UPD_KEY_H_DONE
#include "../fs/upd_sig.c"

static int pass, fail;
static void ck(const char *what, int ok, long got)
{
    if (ok) { pass++; printf("  ok    %s\n", what); }
    else { fail++; printf("  FAIL  %s  (got %ld)\n", what, got); }
}

int main(void)
{
    printf("test_updsig: fs/upd_sig.c (Ed25519 over version, size, SHA-512)\n");
    uint8_t *k = malloc(FIX_KLEN);
    for (int i = 0; i < FIX_KLEN; i++) k[i] = (uint8_t)((i * 7 + 3) & 255);
    uint8_t bad[64];

    ck("signed by the key, the same kernel, version and size: GOOD",
       upd_sig_check(k, FIX_KLEN, "0.9.11", 1, fix_sig) == UPD_SIG_GOOD, 0);
    ck("no sig= at all: NONE (the caller asks)",
       upd_sig_check(k, FIX_KLEN, "0.9.11", 0, fix_sig) == UPD_SIG_NONE, 0);
    ck("a sig= that did not parse: BAD, not NONE",
       upd_sig_check(k, FIX_KLEN, "0.9.11", -1, fix_sig) == UPD_SIG_BAD, 0);
    k[1234] ^= 1;
    ck("one bit of the kernel changed: BAD",
       upd_sig_check(k, FIX_KLEN, "0.9.11", 1, fix_sig) == UPD_SIG_BAD, 0);
    k[1234] ^= 1;
    ck("the same kernel offered as another version: BAD",
       upd_sig_check(k, FIX_KLEN, "0.9.12", 1, fix_sig) == UPD_SIG_BAD, 0);
    ck("the same kernel cut one byte short: BAD",
       upd_sig_check(k, FIX_KLEN - 1, "0.9.11", 1, fix_sig) == UPD_SIG_BAD, 0);
    ck("signed by another key: BAD",
       upd_sig_check(k, FIX_KLEN, "0.9.11", 1, fix_sig_other_key) == UPD_SIG_BAD, 0);
    memcpy(bad, fix_sig, 64); bad[63] ^= 0x80;
    ck("a signature with a bit flipped: BAD",
       upd_sig_check(k, FIX_KLEN, "0.9.11", 1, bad) == UPD_SIG_BAD, 0);
    ck("the release key is 32 bytes and named by its first 8 hex digits",
       strlen(upd_sig_key_id()) == 8 && sizeof fix_pub_unused == 32, 0);
    free(k);
    printf("\n%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}
