/* shell/passhash.c -- see include/passhash.h.
 *
 * Until 0.9.21 a password was kept as a 32-bit djb2 number without a salt.
 * About one in four billion strings has the same number, so a program finds
 * one that opens the account in under a minute. The SHA-256 here is
 * BearSSL's, which the kernel has for HTTPS. */
#include "types.h"
#include "string.h"
#include "passhash.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"

extern uint32_t boot_ms(void);
extern void tlsb_entropy(unsigned char out[32]);       /* net/tls_bear.c */

/* HMAC's two halves with the key already in, copied for every round */
static void hmac_key(const char *pw, br_sha256_context *in, br_sha256_context *out)
{
    uint8_t k[64], b[64];
    size_t n = strlen(pw);
    memset(k, 0, sizeof k);
    if (n > 64) { br_sha256_init(in); br_sha256_update(in, pw, n); br_sha256_out(in, k); }
    else memcpy(k, pw, n);
    for (int i = 0; i < 64; i++) b[i] = k[i] ^ 0x36;
    br_sha256_init(in); br_sha256_update(in, b, 64);
    for (int i = 0; i < 64; i++) b[i] = k[i] ^ 0x5c;
    br_sha256_init(out); br_sha256_update(out, b, 64);
    memset(k, 0, sizeof k); memset(b, 0, sizeof b);
}

void ph_pbkdf2(const char *pw, const uint8_t *salt, int salt_len, uint32_t rounds, uint8_t out[PH_KEY])
{
    static const uint8_t one[4] = { 0, 0, 0, 1 };
    br_sha256_context in, ou, c;
    uint8_t u[32];
    hmac_key(pw, &in, &ou);
    c = in; br_sha256_update(&c, salt, (size_t)salt_len); br_sha256_update(&c, one, 4); br_sha256_out(&c, u);
    c = ou; br_sha256_update(&c, u, 32); br_sha256_out(&c, u);
    memcpy(out, u, 32);
    for (uint32_t r = 1; r < rounds; r++) {
        c = in; br_sha256_update(&c, u, 32); br_sha256_out(&c, u);
        c = ou; br_sha256_update(&c, u, 32); br_sha256_out(&c, u);
        for (int i = 0; i < 32; i++) out[i] ^= u[i];
    }
    memset(&in, 0, sizeof in); memset(&ou, 0, sizeof ou); memset(&c, 0, sizeof c); memset(u, 0, sizeof u);
}

uint32_t ph_rounds(void)
{
    static uint32_t rounds;
    if (rounds) return rounds;
    uint8_t s[PH_SALT] = { 0 }, k[PH_KEY];
    uint32_t t0 = boot_ms(), done = 0, ms;
    do { ph_pbkdf2("measure", s, PH_SALT, 2000, k); done += 2000; ms = boot_ms() - t0; } while (ms < 20 && done < 100000);
    rounds = ms ? done / ms * 200u : 600000u;
    rounds = rounds / 1000u * 1000u;
    if (rounds < 50000u) rounds = 50000u;
    if (rounds > 600000u) rounds = 600000u;
    return rounds;
}

void ph_salt(uint8_t salt[PH_SALT])
{
    unsigned char r[32];
    tlsb_entropy(r);
    memcpy(salt, r, PH_SALT);
}

int ph_same(const uint8_t *a, const uint8_t *b, int n)
{
    uint8_t d = 0;
    for (int i = 0; i < n; i++) d |= a[i] ^ b[i];
    return d == 0;
}

uint32_t ph_tag(const uint8_t salt[PH_SALT], uint32_t legacy)
{
    uint8_t v[4] = { (uint8_t)legacy, (uint8_t)(legacy >> 8), (uint8_t)(legacy >> 16), (uint8_t)(legacy >> 24) }, h[32];
    br_sha256_context c;
    br_sha256_init(&c); br_sha256_update(&c, salt, PH_SALT); br_sha256_update(&c, v, 4); br_sha256_out(&c, h);
    return (uint32_t)h[0] | (uint32_t)h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24;
}
