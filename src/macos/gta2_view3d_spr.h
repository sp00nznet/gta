/*
 * gta2_view3d_spr.h - GTA2 in 3D: what moves, as geometry. Pure C, no Metal
 * and no guest memory: gta2_view3d.m fills it from the sprites it captured,
 * the unit test from numbers.
 *
 * Units are blocks, x east, y south, z up, as the map's. A sprite's image is
 * a rectangle of the atlas: uv[k] are the atlas coordinates of the game's
 * texture corners top-left, top-right, bottom-right, bottom-left, which the
 * game puts on its world corners 0..3 in that order (sub_004B9BC0 gives the
 * vertices at 0x66FE18, 0x66FE38, 0x66FE58, 0x66FE78 those UVs, and
 * sub_004BA4D0 projects the corners [[sprite+4]+0x0C + 8k] onto them; see
 * gta2_view3d.m). rect is where the shader may sample: the image's texels,
 * half a texel in (the atlas outside a frame's rects is stale).
 *
 * The rules (Task 6 of the plan):
 *  - a car is a box on the game's own corners, V3D_CAR_HEIGHT high, its top
 *    the image, its sides the image's border texels darkened by
 *    V3D_SIDE_SHADE;
 *  - a ped and any other object stand upright, facing the camera (yaw only),
 *    the image's size in blocks (pixels / 64), the bottom at the sprite's z;
 *  - a car's shadow is an untextured dark quad on the ground under it.
 */
#ifndef GTA2_VIEW3D_SPR_H
#define GTA2_VIEW3D_SPR_H

#include <stdint.h>

/* A vertex, as the sprite shaders read it (gta2_view3d_shaders.metal.h, SPV). */
typedef struct {
    float p[3];
    float uv[2];
    float rect[4];      /* u0, v0, u1, v1: the image's texels, half a texel in */
    float col[4];       /* the game's shade of the sprite, alpha its vertex alpha */
    uint32_t info;      /* bits 0-7 the top-down check's class; V3D_SPR_FLAT: untextured; V3D_SPR_SIDE: a box's side, looking in */
} v3d_svert_t;

#define V3D_SPR_FLAT 0x100u
/* A box's side: the shader samples at uv and, where that texel is cut, steps
 * a texel at a time into the image (bits 10-11: +u, -u, +v, -v) to the first
 * that shows: a car's image has see-through margins (rounded corners, its
 * outline), where its outermost texels alone would leave the side open. */
#define V3D_SPR_SIDE 0x200u
#define V3D_SPR_IN_SHIFT 10
#define V3D_CAR_HEIGHT 0.3f       /* blocks: the game has no car height; an approximation (spec) */
#define V3D_SIDE_SHADE 0.6f
#define V3D_PX_PER_BLOCK 64.0f
#define V3D_BOX_VERTS 30          /* the top, then four sides, two triangles each */

/* A box: the top on corners c (z + height), then (height > 0) the four sides
 * down to the corners' z, side k from corner k to corner k + 1, each
 * textured by the image's border along that edge, `border` (atlas units) in
 * from the edge's UVs, and looking further in where that is cut
 * (V3D_SPR_SIDE). Returns the vertices written: 6, or V3D_BOX_VERTS. */
int v3d_spr_box(v3d_svert_t *o, const float c[4][3], float height, const float uv[4][2], const float rect[4],
                const float rgba[4], float border, uint32_t info);

/* An upright quad, w x h blocks, its bottom's middle at pos, spread along
 * right (the camera's right in x, y; unit length). mirrored: the image runs
 * the other way (the game's quad maps it so). Returns 6. */
int v3d_spr_billboard(v3d_svert_t *o, const float pos[3], float w, float h, const float right[2], int mirrored,
                      const float uv[4][2], const float rect[4], const float rgba[4], uint32_t info);

/* The part of an image from fractions f = s0, t0, s1, t1 (s along corner 0
 * to 1, t along corner 0 to 3; the game's corners make a parallelogram):
 * its corners and UVs, in the same order. A car's box stands on the part of
 * its image that shows, not on the image's see-through margins. */
void v3d_spr_part(const float c[4][3], const float uv[4][2], const float f[4], float oc[4][3], float ouv[4][2]);

/* The corners moved with their sprite for a blended frame (--fps 60 and 120). The game keeps a sprite's world corners
 * [[sprite+4]+0x0C + 8k] at its tick's place and angle; gta2_fps.c blends only the place (+0x14..) and the angle (+0)
 * for the draw, so corners read at the draw stand where the tick left them, up to a tick ahead of the blended place
 * (a car at speed, a third of a block): the 3D view's cars and whatever else stands on corners moved once a tick,
 * held still between, against a camera and a world that move every frame. Here the corners c (x, y; z is left alone)
 * are turned about tick_pos by heading - tick_heading (gta2_view3d_cam.h's headings: 0 north, clockwise, x east,
 * y south) and carried from tick_pos to pos: the tick's shape at the place and angle drawn. */
void v3d_spr_follow(float c[4][3], const float tick_pos[2], float tick_heading, const float pos[2], float heading);

/* An untextured quad on corners c's x, y at height z (a car's shadow), grown
 * by `grow` blocks past them along both of their edges' directions (the box
 * covers its own footprint). Returns 6. */
int v3d_spr_ground(v3d_svert_t *o, const float c[4][3], float z, float grow, const float rgba[4], uint32_t info);

#endif
