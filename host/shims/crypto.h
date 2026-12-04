#ifndef GT_CRYPTO_H
#define GT_CRYPTO_H

#include <stddef.h>

#include "arm_rt.h"

#define CRYPTO_SHA256_LEN 32
#define CRYPTO_SHA256_HEX 65

typedef struct { u32 s[8]; u64 n; u8 buf[64]; } Sha256;

void crypto_sha256_init(Sha256 *h);
void crypto_sha256_update(Sha256 *h, const void *p, size_t len);
void crypto_sha256_final(Sha256 *h, u8 out[CRYPTO_SHA256_LEN]);
void crypto_sha256(const void *data, size_t n, u8 out[CRYPTO_SHA256_LEN]);

#endif
