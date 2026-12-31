/*
 * gta2_light_native_test.c - src/macos/gta2_light_native.c against the lifted
 * d3ddll corner lighting it replaces (sub_00E02A80), byte for byte.
 *
 * The lifted function is copied out of the lift (tools/extract_lifted_fn.py)
 * and built twice, at -O0 (the Mac's d3ddll, built with no optimisation) and
 * at -O2 (the tablet's), with the game's defines. Each case builds a guest
 * state at random -- vertices, light records, the constants, d3ddll's
 * square-root table, the registers, flags, x87 registers and control word,
 * the back-edge count and yield hook -- runs the three from that same state,
 * and compares everything after: the whole 1 MB of guest memory mapped (the
 * constants, the records, the vertices, the stack and the table), the eight
 * registers, the flags, the x87 registers and their int64 shadows, the
 * control word, the current function, the entry trace, the back-edge count
 * and the hook's calls.
 *
 * The cases: zero, negative and up to 1024 records (more goes to the lifted
 * code, checked too), of every type; corners of quads and of n = -2..8;
 * lights in reach, out of reach, at exactly the reach (d2 == radius^2) and
 * at exactly the radius (f == 0); negative coordinates, huge values, signed
 * zeros, denormals, infinities and NaNs in every field; every rounding mode;
 * and layouts that overlap what the function reads, which must go to the
 * lifted code.
 *
 *   gta2_light_native_test [cases] [seed]     (default 40000, 1)
 */
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "recomp_types.h"
#include "gta2_light_native.h"

/* The game's host defines these (pcrecomp's runtime, gta2_main.c): here the test's own. */
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
double g_st[8];
int g_fp_top;
uint16_t g_fpu_cw;
uint32_t g_cur_func;
ptrdiff_t g_mem_base;
uint32_t g_fs_base, g_gs_base;
uint32_t g_icall_trace[ICALL_TRACE_SIZE], g_icall_from[ICALL_TRACE_SIZE], g_icall_trace_idx, g_icall_count;
static uint32_t trace_ring[16], trace_idx;
void recomp_trace_enter(uint32_t va) { trace_ring[trace_idx++ & 15] = va; }
/* The lifted body's jump table ends in an indirect tail it never takes from the top (no alias entry). */
static recomp_func_t unreachable(uint32_t va) { fprintf(stderr, "light test: the lifted code looked up 0x%08X\n", va); abort(); }
recomp_func_t recomp_lookup(uint32_t va) { return unreachable(va); }
recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_import(uint32_t va) { return unreachable(va); }

void lifted_light_o0(void);
void lifted_light_o2(void);

#define LO 0x00E00000u
#define SPAN 0x00100000u
#define COUNT_VA 0x00E43E38u
#define TABLE_VA 0x00E459E0u
#define VERTS_AREA 0x00E52000u
#define STACK_AREA 0x00E5A000u
#define SQRT_VA 0x00E60000u

