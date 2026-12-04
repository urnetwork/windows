/*
 * ML-DSA-87 signature verification for the update helper: mldsa-native's
 * single-file build, configured here for ML-DSA-87, verification only (no
 * key generation, no signing, no randomness), portable C (no assembly).
 *
 * SPDX-License-Identifier: MPL-2.0
 */
#define MLD_CONFIG_PARAMETER_SET 87
#define MLD_CONFIG_NAMESPACE_PREFIX urnw_mldsa87_impl
#define MLD_CONFIG_NO_KEYPAIR_API
#define MLD_CONFIG_NO_SIGN_API
#define MLD_CONFIG_NO_RANDOMIZED_API
#define MLD_CONFIG_INTERNAL_API_QUALIFIER static

#include "mldsa/mldsa_native.c"

#include "urnw_mldsa87.h"

/* mldsa_native.h's MLDSA87_BYTES and MLDSA87_PUBLICKEYBYTES; the single-file
 * build clears its macros at its end */
#define URNW_MLDSA87_SIGNATURE_BYTES 4627
#define URNW_MLDSA87_PUBLIC_KEY_BYTES 2592

int urnw_mldsa87_verify(const uint8_t *signature, size_t signature_len, const uint8_t *message,
                        size_t message_len, const uint8_t *context, size_t context_len,
                        const uint8_t *public_key, size_t public_key_len)
{
  if (signature_len != URNW_MLDSA87_SIGNATURE_BYTES ||
      public_key_len != URNW_MLDSA87_PUBLIC_KEY_BYTES ||
      context_len > 255)
  {
    return 0;
  }
  return urnw_mldsa87_impl_verify(signature, message, message_len, context, context_len,
                                  public_key) == 0;
}
