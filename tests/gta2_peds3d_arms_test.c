/* The combat rules (gta2_peds3d_arms): the weapon table, the armed sets, the punch, throw and fire choices, and the hand
 * matrix. argv[1] (optional) is a real peds cache folder and argv[2] a real cars cache folder: each is checked when it
 * holds an index.txt, else skipped. Run under ASan/UBSan by CMake. */
#include "gta2_peds3d_arms.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)

static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }

static const struct { int type; const char *model, *upper; int set, thrown; } table[] = {
    { 0, "colt45", "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 }, { 1, "uzi", "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    { 2, "rocket", "WEAPON_sniper", G3PA_SET_ROCKET, 0 },    { 3, "colt45", "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    { 4, "molotov", "WEAPON_throw", G3PA_SET_GROUP, 1 },     { 5, "grenade", "WEAPON_throw", G3PA_SET_GROUP, 1 },
    { 6, "shotgun", "WEAPON_pump", G3PA_SET_ARMED, 0 },      { 7, "bat", "WEAPON_bat_h", G3PA_SET_GROUP, 0 },
    { 8, "flame", "WEAPON_pump", G3PA_SET_ARMED, 0 },       { 9, "uzi", "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    { 10, "colt45", "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
};

static void test_weapon_table(void)
{
    int i;
    for (i = 0; i < 11; i++) {
        const g3pa_weapon_t *w = g3pa_weapon(i);
        CHECK(w != NULL);
        if (!w) continue;
        CHECK(w->type == table[i].type && eq(w->model, table[i].model) && eq(w->upper, table[i].upper));
        CHECK(w->set == table[i].set && w->thrown == table[i].thrown);
    }
    CHECK(g3pa_weapon(-1) == NULL && g3pa_weapon(-2) == NULL && g3pa_weapon(-3) == NULL);
    CHECK(g3pa_weapon(11) == NULL && g3pa_weapon(15) == NULL);
}

static void test_set_clip(void)
{
    int s;
    CHECK(eq(g3pa_set_clip(G3PA_SET_1ARMED, G3P_IDLE), "idle_armed") && !g3pa_set_clip(G3PA_SET_1ARMED, G3P_WALK));
    CHECK(eq(g3pa_set_clip(G3PA_SET_1ARMED, G3P_RUN), "run_1armed"));
    CHECK(eq(g3pa_set_clip(G3PA_SET_ARMED, G3P_IDLE), "idle_armed") && !g3pa_set_clip(G3PA_SET_ARMED, G3P_WALK));
    CHECK(eq(g3pa_set_clip(G3PA_SET_ARMED, G3P_RUN), "run_armed"));
    CHECK(eq(g3pa_set_clip(G3PA_SET_ROCKET, G3P_IDLE), "idle_rocket") && eq(g3pa_set_clip(G3PA_SET_ROCKET, G3P_WALK), "walk_rocket"));
    CHECK(eq(g3pa_set_clip(G3PA_SET_ROCKET, G3P_RUN), "run_rocket"));
    for (s = 0; s < G3PA_SETS; s++) CHECK(g3pa_set_clip(s, G3P_SPRINT) == NULL);
    for (s = 0; s < G3P_CLIPS; s++) CHECK(g3pa_set_clip(G3PA_SET_GROUP, s) == NULL);
    CHECK(g3pa_set_clip(-1, G3P_IDLE) == NULL && g3pa_set_clip(G3PA_SETS, G3P_IDLE) == NULL && g3pa_set_clip(1, 9) == NULL);
}

static g3pa_in_t in(int st, int f, int tk, int per, uint32_t flags, int weapon, int moving)
{
    g3pa_in_t i = { st, f, tk, per, flags, weapon, moving };
    return i;
}

static void test_punch(void)
{
    g3pa_out_t o;
    g3pa_in_t i = in(4, 3, 1, 3, 0x800, -1, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW);
    CHECK(eq(o.base, "FIGHTpunch"));
    CHECK(fabsf(o.base_phase - 0.41667f) < 1e-4f && o.upper == NULL && o.model == NULL && o.reason == G3PA_OK);
    i.moving = G3P_RUN;
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW);
    CHECK(o.base == NULL && o.set == G3PA_SET_GROUP && eq(o.upper, "FIGHTppunch") && fabsf(o.up_phase - 0.41667f) < 1e-4f && o.model == NULL);
    i = in(4, 3, 1, 0, 0x800, -1, G3P_IDLE);               /* per 0 counts as 3 */
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && fabsf(o.base_phase - 0.41667f) < 1e-4f);
    i = in(4, 7, 9, 3, 0x800, -1, G3P_IDLE);               /* ticks past the frame clamp at 1 */
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && NEAR(o.base_phase, 1.0f));
    i = in(4, 0, 0, 3, 0x800, 0, G3P_IDLE);                /* a cop beating with a pistol in its belt */
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && eq(o.base, "FIGHTpunch") && o.model == NULL);
}