static uint8_t *mem;                             /* the guest's [LO, LO + SPAN) */
static uint64_t rng;
static uint64_t r64(void) { rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27; return rng * 0x2545F4914F6CDD1Dull; }
static uint32_t r32(void) { return (uint32_t)(r64() >> 32); }
static uint32_t rn(uint32_t n) { return n ? r32() % n : 0; }
static int chance(int pct) { return (int)rn(100) < pct; }
static float urand(float lo, float hi) { return lo + (hi - lo) * (float)((double)r32() / 4294967296.0); }
static void w32(uint32_t va, uint32_t v) { memcpy(mem + (va - LO), &v, 4); }
static void wf(uint32_t va, float f) { memcpy(mem + (va - LO), &f, 4); }
static uint32_t fb(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
static float bf(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

static float special(void)
{
    static const uint32_t s[] = { 0x00000000u, 0x80000000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0xFFC00001u,
                                  0x7FA00000u, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x00800000u, 0x00000001u, 0x807FFFFFu,
                                  0x7149F2CAu /* 1e30 */, 0xF149F2CAu, 0x3F800000u, 0xBF800000u, 0x437F0000u, 0x4B000000u };
    return bf(s[rn(sizeof s / sizeof s[0])]);
}
/* In a strict case no input is a NaN: then every NaN the arithmetic makes is
 * the default one, and the two builds of the lifted code agree to the byte. */
static int strict;
static int nan_bits(uint32_t v) { return (v & 0x7F800000u) == 0x7F800000u && (v & 0x7FFFFFu); }
/* A float that is mostly v, sometimes anything. */
static float spice(float v, int pct)
{
    if (!chance(pct)) return v;
    for (;;) {
        float f = chance(70) ? special() : bf(r32());
        if (!strict || !nan_bits(fb(f))) return f;
    }
}

/* d3ddll's table (sub_00E01C10 builds it): 2^bits entries, the mantissas of
 * the square roots of [1, 2) then [2, 4), indexed by the top bits. */
static void build_sqrt(int bits, int noise)
{
    uint32_t sh = 24u - (uint32_t)bits, half = 1u << (bits - 1);
    for (uint32_t i = 0; i < half; i++) {
        float a = sqrtf(bf((i << sh) | 0x3F800000u)), b = sqrtf(bf((i << sh) | 0x40000000u));
        w32(SQRT_VA + 4u * i, fb(a) & 0x7FFFFFu);
        w32(SQRT_VA + 4u * (half + i), fb(b) & 0x7FFFFFu);
    }
    if (noise)
        for (uint32_t i = 0; i < 2 * half; i++) if (chance(10)) w32(SQRT_VA + 4u * i, strict ? r32() & 0x807FFFFFu : r32());
    w32(0x00E13864u, SQRT_VA);
    w32(0x00E13868u, sh);
}

/* The table's root of d2, as the function takes it. */
static float table_sqrt(float d2)
{
    uint32_t bits = fb(d2), m = bits & 0x7FFFFFu, e = (uint32_t)((int32_t)(bits & 0x7F800000u) >> 1), sh, tab, v;
    if (e & 0x400000u) e += 0x20000000u; else e += 0x1F800000u, m |= 0x800000u;
    e &= 0x7F800000u;
    memcpy(&tab, mem + (0x00E13864u - LO), 4);
    memcpy(&sh, mem + (0x00E13868u - LO), 4);
    m >>= sh & 31;
    memcpy(&v, mem + (tab + m * 4u - LO), 4);
    return bf(v | e);
}

typedef struct {
    uint32_t r[8], fk, fa, fb, fcf;
    double st[8];
    int64_t sti[8];
    int top;
    uint16_t cw;
    uint32_t cur, backedges, trace[16], tidx;
    void (*hook)(void);
    unsigned hooks;
} cpu_t;
static unsigned hook_calls;
static void hook(void) { hook_calls++; }

static void cpu_get(cpu_t *c)
{
    memset(c, 0, sizeof *c);
    uint32_t r[8] = { g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi };
    memcpy(c->r, r, sizeof r);
    c->fk = g_flag_k, c->fa = g_flag_a, c->fb = g_flag_b, c->fcf = g_flag_cf;
    memcpy(c->st, g_st, sizeof g_st), memcpy(c->sti, g_st_i64, sizeof c->sti);
    c->top = g_fp_top, c->cw = g_fpu_cw, c->cur = g_cur_func, c->backedges = g_backedges;
    memcpy(c->trace, trace_ring, sizeof trace_ring), c->tidx = trace_idx;
    c->hook = recomp_yield_hook, c->hooks = hook_calls;
}
static void cpu_set(const cpu_t *c)
{
    g_eax = c->r[0], g_ecx = c->r[1], g_edx = c->r[2], g_ebx = c->r[3];
    g_esp = c->r[4], g_ebp = c->r[5], g_esi = c->r[6], g_edi = c->r[7];
    g_flag_k = c->fk, g_flag_a = c->fa, g_flag_b = c->fb, g_flag_cf = c->fcf;
    memcpy(g_st, c->st, sizeof g_st), memcpy(g_st_i64, c->sti, sizeof c->sti);
    g_fp_top = c->top, g_fpu_cw = c->cw, g_cur_func = c->cur, g_backedges = c->backedges;
    memcpy(trace_ring, c->trace, sizeof trace_ring), trace_idx = c->tidx;
    recomp_yield_hook = c->hook, hook_calls = c->hooks;
    g_alias_entry = 0;
}

static const char *cpu_diff(const cpu_t *a, const cpu_t *b)
{
    static const char *rn_[8] = { "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi" };
    for (int i = 0; i < 8; i++) if (a->r[i] != b->r[i]) return rn_[i];
    if (a->fk != b->fk || a->fa != b->fa || a->fb != b->fb || a->fcf != b->fcf) return "flags";
    if (memcmp(a->st, b->st, sizeof a->st)) return "x87 registers";
    if (memcmp(a->sti, b->sti, sizeof a->sti)) return "x87 int64 shadows";
    if (a->top != b->top || a->cw != b->cw) return "x87 top or control word";
    if (a->cur != b->cur) return "current function";
    if (memcmp(a->trace, b->trace, sizeof a->trace) || a->tidx != b->tidx) return "entry trace";
    if (a->backedges != b->backedges || a->hooks != b->hooks) return "back edges or yield hook";
    return NULL;
}

static uint8_t *start_mem, *ref_mem, *o2_mem;
static uint64_t cases, natives, fallbacks, want_fallbacks, boundary_cases, zero_f_cases, fails;
static uint64_t lifted_nan_cases, lifted_other_cases, native_nan_cases, strict_cases, rounding_cases, edge_backedges;

static int is_nan_word(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return (v & 0x7F800000u) == 0x7F800000u && (v & 0x7FFFFFu); }

/* Where the lifted code's two builds disagree, they disagree on which NaN a
 * float operation gives: ARM returns the first operand's, and the compiler
 * may swap the operands of a commutative one (and at -O2 drop a float ->
 * double -> float round trip that quiets a signalling NaN). Such a word is
 * judged by the lifted code's own spread: either build's value, or a NaN
 * where both left a NaN. Returns 0 when got is the -O0 build's to the byte,
 * 1 when it differs only there (all of them words of the stack frame), -1
 * when it differs anywhere else. */
static int judge(const uint8_t *got)
{
    if (!memcmp(got, ref_mem, SPAN)) return 0;
    int r = 1;
    for (uint32_t o = 0; o < SPAN; o += 4) {
        if (!memcmp(got + o, ref_mem + o, 4) || !memcmp(got + o, o2_mem + o, 4)) continue;
        /* only in the stack frame: a colour is an integer, never a NaN */
        if (LO + o >= STACK_AREA && LO + o < STACK_AREA + 0x2000u &&
            is_nan_word(ref_mem + o) && is_nan_word(o2_mem + o) && is_nan_word(got + o)) continue;
        return -1;
    }
    return r;
}
static int verbose;

static void report_mem(const char *who, uint64_t ncase, const uint8_t *got)
{
    for (uint32_t o = 0; o < SPAN; o += 4)
        if (memcmp(got + o, ref_mem + o, 4)) {
            uint32_t a, b;
            memcpy(&a, ref_mem + o, 4), memcpy(&b, got + o, 4);
            fprintf(stderr, "light test: case %llu, %s: guest 0x%08X is %08X, the lifted -O0 code left %08X\n",
                    (unsigned long long)ncase, who, LO + o, b, a);
            return;
        }
}

static void one_case(uint64_t ncase)
{
    strict = chance(50);
    /* The constants. */
    wf(0x00E0D100u, chance(90) ? 255.0f : spice(urand(0, 300), 60));
    wf(0x00E0D10Cu, chance(92) ? 0.0f : spice(urand(-1, 1), 60));
    wf(0x00E0D114u, chance(85) ? 1.0f / 255.0f : spice(urand(0, 0.02f), 50));
    wf(0x00E10838u, chance(80) ? (float)rn(256) : spice(urand(-50, 300), 50));
    build_sqrt(8 + 2 * (int)rn(5), chance(10));

    /* The corners: n of them, around a point. */
    int32_t n = chance(80) ? (chance(50) ? 4 : 3) : (int32_t)rn(11) - 2;
    float px = chance(80) ? urand(-300, 300) : spice(urand(-1e6f, 1e6f), 30);
    float py = chance(80) ? urand(-300, 300) : spice(urand(-1e6f, 1e6f), 30);
    float pz = urand(-2, 8);
    float size = chance(70) ? urand(0, 2) : urand(0, 40);
    uint32_t verts = VERTS_AREA + 4u * rn(0x400);
    uint32_t nv = n > 0 ? (uint32_t)n : 0;
    float cx[8] = { 0 }, cy[8] = { 0 }, cz[8] = { 0 };
    for (uint32_t i = 0; i < nv + 4; i++)           /* and the bytes around them */
        for (uint32_t b = 0; b < 0x20; b += 4) w32(verts + 0x20u * i + b, r32());
    for (uint32_t i = 0; i < nv; i++) {
        cx[i] = spice(px + urand(-size, size), 2), cy[i] = spice(py + urand(-size, size), 2), cz[i] = spice(pz + urand(-1, 1), 2);
        wf(verts + 0x80u + 0x20u * i, cx[i]);
        wf(verts + 0x84u + 0x20u * i, cy[i]);
        wf(verts + 0x88u + 0x20u * i, cz[i]);
        w32(verts + 0x10u + 0x20u * i, r32());
    }

    /* The records. */
    int32_t count;
    uint32_t pick = rn(100);
    if (pick < 8) count = 0;
    else if (pick < 11) count = -(int32_t)rn(5) - 1;
    else if (pick < 50) count = 1 + (int32_t)rn(8);
    else if (pick < 80) count = 9 + (int32_t)rn(56);
    else if (pick < 96) count = 65 + (int32_t)rn(236);
    else if (pick < 98) count = 1024;
    else count = 1025 + (int32_t)rn(30);
    int big = count > 300;
    w32(COUNT_VA, (uint32_t)count);
    int32_t nrec = count > 0 ? (count < 1060 ? count : 1060) : 0;
    for (int32_t i = 0; i < nrec; i++) {
        uint32_t r = TABLE_VA + 44u * (uint32_t)i;
        uint32_t word = r32();
        if (chance(big ? 20 : 60)) word = (word & ~0x30000u) | 0x10000u;
        w32(r, word);
        float rad = chance(85) ? (float)rn(256) / 255.0f * 8.0f : spice(urand(-10, 100), 60);
        float L[3], spread = chance(80) ? 12.0f : 400.0f;
        L[0] = px + urand(-spread, spread), L[1] = py + urand(-spread, spread), L[2] = pz + urand(-4, 4);
        float r2 = rad * rad, inv = rad != 0 ? 1.0f / rad : 0.0f;
        if (nv && chance(8)) {                   /* exactly at the reach: d2 == r2, or just past it */
            uint32_t c = rn(nv);
            float rr = (float)(1 + rn(8));
            int ax = (int)rn(3);
            float *cc[3] = { &cx[c], &cy[c], &cz[c] };
            float v = (float)(int)urand(-200, 200);
            *cc[ax] = v;
            wf(verts + 0x80u + 0x20u * c + 4u * (uint32_t)ax, v);
            for (int a = 0; a < 3; a++) L[a] = *cc[a];
            L[ax] = v - (chance(50) ? rr : -rr);
            rad = rr, r2 = rr * rr, inv = 1.0f / rr;
            if (chance(30)) r2 = nextafterf(r2, 0);
            boundary_cases++;
            if (chance(50)) { rad = table_sqrt(r2); zero_f_cases++; }   /* f == 0 at that corner */
        }
        else if (nv && chance(4)) {              /* d2's rounding decides the reach: (1 + y^2) + y^2 is 1, 1 + (y^2 + y^2) is not */
            uint32_t c = rn(nv);
            float P = (float)(int)urand(-200, 200), y = bf(0x323504F3u - rn(2)), sy = chance(50) ? y : -y;
            int all = chance(30);                /* every corner there: the corners' box is that point, its bound that d2 */
            for (uint32_t i = 0; i < nv; i++) {
                if (i != c && !all) continue;
                cx[i] = P + 1, cy[i] = sy, cz[i] = y;
                wf(verts + 0x80u + 0x20u * i, cx[i]), wf(verts + 0x84u + 0x20u * i, cy[i]), wf(verts + 0x88u + 0x20u * i, cz[i]);
            }
            L[0] = P, L[1] = 0, L[2] = 0;
            rad = 2, r2 = 1, inv = 0.5f;
            rounding_cases++;
        }
        wf(r + 0x4, spice((float)rn(256) / 255.0f, 4));
        wf(r + 0x8, rad);
        wf(r + 0xC, spice(r2, 4));
        wf(r + 0x10, spice(inv, 4));
        wf(r + 0x14, spice(L[0], 3)), wf(r + 0x18, spice(L[1], 3)), wf(r + 0x1C, spice(L[2], 3));
        wf(r + 0x20, spice(urand(0, 1), 4)), wf(r + 0x24, spice(urand(0, 1), 4)), wf(r + 0x28, spice(urand(0, 1), 4));
    }

    /* The stack: the return address, the four arguments. */
    uint32_t E = STACK_AREA + 0x100u + 4u * rn(0x400);
    for (uint32_t o = E - 0x100u; o < E + 0x100u; o += 4) w32(o, r32());
    w32(E, 0);
    w32(E + 4, (uint32_t)n);
    w32(E + 8, verts);
    w32(E + 0x10, r32());

    /* Layouts the function cannot keep: the lifted code's. */
    int fallback = count > 1024 && n > 0;
    if (n > 0 && chance(3)) {
        switch (rn(4)) {
        case 0: w32(E + 8, TABLE_VA + 44u * rn(4) - 0x80u); break;          /* the positions on the records */
        case 1: w32(E + 8, 0x00E0D0F0u); fallback = 1; break;                /* the colours on the constants */
        case 2: w32(0x00E13864u, verts - 4u * rn(64)); w32(0x00E13868u, 8 + rn(8)); break;   /* the table under the colours */
        default: w32(E + 8, E - 0x60u); fallback = 1; break;                 /* the corners on the frame */
        }
    }
    if (fallback) want_fallbacks++;

    cpu_t in;
    uint32_t regs[8];
    for (int i = 0; i < 8; i++) regs[i] = r32();
    g_eax = regs[0], g_ecx = regs[1], g_edx = regs[2], g_ebx = regs[3], g_ebp = regs[5], g_esi = regs[6], g_edi = regs[7];
    g_esp = E;
    g_flag_k = rn(9), g_flag_a = r32(), g_flag_b = r32(), g_flag_cf = rn(2);
    for (int i = 0; i < 8; i++) {
        uint64_t b = r64();
        double d = chance(70) ? (double)urand(-1000, 1000) : 0;
        if (chance(30)) memcpy(&d, &b, 8);
        g_st[i] = d;
        g_st_i64[i] = chance(50) ? (int64_t)r64() : 0;
    }
    g_fp_top = (int)rn(8);
    g_fpu_cw = chance(75) ? 0x027F : (uint16_t)(0x007F | (rn(4) << 10) | (rn(4) << 8));
    g_cur_func = r32();
    uint32_t be = rn(100);
    g_backedges = be < 30 ? RECOMP_YIELD_EVERY - rn(3000) : be < 31 ? 0xFFFFFFFFu : be < 33 ? RECOMP_YIELD_EVERY + rn(10) : rn(5000);
    if (n > 0 && chance(6)) {                    /* the count reaches the mark at this call's last back edge, or one either side */
        uint64_t total = (uint64_t)n * ((count > 0 ? (uint64_t)count : 1u) + 1u);
        if (total < RECOMP_YIELD_EVERY) g_backedges = RECOMP_YIELD_EVERY - (uint32_t)total + rn(3) - 1, edge_backedges++;
    }
    recomp_yield_hook = chance(50) ? hook : NULL;
    hook_calls = rn(10);
    for (int i = 0; i < 16; i++) trace_ring[i] = r32();
    trace_idx = r32();
    cpu_get(&in);
    memcpy(start_mem, mem, SPAN);

    /* The lifted function at -O0: the reference. */
    lifted_light_o0();
    cpu_t ref, got;
    cpu_get(&ref);
    memcpy(ref_mem, mem, SPAN);

    /* At -O2 (the tablet's build). */
    memcpy(mem, start_mem, SPAN);
    cpu_set(&in);
    lifted_light_o2();
    cpu_t o2;
    cpu_get(&o2);
    memcpy(o2_mem, mem, SPAN);
    const char *d = cpu_diff(&ref, &o2);
    if (d) {                                     /* a strict case fails below; else the builds' own spread */
        lifted_other_cases++;
        if (verbose || lifted_other_cases <= 3)
            fprintf(stderr, "light test: case %llu, note, not a failure: the lifted code at -O2 differs from -O0 in %s "
                    "(from a NaN in: the builds' own spread)\n", (unsigned long long)ncase, d);
    } else if (memcmp(o2_mem, ref_mem, SPAN)) {
        int nan_only = 1;
        for (uint32_t o = 0; o < SPAN; o += 4)
            if (memcmp(o2_mem + o, ref_mem + o, 4) && !(is_nan_word(o2_mem + o) && is_nan_word(ref_mem + o))) nan_only = 0;
        if (nan_only) lifted_nan_cases++;
        else {
            lifted_other_cases++;
            if (verbose || lifted_other_cases <= 3) report_mem("note, not a failure: the lifted code at -O2, from a NaN in (the builds' own spread)", ncase, o2_mem);
        }
    }

    /* Native. */
    memcpy(mem, start_mem, SPAN);
    cpu_set(&in);
    int done = gta2_light_native();
    if (done) natives++;
    else {
        fallbacks++;
        cpu_t now;
        cpu_get(&now);
        if (cpu_diff(&in, &now) || memcmp(mem, start_mem, SPAN)) {
            fails++;
            fprintf(stderr, "light test: case %llu: the native function changed something and then left the call to the lifted code\n",
                    (unsigned long long)ncase);
        }
        lifted_light_o2();
    }
    if (fallback && done) {
        fails++;
        fprintf(stderr, "light test: case %llu: a layout the native function cannot keep (%d records), and it ran\n",
                (unsigned long long)ncase, count);
    }
    cpu_get(&got);
    /* the registers and the rest as one build of the lifted code left them (either, where they disagree) */
    d = cpu_diff(&ref, &got);
    if (d && !strict && !cpu_diff(&o2, &got)) d = NULL;
    int j = judge(mem);
    if (j == 1) native_nan_cases++;
    if (strict && (memcmp(o2_mem, ref_mem, SPAN) || cpu_diff(&ref, &o2) || memcmp(mem, ref_mem, SPAN) || cpu_diff(&ref, &got))) {
        fails++;
        fprintf(stderr, "light test: case %llu, no NaN in: not the same bytes everywhere\n", (unsigned long long)ncase);
        report_mem(memcmp(o2_mem, ref_mem, SPAN) ? "the lifted code at -O2" : "the native function", ncase,
                   memcmp(o2_mem, ref_mem, SPAN) ? o2_mem : mem);
    }
    if (strict) strict_cases++;
    if (d || j < 0) {
        fails++;
        if (d) fprintf(stderr, "light test: case %llu (n %d, %d records): the native function differs in %s\n",
                       (unsigned long long)ncase, n, count, d);
        else report_mem("the native function", ncase, mem);
    }
    cases++;
}

int main(int argc, char **argv)
{
    uint64_t want = argc > 1 ? strtoull(argv[1], NULL, 0) : 40000;
    rng = argc > 2 ? strtoull(argv[2], NULL, 0) : 1;
    if (!rng) rng = 1;
    verbose = getenv("GTA2_LIGHT_TEST_VERBOSE") != NULL;
    void *want_at = (void *)ADDR(LO);
    mem = mmap(want_at, SPAN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    if (mem != want_at) { perror("light test: mmap"); return 1; }
    start_mem = malloc(SPAN), ref_mem = malloc(SPAN), o2_mem = malloc(SPAN);
    if (!start_mem || !ref_mem || !o2_mem) return 1;
    for (uint32_t o = 0; o < SPAN; o += 4) w32(LO + o, r32());
    gta2_light_native_set(1);
    for (uint64_t i = 0; i < want && fails < 20; i++) one_case(i);

    /* An alias entry (a jump into the body) is the lifted code's, untouched. */
    cpu_t before, after;
    cpu_get(&before);
    g_alias_entry = 0x00E02AE9u;
    int took = gta2_light_native();
    g_alias_entry = 0;
    cpu_get(&after);
    if (took || cpu_diff(&before, &after)) fails++, fprintf(stderr, "light test: an alias entry was taken\n");
    /* Off: every call is the lifted code's. */
    gta2_light_native_set(0);
    g_esp = STACK_AREA + 0x200u;
    if (gta2_light_native()) fails++, fprintf(stderr, "light test: switched off and it ran\n");

    const gta2_light_native_stats_t *s = gta2_light_native_stats();
    printf("light test: %llu cases, %llu native, %llu left to the lifted code (%llu laid out to be), "
           "%llu lights culled for a whole polygon, %llu light-corner sums, %llu at exactly the reach (%llu at f == 0)\n",
           (unsigned long long)cases, (unsigned long long)natives, (unsigned long long)fallbacks,
           (unsigned long long)want_fallbacks, (unsigned long long)s->culled, (unsigned long long)s->added,
           (unsigned long long)boundary_cases, (unsigned long long)zero_f_cases);
    if (!fails && (natives < cases * 8 / 10 || !s->culled || !s->added || fallbacks < want_fallbacks)) {
        fprintf(stderr, "light test: the cases did not reach every path\n");
        fails++;
    }
    printf("light test: %llu records placed where the order of d2's sum decides the reach, %llu calls ending at the yield mark\n",
           (unsigned long long)rounding_cases, (unsigned long long)edge_backedges);
    printf("light test: %llu cases with no NaN in: the three the same to the byte\n", (unsigned long long)strict_cases);
    printf("light test: the lifted code's own builds (-O0, -O2) left different NaNs in %llu cases, "
           "differed otherwise in %llu; the native function took one build's NaN or the other's in %llu\n",
           (unsigned long long)lifted_nan_cases, (unsigned long long)lifted_other_cases, (unsigned long long)native_nan_cases);
    printf("light test: %s\n", fails ? "FAIL" : "every byte the same as the lifted code (NaN payloads: as either build)");
    return fails ? 1 : 0;
}
