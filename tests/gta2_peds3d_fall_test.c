/* The fall, death and get-up rules (gta2_peds3d_fall.c), on a synthetic 16-bone model and clips built here. argv[1]
 * (optional) is a real peds cache folder: every model must find a FWD and a BACK fall, and the fixed clips must be
 * there; the picks are printed. Run under ASan/UBSan by CMake. */
#include "gta2_peds3d_fall.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)

static const char *const bone_names[16] = {
    "Swaist", "Supperlegr", "Slowerlegr", "Sfootr", "Supperlegl", "Slowerlegl", "Sfootl", "Smid",
    "Storso", "Shead", "Supperarmr", "Slowerarmr", "SRhand", "Supperarml", "Slowerarml", "SLhand",
};
static const int bone_parent[16] = { -1, 0, 1, 2, 0, 4, 5, 0, 7, 8, 8, 10, 11, 8, 13, 14 };

static g3p_model_t model;

static void ident(float m[12])
{
    memset(m, 0, 12 * sizeof(float));
    m[0] = m[5] = m[10] = 1.0f;
}

static void build_model(g3p_model_t *m, int with_smid)
{
    int i;
    memset(m, 0, sizeof *m);
    strcpy(m->name, "syn");
    strcpy(m->group, "man");
    m->nbones = 16;
    for (i = 0; i < 16; i++) {
        strcpy(m->bones[i].name, bone_names[i]);
        if (!with_smid && i == 7) strcpy(m->bones[i].name, "Sother");
        m->bones[i].parent = bone_parent[i];
        ident(m->bones[i].local);
        ident(m->bones[i].inv);
    }
}

typedef struct {
    g3p_anim_t a;
    g3p_track_t tr[2];
    g3p_key_t k[2][2];
} clip_t;

/* a clip of the root (identity) and one bone: its rotation about x by deg degrees, from the start to the end */
static void make_clip(clip_t *c, const char *name, const char *bone, float deg0, float deg1)
{
    int i, j;
    float deg[2] = { deg0, deg1 };
    memset(c, 0, sizeof *c);
    strcpy(c->a.name, name);
    c->a.duration = 1.0f;
    c->a.ntracks = 2;
    c->a.tracks = c->tr;
    strcpy(c->tr[0].bone, "Swaist");
    strcpy(c->tr[1].bone, bone);
    if (!strcmp(bone, "Swaist")) {                  /* the root itself turns: one track */
        c->a.ntracks = 1;
        strcpy(c->tr[0].bone, bone);
    }
    for (i = 0; i < 2; i++) {
        c->tr[i].nkeys = 2;
        c->tr[i].keys = c->k[i];
        for (j = 0; j < 2; j++) {
            float a = (i == 0 && c->a.ntracks == 2) ? 0.0f : deg[j] * 3.14159265f / 180.0f;
            c->k[i][j].time = (float)j;
            c->k[i][j].q[0] = sinf(a / 2);
            c->k[i][j].q[3] = cosf(a / 2);
        }
    }
}

static void test_end_facing(void)
{
    static clip_t stand, down, up, side, rtest;
    static g3p_model_t nosmid;
    make_clip(&stand, "stand", "Smid", 0, 0);
    make_clip(&down, "down", "Smid", 0, -90);
    make_clip(&up, "up", "Smid", 0, 90);
    make_clip(&side, "side", "Smid", 0, 20);
    CHECK(g3pf_end_facing(&model, &stand.a, &down.a) == -1);
    CHECK(g3pf_end_facing(&model, &stand.a, &up.a) == 1);
    CHECK(g3pf_end_facing(&model, &stand.a, &stand.a) == 0);
    CHECK(g3pf_end_facing(&model, &stand.a, &side.a) == 0);     /* 20 degrees: sin 0.34 is under 0.5 */
    CHECK(g3pf_end_facing(NULL, &stand.a, &up.a) == 0);
    CHECK(g3pf_end_facing(&model, NULL, &up.a) == 0);
    CHECK(g3pf_end_facing(&model, &stand.a, NULL) == 0);
    /* no Smid: the root stands in */
    build_model(&nosmid, 0);
    make_clip(&rtest, "rdown", "Swaist", 0, -90);
    CHECK(g3pf_end_facing(&nosmid, &stand.a, &rtest.a) == -1);
}