static void test_throw(void)
{
    g3pa_out_t o;
    g3pa_in_t i = in(4, 4, 0, 3, 0, 4, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW);
    CHECK(o.base == NULL && o.set == G3PA_SET_GROUP && eq(o.upper, "WEAPON_throw") && NEAR(o.up_phase, 0.5f) && eq(o.model, "molotov"));
    i.weapon = 5;
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && eq(o.model, "grenade") && eq(o.upper, "WEAPON_throw"));
    i.moving = G3P_WALK;
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && o.base == NULL && eq(o.upper, "WEAPON_throw"));
}

static void test_fire(void)
{
    g3pa_out_t o;
    g3pa_in_t i = in(2, 0, 0, 0, 0x800, 0, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW);
    CHECK(o.base == NULL && o.set == G3PA_SET_1ARMED && eq(o.upper, "WEAPON_hgun_body") && o.up_phase < 0 && eq(o.model, "colt45"));
    i = in(1, 0, 0, 0, 0x800, 6, G3P_RUN);
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && o.set == G3PA_SET_ARMED && eq(o.upper, "WEAPON_pump") && eq(o.model, "shotgun"));
    i = in(0, 0, 0, 0, 0x800, 2, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && o.set == G3PA_SET_ROCKET && eq(o.upper, "WEAPON_sniper") && eq(o.model, "rocket"));
    i.weapon = 9;
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && eq(o.model, "uzi"));
    i.weapon = 3;
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && eq(o.model, "colt45"));
    i.weapon = 10;
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && eq(o.model, "colt45"));
    i.weapon = 4;                                           /* a thrown weapon in hand: group locomotion, no upper */
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && o.set == G3PA_SET_GROUP && o.upper == NULL && eq(o.model, "molotov"));
    i = in(2, 0, 0, 0, 0, 0, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_NOT_MINE && o.reason == G3PA_OK && o.model == NULL && o.base == NULL && o.upper == NULL);
    i = in(3, 0, 0, 0, 0, 0, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_DRAW && o.set == G3PA_SET_1ARMED && eq(o.model, "colt45"));
    i = in(5, 0, 0, 0, 0x800, 0, G3P_IDLE);                 /* another state: not mine */
    CHECK(g3pa_action(&i, &o) == G3PA_NOT_MINE);
}

static void test_weapon_unknown(void)
{
    static const int types[] = { -2, -3, 11, 15 };
    unsigned k;
    g3pa_out_t o;
    g3pa_in_t i;
    for (k = 0; k < sizeof types / sizeof types[0]; k++) {
        i = in(2, 0, 0, 0, 0x800, types[k], G3P_IDLE);
        CHECK(g3pa_action(&i, &o) == G3PA_NOT_MINE && o.reason == G3PA_UNKNOWN_TYPE && o.model == NULL);
    }
    i = in(2, 0, 0, 0, 0x800, -1, G3P_IDLE);
    CHECK(g3pa_action(&i, &o) == G3PA_NOT_MINE && o.reason == G3PA_OK);
}

