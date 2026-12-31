#ifndef GTA2_HLE_EXTENSIONS_H
#define GTA2_HLE_EXTENSIONS_H
#include <stdint.h>

/* GTA2-only screen.c extension, applied to a build-local copy of win32hle.
 * The filter runs on the guest/video thread under the machine lock. It may
 * supply host-owned pixels, valid until the next filter call, without changing
 * the DirectDraw surface. Dimensions are unchanged; pitch and bpp may change.
 * Return -1 to drop a frame after an error, 0 for unchanged, 1 for replaced.
 * It also runs headless, before the recorder, to permit output-level tests. */
extern int (*hle_screen_filter_hook)(const uint8_t **px, int w, int h,
                                     int *pitch, int *bpp, const uint32_t *pal);
/* Invalidate the presenter's sequence cache after display-only state changes. */
void hle_screen_filter_refresh(void);

/* GTA2-only presentation of frames that stay on the GPU (screen.c and
 * d3d_metal.m, build-local copies; gta2_present_hle.m). (NULL, w, h) asks
 * whether the frame hle_dd_frame chose is a texture: 1, or 0 for pixels in
 * memory, which take the filter and recorder as before. (encoder, w, h): a
 * Metal render encoder aimed at the presenter's w x h target; the hook draws
 * the frame there and returns 1. (NULL, 0, 0): no encoder, so frames must
 * come down to memory again. A texture frame skips filter and recorder. */
extern int (*hle_screen_gpu_hook)(void *encoder, int w, int h);
/* Asked before the target is made, with the frame's size (w x h) and the
 * size it is shown at (dw x dh; w x h with whole-pixel scaling): the hook may
 * set *tw x *th, the target's size (w x h unless it says otherwise), which
 * the next (encoder, tw, th) then fills. */
extern int (*hle_screen_gpu_size_hook)(int w, int h, int dw, int dh, int *tw, int *th);

/* d3d_metal.m, GTA2 build. hle_metal_direct: a flip copies the new front
 * into a ring texture instead of packing it to memory. */
extern int hle_metal_direct;
/* Direct presentation: 1 waits for the newest frame's copy (its own tick on
 * screen); 0 shows the one before while the newest is still on the GPU. */
extern int hle_metal_wait_latest;
/* After a flip's frame is copied into ring entry `slot` on the GPU, with the
 * command buffer that copies it: work encoded there is done when it is. */
extern void (*hle_metal_flip_hook)(void *cmdbuf, void *frame, int slot, const uint32_t bits[4]);
/* fn sees the render target being drawn as it is now, with the command buffer
 * drawing it (work there runs between the draws so far and the next). */
void hle_metal_at_target(void (*fn)(void *cmdbuf, void *color, const uint32_t bits[4]));
/* The same; with no pass drawing (the 3D view leaves the world's triangles
 * out, so none began one) the target of the last triangle or clear is begun
 * for fn, its pixels brought up first unless `whole` (fn draws all of it). */
void hle_metal_at_target_ex(void (*fn)(void *cmdbuf, void *color, const uint32_t bits[4]), int whole);
/* Per-pixel lighting (gta2_lighting.c): on or off; the lights (12 floats
 * each: x y z radius, r g b intensity, radius^2 1/radius) and the added
 * ambient for the draws from here; the next draw's lit vertices (0: none). */
extern int hle_metal_pixel_lights;
/* Ambient occlusion: passes also keep each pixel's distance from the camera
 * (on/off); during hle_metal_at_target's callback, the world's distances
 * (an id<MTLTexture>, R32Float, blocks; NULL if none) and the pixels a block
 * spans at distance 1 (0: not measured yet). */
extern int hle_metal_ao_on;
void hle_metal_ao(int on);
void *hle_metal_world_dist(float *block_px);
/* Anisotropic filtering: at most `taps` (2..16) bilinear taps along a pixel's
 * longer extent in a texture; 0 off (the original sampling). */
void hle_metal_aniso(int taps);
/* Soft shadows: sprites' shadows with a penumbra of `radius` texels inward (0: the original edge). */
void hle_metal_shadows(float radius);
void hle_metal_lights(int n, const float (*l)[12], float ambient);
void hle_metal_lit_prim(int n, const float (*xy)[2], const float (*wp)[3], const float (*base)[3], const uint32_t mask[2]);
void *hle_metal_device(void);                  /* id<MTLDevice>, or NULL without Metal */
/* The presenter's frames in flight (the layer's drawables): a ring texture
 * it drew is not overwritten for this many more of them. */
void hle_metal_direct_lag(int frames);
/* The frame hle_dd_frame chose last, when it is a texture (id<MTLTexture>),
 * else NULL. take: the presenter draws it now. bits: the surface's red,
 * green, blue and alpha widths, for quantizing as the readback did. */
void *hle_metal_frame(int take, int *w, int *h, uint32_t bits[4]);

/* ddraw.c, GTA2 build: Lock and Unlock, for a renderer that guards locked
 * pixels itself. The lock hook returns 1 when it does (no TOUCH then). */
struct surf;
extern int (*hle_dd_lock_hook)(struct surf *s);
extern void (*hle_dd_unlock_hook)(struct surf *s);
/* ddraw.c, GTA2 build: a colour fill (Blt DDBLT_COLORFILL) the renderer draws
 * itself: 1 if it did, else DirectDraw fills the pixels in memory. */
extern int (*hle_dd_fill_hook)(struct surf *d, int l, int t, int r, int b, uint32_t colour);
/* d3d_metal.m, GTA2 build: lazy locks. A lock of pixels the GPU has newer
 * guards their pages instead of bringing them down; the first access faults
 * and hle_metal_fault (from the host's SIGBUS/SIGSEGV handler) brings them
 * down and returns 1. 0: the fault is not in guarded pixels. */
/* ddraw.c, GTA2 build: a display size offered besides the table's (5K, or
 * any custom size the player chose); 0 for none. */
extern int hle_dd_extra_mode_w, hle_dd_extra_mode_h;
/* d3d_metal.m, GTA2 build: a bigger picture for a texture surface (an HD
 * pack's tile in its cache slot): 1 with its size and pixels, else 0. And a
 * surface going away. */
extern int (*hle_metal_texture_hook)(struct surf *s, int *w, int *h, const uint32_t **argb, const uint8_t **keyed);
extern void (*hle_metal_free_hook)(struct surf *s);
extern int hle_metal_lazy_locks;
int hle_metal_fault(void *addr);

/* d3d_metal.m, GTA2 build: each triangle before it is batched. 1: not drawn. */
extern int (*hle_metal_tri_hook)(const void *st /* rstate_t* */, const void *a, const void *b, const void *c /* rvert_t* */);
/* Copies the texels (x,y,w,h) of the surface `tex` (an rstate_t's tex) as they are at this point of the
   command stream into dst (an id<MTLTexture>, BGRA8) at (dx,dy). 0 ok. */
int hle_metal_copy_texels(void *tex, int x, int y, int w, int h, void *dst, int dx, int dy);
/* The soft shadows' recognition, shared: 1 if the triangle is a sprite's
 * shadow (the sprite's texture, black, alpha 0xA0, blended by its alpha). */
int hle_metal_is_sprite_shadow(const void *st, const void *a, const void *b, const void *c);

#endif