static void test_pick(void)
{
    static clip_t stand, down, up;
    const g3p_anim_t *c1[2], *c2[2], *c3[3];
    make_clip(&stand, "stand", "Smid", 0, 0);
    make_clip(&down, "down", "Smid", 0, -90);
    make_clip(&up, "up", "Smid", 0, 90);
    c1[0] = &up.a, c1[1] = &down.a;
    CHECK(g3pf_pick(&model, &stand.a, -1, c1, 2) == &down.a);
    CHECK(g3pf_pick(&model, &stand.a, 1, c1, 2) == &up.a);
    c2[0] = &up.a, c2[1] = &up.a;
    CHECK(g3pf_pick(&model, &stand.a, -1, c2, 2) == NULL);
    c3[0] = NULL, c3[1] = &down.a, c3[2] = NULL;
    CHECK(g3pf_pick(&model, &stand.a, -1, c3, 3) == &down.a);
    CHECK(g3pf_pick(&model, &stand.a, 0, c3, 3) == NULL);
}

static void test_fall_table(void)
{
    static const struct {
        int st, f, tk, per; uint32_t flags; int psub, prev_role, prev_done, slot_new;
        int res, role; float phase; int mode;
    } t[] = {
        { 8, 2, 1, 3, 0, 17, -1, 0, 0,               G3PF_DRAW, G3PF_KNOCK, 0.58333333f, G3P_HOLD },
        { 12, 4, 1, 2, 0, 24, -1, 0, 0,              G3PF_DRAW, G3PF_DIVE, 0.5f, G3P_HOLD },
        { 12, 10, 0, 2, 0x1000000, 26, -1, 0, 0,     G3PF_DRAW, G3PF_COWER, -1.0f, G3P_LOOP },
        { 12, 10, 0, 2, 0, 26, -1, 0, 0,             G3PF_DRAW, G3PF_COWER, -1.0f, G3P_LOOP },
        { 12, 3, 0, 2, 0x1000000, 24, -1, 0, 0,      G3PF_DRAW, G3PF_COWER, -1.0f, G3P_LOOP },
        { 12, 0, 0, 0, 0, 15, -1, 0, 0,              G3PF_DRAW, G3PF_DIVE, 0.0f, G3P_HOLD },
        { 15, 0, 6, 0, 0, 22, -1, 0, 0,              G3PF_DRAW, G3PF_FWD, 0.54545455f, G3P_HOLD },
        { 15, 7, 12, 0, 0, 22, -1, 0, 0,             G3PF_DRAW, G3PF_FWD, 1.0f, G3P_HOLD },
        { 16, 3, 11, 0, 0, 15, -1, 0, 0,             G3PF_DRAW, G3PF_BACK, 1.0f, G3P_HOLD },
        { 10, 3, 30, 0, 0, 25, G3PF_KNOCK, 1, 0,     G3PF_DRAW, G3PF_KNOCK, 1.0f, G3P_HOLD },
        { 13, 7, 20, 0, 0, 22, G3PF_FWD, 1, 0,       G3PF_DRAW, G3PF_FWD, 1.0f, G3P_HOLD },
        { 14, 0, 5, 0, 0, 15, G3PF_DIVE, 1, 0,       G3PF_DRAW, G3PF_DIVE, 1.0f, G3P_HOLD },
        { 19, 7, 5, 0, 0, 15, G3PF_DIVE, 0, 0,       G3PF_DRAW, G3PF_FWD, 0.45454545f, G3P_HOLD },
        { 20, 0, 40, 0, 0, 15, -1, 0, 1,             G3PF_DRAW, G3PF_BACK, 1.0f, G3P_HOLD },
        { 21, 0, 3, 0, 0, 15, -1, 0, 0,              G3PF_DRAW, G3PF_FWD, 0.27272727f, G3P_HOLD },
        { 10, 0, 3, 0, 0, 15, -1, 0, 0,              G3PF_DRAW, G3PF_KNOCK, 0.27272727f, G3P_HOLD },
        { 11, 0, 3, 0, 0, 0, -1, 0, 0,               G3PF_HOLD_LAST, -1, 0, 0 },
        { 17, 0, 3, 0, 0, 0, -1, 0, 0,               G3PF_HOLD_LAST, -1, 0, 0 },
        { 18, 0, 3, 0, 0, 0, -1, 0, 0,               G3PF_HOLD_LAST, -1, 0, 0 },
        { 22, 0, 3, 0, 0, 0, -1, 0, 0,               G3PF_HOLD_LAST, -1, 0, 0 },
        { -1, 0, 3, 0, 0, 0, -1, 0, 0,               G3PF_HOLD_LAST, -1, 0, 0 },
        { 0, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 2, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 3, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 4, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 5, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 6, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 7, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
        { 9, 0, 3, 0, 0, 0, -1, 0, 0,                G3PF_NOT_MINE, -1, 0, 0 },
    };
    size_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        g3pf_in_t in;
        g3pf_out_t out;
        int r;
        in.st = t[i].st, in.f = t[i].f, in.tk = t[i].tk, in.per = t[i].per, in.flags = t[i].flags;
        in.psub = t[i].psub, in.prev_role = t[i].prev_role, in.prev_done = t[i].prev_done;
        in.slot_new = t[i].slot_new;
        r = g3pf_action(&in, &out);
        if (r != t[i].res || (r == G3PF_DRAW && (out.role != t[i].role || !NEAR(out.phase, t[i].phase)
                                                 || out.mode != t[i].mode))) {
            printf("FAIL row %zu (st %d): got %d role %d phase %f mode %d\n", i, t[i].st, r, out.role, out.phase,
                   out.mode);
            failures++;
        }
        if (r != G3PF_DRAW) CHECK(out.role == -1);
    }
    CHECK(g3pf_action(NULL, NULL) == G3PF_NOT_MINE);
}

