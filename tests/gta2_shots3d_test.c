/* GTA3 shots for GTA2's 3D view: the axis, the ribbon, the mean colour, the
 * textures each kind needs, the table of shots, the bullets' ends, the spark
 * groups and the puff pool (src/macos/gta2_shots3d.c). Run under ASan/UBSan by CMake. */
#include "gta2_shots3d.h"
#include "gta2_fx3d.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)

static int finite4(const float q[4][3])
{
    int i, k;
    for (i = 0; i < 4; i++)
        for (k = 0; k < 3; k++)
            if (!isfinite(q[i][k])) return 0;
    return 1;
}
static float dist3(const float a[3], const float b[3])
{
    return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

/* A 4x32 image drawn northward: corner 0 -> 3 is its long side, forward. */
static void test_axis(void)
{
    const float c[4][3] = { { -0.03125f, 0, 2 }, { 0.03125f, 0, 2 }, { 0.03125f, 0.5f, 2 }, { -0.03125f, 0.5f, 2 } };
    float axis[3] = { 9, 9, 9 }, len = -1, wid = -1;
    CHECK(g3sh_axis(c, axis, &len, &wid) == 0);
    CHECK(NEAR(axis[0], 0) && NEAR(axis[1], 1) && axis[2] == 0);
    CHECK(NEAR(len, 0.5f) && NEAR(wid, 0.0625f));
    /* turned: the same image drawn eastward-south-east keeps a unit axis in xy */
    {
        const float d[4][3] = { { 0, 0, 1 }, { 0, 1, 1 }, { 3, 1, 1 }, { 3, 0, 1 } };
        CHECK(g3sh_axis(d, axis, &len, &wid) == 0);
        CHECK(NEAR(axis[0], 1) && NEAR(axis[1], 0) && axis[2] == 0 && NEAR(len, 3) && NEAR(wid, 1));
    }
}

static void test_axis_degenerate(void)
{
    const float c[4][3] = { { 1, 2, 3 }, { 1, 2, 3 }, { 1, 2, 3 }, { 1, 2, 3 } };
    float axis[3] = { 9, 9, 9 }, len = -1, wid = -1;
    CHECK(g3sh_axis(c, axis, &len, &wid) == -1);
    CHECK(axis[0] == 1 && axis[1] == 0 && axis[2] == 0 && len == 0);
    CHECK(wid == 0);
}

static void test_ribbon_flat(void)
{
    const float a[3] = { 0, 0, 0 }, b[3] = { 1, 0, 0 }, eye[3] = { 0.5f, 0, 5 }, right[3] = { 1, 0, 0 };
    float q[4][3];
    int i;
    g3sh_ribbon(a, b, 0.1f, eye, right, q);
    CHECK(finite4(q));
    for (i = 0; i < 4; i++) CHECK(NEAR(fabsf(q[i][1]), 0.05f) && NEAR(q[i][2], 0));
    /* a-s, a+s, b+s, b-s */
    CHECK(NEAR(q[0][0], 0) && NEAR(q[1][0], 0) && NEAR(q[2][0], 1) && NEAR(q[3][0], 1));
    CHECK(NEAR(q[0][1], -q[1][1]) && NEAR(q[1][1], q[2][1]) && NEAR(q[0][1], q[3][1]));
}

/* The eye on the line through a and b: the ribbon is seen end-on, so it falls back to a quad across right,
 * facing the camera, of side width. */
static void test_ribbon_axis_at_camera(void)
{
    const float a[3] = { 2, 3, 1 }, b[3] = { 2, 3, 1.5f }, eye[3] = { 2, 3, 10 }, right[3] = { 1, 0, 0 };
    float q[4][3], e[3];
    int k;
    g3sh_ribbon(a, b, 0.1f, eye, right, q);
    CHECK(finite4(q));
    for (k = 0; k < 3; k++) e[k] = q[1][k] - q[0][k];
    CHECK(NEAR(e[0], 0.1f) && NEAR(e[1], 0) && NEAR(e[2], 0));          /* across right, width */
    CHECK(NEAR(dist3(q[0], q[3]), 0.1f) && NEAR(dist3(q[1], q[2]), 0.1f));
    for (k = 0; k < 3; k++) e[k] = q[3][k] - q[0][k];
    CHECK(NEAR(e[2], 0));                                               /* square to the view (along z here) */
    /* as g3sh_axis makes them: a horizontal ribbon, the eye at its height on its line */
    {
        const float h0[3] = { 2, 3, 1 }, h1[3] = { 2.5f, 3, 1 }, heye[3] = { 10, 3, 1 }, hright[3] = { 0, 1, 0 };
        g3sh_ribbon(h0, h1, 0.1f, heye, hright, q);
        CHECK(finite4(q));
        for (k = 0; k < 3; k++) e[k] = q[1][k] - q[0][k];
        CHECK(NEAR(e[0], 0) && NEAR(e[1], 0.1f) && NEAR(e[2], 0));      /* across right, width */
        for (k = 0; k < 3; k++) e[k] = q[3][k] - q[0][k];
        CHECK(NEAR(e[0], 0) && NEAR(e[1], 0) && NEAR(fabsf(e[2]), 0.1f)); /* square to right and the view: upright */
        CHECK(NEAR(q[0][0], 2.25f) && NEAR(q[2][0], 2.25f));            /* at the middle */
    }
}

/* An electro piece's ribbon is lifted off the street (Ruling S19): from any eye, its lowest corner is at or above
 * the sprite's z, and its middle (the coronastar's place) is wid/2 + G3SH_LIFT up. */
static void test_electro_lift(void)
{
    const float pos[3] = { 10, 20, 2 }, axis[3] = { 1, 0, 0 }, right[3] = { 1, 0, 0 };
    const float eyes[4][3] = { { 10, 20, 9 }, { 10, 14, 6 }, { 13, 23, 2.5f }, { 10, 20.5f, 2.01f } };
    float a[3], b[3], q[4][3];
    int e, i;
    g3sh_electro_ends(pos, axis, 0.5f, 0.25f, a, b);
    CHECK(NEAR(a[0], 9.75f) && NEAR(b[0], 10.25f) && NEAR(a[1], 20) && NEAR(b[1], 20));
    CHECK(NEAR(a[2], 2 + 0.125f + G3SH_LIFT) && NEAR(b[2], a[2]));
    for (e = 0; e < 4; e++) {
        g3sh_ribbon(a, b, 0.25f, eyes[e], right, q);
        CHECK(finite4(q));
        for (i = 0; i < 4; i++) CHECK(q[i][2] >= pos[2]);
    }
    /* of no length (a degenerate axis): the square, still above */
    g3sh_electro_ends(pos, axis, 0, 0.25f, a, b);
    g3sh_ribbon(a, b, 0.25f, eyes[1], right, q);
    for (i = 0; i < 4; i++) CHECK(q[i][2] >= pos[2]);
}

static void test_ribbon_zero_length(void)
{
    const float a[3] = { 4, 5, 2 }, eye[3] = { 4, 0, 9 }, right[3] = { 0, 1, 0 };
    float q[4][3], e[3], f[3], mid[3];
    int k;
    g3sh_ribbon(a, a, 0.05f, eye, right, q);
    CHECK(finite4(q));
    for (k = 0; k < 3; k++) {
        e[k] = q[1][k] - q[0][k], f[k] = q[3][k] - q[0][k];
        mid[k] = (q[0][k] + q[1][k] + q[2][k] + q[3][k]) / 4;
    }
    CHECK(NEAR(e[0], 0) && NEAR(e[1], 0.05f) && NEAR(e[2], 0));         /* across right */
    CHECK(NEAR(sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]), 0.05f)); /* a square */
    CHECK(NEAR(e[0] * f[0] + e[1] * f[1] + e[2] * f[2], 0));
    CHECK(NEAR(dist3(mid, a), 0));
    /* the eye at the very point, too: still finite */
    g3sh_ribbon(a, a, 0.05f, a, right, q);
    CHECK(finite4(q));
}

