/*
 * gta2_light_native.c - d3ddll's corner lighting (sub_00E02A80) in plain C,
 * bit for bit what the lifted function does.
 *
 * sub_00E02A80(n, verts, _, shade), stdcall (ret 0x10), lights n D3DTLVERTEX
 * corners against gbh_AddLight's records (gta2_lighting.c has the layout):
 * for each corner, for each record of type 1 (word bits 16-17), the squared
 * distance to the corner's world position (verts + 0x80 + 0x20 i); within
 * reach (d2 <= radius^2), d = a square root by d3ddll's table ([0xE13864],
 * shift [0xE13868]), f = (radius - d) / radius, and when f > 0 the channel
 * sums gain f * intensity * colour; then each channel of the corner's colour
 * (verts + 0x10 + 0x20 i) becomes colour * shade / 255 * sum + ambient, at
 * most 255, rounded by the x87 control word. It is the hottest function of
 * the game's thread: a tile or sprite quad at a time, every light record for
 * every corner, through the lift's eight-register x87 shuffle.
 *
 * Exactness. The lift models the x87 stack as doubles (fp_push, _ST: each
 * operation rounded to double, a float store rounded to float, fistp by the
 * control word's RC through fp_round_cw); this file does the same operations
 * on doubles in the same order, with contraction off (no fused multiply-add),
 * and writes everything the lifted function leaves behind: the corners'
 * colours, the final contents of its stack frame (locals, saved registers,
 * and the argument slots it reuses), eax/ecx/edx, esp past the arguments, the
 * flags of its last instruction, the x87 registers as the push/pop shuffle
 * leaves them (the bottom slots zeroed to the stack's deepest point), the
 * entry trace, and the loop back-edge count with its yield hook.
 *
 * Two things it does not repeat, both exact:
 *   - the active records are read once per call, not once per corner: the
 *     function writes only the colours and its frame, so the records, the
 *     constants and the table read the same each time;
 *   - a light whose sphere reaches none of the corners is skipped for all of
 *     them. For a corner out of reach (d2 > radius^2) the lifted code skips
 *     the light whole: nothing is added, not even +0, so skipping it is not
 *     a question of signed zeros. The test is a lower bound of every
 *     corner's d2, computed as the lift computes d2 but from the corners'
 *     box: with every coordinate finite, |v - L| >= q per axis gives
 *     fl(v - L)^2 >= fl(q)^2 and the rounded sums keep the order, so
 *     lb > radius^2 means d2 > radius^2 at each corner. A NaN or infinite
 *     coordinate turns the bound off (the lifted code goes on with a NaN d2:
 *     the comparison is unordered).
 *
 * Where these could not hold it leaves the call to the lifted code (returns
 * 0): the colours or the frame overlapping what the function reads (the
 * records, the constants, the table, each other), more than LIGHTS_MAX
 * records, or an alias entry. The yield hook, when the count of back edges
 * passes RECOMP_YIELD_EVERY inside the call, runs once the call is done
 * instead of between two corners (another guest thread sees the colours all
 * lit or none; on the PC it could have seen them at any point).
 *
 * tests/gta2_light_native_test.c runs it against the lifted function, built
 * as the Mac (-O0) and the tablet (-O2) build it, on random and edge inputs,
 * and compares every byte. GTA2_LIGHT_LIFTED=1 leaves every call to the
 * lifted code, for comparison. The call is tools/patch_gen_gta2.py's, at the
 * top of the lifted sub_00E02A80.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "gta2_light_native.h"

#pragma STDC FP_CONTRACT OFF
#pragma clang fp contract(off)

#ifdef RECOMP_X87_RING
#error "gta2_light_native.c leaves the x87 registers as fp_push_impl's shuffle does; the ring model needs its own"
#endif
#ifdef RECOMP_X87_LOCAL
#error "gta2_light_native.c leaves the x87 registers as fp_push_impl's shuffle does; RECOMP_X87_LOCAL needs its own"
#endif

#define FN_VA       0x00E02A80u
#define C_255       0x00E0D100u     /* 255.0: the clamp */
#define C_ZERO      0x00E0D10Cu     /* 0.0: the sums' start and the f > 0 test */
#define C_SHADE     0x00E0D114u     /* 1/255: the shade byte's scale */
#define C_AMBIENT   0x00E10838u
#define C_SQRT_TAB  0x00E13864u
#define C_SQRT_SH   0x00E13868u
#define C_COUNT     0x00E43E38u
#define LIGHT_TABLE 0x00E459E0u
#define LIGHT_SIZE  44u
#define LIGHTS_MAX  1024

