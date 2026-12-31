/*
 * gta2_view3d_radar.h - GTA2 in 3D: GTA III's radar, pure C. No Metal and no
 * guest memory: gta2_view3d.m draws and the unit test checks the numbers.
 *
 * The radar's map (spec stage 4) is GTA2's own city seen from above: the
 * chunks' meshes the 3D view already has, drawn straight down into a
 * V3D_RADAR_TEX square texture, V3D_RADAR_PX_PER_BLOCK pixels a block, so
 * each 16x16-block chunk is one V3D_RADAR_SQUARE square (chunk ci at column
 * ci % 16, row ci / 16). Depth tested with Less, the highest lid of each
 * column wins; the walls stand edge-on and do not show. A chunk made again
 * (its hash changed, a garage door, say) has only its square drawn again; a
 * new map has every square drawn before the map is shown (v3d_radar_dirty_t).
 *
 * Units are blocks, x east, y south (north is lower y), z up 0..8, as the
 * map's. Clip space is Metal's (x right, y up, z 0..1); the matrices are
 * column-major, m[col * 4 + row].
 */
#ifndef GTA2_VIEW3D_RADAR_H
#define GTA2_VIEW3D_RADAR_H

#include <stdint.h>

#include "gta2_view3d_map.h"                         /* V3D_NCHUNK */
#include "gta2_view3d_spr.h"                         /* v3d_svert_t, V3D_SPR_FLAT */

#define V3D_RADAR_TEX 2048                           /* the map texture's side, pixels (with its mip levels) */
#define V3D_RADAR_PX_PER_BLOCK 8
#define V3D_RADAR_SQUARE 128                         /* a chunk's square: 16 blocks of 8 pixels */

/* Chunk ci's top-down orthographic matrix: its blocks x 16*cx..16*cx+16 and y 16*cy..16*cy+16 fill clip x and y
 * -1..1, the map's north (lower y) at clip y +1; depth 0 at z 8 to 1 at z 0, so the higher lid wins with Less. */
void v3d_radar_chunk_matrix(int ci, float vp[16]);
/* Chunk ci's square in the map texture: x0, y0, w, h = cx * 128, cy * 128, 128, 128. */
void v3d_radar_square(int ci, int px[4]);

/* The squares still to draw. ready: the map is whole (every square drawn since the last v3d_radar_dirty_all); until
 * then the map is not shown. Begin with v3d_radar_dirty_all. */
typedef struct { uint8_t dirty[V3D_NCHUNK]; int ndirty, ready; } v3d_radar_dirty_t;
/* A new map (another level, or the map texture made anew): every square dirty, ready 0. */
void v3d_radar_dirty_all(v3d_radar_dirty_t *d);
/* Chunk ci made again: its square dirty (ready unchanged). A ci out of 0..V3D_NCHUNK-1 is ignored. */
void v3d_radar_dirty_mark(v3d_radar_dirty_t *d, int ci);
/* Takes up to max dirty squares into out[] in index order, clean once taken; returns how many. ready becomes 1 when
 * none is left. */
int v3d_radar_dirty_take(v3d_radar_dirty_t *d, int max, int out[]);

/* ---- the radar on screen (spec stage 5) ----
 * A disc in the bottom-left corner, at the real edges: its diameter V3D_RADAR_DIAM of the screen's height times the
 * HUD's applied scale (gta2_ui_scale_applied, the --ui-scale the game's HUD really takes: capped where its 640-wide
 * layout would not fit), V3D_RADAR_MARGIN of that from the left and bottom edges. Its top is where the camera looks
 * (yaw, gta2_view3d_cam.h's heading: 0 north, clockwise); its range, the blocks from the centre to the rim, is
 * V3D_RADAR_RANGE_F times the half width of the game's own view rectangle. Screen points are pixels from the top-left
 * (y down); the vertices are in clip space (x right, y up, z 0, w 1), drawn with an identity matrix. The map is
 * g_radar_map (V3D_RADAR_TEX a side, 8 px a block, square (cx, cy) at texel (cx * 128, cy * 128), row 0 north), so a
 * world point's uv is (x, y) / 256. The by-eye sizes (margin, icon, dot) are Task 8's to adjust from captures. */