static void test_mean_rgb(void)
{
    /* a 3x2 image in a stride of 4; the rect is 3x2 at (1,0) */
    uint32_t px[8] = {
        0xFFFFFFFFu, 0xFF000000u | 0x204060u, 0xFF000000u | 0x6080A0u, 0x7FFFFFFFu,
        0xFFFFFFFFu, 0x80000000u | 0x406080u, 0xFFFF0000u,             0x00FFFFFFu,
    };
    uint8_t keyed[8] = { 0, 0, 0, 0, 0, 0, 1, 0 };
    float rgb[3] = { -1, -1, -1 };
    /* in the rect: 0x204060, 0x6080A0, 0x7F.. (half alpha, out), 0x406080 (alpha 0x80: in), 0xFF0000 (keyed, out), alpha 0 (out) */
    int n = g3sh_mean_rgb(px, keyed, 4, 1, 0, 3, 2, rgb);
    CHECK(n == 3);
    CHECK(NEAR(rgb[0], (0x20 + 0x60 + 0x40) / 3.0f / 255.0f));
    CHECK(NEAR(rgb[1], (0x40 + 0x80 + 0x60) / 3.0f / 255.0f));
    CHECK(NEAR(rgb[2], (0x60 + 0xA0 + 0x80) / 3.0f / 255.0f));
    /* keyed may be NULL: the keyed red texel then counts */
    n = g3sh_mean_rgb(px, NULL, 4, 1, 0, 3, 2, rgb);
    CHECK(n == 4 && NEAR(rgb[0], (0x20 + 0x60 + 0x40 + 0xFF) / 4.0f / 255.0f));
    /* all keyed: 0, rgb untouched */
    {
        uint8_t all[8];
        memset(all, 1, sizeof all);
        rgb[0] = rgb[1] = rgb[2] = -1;
        CHECK(g3sh_mean_rgb(px, all, 4, 0, 0, 4, 2, rgb) == 0);
        CHECK(rgb[0] == -1 && rgb[1] == -1 && rgb[2] == -1);
    }
    /* an empty rect */
    CHECK(g3sh_mean_rgb(px, keyed, 4, 0, 0, 0, 2, rgb) == 0 && rgb[0] == -1);
}