static void test_dead(void)
{
    CHECK(g3pf_dead(9, 0) == 1);
    CHECK(g3pf_dead(9, 50) == 0);
    CHECK(g3pf_dead(8, 0) == 0);
}

static void test_getup(void)
{
    CHECK(g3pf_getup_role(-1) == G3PF_GETUP_FRONT);
    CHECK(g3pf_getup_role(1) == G3PF_GETUP);
    CHECK(g3pf_getup_role(0) == G3PF_GETUP);
    CHECK(NEAR(G3PF_GETUP_S, 0.5f));
    CHECK(!strcmp(g3pf_role_clip(G3PF_KNOCK), "KD_front"));
    CHECK(!strcmp(g3pf_role_clip(G3PF_DIVE), "EV_dive"));
    CHECK(!strcmp(g3pf_role_clip(G3PF_COWER), "handsCOWER"));
    CHECK(!strcmp(g3pf_role_clip(G3PF_GETUP), "Getup"));
    CHECK(!strcmp(g3pf_role_clip(G3PF_GETUP_FRONT), "Getup_front"));
    CHECK(g3pf_role_clip(G3PF_FWD) == NULL && g3pf_role_clip(G3PF_BACK) == NULL && g3pf_role_clip(99) == NULL);
    CHECK(g3pf_fwd_ncand == 4 && !strcmp(g3pf_fwd_cand[0], "KO_shot_front") && !strcmp(g3pf_fwd_cand[3], "FALL_collapse"));
    CHECK(g3pf_back_ncand == 4 && !strcmp(g3pf_back_cand[2], "KD_front") && !strcmp(g3pf_back_cand[3], "KO_skid_back"));
}

