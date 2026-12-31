/* IDirectDrawGammaControl for GTA2. Three stdcall arguments for Get/Set:
 * (this, flags, ramp), verified at dmavideo.dll's Vid_SetGamma 0x01002D20.
 * Display state is shared across primary surfaces/interfaces and survives a
 * video mode change; no gamma is written back to the game's framebuffer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "ddraw_int.h"
#include "host.h"
#include "gta2_gamma.h"
#include "gta2_hle_extensions.h"

static gta2_gamma g_gamma;
static int g_trace;
static const uint8_t k_gamma_iid[16] = {
    0x3E, 0x1C, 0xC1, 0x69, 0x6B, 0xB4, 0xD1, 0x11, 0xAD, 0x7A, 0x00, 0xC0, 0x4F, 0xC2, 0x9B, 0x4E
};
static const uint8_t k_unknown_iid[16] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46
};

static void gamma_query(void) {
    uint32_t out = A32(2), iid = A32(1);
    if (!out) RET(0x80004003u, 3); /* E_POINTER */
    MEM32(out) = 0;
    if (!iid) RET(0x80070057u, 3);
    uint32_t result;
    if (!memcmp(hle_ptr(iid), k_unknown_iid, 16)) result = MEM32(A32(0) + 8);
    else if (!memcmp(hle_ptr(iid), k_gamma_iid, 16)) result = A32(0);
    else RET(0x80004002u, 3);      /* E_NOINTERFACE */
    MEM32(result + 4)++;
    MEM32(out) = result;
    RET(0, 3);
}
static void gamma_addref(void) { uint32_t n = ++MEM32(A32(0) + 4); RET(n, 1); }
static void gamma_release(void) {
    uint32_t self = A32(0), n = --MEM32(self + 4);
    if (!n) {
        uint32_t surface = MEM32(self + 8);
        hle_com_free(self);
        /* Keep the primary alive for this interface, and let DirectDraw
         * release its own resources when this was its last reference. */
        hle_call_guest(hle_resolve("IDirectDrawSurface::Release"), 1, &surface);
    }
    RET(n, 1);
}
static void gamma_get(void) {
    if (A32(1) || !A32(2)) RET(0x80070057u, 3);
    memcpy(APTR(2), g_gamma.ramp, sizeof g_gamma.ramp);
    if (g_trace) fprintf(stderr, "[gamma] GetGammaRamp\n");
    RET(0, 3);
}
static void gamma_set(void) {
    /* DDSGR_CALIBRATE (1) is allowed without offering hardware calibration,
     * per DirectDraw: use the supplied ramp without calibrating it. */
    if (A32(1) & ~1u || !A32(2)) RET(0x80070057u, 3);
    if (gta2_gamma_set(&g_gamma, APTR(2))) hle_screen_filter_refresh();
    if (g_trace) fprintf(stderr, "[gamma] SetGammaRamp (%s)\n", g_gamma.identity ? "identity" : "active");
    RET(0, 3);
}
static const win32hle_shim k_vtable[] = {
    { "IDirectDrawGammaControl::QueryInterface", gamma_query },
    { "IDirectDrawGammaControl::AddRef", gamma_addref },
    { "IDirectDrawGammaControl::Release", gamma_release },
    { "IDirectDrawGammaControl::GetGammaRamp", gamma_get },
    { "IDirectDrawGammaControl::SetGammaRamp", gamma_set },
    { 0, 0 }
};
static uint32_t surface_query(uint32_t surface, const uint8_t *iid) {
    if (memcmp(iid, k_gamma_iid, 16)) return 0;
    surf_t *s = hle_dd_surf(surface);
    if (!s || !s->primary) return 0;
    static uint32_t table;
    if (!table) table = hle_com_vtable(k_vtable);
    uint32_t obj = hle_com_new(table, 12);
    if (obj) {
        MEM32(obj + 8) = surface;
        MEM32(surface + 4)++;
    }
    return obj;
}
static int filter(const uint8_t **px, int w, int h, int *pitch, int *bpp, const uint32_t *pal) {
    int result = gta2_gamma_filter(&g_gamma, px, w, h, pitch, bpp, pal);
    if (result < 0) fprintf(stderr, "[gamma] cannot transform %dx%d frame\n", w, h);
    return result;
}
const gta2_gamma *gta2_gamma_current(void) { return &g_gamma; }
void gta2_gamma_start(void) {
    gta2_gamma_init(&g_gamma);
    g_trace = getenv("GTA2_GAMMA_TRACE") != NULL;
    hle_dd_surface_qi_hook = surface_query;
    hle_screen_filter_hook = filter;
}