static void test_have_kinds(void)
{
    int tex[G3SH_TEXS], k;
    for (k = 0; k < G3SH_TEXS; k++) tex[k] = -1;
    CHECK(g3sh_have(tex, G3FX_JET) == 1);                /* the flame role, always */
    CHECK(g3sh_have(tex, G3FX_BULLET) == 0 && g3sh_have(tex, G3FX_ELECTRO) == 0);
    tex[G3SH_STREEK] = 4;
    CHECK(g3sh_have(tex, G3FX_BULLET) == 1);
    CHECK(g3sh_have(tex, G3FX_SPARK) == 0);
    CHECK(g3sh_have(tex, G3FX_ELECTRO) == 0);
    CHECK(g3sh_have(tex, G3FX_JET) == 1);
    CHECK(g3sh_have(tex, G3FX_FLASH) == 0);
    tex[G3SH_WHITE] = 5;
    CHECK(g3sh_have(tex, G3FX_SPARK) == 1);
    tex[G3SH_CORONASTAR] = 6;
    CHECK(g3sh_have(tex, G3FX_ELECTRO) == 1);
    for (k = 0; k < G3SH_TEXS; k++) tex[k] = -1;
    tex[G3SH_GUNFLASH1] = 0, tex[G3SH_GUNFLASH2] = 1, tex[G3SH_GUNFLASH3] = 2;
    CHECK(g3sh_have(tex, G3FX_FLASH) == 0);
    tex[G3SH_GUNFLASH4] = 3;
    CHECK(g3sh_have(tex, G3FX_FLASH) == 1);
    /* the kinds that are not shots */
    for (k = 0; k < G3SH_TEXS; k++) tex[k] = k;
    CHECK(g3sh_have(tex, G3FX_NONE) == 0 && g3sh_have(tex, G3FX_SMOKE) == 0 && g3sh_have(tex, G3FX_FIRE) == 0);
    CHECK(g3sh_have(tex, G3FX_EXPLOSION) == 0 && g3sh_have(tex, G3FX_RING) == 0 && g3sh_have(tex, G3FX_PED_FLAME) == 0);
    CHECK(g3sh_have(tex, G3FX_KINDS) == 0 && g3sh_have(tex, -1) == 0);
    /* the converter's names */
    CHECK(!strcmp(g3sh_tex_name[G3SH_GUNFLASH1], "gunflash1") && !strcmp(g3sh_tex_name[G3SH_GUNFLASH4], "gunflash4"));
    CHECK(!strcmp(g3sh_tex_name[G3SH_STREEK], "streek") && !strcmp(g3sh_tex_name[G3SH_WHITE], "white"));
    CHECK(!strcmp(g3sh_tex_name[G3SH_CORONASTAR], "coronastar") && !strcmp(g3sh_tex_name[G3SH_SMOKE], "bullethitsmoke"));
}

/* The bullets in flight are type 4 code objects of kinds 254 (machine guns) and 265 (pistols), shots-findings 2;
 * their neighbours, the signal lamp's bar (255), the thrown grenade (183) and the flames (0xC5) are not. */
static void test_bullet_kind(void)
{
    CHECK(G3SH_KIND_MG == 254 && G3SH_KIND_PISTOL == 265);
    CHECK(g3sh_bullet_kind(254) == 1 && g3sh_bullet_kind(265) == 1);
    CHECK(g3sh_bullet_kind(253) == 0 && g3sh_bullet_kind(255) == 0);
    CHECK(g3sh_bullet_kind(264) == 0 && g3sh_bullet_kind(266) == 0);
    CHECK(g3sh_bullet_kind(183) == 0 && g3sh_bullet_kind(0xC5) == 0);
    CHECK(g3sh_bullet_kind(0) == 0 && g3sh_bullet_kind(-1) == 0);
}

static g3sh_track_t track;          /* 1024 slots: static, as the effects keep it */

static int track_holds(const g3sh_track_t *t, uint32_t addr)
{
    int i;
    for (i = 0; i < G3SH_TRACK; i++)
        if (t->s[i].used && t->s[i].addr == addr) return 1;
    return 0;
}

/* One address seen twice in tick 10 (a frame drawn again), then in tick 11 one bullet step on: born once, its
 * motion the step from tick 10's first place. */
static void test_track_same(void)
{
    const float p0[3] = { 10, 20, 2 }, p0b[3] = { 10.05f, 20, 2 }, p1[3] = { 10.1875f, 20, 2 };
    const g3sh_slot_t *s;
    int born = -1;
    g3sh_track_init(&track);
    s = g3sh_track_note(&track, 0x1000, G3FX_BULLET, -1, p0, 10, &born);
    CHECK(s && born == 1 && s->tick0 == 10 && s->has_motion == 0 && s->addr == 0x1000 && s->cls == G3FX_BULLET);
    s = g3sh_track_note(&track, 0x1000, G3FX_BULLET, -1, p0b, 10, &born);   /* the same tick: nothing changes */
    CHECK(s && born == 0 && s->has_motion == 0 && NEAR(s->pos[0], 10));
    s = g3sh_track_note(&track, 0x1000, G3FX_BULLET, -1, p1, 11, &born);
    CHECK(s && born == 0 && s->has_motion == 1 && s->tick0 == 10 && s->tick == 11);
    CHECK(NEAR(s->motion[0], 0.1875f) && NEAR(s->motion[1], 0) && NEAR(s->motion[2], 0));
    CHECK(NEAR(s->pos[0], 10.1875f));
    s = g3sh_track_note(&track, 0x1000, G3FX_BULLET, -1, p0, 11, &born);    /* again in tick 11: still nothing */
    CHECK(s && born == 0 && NEAR(s->motion[0], 0.1875f) && NEAR(s->pos[0], 10.1875f));
    CHECK(track.replaced == 0);
}