static inline uint32_t rd32(uint32_t va) { uint32_t v; memcpy(&v, (const void *)ADDR(va), 4); return v; }
static inline float rdf(uint32_t va) { float v; memcpy(&v, (const void *)ADDR(va), 4); return v; }
static inline void wr32(uint32_t va, uint32_t v) { memcpy((void *)ADDR(va), &v, 4); }
static inline uint32_t fbits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
static inline float bitsf(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

/* [a0, a1) and [b0, b1), 64-bit so that nothing wraps */
static inline int overlaps(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) { return a0 < b1 && b0 < a1; }

typedef struct { float x, y, z, r2, rad, inv, inten, cr, cg, cb; int finite; } light_t;

static int g_on = -1;
static gta2_light_native_stats_t g_stats;

void gta2_light_native_set(int on) { g_on = on ? 1 : 0; }
const gta2_light_native_stats_t *gta2_light_native_stats(void) { return &g_stats; }

/* The lifted loop's RECOMP_BACKEDGE, `count` times. */
static void backedges(uint64_t count)
{
    while (count) {
        uint32_t c = g_backedges;
        if (!recomp_yield_hook) { g_backedges = c + (uint32_t)count; return; }
        if (c == 0xFFFFFFFFu) { g_backedges = 0; count--; continue; }     /* wraps below the mark */
        uint64_t to_mark = c >= RECOMP_YIELD_EVERY ? 1 : (uint64_t)(RECOMP_YIELD_EVERY - c);
        if (count < to_mark) { g_backedges = c + (uint32_t)count; return; }
        count -= to_mark;
        g_backedges = 0;
        recomp_yield_hook();
    }
}

int gta2_light_native(void)
{
    if (g_on < 0) {
        const char *e = getenv("GTA2_LIGHT_LIFTED");
        g_on = !(e && *e && *e != '0');
    }
    if (!g_on || g_alias_entry) return 0;

    const uint32_t E = g_esp;                    /* at the return address; ebp = E - 4 */
    const uint32_t n_word = rd32(E + 4), verts = rd32(E + 8), shade = rd32(E + 0x10) & 0xFFu;
    const int32_t n = (int32_t)n_word;
    /* static, not 45 KB of stack a call: one guest thread at a time runs lifted code (the machine lock) */
    static light_t L[LIGHTS_MAX];
    static uint8_t skip[LIGHTS_MAX];
    int k = 0;
    int32_t count = 0;

    if (n > 0) {
        /* What it writes: the colours (within the corners' span) and its frame. */
        const uint64_t v0 = (uint64_t)verts + 0x10u, v1 = (uint64_t)verts + 0x20u * (uint64_t)(n - 1) + 0x8Cu;
        const uint64_t f0 = (uint64_t)E - 0x44u, f1 = (uint64_t)E + 0x14u;
        if (v1 > 0x100000000ull || E < 0x44u || f1 > 0x100000000ull || overlaps(v0, v1, f0, f1)) goto lifted;
        static const uint32_t consts[] = { C_255, C_ZERO, C_SHADE, C_AMBIENT, C_SQRT_TAB, C_SQRT_SH, C_COUNT };
        for (unsigned i = 0; i < sizeof consts / sizeof consts[0]; i++)
            if (overlaps(v0, v1, consts[i], consts[i] + 4u) || overlaps(f0, f1, consts[i], consts[i] + 4u)) goto lifted;
        count = (int32_t)rd32(C_COUNT);
        if (count > LIGHTS_MAX) goto lifted;
        if (count > 0) {
            const uint64_t t0 = LIGHT_TABLE, t1 = LIGHT_TABLE + (uint64_t)LIGHT_SIZE * (uint64_t)count;
            if (overlaps(v0, v1, t0, t1) || overlaps(f0, f1, t0, t1)) goto lifted;
            for (int32_t i = 0; i < count; i++) {
                const uint32_t r = LIGHT_TABLE + LIGHT_SIZE * (uint32_t)i;
                if ((rd32(r) & 0x30000u) != 0x10000u) continue;
                light_t *l = &L[k++];
                l->inten = rdf(r + 0x4), l->rad = rdf(r + 0x8), l->r2 = rdf(r + 0xC), l->inv = rdf(r + 0x10);
                l->x = rdf(r + 0x14), l->y = rdf(r + 0x18), l->z = rdf(r + 0x1C);
                l->cr = rdf(r + 0x20), l->cg = rdf(r + 0x24), l->cb = rdf(r + 0x28);
                l->finite = isfinite(l->x) && isfinite(l->y) && isfinite(l->z);
            }
            if (k) {                             /* the square-root table, all it can index */
                const uint32_t tab = rd32(C_SQRT_TAB), sh = rd32(C_SQRT_SH) & 31u;
                const uint64_t s0 = tab, s1 = (uint64_t)tab + 4u * ((uint64_t)(0xFFFFFFu >> sh) + 1u);
                if (s1 > 0x100000000ull || overlaps(v0, v1, s0, s1) || overlaps(f0, f1, s0, s1)) goto lifted;
            }
        }
    }

    /* The call is ours from here. RECOMP_ENTER's part: */
    g_cur_func = FN_VA;
#ifdef RECOMP_TRACE
    recomp_trace_enter(FN_VA);
#endif
    g_stats.calls++;
    /* push ebp; and [ebp+0x14] = shade & 0xFF; fild; fmul [0xE0D114]; fstp [ebp-4] */
    const float s_f = (float)((double)(int32_t)shade * (double)rdf(C_SHADE));
    wr32(E - 4, g_ebp);
    wr32(E + 0x10, shade);
    wr32(E - 8, fbits(s_f));
    if (n <= 0) {                                /* cmp eax, ecx; jle: straight out */
        g_st[7] = 0.0, g_st_i64[7] = 0;          /* the fild, popped */
        g_eax = n_word;
        g_ecx = 0;
        g_esp = E + 20;
        g_flag_k = FK_CMP, g_flag_a = n_word, g_flag_b = 0, g_flag_cf = 0;
        return 1;
    }

    const double z0 = (double)rdf(C_ZERO), amb = (double)rdf(C_AMBIENT), c255 = (double)rdf(C_255);
    const double s = (double)s_f;
    const uint32_t tab = rd32(C_SQRT_TAB), sh = rd32(C_SQRT_SH) & 31u;

    /* The lights whose reach takes in none of the corners: see the header. */
    memset(skip, 0, (size_t)k);
    if (k) {
        float lo[3], hi[3];
        int finite = 1;
        for (int32_t i = 0; i < n && finite; i++) {
            const uint32_t p = verts + 0x80u + 0x20u * (uint32_t)i;
            for (int a = 0; a < 3; a++) {
                const float v = rdf(p + 4u * (uint32_t)a);
                if (!isfinite(v)) { finite = 0; break; }
                if (i == 0 || v < lo[a]) lo[a] = v;
                if (i == 0 || v > hi[a]) hi[a] = v;
            }
        }
        if (finite)
            for (int j = 0; j < k; j++) {
                const light_t *l = &L[j];
                if (!l->finite) continue;
                const float c[3] = { l->x, l->y, l->z };
                double q[3];
                for (int a = 0; a < 3; a++)
                    q[a] = c[a] < lo[a] ? (double)lo[a] - (double)c[a] : c[a] > hi[a] ? (double)c[a] - (double)hi[a] : 0.0;
                const double qx2 = q[0] * q[0], qy2 = q[1] * q[1], qz2 = q[2] * q[2];
                const double lb = (qx2 + qy2) + qz2;
                if (lb > (double)l->r2) skip[j] = 1, g_stats.culled++;
            }
    }

    uint32_t old = 0, red = 0, green = 0, blue = 0, Rb = 0, Gb = 0, Bb = 0, Ri = 0, Gi = 0, Bi = 0;
    float Bacc_f = 0, Cacc_f = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint32_t vc = verts + 0x10u + 0x20u * (uint32_t)i, vp = verts + 0x80u + 0x20u * (uint32_t)i;
        const double px = (double)rdf(vp), py = (double)rdf(vp + 4), pz = (double)rdf(vp + 8);
        double A = z0, B = z0, C = z0;           /* fld [0xE0D10C] three times: red, green, blue */
        for (int j = 0; j < k; j++) {
            if (skip[j]) continue;
            const light_t *l = &L[j];
            const double dx = px - (double)l->x, dy = py - (double)l->y, dz = pz - (double)l->z;
            const double dx2 = dx * dx, dy2 = dy * dy, dz2 = dz * dz;
            const double d2 = (dx2 + dy2) + dz2;
            if (d2 > (double)l->r2) continue;    /* fcom; test ah, 0x41; je: out of reach (NaN goes on) */
            /* fstp [ebp+0x14]; the square root by d3ddll's table */
            const uint32_t bits = fbits((float)d2);
            uint32_t m = bits & 0x007FFFFFu;
            uint32_t e = (uint32_t)((int32_t)(bits & 0x7F800000u) >> 1);
            if (e & 0x00400000u) e += 0x20000000u;
            else e += 0x1F800000u, m |= 0x00800000u;
            e &= 0x7F800000u;
            m >>= sh;
            const float d = bitsf(rd32(tab + m * 4u) | e);
            double f = (double)l->rad - (double)d;
            f = f * (double)l->inv;
            if (!(f > z0)) continue;             /* fcom [0xE0D10C]; test ah, 0x41; jne */
            f = f * (double)l->inten;
            const double ar = (double)l->cr * f, ag = (double)l->cg * f, ab = (double)l->cb * f;
            A = A + ar, B = B + ag, C = C + ab;
            g_stats.added++;
        }
        /* the colour */
        old = rd32(vc);
        green = (old >> 8) & 0xFFu, blue = old & 0xFFu, red = (old >> 16) & 0xFFu;
        Bacc_f = (float)B, Cacc_f = (float)C;    /* fstp [ebp+0xC], fstp [ebp-8] */
        const float green_f = (float)(double)(int64_t)green, blue_f = (float)(double)(int64_t)blue;
        const double rs = (double)(int64_t)red * s, rd = rs * A + amb;
        Rb = rd > c255 ? 0x437F0000u : fbits((float)rd);
        const double gs = s * (double)green_f, gsum = gs * (double)Bacc_f, gd = gsum + amb;
        Gb = gd > c255 ? 0x437F0000u : fbits((float)gd);
        const double bs = s * (double)blue_f, bsum = bs * (double)Cacc_f, bd = bsum + amb;
        Bb = bd > c255 ? 0x437F0000u : fbits((float)bd);
        Ri = (uint32_t)(int32_t)fp_round_cw((double)bitsf(Rb), g_fpu_cw);
        Gi = (uint32_t)(int32_t)fp_round_cw((double)bitsf(Gb), g_fpu_cw);
        Bi = (uint32_t)(int32_t)fp_round_cw((double)bitsf(Bb), g_fpu_cw);
        wr32(vc, (((Ri << 8) | Gi) << 8) | (old & 0xFF000000u) | Bi);
    }

    /* The frame as the last corner left it (ebp = E - 4). */
    wr32(E + 0x4, Bb);                           /* [ebp+8] */
    wr32(E + 0x8, fbits(Bacc_f));                /* [ebp+0xC] */
    wr32(E + 0x10, Gb);                          /* [ebp+0x14] */
    wr32(E - 0xC, fbits(Cacc_f));                /* [ebp-8] */
    wr32(E - 0x10, Rb);                          /* [ebp-0xC] */
    wr32(E - 0x14, 0);                           /* [ebp-0x10], the corner count */
    wr32(E - 0x18, Ri), wr32(E - 0x1C, Gi), wr32(E - 0x20, Bi);
    wr32(E - 0x24, 0), wr32(E - 0x28, green);    /* the fild qword pairs */
    wr32(E - 0x2C, 0), wr32(E - 0x30, blue);
    wr32(E - 0x34, 0), wr32(E - 0x38, red);
    wr32(E - 0x3C, g_edi), wr32(E - 0x40, g_esi), wr32(E - 0x44, g_ebx);
    /* The x87 registers: seven deep when a record of type 1 was looked at, else three. */
    const int depth = (count > 0 && k > 0) ? 7 : 3;
    for (int i = 8 - depth; i < 8; i++) g_st[i] = 0.0, g_st_i64[i] = 0;
    g_eax = 0;                                   /* the corner count, at 0 */
    g_ecx = 0;
    g_edx = old & 0xFF000000u;
    g_esp = E + 20;
    g_flag_k = FK_DEC, g_flag_a = 1, g_flag_b = 1, g_flag_cf = 0;
    /* RECOMP_BACKEDGE: once per record per corner (once when there are none), once per corner */
    backedges((uint64_t)n * ((count > 0 ? (uint64_t)count : 1u) + 1u));
    return 1;

lifted:
    g_stats.lifted++;
    return 0;
}
