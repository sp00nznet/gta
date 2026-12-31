/*
 * gta2_lighting.c - GTA2's dynamic lights per pixel (--lighting pixel).
 *
 * d3ddll lights a polygon at its corners. gbh_AddLight (sub_00E01D70) keeps
 * each light in a 44-byte record from 0x00E459E0 (count at 0x00E43E38): +0
 * the game's word (bits 16-17 the type: 1 lights), +4 intensity (byte 0 /
 * 255), +8 radius (byte 1 / 255 * 8), +C radius^2, +10 1 / radius, +14..+1C
 * the position, +20..+28 the colour (0..1). Before a quad (sub_00E02CC0) or
 * a triangle (sub_00E04020) goes to DrawPrimitive, and only when lighting is
 * on and the scene is not at full brightness (0x00E10838 below 255), it
 * calls sub_00E02A80(n, verts, _, shade): each D3DTLVERTEX's colour (verts +
 * 0x20 i + 0x10) becomes, per channel, colour * shade / 255 * sum of the
 * lights within reach of the corner's world position (verts + 0x80 + 0x20 i)
 * of (radius - distance) / radius * intensity * light colour, plus
 * 0x00E10838, at most 255.
 *
 * The edits in tools/patch_gen_gta2.py call gta2_light_prim just before that
 * lighting and gta2_light_done after the draw. With per-pixel lighting on,
 * the corners' world positions, unlit colours and the lights go to
 * d3d_metal.m, whose shader evaluates the same sum at each pixel from the
 * interpolated world position; the corners keep their values (up to the
 * square root, exact here, a table in d3ddll), the light pools between them
 * are round instead of spread across the polygon. Off (the default, and the
 * Classic picture), nothing is recorded and d3ddll's corner colours are drawn.
 * Nothing here changes what the game computes: the guest's vertices are only
 * read.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "gta2_light_native.h"

extern int hle_metal_pixel_lights;
void hle_metal_lights(int n, const float (*l)[12], float ambient);
void hle_metal_lit_prim(int n, const float (*xy)[2], const float (*wp)[3], const float (*base)[3], const uint32_t mask[2]);

#define LIGHT_COUNT 0x00E43E38u
#define LIGHT_TABLE 0x00E459E0u
#define LIGHT_AMBIENT 0x00E10838u
#define MAX_LIGHTS 64                       /* d3d_metal.m's LIGHTS */

static uint64_t g_prims, g_lit, g_too_many;
static int g_most;
/* GTA2_LIGHT_CHECK: the formula here against d3ddll's at each corner. */
static int g_check = -1;
static uint64_t g_checked, g_off1, g_off_more;
static int g_worst;
static struct { uint32_t verts; int n, k; float l[MAX_LIGHTS][12], wp[4][3], base[4][3], amb; } g_last;

static float f32(uint32_t va) { uint32_t v = MEM32(va); float f; memcpy(&f, &v, 4); return f; }