/* An address reused at once by a new spark: its rel went back (0x82, then 0x7F), so it is born again. */
static void test_track_reused(void)
{
    const float p0[3] = { 1, 1, 2 }, p1[3] = { 3, 1, 2 };
    const g3sh_slot_t *s;
    int born = -1;
    g3sh_track_init(&track);
    s = g3sh_track_note(&track, 0x2000, G3FX_SPARK, 0x82, p0, 10, &born);
    CHECK(born == 1);
    s = g3sh_track_note(&track, 0x2000, G3FX_SPARK, 0x7F, p1, 11, &born);
    CHECK(s && born == 1 && s->has_motion == 0 && s->tick0 == 11 && s->rel == 0x7F && NEAR(s->pos[0], 3));
    /* its rel going on is the same spark */
    s = g3sh_track_note(&track, 0x2000, G3FX_SPARK, 0x80, p0, 12, &born);
    CHECK(s && born == 0 && s->has_motion == 1 && s->tick0 == 11 && NEAR(s->motion[0], -2));
}

/* One sprite address shared across kinds (shots-findings 4): a spark's, then a bullet's, then a flash's. */
static void test_track_class_change(void)
{
    const float p0[3] = { 1, 1, 2 }, p1[3] = { 1.5f, 1, 2 }, p2[3] = { 2, 1, 2 };
    const g3sh_slot_t *s;
    int born = -1;
    g3sh_track_init(&track);
    s = g3sh_track_note(&track, 0x3000, G3FX_SPARK, 0x7F, p0, 10, &born);
    CHECK(born == 1);
    s = g3sh_track_note(&track, 0x3000, G3FX_BULLET, -1, p1, 11, &born);
    CHECK(s && born == 1 && s->has_motion == 0 && s->cls == G3FX_BULLET && s->tick0 == 11);
    s = g3sh_track_note(&track, 0x3000, G3FX_FLASH, 0xC6, p2, 12, &born);
    CHECK(s && born == 1 && s->has_motion == 0 && s->cls == G3FX_FLASH && s->tick0 == 12);
}

/* Gone more than G3SH_STALE ticks: a new particle in the old address. */
static void test_track_gap(void)
{
    const float p[3] = { 1, 1, 2 };
    const g3sh_slot_t *s;
    int born = -1;
    g3sh_track_init(&track);
    g3sh_track_note(&track, 0x4000, G3FX_BULLET, -1, p, 10, &born);
    s = g3sh_track_note(&track, 0x4000, G3FX_BULLET, -1, p, 15, &born);
    CHECK(s && born == 1 && s->has_motion == 0 && s->tick0 == 15);
    /* within G3SH_STALE: the same one */
    s = g3sh_track_note(&track, 0x4000, G3FX_BULLET, -1, p, 15 + G3SH_STALE, &born);
    CHECK(s && born == 0 && s->has_motion == 1);
    /* aged: freed once unseen more than G3SH_STALE ticks, kept until then */
    g3sh_track_age(&track, 15 + 2 * G3SH_STALE);
    CHECK(track_holds(&track, 0x4000));
    g3sh_track_age(&track, 16 + 2 * G3SH_STALE);
    CHECK(!track_holds(&track, 0x4000));
}

/* The effects' reset: every slot empty, the counter 0. */
static void test_track_reset(void)
{
    const float p[3] = { 1, 1, 2 };
    int born, i, used = 0;
    g3sh_track_init(&track);
    for (i = 0; i < 40; i++) g3sh_track_note(&track, 0x5000 + 0x40u * (uint32_t)i, G3FX_SPARK, 0x7F, p, 10, &born);
    track.replaced = 7;
    g3sh_track_init(&track);
    for (i = 0; i < G3SH_TRACK; i++) used += track.s[i].used;
    CHECK(used == 0 && track.replaced == 0);
    g3sh_track_note(&track, 0x5000, G3FX_SPARK, 0x80, p, 11, &born);
    CHECK(born == 1);
}

/* Full (1025 addresses in one tick): the least recently seen, the first, is replaced and counted; never NULL. */
static void test_track_full(void)
{
    const float p[3] = { 1, 1, 2 };
    const g3sh_slot_t *s = NULL;
    int born = 0, i, all = 1;
    g3sh_track_init(&track);
    for (i = 0; i <= G3SH_TRACK; i++) {
        s = g3sh_track_note(&track, 0x10000 + 0x40u * (uint32_t)i, G3FX_BULLET, -1, p, 10, &born);
        if (!s || born != 1) all = 0;
    }
    CHECK(all);
    CHECK(track.replaced == 1);
    CHECK(!track_holds(&track, 0x10000));
    for (i = 1; i <= G3SH_TRACK; i++)
        if (!track_holds(&track, 0x10000 + 0x40u * (uint32_t)i)) all = 0;
    CHECK(all);
}

