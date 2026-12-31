/* android_sha256 (src/android/android_sha256.c) against the FIPS 180-4
 * example vectors: the empty message, "abc", the 448-bit two-block message
 * and one million 'a' fed in one call. Built and run on the Mac by
 * tools/android/host_tests.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "android_sha256.h"

static int check(const char *what, const void *data, size_t n, const char *want) {
    uint8_t out[32];
    char hex[65];
    android_sha256(data, n, out);
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", out[i]);
    if (strcmp(hex, want) != 0) {
        fprintf(stderr, "android_sha256: %s: got %s, want %s\n", what, hex, want);
        return 1;
    }
    return 0;
}

int main(void) {
    int bad = 0;
    bad += check("empty", "", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    bad += check("abc", "abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    static const char two[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    bad += check("448 bits", two, sizeof two - 1, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    size_t n = 1000000;
    char *a = malloc(n);
    if (!a) { fprintf(stderr, "android_sha256: no memory for the million\n"); return 1; }
    memset(a, 'a', n);
    bad += check("a million a", a, n, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    free(a);
    if (bad) return 1;
    printf("android_sha256: 4 vectors ok\n");
    return 0;
}
