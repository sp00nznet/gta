/* GTA2 on Android (docs/android.md): SHA-256 (FIPS 180-4) in place of the
 * Mac's CommonCrypto CC_SHA256, for gta2_hd.c's style and image checks. */
#ifndef ANDROID_SHA256_H
#define ANDROID_SHA256_H
#include <stddef.h>
#include <stdint.h>

/* The digest of the n bytes at data, into out. */
void android_sha256(const void *data, size_t n, uint8_t out[32]);

#endif