/* Single-link groups: (0,0) and (0.2,0) within 0.25 of each other, (3,0) alone. */
static void test_groups(void)
{
    const float p[3][3] = { { 0, 0, 2 }, { 0.2f, 0, 2 }, { 3, 0, 2 } };
    int group[3] = { -1, -1, -1 };
    CHECK(g3sh_groups(p, 3, 0.25f, group) == 2);
    CHECK(group[0] == 0 && group[1] == 0 && group[2] == 2);
    /* a chain links through its middle: 0 - 2 - 1 each 0.2 apart, the ends 0.4 apart, all the first's */
    {
        const float c[3][3] = { { 0, 0, 0 }, { 0.4f, 0, 0 }, { 0.2f, 0, 0 } };
        CHECK(g3sh_groups(c, 3, 0.25f, group) == 1);
        CHECK(group[0] == 0 && group[1] == 0 && group[2] == 0);
    }
    CHECK(g3sh_groups(p, 0, 0.25f, group) == 0);
}

/* A live bullet last seen at tick 10: its end counts for G3SH_END_TICKS ticks, within the distance in xy. */
static void test_bullet_end_live(void)
{
    const float b[3] = { 1, 1, 2 }, near[3] = { 1.05f, 1, 2 }, far[3] = { 1.5f, 1, 2 };
    int born;
    g3sh_track_init(&track);
    g3sh_track_note(&track, 0x3000, G3FX_BULLET, -1, b, 10, &born);
    CHECK(G3SH_END_TICKS == 2 && G3SH_PUFF_NEAR == 0.25f);
    CHECK(g3sh_track_bullet_end(&track, near, G3SH_PUFF_NEAR, 11) == 1);
    CHECK(g3sh_track_bullet_end(&track, near, G3SH_PUFF_NEAR, 12) == 1);
    CHECK(g3sh_track_bullet_end(&track, near, G3SH_PUFF_NEAR, 13) == 0);
    CHECK(g3sh_track_bullet_end(&track, far, G3SH_PUFF_NEAR, 11) == 0);
    CHECK(g3sh_track_bullet_end(&track, near, G3SH_PUFF_NEAR, 9) == 0);   /* before it was seen */
    CHECK(track.nends == 0);
}

/* The bullet's sprite reused at once by a spark (shots-findings 5): its last place is kept in the ends. */
static void test_bullet_end_reused(void)
{
    const float b0[3] = { 1, 0.625f, 2 }, b1[3] = { 1, 0.8125f, 2 }, sp[3] = { 1, 0.8f, 2 };
    int born;
    g3sh_track_init(&track);
    g3sh_track_note(&track, 0x4000, G3FX_BULLET, -1, b0, 10, &born);
    g3sh_track_note(&track, 0x4000, G3FX_BULLET, -1, b1, 11, &born);
    g3sh_track_note(&track, 0x4000, G3FX_SPARK, 0x7F, sp, 12, &born);
    CHECK(born == 1 && track.nends == 1);
    CHECK(NEAR(track.ends[0].pos[1], 0.8125f) && track.ends[0].tick == 11);
    CHECK(g3sh_track_bullet_end(&track, sp, G3SH_PUFF_NEAR, 12) == 1);
    CHECK(g3sh_track_bullet_end(&track, sp, G3SH_PUFF_NEAR, 14) == 0);
    /* a spark's slot reborn is no bullet end; the table full pushes the bullet it replaces */
    g3sh_track_note(&track, 0x4000, G3FX_SPARK, 0x82, sp, 13, &born);
    g3sh_track_note(&track, 0x4000, G3FX_SPARK, 0x7F, sp, 14, &born);   /* its rel went back: a new spark */
    CHECK(born == 1 && track.nends == 1);
    g3sh_track_init(&track);
    CHECK(track.nends == 0);
    {
        int i;
        for (i = 0; i <= G3SH_TRACK; i++)
            g3sh_track_note(&track, 0x10000 + 0x40u * (uint32_t)i, G3FX_BULLET, -1, b0, 10, &born);
        CHECK(track.replaced == 1 && track.nends == 1);
    }
    /* the ring keeps the last G3SH_ENDS: the oldest written over */
    {
        int i;
        g3sh_track_init(&track);
        for (i = 0; i <= G3SH_ENDS; i++) {
            const float q[3] = { (float)i * 10, 0, 2 };
            g3sh_track_note(&track, 0x5000, G3FX_BULLET, -1, q, 20, &born);
            g3sh_track_note(&track, 0x5000, G3FX_SPARK, 0x7F, q, 20, &born);
        }
        const float first[3] = { 0, 0, 2 }, last[3] = { (float)G3SH_ENDS * 10, 0, 2 };
        CHECK(track.nends == G3SH_ENDS + 1);
        CHECK(g3sh_track_bullet_end(&track, first, G3SH_PUFF_NEAR, 20) == 0);
        CHECK(g3sh_track_bullet_end(&track, last, G3SH_PUFF_NEAR, 20) == 1);
    }
}

/* Three sparks born at one tick close together, no bullet ever noted (a car's scrape): a group, no bullet end. */
static void test_puff_needs_bullet(void)
{
    const float p[3][3] = { { 5, 5, 2 }, { 5.1f, 5, 2 }, { 5, 5.12f, 2 } };
    int group[3], born, i;
    g3sh_track_init(&track);
    for (i = 0; i < 3; i++) g3sh_track_note(&track, 0x6000 + 0x40u * (uint32_t)i, G3FX_SPARK, 0x7F, p[i], 30, &born);
    CHECK(g3sh_groups(p, 3, G3SH_PUFF_NEAR, group) == 1);
    CHECK(group[0] == 0 && group[1] == 0 && group[2] == 0);
    CHECK(g3sh_track_bullet_end(&track, p[0], G3SH_PUFF_NEAR, 30) == 0);
}

