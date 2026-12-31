/* gta2_view3d_tiles.h: the tiles' animation table and the HD texels. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_view3d_tiles.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

static void test_remap(void) {
    uint16_t game[V3D_TILES], out[V3D_TILES];
    for (int t = 0; t < V3D_TILES; t++) game[t] = (uint16_t)(t < 992 ? t : 0);   /* sub_004BF7B0's table */
    int bad = -1;
    /* 992..1023 map to 0: the engine's own tiles, never on a map face; not counted */
    CHECK(v3d_tile_remap(game, out, &bad) == 0 && bad == 0 && out[1000] == 0, "the game's start: none animated");
    for (int t = 0; t < 992; t++) CHECK(out[t] == t, "identity at %d", t);
    game[400] = 403, game[401] = 2000;                  /* water at frame 3; a word the game never writes */
    CHECK(v3d_tile_remap(game, out, &bad) == 1 && bad == 1, "one animated, one bad (%d)", bad);
    CHECK(out[400] == 403 && out[401] == 401, "animated %d, bad kept %d", out[400], out[401]);
    CHECK(v3d_tile_remap(NULL, out, &bad) == 0 && bad == 0 && out[777] == 777, "no table: every tile itself");
}

static void test_hd(void) {
    CHECK(v3d_hd_side(2) == 128 && v3d_hd_side(4) == 256 && v3d_hd_side(8) == 256 && v3d_hd_side(3) == 0, "sides");
    uint8_t idx[64 * 64];
    for (int i = 0; i < 64 * 64; i++) idx[i] = (uint8_t)((i % 64) < 32 ? 0 : 7);   /* the left half index 0 */
    /* a 2x image (128) into a 128 array: texel for texel, R G B A -> B G R, alpha from the index */
    int w = 128;
    uint8_t *img = malloc((size_t)w * w * 4), *o = malloc(256 * 256 * 4);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *p = img + 4 * (y * w + x);
            p[0] = (uint8_t)x, p[1] = (uint8_t)y, p[2] = 200, p[3] = 255;
        }
    v3d_hd_texels(img, w, idx, 128, o);
    const uint8_t *q = o + 4 * (10 * 128 + 100);
    CHECK(q[0] == 200 && q[1] == 10 && q[2] == 100 && q[3] == 255, "same size: %d %d %d %d", q[0], q[1], q[2], q[3]);
    q = o + 4 * (10 * 128 + 20);
    CHECK(q[3] == 0, "index 0 cut (x 20 of 128 is index x 10)");
    /* into a 64 array: each texel the mean of a 2x2 square */
    v3d_hd_texels(img, w, idx, 64, o);
    q = o + 4 * (5 * 64 + 40);
    CHECK(q[2] == 81 && q[1] == 11 && q[3] == 255, "box: r %d (80, 81 -> 81 rounded) g %d", q[2], q[1]);
    /* into a 256 array: repeated */
    v3d_hd_texels(img, w, idx, 256, o);
    q = o + 4 * (21 * 256 + 201);
    CHECK(q[2] == 100 && q[1] == 10 && q[3] == 255, "repeat: r %d g %d", q[2], q[1]);
    free(img), free(o);
}

int main(void) {
    test_remap();
    test_hd();
    if (fails) { printf("FAILED (%d)\n", fails); return 1; }
    printf("gta2_view3d_tiles: all passed\n");
    return 0;
}