static void set_mat(float m[12], float x, float y, float z)
{
    static const float id[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    memcpy(m, id, sizeof id);
    m[3] = x; m[7] = y; m[11] = z;
}

static g3p_model_t model;                                   /* static: big, zeroed */

static void test_hand_matrix(void)
{
    float world[G3P_MAX_BONES][12], out[12], want[12];
    g3p_part_t part;
    int i;
    memset(&model, 0, sizeof model);
    memset(&part, 0, sizeof part);
    model.nbones = 8;
    strcpy(model.bones[0].name, "Swaist");
    strcpy(model.bones[5].name, "SRHAND");                  /* case-insensitive */
    for (i = 0; i < G3P_MAX_BONES; i++) set_mat(world[i], (float)i, 2.0f * (float)i, 3.0f);
    world[5][0] = 0.0f; world[5][1] = -1.0f; world[5][4] = 1.0f; world[5][5] = 0.0f;      /* a quarter turn */
    CHECK(g3pa_hand_matrix(&model, world, out) == 0);
    for (i = 0; i < 12; i++) CHECK(NEAR(out[i], world[5][i]));          /* no rigid part: the bone itself */
    part.bone = 5;
    set_mat(part.m, 0.1f, 0.0f, 0.0f);
    model.nparts = 1;
    model.parts = &part;
    g3p_rigid_matrix(world[5], part.m, want);
    CHECK(g3pa_hand_matrix(&model, world, out) == 0);
    for (i = 0; i < 12; i++) CHECK(fabsf(out[i] - want[i]) < 1e-6f);
    CHECK(fabsf(out[7] - (world[5][7] + 0.1f * world[5][4])) < 1e-6f);   /* rotated: really world * part */
    part.bone = 2;                                          /* a rigid part on another bone does not count */
    CHECK(g3pa_hand_matrix(&model, world, out) == 0 && NEAR(out[3], world[5][3]) && NEAR(out[7], world[5][7]));
    strcpy(model.bones[5].name, "Shand");
    CHECK(g3pa_hand_matrix(&model, world, out) == -1);
    model.nparts = 0;
    model.parts = NULL;
}

static void test_hand_matrix_null(void)
{
    float world[G3P_MAX_BONES][12], out[12];
    memset(world, 0, sizeof world);
    memset(&model, 0, sizeof model);
    model.nbones = 1;
    strcpy(model.bones[0].name, "SRhand");
    CHECK(g3pa_hand_matrix(NULL, world, out) == -1);
    CHECK(g3pa_hand_matrix(&model, NULL, out) == -1);
    CHECK(g3pa_hand_matrix(&model, world, NULL) == -1);
    CHECK(g3pa_hand_matrix(&model, world, out) == 0);
}

static void test_clip_names(void)
{
    static const char *const want[] = { "WEAPON_hgun_body", "WEAPON_sniper", "WEAPON_throw", "WEAPON_pump", "WEAPON_bat_h",
                                        "FIGHTppunch", "FIGHTpunch", "idle_armed", "run_1armed", "run_armed", "idle_rocket",
                                        "walk_rocket", "run_rocket" };
    const char *names[G3PA_MAX_CLIPS + 4], *few[3];
    int n = g3pa_clip_names(names, G3PA_MAX_CLIPS + 4), i, j, k;
    CHECK(n == (int)(sizeof want / sizeof want[0]) && n <= G3PA_MAX_CLIPS);
    for (k = 0; k < (int)(sizeof want / sizeof want[0]); k++) {
        int found = 0;
        for (i = 0; i < n; i++) found += eq(names[i], want[k]);
        CHECK(found == 1);                                  /* each once */
    }
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++) CHECK(!eq(names[i], names[j]));
    CHECK(g3pa_clip_names(few, 3) == 3 && eq(few[0], names[0]) && eq(few[2], names[2]));   /* cut at max */
    CHECK(g3pa_clip_names(NULL, 5) == 0 && g3pa_clip_names(names, 0) == 0);
}

