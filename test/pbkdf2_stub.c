/**
 * PBKDF2-HMAC-SHA256 for host-based testing, in place of mbedTLS. Checked
 * against published vectors in test_web_auth.c. Not for use in the firmware.
 */

#include "mbedtls/pkcs5.h"
#include <string.h>

typedef struct { uint32_t h[8]; uint8_t buf[64]; size_t used; uint64_t total; } sha_t;

static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2,
};

static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

static void block(sha_t *s, const uint8_t *p)
{
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) {
        w[i] = (uint32_t)p[i*4] << 24 | (uint32_t)p[i*4+1] << 16 | (uint32_t)p[i*4+2] << 8 | p[i*4+3];
    }
    for (int i = 16; i < 64; i++) {
        w[i] = w[i-16] + w[i-7] + (ror(w[i-15],7) ^ ror(w[i-15],18) ^ (w[i-15] >> 3)) +
               (ror(w[i-2],17) ^ ror(w[i-2],19) ^ (w[i-2] >> 10));
    }
    memcpy(v, s->h, sizeof(v));
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = v[7] + (ror(v[4],6) ^ ror(v[4],11) ^ ror(v[4],25)) +
                      ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        uint32_t t2 = (ror(v[0],2) ^ ror(v[0],13) ^ ror(v[0],22)) +
                      ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(&v[1], &v[0], 7 * sizeof(v[0]));
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}

static void sha_init(sha_t *s)
{
    static const uint32_t H[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    memcpy(s->h, H, sizeof(H));
    s->used = 0;
    s->total = 0;
}

static void sha_update(sha_t *s, const uint8_t *p, size_t len)
{
    s->total += len;
    while (len--) {
        s->buf[s->used++] = *p++;
        if (s->used == 64) { block(s, s->buf); s->used = 0; }
    }
}

static void sha_final(sha_t *s, uint8_t out[32])
{
    uint64_t bits = s->total * 8;
    uint8_t b = 0x80;
    sha_update(s, &b, 1);
    b = 0;
    while (s->used != 56) sha_update(s, &b, 1);
    for (int i = 7; i >= 0; i--) { b = (uint8_t)(bits >> (i * 8)); sha_update(s, &b, 1); }
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}

// HMAC of a || b. Keys here are at most one block long.
static void hmac(const uint8_t *key, size_t klen, const uint8_t *a, size_t alen,
                 const uint8_t *b, size_t blen, uint8_t out[32])
{
    uint8_t pad[64];
    sha_t s;
    for (size_t i = 0; i < 64; i++) pad[i] = (i < klen ? key[i] : 0) ^ 0x36;
    sha_init(&s);
    sha_update(&s, pad, 64);
    sha_update(&s, a, alen);
    sha_update(&s, b, blen);
    sha_final(&s, out);
    for (size_t i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5c;
    sha_init(&s);
    sha_update(&s, pad, 64);
    sha_update(&s, out, 32);
    sha_final(&s, out);
}

int mbedtls_pkcs5_pbkdf2_hmac_ext(mbedtls_md_type_t md_type,
                                  const unsigned char *password, size_t plen,
                                  const unsigned char *salt, size_t slen,
                                  unsigned int iteration_count,
                                  uint32_t key_length, unsigned char *output)
{
    // One output block is all the firmware asks for
    if (md_type != MBEDTLS_MD_SHA256 || plen > 64 || key_length != 32) return -1;
    static const uint8_t one[4] = { 0, 0, 0, 1 };
    uint8_t u[32];
    hmac(password, plen, salt, slen, one, sizeof(one), u);
    memcpy(output, u, 32);
    for (unsigned int i = 1; i < iteration_count; i++) {
        hmac(password, plen, u, 32, NULL, 0, u);
        for (int j = 0; j < 32; j++) output[j] ^= u[j];
    }
    return 0;
}