static g3sh_puffs_t puffs;

/* Born at 1.0: half its life at 1.25, size and alpha half way; past its life at 1.6, dead. */
static void test_puff_step(void)
{
    const float p[3] = { 1, 2, 3 };
    g3sh_puffs_init(&puffs);
    CHECK(puffs.nlive == 0 && puffs.replaced == 0);
    g3sh_puff_emit(&puffs, p, 1.0f);
    CHECK(puffs.nlive == 1 && puffs.p[0].live && NEAR(puffs.p[0].size, G3SH_PUFF_SIZE0) && NEAR(puffs.p[0].alpha, G3SH_PUFF_ALPHA0));
    CHECK(NEAR(puffs.p[0].pos[0], 1) && NEAR(puffs.p[0].pos[1], 2) && NEAR(puffs.p[0].pos[2], 3));
    g3sh_puffs_step(&puffs, 1.25f);
    CHECK(puffs.p[0].live && NEAR(puffs.p[0].t, 0.5f) && NEAR(puffs.p[0].size, 0.425f) && NEAR(puffs.p[0].alpha, 0.35f));
    g3sh_puffs_step(&puffs, 1.6f);
    CHECK(!puffs.p[0].live && puffs.nlive == 0);
    /* time going back kills it too */
    g3sh_puff_emit(&puffs, p, 2.0f);
    g3sh_puffs_step(&puffs, 1.9f);
    CHECK(puffs.nlive == 0);
}

/* The game paused: stepping twice at one time changes nothing. */
static void test_puff_pause(void)
{
    const float p[3] = { 1, 2, 3 };
    g3sh_puffs_init(&puffs);
    g3sh_puff_emit(&puffs, p, 1.0f);
    g3sh_puffs_step(&puffs, 1.1f);
    g3sh_puff_t a = puffs.p[0];
    g3sh_puffs_step(&puffs, 1.1f);
    CHECK(memcmp(&a, &puffs.p[0], sizeof a) == 0 && puffs.nlive == 1);
}

/* 65 emits into 64: the oldest replaced and counted. */
static void test_puff_pool_full(void)
{
    int i, first = 0;
    g3sh_puffs_init(&puffs);
    for (i = 0; i <= G3SH_PUFFS; i++) {
        const float p[3] = { (float)i, 0, 2 };
        g3sh_puff_emit(&puffs, p, 1.0f + 0.001f * (float)i);
    }
    CHECK(puffs.replaced == 1 && puffs.nlive == G3SH_PUFFS);
    for (i = 0; i < G3SH_PUFFS; i++) first += puffs.p[i].live && puffs.p[i].pos[0] == 0;
    CHECK(first == 0);
}

/* The flash's picture is a hash of the sprite's address and its first tick: the same twice, all four seen. */
static void test_flash_pick_stable(void)
{
    int seen[4] = { 0, 0, 0, 0 }, i, k;
    for (i = 0; i < 1000; i++) {
        uint32_t addr = 0x100000u + (uint32_t)i * 0x40u, tick0 = 10u + (uint32_t)i % 7u;
        int a = g3sh_flash_pick(addr, tick0), b = g3sh_flash_pick(addr, tick0);
        CHECK(a == b && a >= 0 && a <= 3);
        if (a >= 0 && a <= 3) seen[a]++;
    }
    for (k = 0; k < 4; k++) CHECK(seen[k] > 0);
    CHECK(G3SH_FLASH_SIZE > 0.1f && G3SH_FLASH_SIZE < 0.5f);
}

/* One flash sprite lives 3 ticks (0xC6, 0xC7, 0xC8), two frames in the first: one birth, tick0 the first tick throughout. */
static void test_flash_one_per_life(void)
{
    static g3sh_track_t track;
    const float p[3] = { 3, 4, 1 };
    const g3sh_slot_t *s;
    int born = -1, births = 0, a, b;
    g3sh_track_init(&track);
    s = g3sh_track_note(&track, 0x2000, G3FX_FLASH, 0xC6, p, 10, &born);
    births += born, a = g3sh_flash_pick(0x2000, s->tick0);
    CHECK(s->tick0 == 10 && s->cls == G3FX_FLASH);
    s = g3sh_track_note(&track, 0x2000, G3FX_FLASH, 0xC6, p, 10, &born);   /* the second frame of tick 10 */
    births += born;
    CHECK(s->tick0 == 10);
    s = g3sh_track_note(&track, 0x2000, G3FX_FLASH, 0xC7, p, 11, &born);
    births += born;
    CHECK(s->tick0 == 10 && s->tick == 11);
    s = g3sh_track_note(&track, 0x2000, G3FX_FLASH, 0xC8, p, 12, &born);
    births += born, b = g3sh_flash_pick(0x2000, s->tick0);
    CHECK(s->tick0 == 10 && births == 1 && a == b);
}

