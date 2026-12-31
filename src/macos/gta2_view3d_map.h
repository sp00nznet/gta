/*
 * gta2_view3d_map.h - GTA2 in 3D: the city's faces from the map's blocks.
 *
 * Pure C, no guest memory and no Metal: it reads a DMAP (the compressed map
 * the game keeps in memory, also a chunk of every .gmp) and turns a 16x16
 * chunk of it into textured quads. v3d_dmap_from_guest, which needs the
 * runtime, is in gta2_view3d.m; the rest links into the unit test alone.
 *
 * The format is DMA Design's "GBH Map Format" v8.2,
 * https://gtamp.com/gta2/gta2-gmp-map-file-format/. What the format does not
 * say (the heights of the slopes, which way "up" is, who owns a wall, the
 * diagonal blocks) is INFERRED, and marked so in gta2_view3d_map.c; the
 * top-down check of the later tasks is what confirms or flips it.
 *
 * Units are blocks. x is east, y is south, z is up (INFERRED). A face's
 * corners are counter-clockwise seen from outside when x,y,z are taken as plain
 * right-handed numbers (x cross y = z). With x east, y south and z up that is a left-handed world: a
 * viewer standing outside sees the same order clockwise, so a renderer that draws the world as
 * east/south/up must set its front-face winding accordingly.
 */
#ifndef GTA2_VIEW3D_MAP_H
#define GTA2_VIEW3D_MAP_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint32_t *base;      /* [256*256], base[y*256+x]: the column's index into colwords */
    const uint32_t *colwords;  /* a column: byte 0 height, byte 1 offset, then height-offset block numbers */
    uint32_t ncol;             /* colwords' count */
    const uint8_t *blocks;     /* 12 bytes each: u16 left, right, top, bottom, lid; u8 arrows; u8 slope_type */
    uint32_t nblocks;
    void *owned;               /* v3d_dmap_from_file's copy when the chunk is not 4-aligned in the file (bil.gmp); else NULL */
} v3d_dmap_t;

/* The first chunk tagged tag (4 bytes) of a GBMP file: 0 found (*p, *len its data, inside gmp), 1 none, -1 not GBMP or a
 * chunk overruns the file. The one walk v3d_dmap_from_file and v3d_anim_from_file share. */
int  v3d_gbmp_chunk(const uint8_t *gmp, size_t n, const char tag[4], const uint8_t **p, size_t *len);
int  v3d_dmap_from_file(const uint8_t *gmp, size_t n, v3d_dmap_t *out);  /* finds the DMAP chunk; 0 ok. Looks into gmp, which must outlive it */
void v3d_dmap_free(v3d_dmap_t *m);                                        /* frees what from_file copied, if anything */
int  v3d_dmap_from_guest(uint32_t dmap_va, v3d_dmap_t *out);  /* gta2_view3d.m. [[0x662C08]]: +0 base, +0x40000 ncol, +0x40004 nblocks, +0x40008 colwords*, +0x4000C blocks* */
const uint8_t *v3d_block(const v3d_dmap_t *m, int x, int y, int z);      /* NULL = air; the sub_004653C0 lookup */

typedef struct {
    float p[4][3];       /* corners, counter-clockwise from outside; a triangle repeats its last corner */
    float uv[4][2];      /* tile texel space 0..1, one per corner of p[] */
    uint16_t tile;       /* 0..1022 */
    uint8_t light;       /* a lid's light level 0..3 (0 normal, darker above) */
    uint8_t flat;        /* the face word's flat bit */
    uint8_t two_sided;   /* seen from both sides: a flat lid or slope face; a side face never is (the game culls them) */
    uint8_t kind;        /* V3D_* */
    uint8_t ao;          /* ambient occlusion marks, 0 off: bits 0-3, edge i (corner i to corner i + 1 mod 4) touches a concave face; bits 4-7, corner i does */
} v3d_face_t;
enum { V3D_LID, V3D_LEFT, V3D_RIGHT, V3D_TOP, V3D_BOTTOM };

#define V3D_CHUNK 16

#define V3D_SIDE_MIRROR_DEFAULT 0u   /* the game's own rule for every side; see side_u in gta2_view3d_map.c */
extern unsigned v3d_side_mirror;     /* a diagnostic, bits 1 << edge (L, R, T, B): those sides' tiles mirrored against the game's rule; GTA2_3D_SIDE_MIRROR sets it */
/* The faces of chunk (cx,cy), 0..15, all 8 levels. Returns the number of
 * faces; writes up to cap of them, so a call with cap 0 sizes the buffer. */
size_t   v3d_chunk_faces(const v3d_dmap_t *m, int cx, int cy, v3d_face_t *out, size_t cap);
/* The same, but a face skip(ctx, x, y, z, kind) answers non-zero for (the block's x, y, z and the face's V3D_*
 * kind) is left out; the rest is as v3d_chunk_faces makes it (NULL skip: identical). It is how a replaced lid or a
 * hidden pole side vanishes from the mesh. */
