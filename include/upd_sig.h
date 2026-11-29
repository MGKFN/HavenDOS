#pragma once
#include "types.h"

/* v0.9.11 -- signed updates.
 *
 * An update's manifest may carry  sig=<128 hex digits> : an Ed25519
 * signature by Tech Haven Studios' release key over
 *
 *     "havendos-update-v1\n" <version> "\n" <size, decimal> "\n" <SHA-512 of the kernel>
 *
 * (the last part the 64 raw bytes). The version is inside, so an old
 * signed kernel cannot be offered under a newer number; the size is
 * inside, so it cannot be padded. The public key is
 * include/update_key.h; the private one only signs, in the release
 * workflow (tools/make_iso_manifest.py, secret HAVENDOS_SIGN_KEY).
 *
 * Verification is Monocypher's Ed25519 (third_party/monocypher, CC0/BSD). */

#define UPD_SIG_NONE   0   /* the manifest has no sig=                    */
#define UPD_SIG_GOOD   1   /* signed with the key this kernel trusts      */
#define UPD_SIG_BAD  (-1)  /* signed, but not by that key, or the kernel / */
                           /* version / size differ from what was signed  */

/* have_sig and sig[] as upd_manifest_parse() left them. */
int upd_sig_check(const uint8_t *img, uint32_t n, const char *version,
                  int have_sig, const uint8_t sig[64]);

/* For the screens: the first 8 hex digits of the trusted key. */
const char *upd_sig_key_id(void);