static void test_key(void)
{
    static const g3p_anim_t a = { "WEAPON_hgun_body", 1.0f, 0, NULL }, b = { "FIGHTpunch", 1.0f, 0, NULL };
    g3p_act_t loco = { .a = NULL, .up = NULL, .root = G3P_ROOT_DROP_XY };
    g3p_act_t up = { .a = NULL, .up = &a, .root = G3P_ROOT_DROP_XY }, base = { .a = &b, .root = G3P_ROOT_DROP_XY };
    uint32_t k[G3PA_SETS];
    int s, t;
    CHECK(g3pa_key(&loco, G3PA_SET_GROUP) == G3P_ACT_LOCO);       /* the unarmed walk's own key: no fade to or from it */
    for (s = 0; s < G3PA_SETS; s++) {
        k[s] = g3pa_key(&up, s);
        CHECK(k[s] != 0 && k[s] != G3P_ACT_LOCO);
        CHECK(g3pa_key(&up, s) == k[s]);                            /* the same action, the same key */
        for (t = 0; t < s; t++) CHECK(k[t] != k[s]);                /* a set change is a change */
        if (s != G3PA_SET_GROUP) CHECK(g3pa_key(&loco, s) != G3P_ACT_LOCO && g3pa_key(&loco, s) != 0);
    }
    up.up_t = 0.7f, up.up_mode = G3P_LOOP;                          /* times and modes are not in it */
    CHECK(g3pa_key(&up, G3PA_SET_1ARMED) == k[G3PA_SET_1ARMED]);
    CHECK(g3pa_key(&base, G3PA_SET_GROUP) != g3pa_key(&up, G3PA_SET_GROUP));
    CHECK(g3pa_key(&base, G3PA_SET_GROUP) != 0 && g3pa_key(&base, G3PA_SET_GROUP) != G3P_ACT_LOCO);
    CHECK(g3pa_key(NULL, G3PA_SET_GROUP) == G3P_ACT_LOCO);                     /* NULL: no clips */
    CHECK(g3pa_key(NULL, G3PA_SET_ROCKET) != 0 && g3pa_key(NULL, G3PA_SET_ROCKET) != G3P_ACT_LOCO);
    CHECK(g3pa_key(&up, 9) == g3pa_key(&up, G3PA_SET_GROUP));                   /* a set out of range is the group's */
}

static void test_set_note(void)
{
    uint32_t mem = 0;                                       /* a slot reset: none, taken as the group's */
    CHECK(g3pa_set_note(&mem, G3PA_SET_GROUP) == -1 && mem == 1u);
    CHECK(g3pa_set_note(&mem, G3PA_SET_1ARMED) == G3PA_SET_GROUP && mem == 2u);
    CHECK(g3pa_set_note(&mem, G3PA_SET_1ARMED) == -1 && mem == 2u);
    CHECK(g3pa_set_note(&mem, G3PA_SET_ROCKET) == G3PA_SET_1ARMED);
    CHECK(g3pa_set_note(&mem, G3PA_SET_GROUP) == G3PA_SET_ROCKET && mem == 1u);
    mem = 0;
    CHECK(g3pa_set_note(&mem, G3PA_SET_ARMED) == G3PA_SET_GROUP && mem == 3u);
    mem = 99;                                               /* garbage reads as the group's */
    CHECK(g3pa_set_note(&mem, G3PA_SET_GROUP) == -1 && mem == 1u);
    mem = 2;                                                /* a set out of range is the group's */
    CHECK(g3pa_set_note(&mem, 7) == G3PA_SET_1ARMED && mem == 1u);
    CHECK(g3pa_set_note(NULL, G3PA_SET_ARMED) == -1);
}