size_t   v3d_chunk_faces_skip(const v3d_dmap_t *m, int cx, int cy, int (*skip)(void *ctx, int x, int y, int z, int kind),
                              void *ctx, v3d_face_t *out, size_t cap);
/* The ambient occlusion marks (v3d_face_t.ao), made with the faces: concave corners, where a wall stands on the lid
 * below it (the lid's edges and corners next to the wall's foot) and where two walls meet (the walls' vertical edges
 * and the foot's). Only a lid of a plain or sloped block at z >= 1 (water, z 0, gets none) and the four own sides of
 * a plain block (codes 0, 62, 63) are covered; flat faces, diagonals 45-52, half blocks 53-61, slope sides and the
 * flat pairs' reverses are not, and are counted in out. A mark reads the neighbouring blocks, never the neighbouring
 * chunks' faces, so a chunk's marks come from the map alone. Corners: 0 NW, 1 NE, 2 SE, 3 SW on a lid; on a wall
 * 0 bottom-a, 1 bottom-b, 2 top-b, 3 top-a, its edge 0 the foot, 1 at b, 3 at a (a wall has no corner bits). */
typedef struct { int on; uint32_t marked, out; } v3d_ao_t;   /* in: fill the marks; out: faces written with a mark, faces written the rule does not cover */
/* v3d_chunk_faces_skip's faces, with ao filled when ao is not NULL and ao->on; else every ao is 0. */
size_t   v3d_chunk_faces_ao(const v3d_dmap_t *m, int cx, int cy, int (*skip)(void *ctx, int x, int y, int z, int kind),
                            void *sctx, v3d_ao_t *ao, v3d_face_t *out, size_t cap);
/* 1 when the block is a wall toward side (V3D_LEFT..V3D_BOTTOM): a full block (ground type 1-3, code 0, 62 or 63), or
 * one whose side word has a tile and no flat bit (an air building's wall). Outside the map, or air with no such side: 0. */
int      v3d_ao_wall(const v3d_dmap_t *m, int x, int y, int z, int side);
/* Each chunk set in need also sets its 8 neighbours inside the 16x16 (a mark reads the neighbours' blocks); no cascade. */
void     v3d_chunks_grow(uint8_t need[256]);
/* The shader's formula, for the tests: the occlusion factor at (s, t) of a face (0..1 across and down; corners 0..3 at
 * (0,0) (1,0) (1,1) (0,1)). Edge distances d0 = t, d1 = 1 - s, d2 = 1 - t, d3 = s; a corner's is the length from it;
 * w(d) = (1 - min(d / radius, 1))^2; the largest w of the marks set; 1 - strength * w. Exactly 1 when ao is 0 or strength 0. */
float    v3d_ao_factor(unsigned ao, float s, float t, float strength, float radius);
/* lid != 0: min(base, ao_factor), else base * ao_factor. */
float    v3d_ao_shade(int lid, float base, float ao_factor);
uint64_t v3d_chunk_hash(const v3d_dmap_t *m, int cx, int cy);   /* 64-bit xor-multiply-fold hash, 8 bytes a step, of the chunk's column words and the blocks they reference */
/* The change check spread over a world tick's draws (gta2_view3d.m's
 * map_update): a round of the 256 chunks starts at the first draw of each
 * tick, and each draw takes the next ceil(256 / n) of them, n the draws the
 * last tick had; a round not done when the next tick comes is finished first,
 * at that tick's first draw. So every chunk is hashed at least once between a
 * tick's first draw and the next tick's first draw, both included: a chunk
 * changed in a tick is made again by the next tick's first draw at the
 * latest, within the tick itself when the draws are 1-4 a tick and steady. */
#define V3D_NCHUNK 256
typedef struct { uint32_t tick; int have, next, draws, last_draws; } v3d_sweep_t;   /* zeroed: no round yet */
int  v3d_sweep_next(v3d_sweep_t *s, uint32_t tick, int range[2][2]);   /* this draw's chunks: n ranges [from, to), n 0..2 */
void v3d_sweep_done(v3d_sweep_t *s, uint32_t tick);                     /* all 256 checked at this draw (the map made whole) */
int      v3d_solid(const v3d_dmap_t *m, float x, float y, float z);  /* 1: the camera stops here: a road, pavement or field block (a slope to its lid), an air block's wall, or the closed half of a drawn diagonal wall */
/* A slope code's (1-44, the slope byte >> 2) direction (0 up, 1 down, 2 left,
 * 3 right) and its lid's heights at the low and the high edge (0..1 of the
 * block); -1 for any other code. The one formula block_faces, v3d_solid and
 * v3d_ground_z use. */
int      v3d_slope(int code, float *lo, float *hi);
/* The ground's height under x, y near z (blocks): the top of the first block
 * of ground type 1-3 from the level z + 0.5 is in down to two under z, a
 * slope's height where x, y is. 0 found, -1 none (air, outside the map). */
int      v3d_ground_z(const v3d_dmap_t *m, float x, float y, float z, float *out);

#endif