/* Just before d3ddll lights `n` vertices at `verts` with shade byte `shade`. */
void gta2_light_prim(uint32_t verts, uint32_t n, uint32_t shade) {
    if (g_check < 0) g_check = getenv("GTA2_LIGHT_CHECK") != NULL;
    g_last.verts = 0;
    if ((!hle_metal_pixel_lights && !g_check) || !verts || n < 3 || n > 4) return;
    g_prims++;
    float l[MAX_LIGHTS][12];
    int count = (int)MEM32(LIGHT_COUNT), k = 0;
    if (count < 0 || count > 1024) return;
    for (int i = 0; i < count; i++) {
        uint32_t r = LIGHT_TABLE + 44u * (uint32_t)i;
        if (((MEM32(r) >> 16) & 3) != 1) continue;       /* sub_00E02A80 uses type 1 only */
        if (k == MAX_LIGHTS) { g_too_many++; hle_metal_lit_prim(0, NULL, NULL, NULL, NULL); return; }   /* d3ddll's corners */
        float *o = l[k++];
        o[0] = f32(r + 0x14), o[1] = f32(r + 0x18), o[2] = f32(r + 0x1C), o[3] = f32(r + 0x8);
        o[4] = f32(r + 0x20), o[5] = f32(r + 0x24), o[6] = f32(r + 0x28), o[7] = f32(r + 0x4);
        o[8] = f32(r + 0xC), o[9] = f32(r + 0x10), o[10] = 0, o[11] = 0;
    }
    if (k > g_most) g_most = k;
    if (hle_metal_pixel_lights) hle_metal_lights(k, (const float (*)[12])l, f32(LIGHT_AMBIENT));
    float xy[4][2], wp[4][3], base[4][3], s = (float)(shade & 0xFF) * (1.0f / 255.0f);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = verts + 0x20u * i, w = verts + 0x80u + 0x20u * i, c = MEM32(v + 0x10);
        xy[i][0] = f32(v), xy[i][1] = f32(v + 4);
        wp[i][0] = f32(w), wp[i][1] = f32(w + 4), wp[i][2] = f32(w + 8);
        base[i][0] = (float)((c >> 16) & 0xFF) * s, base[i][1] = (float)((c >> 8) & 0xFF) * s, base[i][2] = (float)(c & 0xFF) * s;
    }
    /* The lights within reach of the corners' box: the others give 0 at
     * every point of the polygon (outside their radius everywhere on it). */
    uint32_t mask[2] = { 0, 0 };
    float lo[3], hi[3];
    for (int c = 0; c < 3; c++) {
        lo[c] = hi[c] = wp[0][c];
        for (uint32_t i = 1; i < n; i++) lo[c] = fminf(lo[c], wp[i][c]), hi[c] = fmaxf(hi[c], wp[i][c]);
    }
    for (int i = 0; i < k; i++) {
        float d2 = 0;
        for (int c = 0; c < 3; c++) {
            float q = l[i][c] < lo[c] ? lo[c] - l[i][c] : l[i][c] > hi[c] ? l[i][c] - hi[c] : 0;
            d2 += q * q;
        }
        if (d2 <= l[i][8]) mask[i >> 5] |= 1u << (i & 31);
    }
    if (hle_metal_pixel_lights)
        hle_metal_lit_prim((int)n, (const float (*)[2])xy, (const float (*)[3])wp, (const float (*)[3])base, mask);
    g_lit++;
    if (g_check) {
        g_last.verts = verts, g_last.n = (int)n, g_last.k = k, g_last.amb = f32(LIGHT_AMBIENT);
        memcpy(g_last.l, l, sizeof l[0] * (size_t)k), memcpy(g_last.wp, wp, sizeof wp), memcpy(g_last.base, base, sizeof base);
    }
}
/* The shader's sum (d3d_metal.m's fs) at one point, in C: a channel 0..255. */
static void lit_at(const float p[3], const float base[3], float out[3]) {
    float acc[3] = { 0, 0, 0 };
    for (int i = 0; i < g_last.k; i++) {
        const float *L = g_last.l[i];
        float dx = p[0] - L[0], dy = p[1] - L[1], dz = p[2] - L[2], d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > L[8]) continue;
        float f = (L[3] - sqrtf(d2)) * L[9];
        if (f > 0) for (int c = 0; c < 3; c++) acc[c] += f * L[7] * L[4 + c];
    }
    for (int c = 0; c < 3; c++) out[c] = fminf(base[c] * acc[c] + g_last.amb, 255.0f);
}
/* After the draw: the vertices are no longer the ones lit. */
void gta2_light_done(void) {
    if (hle_metal_pixel_lights) hle_metal_lit_prim(0, NULL, NULL, NULL, NULL);
    if (!g_check || !g_last.verts) return;
    for (int i = 0; i < g_last.n; i++) {                 /* d3ddll has lit the corners by now */
        uint32_t c = MEM32(g_last.verts + 0x20u * (uint32_t)i + 0x10);
        int got[3] = { (int)((c >> 16) & 0xFF), (int)((c >> 8) & 0xFF), (int)(c & 0xFF) };
        float want[3];
        lit_at(g_last.wp[i], g_last.base[i], want);
        for (int ch = 0; ch < 3; ch++) {
            int d = abs(got[ch] - (int)lrintf(want[ch]));
            if (d > g_worst) g_worst = d;
            if (d == 1) g_off1++;
            else if (d > 1) g_off_more++;
            g_checked++;
        }
    }
    g_last.verts = 0;
}

void gta2_lighting_report(void) {
    const gta2_light_native_stats_t *ns = gta2_light_native_stats();
    if (ns->calls || ns->lifted)
        fprintf(stderr, "[light] corners: %llu calls lit in C (gta2_light_native.c), %llu by the lifted code; "
                "%llu lights skipped for a whole polygon\n", (unsigned long long)ns->calls,
                (unsigned long long)ns->lifted, (unsigned long long)ns->culled);
    if (g_check > 0 && g_checked)
        fprintf(stderr, "[light] check: %llu corner channels against d3ddll's, %llu off by 1, %llu by more (worst %d)\n",
                (unsigned long long)g_checked, (unsigned long long)g_off1, (unsigned long long)g_off_more, g_worst);
    if (hle_metal_pixel_lights && g_prims)
        fprintf(stderr, "[light] per pixel: %llu lit polygons, up to %d lights, %llu with more than %d (left to d3ddll)\n",
                (unsigned long long)g_lit, g_most, (unsigned long long)g_too_many, MAX_LIGHTS);
}

/* The scene's ambient light, 0..1: d3ddll's 0x00E10838 (0..255, which
 * sub_00E02A80 adds to every lit corner) over 255. gbh_SetAmbient
 * (sub_00E01D50) stores its argument times [0xE0D100] there; the game calls
 * it through [0x5952F4] with 1.0 at a level's start (0x00456BE7) and, each
 * frame while lighting is on ([0x595011]), with the level's ambient, the Q14
 * word [[0x6633C8]] (sub_00472110 at 0x00472129: sub_00401B10 is that word
 * times 1/16384, [0x56E3C4]). The 3D view's sky and fog take their colour
 * from it (gta2_view3d.m). */
float gta2_light_ambient(void) {
    float a = f32(LIGHT_AMBIENT) / 255.0f;
    return a != a ? 1.0f : a < 0 ? 0 : a > 1 ? 1 : a;
}