/* A dual pistol: at one tick one flash and two bullets; the flash is born once and not again on the next ticks. */
static void test_flash_dual_pistol(void)
{
    static g3sh_track_t track;
    const float pa[3] = { 5, 5, 1 }, pb[3] = { 5.2f, 5, 1 }, pc[3] = { 5.2f, 5.1f, 1 };
    int born, flashes = 0, bullets = 0, t;
    g3sh_track_init(&track);
    for (t = 10; t <= 12; t++) {
        g3sh_track_note(&track, 0xA000, G3FX_FLASH, 0xC6 + (t - 10), pa, (uint32_t)t, &born);
        flashes += born && t == 10;
        CHECK(!born || t == 10);
        if (t == 10) {
            g3sh_track_note(&track, 0xB000, G3FX_BULLET, -1, pb, 10, &born), bullets += born;
            g3sh_track_note(&track, 0xC000, G3FX_BULLET, -1, pc, 10, &born), bullets += born;
        }
    }
    CHECK(flashes == 1 && bullets == 2);
}

/* Which sighting draws GTA III's flash: a life's first tick (tick0), unless a tick of this life before it was drawn
 * (tick - phase .. tick - 1 among the ticks the effects drew): a slot the full table took from a live flash is reborn
 * later and draws no second flash, but a life whose 0xC6 tick the draw missed (a gap, Ruling S20) still draws once. */
static void test_flash_first_guard(void)
{
    static g3sh_track_t track;
    static g3sh_seen_t seen;
    const float p[3] = { 3, 4, 1 };
    const g3sh_slot_t *s;
    int born, i, ok = 1, draws;
    g3sh_seen_init(&seen);
    CHECK(!g3sh_seen_has(&seen, 0) && !g3sh_seen_has(&seen, 10));
    /* the rule alone */
    CHECK(g3sh_flash_first(0, 10, 10, &seen) == 1);
    CHECK(g3sh_flash_first(0, 11, 10, &seen) == 0);  /* the life's later tick */
    CHECK(g3sh_flash_first(1, 11, 11, &seen) == 1);  /* first seen at 0xC7, tick 10 never drawn: drawn late */
    CHECK(g3sh_flash_first(2, 12, 12, &seen) == 1);  /* ...or at 0xC8 */
    g3sh_seen_note(&seen, 10);
    CHECK(g3sh_seen_has(&seen, 10));
    CHECK(g3sh_flash_first(1, 11, 11, &seen) == 0);  /* tick 10 drawn: the life was there and handled then */
    CHECK(g3sh_flash_first(2, 12, 12, &seen) == 0);
    g3sh_seen_init(&seen), g3sh_seen_note(&seen, 11);
    CHECK(g3sh_flash_first(2, 12, 12, &seen) == 0);  /* drawn at 11 (0xC7), the slot reborn at 12: none again */
    /* the ring keeps the last G3SH_SEEN ticks, a tick once */
    g3sh_seen_init(&seen);
    g3sh_seen_note(&seen, 20), g3sh_seen_note(&seen, 20), g3sh_seen_note(&seen, 21), g3sh_seen_note(&seen, 22);
    CHECK(g3sh_seen_has(&seen, 20) && g3sh_seen_has(&seen, 21) && g3sh_seen_has(&seen, 22));
    g3sh_seen_note(&seen, 23);
    CHECK(!g3sh_seen_has(&seen, 20) && g3sh_seen_has(&seen, 23));

    /* a replaced live slot, through the table: born at 0xC6 on tick 10 (drawn), pushed out by tick 11's others,
     * reborn at 0xC7 with tick0 11: no second flash */
    g3sh_seen_init(&seen);
    g3sh_track_init(&track);
    g3sh_seen_note(&seen, 10);
    s = g3sh_track_note(&track, 0x2000, G3FX_FLASH, 0xC6, p, 10, &born);
    CHECK(born && g3sh_flash_first(0, 10, s->tick0, &seen));
    g3sh_seen_note(&seen, 11);
    for (i = 0; i < G3SH_TRACK; i++) {
        s = g3sh_track_note(&track, 0x10000 + 0x40u * (uint32_t)i, G3FX_BULLET, -1, p, 11, &born);
        if (!born) ok = 0;
    }
    CHECK(ok && track.replaced >= 1);
    s = g3sh_track_note(&track, 0x2000, G3FX_FLASH, 0xC7, p, 11, &born);
    CHECK(born && s->tick0 == 11);                   /* reborn: its tick0 is now */
    CHECK(g3sh_flash_first(1, 11, s->tick0, &seen) == 0);

    /* a life first seen at 0xC7 after a gap (tick 10 not drawn): drawn on that tick (both its frames), not after */
    g3sh_seen_init(&seen);
    g3sh_track_init(&track);
    g3sh_seen_note(&seen, 9);
    draws = 0;
    g3sh_seen_note(&seen, 11);
    s = g3sh_track_note(&track, 0x3000, G3FX_FLASH, 0xC7, p, 11, &born);
    draws += g3sh_flash_first(1, 11, s->tick0, &seen);
    s = g3sh_track_note(&track, 0x3000, G3FX_FLASH, 0xC7, p, 11, &born);   /* the tick's second frame */
    draws += g3sh_flash_first(1, 11, s->tick0, &seen);
    g3sh_seen_note(&seen, 12);
    s = g3sh_track_note(&track, 0x3000, G3FX_FLASH, 0xC8, p, 12, &born);
    CHECK(!born && s->tick0 == 11 && g3sh_flash_first(2, 12, s->tick0, &seen) == 0);
    CHECK(draws == 2);                               /* one life, one tick: every frame of it, as at 0xC6 */
}

