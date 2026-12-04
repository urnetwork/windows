/*
 * ML-DSA-87 signature verification for the update helper
 * (src/Common/ReleaseSignatures.h): mldsa-native, verify only, portable C.
 *
 * SPDX-License-Identifier: MPL-2.0
 */
#ifndef URNW_MLDSA87_H
#define URNW_MLDSA87_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when `signature` is `public_key`'s ML-DSA-87 signature over `message`
 * with the FIPS 204 context `context`; 0 otherwise, also for a signature or
 * key of the wrong size or a context over 255 bytes. */
int urnw_mldsa87_verify(const uint8_t *signature, size_t signature_len, const uint8_t *message,
                        size_t message_len, const uint8_t *context, size_t context_len,
                        const uint8_t *public_key, size_t public_key_len);

#ifdef __cplusplus
}
#endif

#endif