#define V3D_RADAR_DIAM 0.20f                         /* of H x ui */
#define V3D_RADAR_RANGE_F 1.5f                       /* times the view rectangle's half width */
#define V3D_RADAR_FAN 64                             /* the map's triangles */
#define V3D_RADAR_HEIGHT 1.0f                        /* blocks above or below the player past which a dot is a triangle */
#define V3D_RADAR_MARGIN 0.04f                       /* of H x ui, from the left and bottom edges (by eye: Task 8) */
#define V3D_RADAR_ICON 0.20f                         /* of the radius: radar_north's and radar_centre's side (by eye: Task 8) */
#define V3D_RADAR_DOT 0.08f                          /* of the radius: a dot's side, its dark border 1.5 times that (by eye: Task 8) */
#define V3D_RADAR_MAP_BLOCKS 256.0f                  /* the map texture's side in blocks: V3D_RADAR_TEX / V3D_RADAR_PX_PER_BLOCK */
#define V3D_RADAR_DOT_VERTS 12                       /* a dot at most: a square's border and fill */
#define V3D_RADAR_VERTS (3 * V3D_RADAR_FAN + 24 + 6 + 6) /* the fan, the disc in quarters at most, radar_north, radar_centre */

/* The centre (cx, cy) and radius r in pixels, the screen W x H, the range in blocks, the camera's yaw (radians) and
 * the player at `at` (blocks). */
typedef struct { float cx, cy, r, W, H, range, yaw; float at[3]; } v3d_radar_t;

/* The disc on a W x H screen at HUD scale ui: r = 0.5 x V3D_RADAR_DIAM x H x ui, m = V3D_RADAR_MARGIN x H x ui, the
 * centre (m + r, H - m - r). Sets cx, cy, r, W and H; range, yaw and at are the caller's. */
void v3d_radar_layout(v3d_radar_t *r, float W, float H, float ui);
/* The range from the game's view rectangle (x0, x1, y0, y1, blocks): V3D_RADAR_RANGE_F x (x1 - x0) / 2. */
float v3d_radar_range(const float rect[4]);

enum { V3D_RADAR_SQ, V3D_RADAR_UP, V3D_RADAR_DOWN };
/* A world point on the radar: out (pixels) and its dot's shape (UP above at.z + V3D_RADAR_HEIGHT, DOWN below at.z -
 * V3D_RADAR_HEIGHT, else SQ). With forward f = (sin yaw, -cos yaw) and right (cos yaw, sin yaw), d = p - at, u = d.right
 * and v = d.f: (cx + u r / range, cy - v r / range). A point beyond the range is put on the rim, in its direction
 * (returns 1); else 0. The player's own point is the centre. */
int v3d_radar_point(const v3d_radar_t *r, const float p[3], float out[2], int *shape);
/* The map: V3D_RADAR_FAN triangles from the centre to the rim (the first rim point at the top, clockwise), 3 x
 * V3D_RADAR_FAN vertices in clip space, white, textured (info 0); each vertex's uv its world point / 256 blocks, rect
 * {-1e9, -1e9, 1e9, 1e9} so the sampler's border (opaque black) shows outside the map. Returns 3 x V3D_RADAR_FAN. */
int v3d_radar_fan(v3d_svert_t *o, const v3d_radar_t *r);
/* radardisc over the disc's square (side 2r), white, uv 0..1, rect {0, 0, 1, 1}: one quad (6 vertices) with quarter 0;
 * with quarter 1, four quadrants (24) each with the whole texture, mirrored: uv (0, 0) at the square's outer corner, (1,
 * 1) at the centre. Returns the vertices written. */
int v3d_radar_disc(v3d_svert_t *o, const v3d_radar_t *r, int quarter);
/* A textured square of `side` pixels centred at `at` (pixels), turned clockwise on the screen by angle (radians), uv
 * 0..1 (v down), rect {0, 0, 1, 1}, in rgba. Returns 6. */
int v3d_radar_icon(v3d_svert_t *o, const v3d_radar_t *r, const float at[2], float side, float angle, const float rgba[4]);
/* The rim's point toward world -y (north), pixels. */
void v3d_radar_north(const v3d_radar_t *r, float out[2]);
/* A dot at `at` (pixels): its dark (0, 0, 0, 1) shape 1.5 times the size, then the shape in rgba, V3D_SPR_FLAT; the
 * size V3D_RADAR_DOT x r. SQ: a square (12 vertices); UP or DOWN: a triangle pointing that way (6). */
int v3d_radar_dot(v3d_svert_t *o, const v3d_radar_t *r, const float at[2], int shape, const float rgba[4]);

#endif