/* The flash's owner: the ped nearest in xy to the point G3SH_FLASH_AHEAD behind the flash along its axis. */
static void test_flash_owner_back(void)
{
    const g3sh_ped_t peds[2] = { { 0x100, { 10, 10, 2 } }, { 0x200, { 10.2f, 10.304f, 2 } } };
    const g3sh_ped_t swapped[2] = { { 0x200, { 10.2f, 10.304f, 2 } }, { 0x100, { 10, 10, 2 } } };
    const float flash[3] = { 10, 10.304f, 2 }, axis[3] = { 0, 1, 0 };
    CHECK(g3sh_flash_owner(peds, 2, flash, axis) == 0);
    CHECK(g3sh_flash_owner(swapped, 2, flash, axis) == 1);   /* the one nearer the flash itself is not picked */
    CHECK(g3sh_flash_owner(peds, 0, flash, axis) == -1);
    CHECK(G3SH_FLASH_AHEAD == 0.304f && G3SH_OWNER_TOL == 0.1f);
}
static void test_flash_owner_tol(void)
{
    const g3sh_ped_t lone[1] = { { 0x100, { 10.15f, 10, 2 } } };   /* 0.15 off the back point (10, 10) */
    const float flash[3] = { 10, 10.304f, 2 }, axis[3] = { 0, 1, 0 };
    CHECK(g3sh_flash_owner(lone, 1, flash, axis) == -1);
}
static void test_flash_owner_nearest(void)
{
    /* the back point of a flash at (5.304, 3) along +x is (5, 3); z plays no part */
    const g3sh_ped_t peds[2] = { { 0x100, { 5, 3.02f, 9 } }, { 0x200, { 5.08f, 3, 2 } } };
    const g3sh_ped_t swapped[2] = { { 0x200, { 5.08f, 3, 2 } }, { 0x100, { 5, 3.02f, 9 } } };
    const float flash[3] = { 5.304f, 3, 2 }, axis[3] = { 1, 0, 0 };
    CHECK(g3sh_flash_owner(peds, 2, flash, axis) == 0);
    CHECK(g3sh_flash_owner(swapped, 2, flash, axis) == 1);
}

/* The muzzle through a weapon's drawn matrix: the point, and the box's long axis toward its far end, in the world. */
static void test_muzzle_world(void)
{
    const float lo[3] = { -0.1f, -0.02f, -0.03f }, hi[3] = { 0.4f, 0.02f, 0.05f }, mz[3] = { 0.4f, 0, 0.01f };
    /* turned a quarter about z (x -> y), scaled 0.2, at (10, 20, 2) */
    const float m[12] = { 0, -0.2f, 0, 10, 0.2f, 0, 0, 20, 0, 0, 0.2f, 2 };
    float pos[3], dir[3];
    CHECK(g3sh_muzzle(m, mz, lo, hi, pos, dir) == 0);
    CHECK(NEAR(pos[0], 10) && NEAR(pos[1], 20.08f) && NEAR(pos[2], 2.002f));
    CHECK(NEAR(dir[0], 0) && NEAR(dir[1], 1) && NEAR(dir[2], 0));
    /* a box longer toward -y: the axis points there */
    {
        const float lo2[3] = { -0.01f, -0.6f, -0.02f }, hi2[3] = { 0.01f, 0.1f, 0.02f }, mz2[3] = { 0, -0.6f, 0 };
        const float id[12] = { 1, 0, 0, 1, 0, 1, 0, 2, 0, 0, 1, 3 };
        CHECK(g3sh_muzzle(id, mz2, lo2, hi2, pos, dir) == 0);
        CHECK(NEAR(pos[0], 1) && NEAR(pos[1], 1.4f) && NEAR(pos[2], 3));
        CHECK(NEAR(dir[0], 0) && NEAR(dir[1], -1) && NEAR(dir[2], 0));
    }
    /* a flat matrix: no axis */
    {
        const float flat[12] = { 0 };
        CHECK(g3sh_muzzle(flat, mz, lo, hi, pos, dir) == -1);
    }
}

int main(void)
{
    test_axis();
    test_axis_degenerate();
    test_ribbon_flat();
    test_ribbon_axis_at_camera();
    test_ribbon_zero_length();
    test_electro_lift();
    test_mean_rgb();
    test_have_kinds();
    test_bullet_kind();
    test_track_same();
    test_track_reused();
    test_track_class_change();
    test_track_gap();
    test_track_reset();
    test_track_full();
    test_groups();
    test_bullet_end_live();
    test_bullet_end_reused();
    test_puff_needs_bullet();
    test_puff_step();
    test_puff_pause();
    test_puff_pool_full();
    test_flash_pick_stable();
    test_flash_one_per_life();
    test_flash_dual_pistol();
    test_flash_first_guard();
    test_flash_owner_back();
    test_flash_owner_tol();
    test_flash_owner_nearest();
    test_muzzle_world();
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_shots3d: all tests passed\n");
    return 0;
}