static void test_lying(void)
{
    static const int yes[] = { 10, 13, 14, 19, 20, 21 }, no[] = { -1, 0, 2, 8, 9, 11, 12, 15, 16, 17, 18, 22 };
    size_t i;
    for (i = 0; i < sizeof yes / sizeof yes[0]; i++) CHECK(g3pf_lying(yes[i]));
    for (i = 0; i < sizeof no / sizeof no[0]; i++) CHECK(!g3pf_lying(no[i]));
}

static int mem_eq(g3pf_mem_t a, int role, int done, int lay, int facing)
{
    return a.role == role && a.done == done && a.lay == lay && a.facing == facing;
}

static void test_mem(void)
{
    static const int facings[] = { -1, 0, 1 };
    g3pf_mem_t m, r;
    g3pf_out_t o;
    int role, f, d, l;
    /* the round trip, every field */
    for (role = 0; role < G3PF_ROLES; role++)
        for (f = 0; f < 3; f++)
            for (d = 0; d < 2; d++)
                for (l = 0; l < 2; l++) {
                    m.role = role, m.done = d, m.lay = l, m.facing = facings[f];
                    CHECK(g3pf_mem_pack(&m) != 0);
                    r = g3pf_mem_unpack(g3pf_mem_pack(&m));
                    CHECK(mem_eq(r, role, d, l, facings[f]));
                }
    /* no memory: a reset slot's 0, a NULL, role -1 */
    CHECK(mem_eq(g3pf_mem_unpack(0), -1, 0, 0, 0));
    m.role = -1, m.done = 1, m.lay = 1, m.facing = 1;
    CHECK(g3pf_mem_pack(&m) == 0);
    CHECK(g3pf_mem_pack(NULL) == 0);
    /* after a draw */
    o.role = G3PF_FWD, o.phase = 0.5f, o.mode = G3P_HOLD;
    CHECK(mem_eq(g3pf_mem_after(15, &o, -1), G3PF_FWD, 0, 0, -1));          /* falling: not down yet */
    o.phase = 0.99f;
    CHECK(mem_eq(g3pf_mem_after(15, &o, -1), G3PF_FWD, 1, 1, -1));          /* the fall's end: on the ground */
    o.role = G3PF_KNOCK, o.phase = 0.3f;
    CHECK(mem_eq(g3pf_mem_after(10, &o, 1), G3PF_KNOCK, 0, 1, 1));          /* lying, still falling (a run-over) */
    o.role = G3PF_COWER, o.phase = -1.0f, o.mode = G3P_LOOP;
    CHECK(mem_eq(g3pf_mem_after(12, &o, 0), G3PF_COWER, 0, 0, 0));          /* burning: upright, never done */
    o.phase = 1.0f;
    CHECK(mem_eq(g3pf_mem_after(12, &o, 0), G3PF_COWER, 0, 0, 0));          /* a loop is never done */
    o.mode = G3P_HOLD;
    CHECK(mem_eq(g3pf_mem_after(12, &o, 0), G3PF_COWER, 1, 0, 0));          /* ...held, done, but not lying */
    o.role = G3PF_DIVE, o.phase = 1.0f;
    CHECK(mem_eq(g3pf_mem_after(12, &o, -1), G3PF_DIVE, 1, 1, -1));         /* the dive's end: down */
    o.role = G3PF_GETUP;
    CHECK(mem_eq(g3pf_mem_after(0, &o, 1), G3PF_GETUP, 1, 0, 1));           /* up again */
    CHECK(mem_eq(g3pf_mem_after(10, NULL, 1), -1, 0, 0, 0));
}