static void test_set_carry(void)
{
    static g3p_slot_t s;
    static const float from[G3P_CLIPS] = { 2.0f, 1.0f, 0.8f, 0.6f }, to[G3P_CLIPS] = { 4.0f, 1.0f, 0.4f, 0.0f };
    memset(&s, 0, sizeof s);
    s.clip = G3P_RUN, s.t = 2.2f;                           /* 2.75 cycles of 0.8: the fraction 0.75 */
    s.prev_clip = G3P_WALK, s.prev_t = 0.3f, s.blend = 0.6f;
    s.prev2_clip = G3P_IDLE, s.prev2_mix = 0.4f;
    g3pa_set_carry(&s, from, to);
    CHECK(NEAR(s.t, 0.3f) && s.clip == G3P_RUN);            /* 0.75 of the new 0.4 s cycle: in step */
    CHECK(s.prev_clip == -1 && s.prev2_clip == -1 && s.blend == 0.0f && s.prev2_mix == 0.0f);
    s.clip = G3P_SPRINT, s.t = 0.5f;                        /* a clip with no duration in one set: its time kept */
    g3pa_set_carry(&s, from, to);
    CHECK(NEAR(s.t, 0.5f));
    s.clip = -1, s.t = 0.0f;                                /* before the first step: nothing to carry */
    g3pa_set_carry(&s, from, to);
    CHECK(s.clip == -1 && s.t == 0.0f);
    s.clip = G3P_IDLE, s.t = -1.0f;                         /* the fraction is taken in 0..1 */
    g3pa_set_carry(&s, from, to);
    CHECK(NEAR(s.t, 2.0f));
    g3pa_set_carry(NULL, from, to);
    s.clip = G3P_WALK, s.t = 0.25f;
    g3pa_set_carry(&s, NULL, to);
    CHECK(NEAR(s.t, 0.25f));
}

static void test_weapon_reason(void)
{
    CHECK(g3pa_weapon_reason(1, 1, 1) == G3PA_W_DRAWN);
    CHECK(g3pa_weapon_reason(0, 0, 1) == G3PA_W_NO_CACHE && g3pa_weapon_reason(0, 1, 0) == G3PA_W_NO_CACHE);
    CHECK(g3pa_weapon_reason(-1, 0, 1) == G3PA_W_OLD_CACHE && g3pa_weapon_reason(-1, 1, 0) == G3PA_W_OLD_CACHE);
    CHECK(g3pa_weapon_reason(1, 0, 1) == G3PA_W_NO_MODEL && g3pa_weapon_reason(1, 0, 0) == G3PA_W_NO_MODEL);
    CHECK(g3pa_weapon_reason(1, 1, 0) == G3PA_W_NO_HAND);
    CHECK(G3PA_W_NO_GPU < G3PA_W_REASONS && G3PA_W_DRAWN == 0);
}

static void test_upper(void)
{
    static g3p_key_t key = { 0.0f, { 0, 0, 0, 1 }, { 0, 0, 0 } };
    static g3p_track_t tr[3];
    static g3p_anim_t a = { "WEAPON_pump", 1.0f, 3, tr }, legs = { "legs", 1.0f, 1, tr + 2 };
    static const char *const bones[5] = { "Swaist", "Smid", "Shead", "SRhand", "SLthigh" };
    static const int parent[5] = { -1, 0, 1, 1, 0 };
    const char *names[G3PA_MAX_CLIPS];
    int i, n, nup = 0;
    memset(&model, 0, sizeof model);
    model.nbones = 5;
    for (i = 0; i < 5; i++) strcpy(model.bones[i].name, bones[i]), model.bones[i].parent = parent[i];
    strcpy(tr[0].bone, "smid"), strcpy(tr[1].bone, "Shead"), strcpy(tr[2].bone, "SLthigh");
    for (i = 0; i < 3; i++) tr[i].nkeys = 1, tr[i].keys = &key;
    CHECK(g3pa_upper_mask(&model, &a) == ((1u << 1) | (1u << 2)));   /* the clip's bones under Smid: not the leg */
    CHECK(g3pa_upper_mask(&model, &legs) == 0);                       /* a clip with no upper-body track */
    CHECK(g3pa_upper_mask(NULL, &a) == 0 && g3pa_upper_mask(&model, NULL) == 0);
    strcpy(model.bones[1].name, "Sspine");                            /* no Smid: no upper body */
    CHECK(g3pa_upper_mask(&model, &a) == 0);
    /* the upper clips: every weapon's and the moving punch, not the standing punch or the sets' */
    CHECK(g3pa_is_upper("WEAPON_hgun_body") && g3pa_is_upper("WEAPON_sniper") && g3pa_is_upper("WEAPON_throw"));
    CHECK(g3pa_is_upper("WEAPON_pump") && g3pa_is_upper("WEAPON_bat_h") && g3pa_is_upper("FIGHTppunch"));
    CHECK(!g3pa_is_upper("FIGHTpunch") && !g3pa_is_upper("idle_armed") && !g3pa_is_upper("run_rocket"));
    CHECK(!g3pa_is_upper(NULL) && !g3pa_is_upper("weapon_pump"));     /* exact names, as g3p_anim */
    n = g3pa_clip_names(names, G3PA_MAX_CLIPS);
    for (i = 0; i < n; i++) nup += g3pa_is_upper(names[i]);
    CHECK(nup == 6);
}

