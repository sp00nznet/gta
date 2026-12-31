/* gta2_android_pad_parse (src/android/gta2_android_pad.c, built here with
 * GTA2_PAD_PARSE_ONLY: the line parser without SDL) against good lines, the
 * range edges and malformed lines. Built and run on the Mac by
 * tools/android/host_tests.sh. */
#include <stdio.h>
#include <string.h>
#include "gta2_android_pad.h"

static int s_fail;

static void good(const char *line, uint64_t seq, unsigned buttons, int lx, int ly, int ms) {
    gta2_pad_line p;
    memset(&p, 0x5a, sizeof p);
    if (!gta2_android_pad_parse(line, &p)) {
        printf("android pad: \"%s\" refused, should parse\n", line);
        s_fail++;
        return;
    }
    if (p.seq != seq || p.buttons != buttons || p.lx != lx || p.ly != ly || p.ms != ms) {
        printf("android pad: \"%s\" read as %llu %x %d %d %d\n", line, (unsigned long long)p.seq, p.buttons, p.lx, p.ly,
               p.ms);
        s_fail++;
    }
}

static void bad(const char *line) {
    gta2_pad_line p;
    if (gta2_android_pad_parse(line, &p)) {
        printf("android pad: \"%s\" parsed, should be refused\n", line);
        s_fail++;
    }
}

int main(void) {
    int n = 0;
    good("1765540000123 1 0 0 250\n", 1765540000123ull, 0x1, 0, 0, 250); n++;
    good("1765540000123 0x1 0 0 250\r\n", 1765540000123ull, 0x1, 0, 0, 250); n++;
    good("7 0000 0 -32768 5000", 7, 0, 0, -32768, 5000); n++;
    good("18446744073709551615 7fff 32767 -32768 30000", 18446744073709551615ull, 0x7fff, 32767, -32768, 30000); n++;
    good("  9\t1000  -1 1 1 ", 9, 0x1000, -1, 1, 1); n++;
    good("0 4000 0 0 1", 0, 0x4000, 0, 0, 1); n++;

    bad(""); n++;
    bad("\n"); n++;
    bad("1 1 0 0"); n++;                     /* a field missing */
    bad("1 1 0 0 250 9"); n++;               /* one too many */
    bad("1 1 0 0 0"); n++;                   /* MS under 1 */
    bad("1 1 0 0 30001"); n++;               /* MS over 30000 */
    bad("1 8000 0 0 250"); n++;              /* bit 15: no such button */
    bad("1 1 32768 0 250"); n++;             /* LX over */
    bad("1 1 0 -32769 250"); n++;            /* LY under */
    bad("-1 1 0 0 250"); n++;                /* SEQ signed */
    bad("18446744073709551616 1 0 0 250"); n++;   /* SEQ over 64 bits */
    bad("1 g 0 0 250"); n++;                 /* BUTTONS not hex */
    bad("1 0x 0 0 250"); n++;
    bad("1 1 0 0 250ms"); n++;               /* trailing letters */
    bad("1 1 0.5 0 250"); n++;
    bad("a 1 0 0 250"); n++;
    bad("1 -1 0 0 250"); n++;                /* BUTTONS signed */
    bad("1 1 0 0 250\n2 1 0 0 250"); n++;    /* two lines */

    if (s_fail) {
        printf("android pad: %d of %d cases FAILED\n", s_fail, n);
        return 1;
    }
    printf("android pad: %d lines parsed or refused as they should\n", n);
    return 0;
}
