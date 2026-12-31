/*
 * gta2_android_nogpu.c - GTA2 on Android (docs/android.md): the remaining
 * Stage-4 / Metal-extension symbols the Mac's .m files give its C side, with
 * what the Mac does when there is no Metal presenter (23 of the 51 symbols;
 * stage 2 moved hle_d3d_metal_enable and gta2_world_drawn to gta2_present_vk.c,
 * and stage 3 moved all 26 gta2_view3d_* symbols to gta2_view3d*_vk.c;
 * tools/android/check_gpu_symbols.py keeps each of the 51 defined once).
 */
#include <stdint.h>
#include <stdio.h>
#include <strings.h>
#include "d3d_gpu.h"
#include "gta2_hle_extensions.h"
#include "gta2_metal_present.h"

/* ---- Direct3D on the GPU: win32hle's d3d_metal.m, GTA2 build ---- */

/* The hooks gta2_main.c sets and the switches it and gta2_lighting.c read, at
 * d3d_metal.m's initial values. d3d_vulkan.c calls the texture and free hooks
 * as d3d_metal.m does; hle_metal_pixel_lights stays 0, so gta2_lighting.c
 * keeps d3ddll's corner lighting, as with the per-pixel lights off on the Mac. */
int (*hle_metal_texture_hook)(struct surf *s, int *w, int *h, const uint32_t **argb, const uint8_t **keyed);
void (*hle_metal_free_hook)(struct surf *s);
int hle_metal_lazy_locks;
int hle_metal_pixel_lights;
int hle_metal_wait_latest = 1;

/* No pixels are ever guarded (d3d_vulkan.c sets no lock hook; its lazy locks come later in stage 2):
 * the fault is not ours. */
int hle_metal_fault(void *addr) {
    (void)addr;
    return 0;
}
/* Per-pixel lights: only called while hle_metal_pixel_lights, which no setter here turns on. */
void hle_metal_lights(int n, const float (*l)[12], float ambient) {
    (void)n, (void)l, (void)ambient;
}
void hle_metal_lit_prim(int n, const float (*xy)[2], const float (*wp)[3], const float (*base)[3], const uint32_t mask[2]) {
    (void)n, (void)xy, (void)wp, (void)base, (void)mask;
}

/* ---- the presenter: gta2_present_hle.m ---- */

static void needs_gpu(int *told, const char *effect, const char *name) {
    if (*told) return;
    *told = 1;
    fprintf(stderr, "[present] %s%s%s needs the GPU presenter (Android stage 4): not applied\n", effect, name ? " " : "",
            name ? name : "");
}

/* Frames stay in memory, where SDL shows them: gta2_main.c says so ("frames through memory"). */
int gta2_present_start(void (*capture)(const uint8_t *px, int w, int h, int pitch, int bpp), uint32_t interval_ms) {
    (void)capture, (void)interval_ms;
    return -1;
}
/* The activity is fullscreen with no cutout area. */
int gta2_display_top_inset(void) { return 0; }
int gta2_present_direct(void) { return 0; }

static const char *const k_presets[] = { "classic", "enhanced", "remastered" };
int gta2_present_preset_of(const char *name) {
    for (int i = 0; name && i < 3; i++) if (!strcasecmp(name, k_presets[i])) return i;
    return -1;
}
void gta2_present_preset(int preset) {
    static int set = -1, told;
    if (preset < 0 || preset > 2 || preset == set) return;   /* the pump asks every frame: only a change */
    set = preset;
    if (preset) needs_gpu(&told, "picture", k_presets[preset]);
}
void gta2_present_aa(int mode) {
    static int told;
    static const char *const names[] = { "off", "FXAA", "SMAA 1x" };
    if (mode > 0 && mode <= 2) needs_gpu(&told, "anti-aliasing", names[mode]);
}
void gta2_present_bloom(float strength, float threshold) {
    static int told;
    (void)threshold;
    if (strength > 0) needs_gpu(&told, "bloom", NULL);
}
void gta2_present_lighting(int pixel) {
    static int told;
    if (pixel) needs_gpu(&told, "per-pixel lighting", NULL);
}
void gta2_present_shadows(int soft) {
    static int told;
    if (soft) needs_gpu(&told, "soft shadows", NULL);
}
void gta2_present_aniso(int taps) {
    static int told;
    if (taps >= 2 && taps <= 16) needs_gpu(&told, "anisotropic filtering", NULL);
}
void gta2_present_ao(float strength, float radius) {
    static int told;
    (void)radius;
    if (strength > 0) needs_gpu(&told, "ambient occlusion", NULL);
}
int gta2_present_load_lut(const char *path, float strength) {
    (void)strength;
    fprintf(stderr, "[present] LUT %s needs the GPU presenter (Android stage 4): not applied\n", path ? path : "");
    return -1;
}

static const char *const k_scalers[] = { "off", "lanczos", "metalfx" };
int gta2_present_scaler_of(const char *name) {
    for (int i = 0; name && i < 3; i++) if (!strcasecmp(name, k_scalers[i])) return i;
    return -1;
}
/* The mode in effect: 0, SDL scales the frames. */
int gta2_present_scaler(int mode) {
    static int told;
    if (mode > 0 && mode <= 2) needs_gpu(&told, "scaler", k_scalers[mode]);
    return 0;
}
/* Nothing resampled, so nothing to report. */
void gta2_present_scale_report(void) {}
