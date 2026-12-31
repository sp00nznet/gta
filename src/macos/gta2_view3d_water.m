/*
 * gta2_view3d_water.m - GTA2 in 3D: GTA III's water_old bound for the city's water range (see gta2_view3d_water.h).
 *
 * gta2_view3d.m's draw_city asks once a frame, before it draws the water: the option ("3D water", gta_menu.c), then
 * the cars' cache (gta2_view3d_cars.h), which holds water_old by name. The texture is fetched from the cache at each
 * call and never kept here, so nothing is used after the cache closes. One sampler, made once. Each change of the
 * answer is said once. No ARC.
 */
#import <Metal/Metal.h>
#include <stdio.h>
#include "gta2_view3d_cars.h"
#include "gta2_view3d_water.h"

int gta_menu_gta2_water3d(void);                                  /* 1 GTA III water (F10 "3D water"; gta_menu.c) */

#define ANISOTROPY 4

enum { SAID_NOTHING, SAID_GTA3, SAID_OPTION, SAID_NO_CACHE, SAID_OLD_CACHE, SAID_NO_GPU };
static int g_said = SAID_NOTHING;
static id<MTLSamplerState> g_smp;                                  /* repeating, linear mips, anisotropy 4 */
static int g_smp_state;                                           /* 1 made, -1 could not be */

static void say(int state) {
    if (state == g_said) return;
    g_said = state;
    switch (state) {
    case SAID_GTA3: fprintf(stderr, "[3d] water: GTA III water (water_old)\n"); break;
    case SAID_OPTION: fprintf(stderr, "[3d] water: tiles (the option)\n"); break;
    case SAID_NO_CACHE: fprintf(stderr, "[3d] water: no GTA III cache open; the tiles are drawn\n"); break;
    case SAID_OLD_CACHE: fprintf(stderr, "[3d] water: convert again for GTA III water\n"); break;
    case SAID_NO_GPU: fprintf(stderr, "[3d] water: water_old or its sampler could not be made on the GPU; the tiles are drawn\n"); break;
    }
}

static int sampler_init(id<MTLDevice> dev) {
    if (g_smp_state) return g_smp_state > 0 ? 0 : -1;
    g_smp_state = -1;
    MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterLinear;
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat;
    sd.maxAnisotropy = ANISOTROPY;
    g_smp = [dev newSamplerStateWithDescriptor:sd];
    [sd release];
    if (!g_smp) return -1;
    g_smp_state = 1;
    return 0;
}

int gta2_view3d_water_bind(id<MTLRenderCommandEncoder> e) {
    if (!gta_menu_gta2_water3d()) { say(SAID_OPTION); return 0; }
    int i = gta2_view3d_cars_water_texture();
    if (i == -2) { say(SAID_NO_CACHE); return 0; }     /* the cache opens in gta2_view3d_cars_frame, after the city: a frame late */
    if (i < 0) { say(SAID_OLD_CACHE); return 0; }      /* a cache from before water_old */
    id<MTLTexture> t = gta2_view3d_cars_texture(e.device, (uint32_t)i);
    if (!t || sampler_init(e.device) != 0) { say(SAID_NO_GPU); return 0; }
    [e setFragmentTexture:t atIndex:2];
    [e setFragmentSamplerState:g_smp atIndex:1];
    say(SAID_GTA3);
    return 1;
}
