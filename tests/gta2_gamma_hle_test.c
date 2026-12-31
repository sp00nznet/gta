/* Exercise the real guest ABI and vtables, not host-side substitutes. */
#include <stdio.h>
#include <string.h>
#include "win32hle.h"
#include "host.h"
#include "ddraw_int.h"
#include "gta2_gamma.h"
#include "gta2_hle_extensions.h"

const recomp_dispatch_entry_t recomp_dispatch_table[1];
const uint32_t recomp_dispatch_count = 0;
static int failures;
static int recorded_bpp, recorded_count;
static uint32_t recorded_pixel;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define VA(p) hle_va(p)

static void record(const uint8_t *pixels, int w, int h, int pitch, int bpp) {
    (void)w; (void)h; (void)pitch;
    recorded_count++;
    recorded_bpp = bpp;
    recorded_pixel = 0;
    memcpy(&recorded_pixel, pixels, bpp == 16 ? 2 : 4);
}

static uint32_t call(const char *name, int count, uint32_t *args) {
    return hle_call_guest(hle_resolve(name), count, args);
}
static uint32_t method(uint32_t obj, int slot, int count, uint32_t *args) {
    return hle_call_guest(MEM32(MEM32(obj) + 4 * slot), count, args);
}
static uint32_t surface(uint32_t dd, int primary) {
    uint32_t *desc = hle_alloc(124), *out = hle_alloc(4);
    desc[0] = 124;
    desc[1] = primary ? 1 : 1 | 2 | 4;
    desc[2] = 2; desc[3] = 2;
    desc[26] = primary ? 0x200 : 0x40;
    uint32_t args[] = {dd, VA(desc), VA(out), 0};
    CHECK(call("IDirectDraw::CreateSurface", 4, args) == 0);
    CHECK(*out != 0);
    return *out;
}
int main(void) {
    recomp_host_init();
    gta2_gamma_start();
    uint32_t *out = hle_alloc(4), create[] = {0, VA(out), 0};
    CHECK(call("DirectDrawCreate", 3, create) == 0);
    uint32_t dd = *out, primary = surface(dd, 1), offscreen = surface(dd, 0);
    uint8_t *iid = hle_alloc(16);
    const uint8_t gamma_iid[16] = {0x3E,0x1C,0xC1,0x69,0x6B,0xB4,0xD1,0x11,0xAD,0x7A,0,0xC0,0x4F,0xC2,0x9B,0x4E};
    memcpy(iid, gamma_iid, 16);
    uint32_t query[] = {primary, VA(iid), VA(out)};
    CHECK(call("IDirectDrawSurface::QueryInterface", 3, query) == 0);
    uint32_t gamma = *out;
    CHECK(gamma && MEM32(gamma + 4) == 1);
    CHECK(MEM32(primary + 4) == 2);
    query[0] = offscreen;
    CHECK(call("IDirectDrawSurface::QueryInterface", 3, query) == 0x80004002u);

    uint16_t (*ramp)[256] = hle_alloc(3 * 256 * 2);
    uint16_t (*saved)[256] = hle_alloc(3 * 256 * 2);
    uint32_t get[] = {gamma, 0, VA(saved)};
    CHECK(method(gamma, 3, 3, get) == 0);
    CHECK(saved[0][255] == 65535 && saved[2][0] == 0);
    for (int c = 0; c < 3; c++)
        for (int i = 0; i < 256; i++) ramp[c][i] = c == 0 ? 65535 : 0;
    uint32_t set[] = {gamma, 0, VA(ramp)};
    CHECK(method(gamma, 4, 3, set) == 0);
    CHECK(method(gamma, 3, 3, get) == 0);
    CHECK(!memcmp(ramp, saved, 3 * 256 * 2));

    /* A second interface sees the display's current ramp, even though it
     * has its own reference count. Null/unknown flags never modify state. */
    query[0] = primary;
    CHECK(call("IDirectDrawSurface::QueryInterface", 3, query) == 0);
    uint32_t other = *out;
    get[0] = other;
    CHECK(method(other, 3, 3, get) == 0);
    CHECK(!memcmp(ramp, saved, 3 * 256 * 2));
    set[1] = 2;
    CHECK(method(gamma, 4, 3, set) == 0x80070057u);
    set[1] = 0; set[2] = 0;
    CHECK(method(gamma, 4, 3, set) == 0x80070057u);
    get[1] = 1;
    CHECK(method(other, 3, 3, get) == 0x80070057u);
    get[1] = 0;
    CHECK(method(other, 3, 3, get) == 0);
    CHECK(!memcmp(ramp, saved, 3 * 256 * 2));

    uint16_t white = 65535;
    const uint8_t *pixels = (const uint8_t *)&white;
    int pitch = 2, bpp = 16;
    CHECK(hle_screen_filter_hook(&pixels, 1, 1, &pitch, &bpp, NULL) == 1);
    CHECK(bpp == 32 && *(const uint32_t *)pixels == 0xFFFF0000);
    CHECK(white == 65535);

    /* The patched presenter must actually invoke the filter before recording,
     * including without a window, and leave the guest surface unchanged. */
    uint8_t *surface_pixels;
    int width, height, surface_pitch, surface_bpp;
    CHECK(hle_dd_surface_pixels(primary, &surface_pixels, &width, &height,
                                 &surface_pitch, &surface_bpp) == 1);
    CHECK(surface_bpp == 16);
    memcpy(surface_pixels, &white, 2);
    hle_screen_frame_hook = record;
    hle_screen_present();
    CHECK(recorded_count == 1 && recorded_bpp == 32 && recorded_pixel == 0xFFFF0000);
    CHECK(*(uint16_t *)surface_pixels == 65535);
    for (int c = 0; c < 3; c++)
        for (int i = 0; i < 256; i++) ramp[c][i] = (uint16_t)(i * 257);
    set[1] = 0; set[2] = VA(ramp);
    CHECK(method(gamma, 4, 3, set) == 0);
    hle_screen_present();
    CHECK(recorded_count == 2 && recorded_bpp == 16 && recorded_pixel == 65535);
    hle_screen_frame_hook = NULL;

    /* QI supports its two actual interfaces, and returns live refcounts. */
    query[0] = gamma;
    CHECK(method(gamma, 0, 3, query) == 0);
    CHECK(*out == gamma && MEM32(gamma + 4) == 2);
    CHECK(method(gamma, 2, 1, &gamma) == 1);
    uint32_t null_query[] = {gamma, VA(iid), 0};
    CHECK(method(gamma, 0, 3, null_query) == 0x80004003u);
    const uint8_t unknown_iid[16] = {0,0,0,0,0,0,0,0,0xC0,0,0,0,0,0,0,0x46};
    memcpy(iid, unknown_iid, 16);
    CHECK(method(gamma, 0, 3, query) == 0 && *out == primary);
    CHECK(call("IDirectDrawSurface::Release", 1, &primary) == 3);
    memset(iid, 0x55, 16);
    CHECK(method(gamma, 0, 3, query) == 0x80004002u && *out == 0);
    CHECK(method(gamma, 1, 1, &gamma) == 2);
    CHECK(method(gamma, 2, 1, &gamma) == 1);
    CHECK(method(gamma, 2, 1, &gamma) == 0);
    CHECK(MEM32(primary + 4) == 2);
    /* The game's surface reference may go before its gamma interface. */
    CHECK(call("IDirectDrawSurface::Release", 1, &primary) == 1);
    CHECK(hle_dd_surf(primary) != NULL);
    CHECK(method(other, 2, 1, &other) == 0);
    CHECK(hle_dd_surf(primary) == NULL);
    printf("gamma guest ABI: %s\n", failures ? "FAIL" : "PASS");
    return !!failures;
}
