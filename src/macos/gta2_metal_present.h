#ifndef GTA2_METAL_PRESENT_H
#define GTA2_METAL_PRESENT_H
#include <stdint.h>

/* GTA2's frame drawn from its GPU texture into the presenter's own target,
 * with the result the readback path gives: each channel rounded to the
 * primary surface's width (as d3d_metal.m's pack kernel stores it), widened
 * to 8 bits by bit replication (SDL's RGB565 -> RGB888), then the display
 * gamma table. Bit-exact with gta2_gamma_filter on the packed pixels.
 * No SDL here; Metal objects are passed as void * (id<...>, not retained). */

/* Pipelines on this device for BGRA8Unorm targets. 0, or -1 on failure. */
int gta2_metal_present_init(void *device);
/* Draws texture (w x h, BGRA8) into the encoder's target, which is w x h.
 * bits: the surface's red, green, blue widths (0..8 each; 0 gives black).
 * lut: the 8-bit display table per channel (red, green, blue). */
int gta2_metal_present_encode(void *encoder, void *texture, int w, int h,
                              const uint32_t bits[3], const uint8_t lut[3][256]);

/* Picture effects drawn with the frame, after the gamma (all 0, or NULL:
 * none, and the frame is the exact path above): sharpen 0..1, contrast,
 * saturation and vibrance about 0 (-1..1), vignette 0..1, FXAA 0 or 1. */
void gta2_metal_present_picture(const float fx[6]);
/* A 3D colour LUT, n^3 RGB triples in .cube order (red fastest), applied at
 * `strength` 0..1 after the grading; NULL removes it. 0, or -1. */
int gta2_metal_present_lut(const float *rgb, int n, float strength);
/* Bloom: strength 0 (off) .. 2, over a threshold 0..0.95 on the shown colour's
 * brightest channel. Screen-blended after the sharpen, before the grading. */
void gta2_metal_present_bloom(float strength, float threshold);
int gta2_metal_present_bloom_on(void);
/* Bloom comes from the world alone, not the HUD drawn over it: at the end of
 * the world's drawing, bloom_world encodes its bright parts (the target as
 * shown: BGRA8, the surface's channel widths in bits) into cmdbuf, the
 * command buffer drawing it. At the flip, bloom_frame encodes the rest into
 * the command buffer that copies the frame to ring entry `slot` (0..15), so
 * it is ready when the frame is. A frame with no world drawn (a menu) has no
 * bloom; with bloom off, bloom_frame only forgets the slot. 0, or -1. */
int gta2_metal_present_bloom_world(void *cmdbuf, void *target, const uint32_t bits[4]);
int gta2_metal_present_bloom_frame(void *cmdbuf, void *frame, int slot, const uint32_t bits[4]);

/* Ambient occlusion: strength 0 (off) .. 1, radius in blocks (0.25..3). On
 * the world before the HUD, from its distances (hle_metal_world_dist):
 * ao_world multiplies `target` by the occlusion into cmdbuf. 0, or -1. */
void gta2_metal_present_ao(float strength, float radius);
int gta2_metal_present_ao_on(void);
int gta2_metal_present_ao_world(void *cmdbuf, void *target, void *dist, float block_px);
void gta2_metal_present_ao_report(float block_px);

/* SMAA 1x (gta2_smaa.m): 1 on, 0 off; returns what is set (0 if it could
 * not be made). aa_world anti-aliases `target` (BGRA8, a render target: the
 * world as drawn, before the HUD) in place into cmdbuf, the command buffer
 * drawing it. 0 (also when off), or -1 with the target untouched. */
int gta2_metal_present_smaa(int on);
int gta2_metal_present_smaa_on(void);
int gta2_metal_present_aa_world(void *cmdbuf, void *target);
uint64_t gta2_metal_present_smaa_frames(void);

/* The scaler: each frame resampled on the GPU to the size it is shown at,
 * instead of SDL's nearest or bilinear stretch. mode 0 off (the original),
 * 1 Lanczos-3 both ways (shrinking: supersampling's downsample, a frame
 * rendered above the window's size), 2 MetalFX spatial upscaling when the
 * frame is smaller than shown, Lanczos when larger. Returns the mode set
 * (2 falls to 1 where MetalFX is not supported). */
int gta2_metal_present_scaler(int mode);
int gta2_metal_present_scaler_on(void);
/* The presenter's shown size (0 x 0: as is), for the frames from the next flip. */
void gta2_metal_present_scale_to(int w, int h);
/* At the flip, like bloom_frame: `frame` (ring entry `slot`) resampled to the
 * shown size into cmdbuf. Its result: 8-bit channels as shown before the
 * display table (draw it with bits 8, 8, 8). 0, or -1. */
int gta2_metal_present_scale_frame(void *cmdbuf, void *frame, int slot, const uint32_t bits[4]);
/* frame's resampled texture, if it has one of w x h; else NULL. */
void *gta2_metal_present_scaled(void *frame, int w, int h);
void gta2_metal_present_scale_report(void);

/* The host side (gta2_present_hle.m): after hle_screen_open, before frames.
 * Enables direct presentation when the SDL renderer is Metal on the same
 * device as Direct3D; otherwise frames keep coming down to memory.
 * capture: optional, called with each presented frame's pixels (XRGB8888)
 * at most every interval_ms; only then is a frame read back. */
int gta2_present_start(void (*capture)(const uint8_t *px, int w, int h, int pitch, int bpp),
                       uint32_t interval_ms);
/* The main display's top safe-area inset in points (a notch), else 0. */
int gta2_display_top_inset(void);
/* Picture presets: 0 classic (exact), 1 enhanced, 2 remastered. */
int gta2_present_preset_of(const char *name);       /* -1 if unknown */
const char *gta2_present_preset_name(int preset);
void gta2_present_preset(int preset);
void gta2_present_aa(int mode);                     /* 0 off, 1 FXAA, 2 SMAA; on top of the preset */
/* Bloom over the preset's: strength 0..2 (0 off), threshold 0..1; -1 for
 * either keeps the preset's (Remastered: 0.5 over 0.75; the others none). */
void gta2_present_bloom(float strength, float threshold);
/* d3ddll's dynamic lights at polygon corners (0, the original) or per pixel
 * (1), over the preset's (Enhanced and Remastered: per pixel). */
void gta2_present_lighting(int pixel);
/* Sprites' shadows softened at the edge (1) or the original (0), over the
 * preset's (Remastered: soft). */
void gta2_present_shadows(int soft);
/* Anisotropic filtering, at most `taps` (2..16; 0 off, the default in every preset). */
void gta2_present_aniso(int taps);
/* Ambient occlusion over the preset's: strength 0..1 (0 off), radius in
 * blocks; -1 keeps the preset's (Remastered: 0.6 over 0.75 blocks). */
void gta2_present_ao(float strength, float radius);
/* The 3D view's ambient occlusion (its corners, gta2_view3d.m): the same strength (0 off), and the radius in blocks
 * --ao gives, else 0.35 (the 2D's 0.75 is for its distances). */
void gta2_present_ao3d(float *strength, float *radius);
int gta2_present_load_lut(const char *path, float strength);   /* a .cube colour LUT */
/* The scaler (gta2_metal_present_scaler): 0 off, 1 lanczos, 2 metalfx. */
int gta2_present_scaler_of(const char *name);       /* -1 if unknown */
const char *gta2_present_scaler_name(int mode);
int gta2_present_scaler(int mode);                  /* the mode set */
void gta2_present_scale_report(void);
/* 1 while frames are presented from the GPU. */
int gta2_present_direct(void);

#endif