static void test_getup_next(void)
{
    g3pf_mem_t m = { G3PF_KNOCK, 1, 1, 1 };
    CHECK(g3pf_getup_next(&m, 1, 3.0f) == G3PF_UP_START);                  /* lay, and the lying was the last action */
    CHECK(g3pf_getup_next(&m, 0, 3.0f) == G3PF_UP_NONE);                   /* something else came between */
    m.lay = 0;
    CHECK(g3pf_getup_next(&m, 1, 3.0f) == G3PF_UP_NONE);                   /* not on the ground */
    m.role = G3PF_GETUP_FRONT, m.done = 0, m.lay = 0, m.facing = -1;
    CHECK(g3pf_getup_next(&m, 1, 0.0f) == G3PF_UP_GOING);
    CHECK(g3pf_getup_next(&m, 1, 0.49f) == G3PF_UP_GOING);
    CHECK(g3pf_getup_next(&m, 1, G3PF_GETUP_S) == G3PF_UP_NONE);           /* played: locomotion */
    CHECK(g3pf_getup_next(&m, 0, 0.1f) == G3PF_UP_NONE);
    m.lay = 1;
    CHECK(g3pf_getup_next(&m, 1, 0.7f) == G3PF_UP_NONE);                   /* a get-up never starts a get-up */
    m.role = -1;
    CHECK(g3pf_getup_next(&m, 1, 0.0f) == G3PF_UP_NONE);
    CHECK(g3pf_getup_next(NULL, 1, 0.0f) == G3PF_UP_NONE);
}

/* The memory carried from one frame into the next one's g3pf_action, as the drawing does it. */
static int next_action(const g3pf_mem_t *mem, int same, int jacked, int st, int tk, g3pf_out_t *out)
{
    g3pf_in_t in;
    memset(&in, 0, sizeof in);
    in.st = st, in.tk = tk, in.psub = 15, in.prev_role = 99, in.prev_done = 99;
    g3pf_in_prev(&in, mem, same, jacked);
    return g3pf_action(&in, out);
}

static void test_in_prev(void)
{
    static const int lying[] = { 10, 13, 14, 19, 20, 21 }, def[] = { G3PF_KNOCK, G3PF_FWD, G3PF_BACK, G3PF_FWD, G3PF_BACK, G3PF_FWD };
    g3pf_out_t o, out;
    g3pf_mem_t m;
    size_t i;
    /* a fall that ended on the ground: its end, held in the lying state that follows */
    o.role = G3PF_FWD, o.phase = 1.0f, o.mode = G3P_HOLD;
    m = g3pf_mem_after(15, &o, -1);
    CHECK(next_action(&m, 1, 0, 13, 20, &out) == G3PF_DRAW && out.role == G3PF_FWD && NEAR(out.phase, 1.0f));
    CHECK(next_action(&m, 0, 0, 13, 3, &out) == G3PF_DRAW && out.role == G3PF_FWD && NEAR(out.phase, 0.27273f));
    /* a get-up that just ended (its last frame is done, upright), then knocked down or killed at once (or after held
     * frames, which keep the memory): the state's own fall from the ped's ticks, never the get-up's standing end */
    o.role = G3PF_GETUP, o.phase = 1.0f, o.mode = G3P_HOLD;
    m = g3pf_mem_after(0, &o, 0);
    CHECK(m.done == 1 && m.lay == 0);
    for (i = 0; i < sizeof lying / sizeof lying[0]; i++) {
        int r = next_action(&m, 1, 0, lying[i], 3, &out);
        if (r != G3PF_DRAW || out.role != def[i] || !NEAR(out.phase, 0.27273f)) {
            printf("FAIL after a get-up, st %d: got %d role %d phase %f\n", lying[i], r, out.role, out.phase);
            failures++;
        }
    }
    o.role = G3PF_GETUP_FRONT;
    m = g3pf_mem_after(2, &o, 0);
    CHECK(next_action(&m, 1, 0, 19, 3, &out) == G3PF_DRAW && out.role == G3PF_FWD);
    /* the burning cowering, held at its end, is upright too */
    o.role = G3PF_COWER;
    m = g3pf_mem_after(12, &o, 0);
    CHECK(next_action(&m, 1, 0, 20, 3, &out) == G3PF_DRAW && out.role == G3PF_BACK);
    /* Ruling B1: the jacked driver lies as if KNOCK had ended, whatever the memory */
    m = g3pf_mem_unpack(0);
    CHECK(next_action(&m, 0, 1, 10, 0, &out) == G3PF_DRAW && out.role == G3PF_KNOCK && NEAR(out.phase, 1.0f));
    m = g3pf_mem_after(0, &o, 0);
    CHECK(next_action(&m, 1, 1, 21, 0, &out) == G3PF_DRAW && out.role == G3PF_KNOCK && NEAR(out.phase, 1.0f));
    CHECK(next_action(&m, 1, 1, 15, 0, &out) == G3PF_DRAW && out.role == G3PF_FWD);   /* B1 is for the lying only */
    /* no memory, or none passed */
    {
        g3pf_in_t in;
        memset(&in, 0, sizeof in);
        in.st = 10, in.prev_role = 5, in.prev_done = 1;
        g3pf_in_prev(&in, NULL, 1, 0);
        CHECK(in.prev_role == -1 && in.prev_done == 0);
        g3pf_in_prev(NULL, &m, 1, 0);
    }
}

