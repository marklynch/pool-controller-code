/**
 * Mock mbedtls/pkcs5.h for host-based testing, implemented by pbkdf2_stub.c.
 */

#ifndef MBEDTLS_PKCS5_H
#define MBEDTLS_PKCS5_H

#include <stddef.h>
#include <stdint.h>

typedef enum { MBEDTLS_MD_SHA256 = 0x09 } mbedtls_md_type_t;

int mbedtls_pkcs5_pbkdf2_hmac_ext(mbedtls_md_type_t md_type,
                                  const unsigned char *password, size_t plen,
                                  const unsigned char *salt, size_t slen,
                                  unsigned int iteration_count,
                                  uint32_t key_length, unsigned char *output);

#endif // MBEDTLS_PKCS5_H
