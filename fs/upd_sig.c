/* fs/upd_sig.c -- v0.9.11: checking an update's signature (include/upd_sig.h) */
#include "../include/upd_sig.h"
#include "../include/update_key.h"
#include "../third_party/monocypher/monocypher-ed25519.h"

const char *upd_sig_key_id(void){ return UPD_KEY_ID; }

extern void bg_breathe(void) __attribute__((weak));
int upd_sig_check(const uint8_t *img, uint32_t n, const char *version,
                  int have_sig, const uint8_t sig[64])
{
    if (have_sig == 0) return UPD_SIG_NONE;
    if (have_sig != 1 || !img || !version) return UPD_SIG_BAD;

    /* "havendos-update-v1\n" version "\n" size "\n" sha512 */
    uint8_t msg[19 + 32 + 1 + 10 + 1 + 64];
    uint32_t k = 0;
    const char *head = "havendos-update-v1\n";
    while (*head) msg[k++] = (uint8_t)*head++;
    for (uint32_t i = 0; version[i] && i < 32; i++) msg[k++] = (uint8_t)version[i];
    msg[k++] = '\n';
    char num[12]; int d = 0; uint32_t v = n;
    do { num[d++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (d) msg[k++] = (uint8_t)num[--d];
    msg[k++] = '\n';
    /* v0.9.21.1: in pieces, with a turn for the others in between */
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    for (uint32_t i = 0; i < n; i += 65536u) {
        crypto_sha512_update(&c, img + i, n - i < 65536u ? n - i : 65536u);
        if (bg_breathe) bg_breathe();
    }
    crypto_sha512_final(&c, msg + k);
    k += 64;
    return crypto_ed25519_check(sig, upd_pubkey, msg, k) == 0 ? UPD_SIG_GOOD : UPD_SIG_BAD;
}