static int has_index(const char *dir)
{
    char p[1024];
    struct stat st;
    snprintf(p, sizeof p, "%s/index.txt", dir);
    return !stat(p, &st);
}

static void test_real_clips(const g3p_cache_t *c)
{
    static const char *const extra[] = { "FIGHTppunch", "FIGHTpunch" };
    unsigned k;
    int s, cl, t;
    for (t = 0; t < 11; t++) {
        const g3pa_weapon_t *w = g3pa_weapon(t);
        if (!g3p_anim(c, w->upper)) { printf("FAIL missing upper clip %s\n", w->upper); failures++; }
    }
    for (s = 0; s < G3PA_SETS; s++)
        for (cl = 0; cl < G3P_CLIPS; cl++) {
            const char *n = g3pa_set_clip(s, cl);
            if (n && !g3p_anim(c, n)) { printf("FAIL missing set clip %s\n", n); failures++; }
        }
    for (k = 0; k < 2; k++)
        if (!g3p_anim(c, extra[k])) { printf("FAIL missing clip %s\n", extra[k]); failures++; }
}

static void test_real_weapons(const g3c_cache_t *c)
{
    int t;
    for (t = 0; t < 11; t++) {
        const g3c_model_t *m = g3c_weapon(c, g3pa_weapon(t)->model);
        CHECK(m != NULL);
        if (m) CHECK(m->nparts == 1);
    }
}

static void test_real_hands(const g3p_cache_t *c)
{
    float world[G3P_MAX_BONES][12], out[12];
    uint32_t i;
    int bad = 0;
    const char *names[G3PA_MAX_CLIPS];
    int n = g3pa_clip_names(names, G3PA_MAX_CLIPS), k;
    memset(world, 0, sizeof world);
    for (i = 0; i < c->nmodels; i++) {
        if (g3pa_hand_matrix(&c->models[i], world, out)) { printf("no SRhand: %s\n", c->models[i].name); bad++; }
        for (k = 0; k < n; k++)                             /* every upper clip moves this skeleton's upper body */
            if (g3pa_is_upper(names[k]) && !g3pa_upper_mask(&c->models[i], g3p_anim(c, names[k]))) {
                printf("no upper body for %s: %s\n", names[k], c->models[i].name);
                bad++;
            }
    }
    CHECK(bad == 0);
}

int main(int argc, char **argv)
{
    test_weapon_table();
    test_set_clip();
    test_punch();
    test_throw();
    test_fire();
    test_weapon_unknown();
    test_hand_matrix();
    test_hand_matrix_null();
    test_clip_names();
    test_key();
    test_set_note();
    test_set_carry();
    test_weapon_reason();
    test_upper();
    if (argc > 1 && has_index(argv[1])) {
        static g3p_cache_t pc;
        char why[256];
        if (g3p_open(&pc, argv[1], why, sizeof why)) { printf("FAIL peds cache: %s\n", why); failures++; }
        else { test_real_clips(&pc); test_real_hands(&pc); g3p_close(&pc); }
    } else printf("skip: no real peds cache\n");
    if (argc > 2 && has_index(argv[2])) {
        static g3c_cache_t cc;
        char why[256];
        if (g3c_open(&cc, argv[2], why, sizeof why)) { printf("FAIL cars cache: %s\n", why); failures++; }
        else { test_real_weapons(&cc); g3c_close(&cc); }
    } else printf("skip: no real cars cache\n");
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("gta2_peds3d_arms: ok\n");
    return 0;
}