/* ---- the real cache (optional) ---- */

static const g3p_anim_t *find(const g3p_cache_t *c, const char *name) { return g3p_anim(c, name); }

static void test_real_fall_roles(const char *dir)
{
    g3p_cache_t c;
    char why[256], probe[1100], seen[64][160];
    struct stat st;
    uint32_t i, nseen = 0;
    int r, k;
    snprintf(probe, sizeof probe, "%s/index.txt", dir);
    if (stat(probe, &st)) { printf("gta2_peds3d_fall: no real cache at %s, skipped\n", dir); return; }
    if (g3p_open(&c, dir, why, sizeof why)) { printf("FAIL real cache: %s\n", why); failures++; return; }
    for (r = 0; r < G3PF_ROLES; r++) {
        const char *n = g3pf_role_clip(r);
        if (n && !find(&c, n)) { printf("FAIL the cache has no clip %s\n", n); failures++; }
    }
    {
        const g3p_anim_t *stand = find(&c, "idle_stance");
        if (!stand) { printf("FAIL the cache has no idle_stance\n"); failures++; g3p_close(&c); return; }
        for (i = 0; i < c.nmodels; i++) {
            const g3p_model_t *m = &c.models[i];
            const g3p_anim_t *fc[8], *bc[8], *fwd, *back;
            char line[160];
            int kf = g3pf_fwd_ncand, kb = g3pf_back_ncand, j;
            for (j = 0; j < kf; j++) fc[j] = find(&c, g3pf_fwd_cand[j]);
            for (j = 0; j < kb; j++) bc[j] = find(&c, g3pf_back_cand[j]);
            fwd = g3pf_pick(m, stand, -1, fc, kf);
            back = g3pf_pick(m, stand, 1, bc, kb);
            if (!fwd || !back) { printf("FAIL %s: FWD %s BACK %s\n", m->name, fwd ? "ok" : "none", back ? "ok" : "none"); failures++; }
            snprintf(line, sizeof line, "FWD %s BACK %s | KNOCK %d DIVE %d COWER %d", fwd ? fwd->name : "-",
                     back ? back->name : "-", g3pf_end_facing(m, stand, find(&c, "KD_front")),
                     g3pf_end_facing(m, stand, find(&c, "EV_dive")), g3pf_end_facing(m, stand, find(&c, "handsCOWER")));
            for (k = 0; k < (int)nseen; k++) if (!strcmp(seen[k], line)) break;
            if (k == (int)nseen && nseen < 64) { strcpy(seen[nseen++], line); printf("gta2_peds3d_fall: %s: %s\n", m->name, line); }
        }
        printf("gta2_peds3d_fall: real cache: %u models, %u distinct results\n", c.nmodels, nseen);
    }
    g3p_close(&c);
}

int main(int argc, char **argv)
{
    build_model(&model, 1);
    test_end_facing();
    test_pick();
    test_fall_table();
    test_dead();
    test_getup();
    test_lying();
    test_mem();
    test_getup_next();
    test_in_prev();
    if (argc > 1) test_real_fall_roles(argv[1]);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_peds3d_fall: ok\n");
    return 0;
}
