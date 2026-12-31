/* The car rules (gta2_peds3d_car): doors, seats, the door timelines and the anchors. argv[1] is the cars v3 fixture
 * folder; argv[2] (optional) a real peds cache and argv[3] a real cars cache, each checked when it holds an index.txt,
 * else skipped. Run under ASan/UBSan by CMake. */
#include "gta2_peds3d_car.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b, e) (fabsf((a) - (b)) < (e))

static void test_door_map(void)
{
    const int8_t rx1[] = { 20, -20 }, ry1[] = { 17, 17 };
    const int8_t rx4[] = { 16, -16, 16, -16 }, ry4[] = { 0, 0, -10, -10 };
    CHECK(g3pc_door_map(2, rx1, ry1, 0) == G3C_DOOR_LF && g3pc_door_map(2, rx1, ry1, 1) == G3C_DOOR_RF);
    CHECK(g3pc_door_map(4, rx4, ry4, 0) == G3C_DOOR_LF && g3pc_door_map(4, rx4, ry4, 1) == G3C_DOOR_RF);
    CHECK(g3pc_door_map(4, rx4, ry4, 2) == G3C_DOOR_LR && g3pc_door_map(4, rx4, ry4, 3) == G3C_DOOR_RR);
}

static void test_door_map_marker(void)
{
    const int8_t rx[] = { 18, -18, -18 }, ry[] = { 30, 30, -10 };
    const int8_t rb[] = { 18, -18, 64 }, yb[] = { 30, 30, -20 };
    const int8_t r0[] = { 0, 20 }, y0[] = { 5, 5 };
    CHECK(g3pc_door_map(3, rb, yb, 2) == -1);
    CHECK(g3pc_door_map(3, rb, yb, 0) == G3C_DOOR_LF && g3pc_door_map(3, rb, yb, 1) == G3C_DOOR_RF);
    CHECK(g3pc_door_map(3, rx, ry, 2) == G3C_DOOR_RR && g3pc_door_map(3, rx, ry, 1) == G3C_DOOR_RF);
    CHECK(g3pc_door_map(2, r0, y0, 0) == -1 && g3pc_door_map(2, r0, y0, 1) == G3C_DOOR_LF);
    CHECK(g3pc_door_map(3, rb, yb, 3) == -1 && g3pc_door_map(3, rb, yb, -1) == -1);
    CHECK(g3pc_door_map(0, rb, yb, 0) == -1);
}

static void test_seat_of_door(void)
{
    CHECK(g3pc_seat_of_door(G3C_DOOR_LF) == G3PC_SEAT_DRIVER && g3pc_seat_of_door(G3C_DOOR_RF) == G3PC_SEAT_FRONT);
    CHECK(g3pc_seat_of_door(G3C_DOOR_LR) == G3PC_SEAT_BACK_L && g3pc_seat_of_door(G3C_DOOR_RR) == G3PC_SEAT_BACK_R);
    CHECK(g3pc_seat_of_door(-1) == -1 && g3pc_seat_of_door(G3C_DOORS) == -1);
    CHECK(g3pc_side_of_seat(G3PC_SEAT_DRIVER) == 0 && g3pc_side_of_seat(G3PC_SEAT_BACK_L) == 0);
    CHECK(g3pc_side_of_seat(G3PC_SEAT_FRONT) == 1 && g3pc_side_of_seat(G3PC_SEAT_BACK_R) == 1);
    CHECK(g3pc_side_of_seat(G3PC_SEATS) == -1);
}

/* A table entry with flip turns the model half a turn: the car's door or seat i is the model's 3 - i. */
static void test_flip(void)
{
    int i;
    CHECK(g3pc_flip_door(G3C_DOOR_LF, 1) == G3C_DOOR_RR && g3pc_flip_door(G3C_DOOR_RF, 1) == G3C_DOOR_LR);
    CHECK(g3pc_flip_door(G3C_DOOR_LR, 1) == G3C_DOOR_RF && g3pc_flip_door(G3C_DOOR_RR, 1) == G3C_DOOR_LF);
    CHECK(g3pc_flip_seat(G3PC_SEAT_DRIVER, 1) == G3PC_SEAT_BACK_R && g3pc_flip_seat(G3PC_SEAT_FRONT, 1) == G3PC_SEAT_BACK_L);
    CHECK(g3pc_flip_seat(G3PC_SEAT_BACK_L, 1) == G3PC_SEAT_FRONT && g3pc_flip_seat(G3PC_SEAT_BACK_R, 1) == G3PC_SEAT_DRIVER);
    for (i = 0; i < G3C_DOORS; i++) {
        CHECK(g3pc_flip_door(i, 0) == i && g3pc_flip_seat(i, 0) == i);
        CHECK(g3pc_flip_door(g3pc_flip_door(i, 1), 1) == i);
        /* the seat behind a flipped door is the flipped seat of that door */
        CHECK(g3pc_seat_of_door(g3pc_flip_door(i, 1)) == g3pc_flip_seat(g3pc_seat_of_door(i), 1));
    }
    CHECK(g3pc_flip_door(-1, 1) == -1 && g3pc_flip_door(G3C_DOORS, 1) == -1 && g3pc_flip_door(-1, 0) == -1);
    CHECK(g3pc_flip_seat(-1, 1) == -1 && g3pc_flip_seat(G3PC_SEATS, 1) == -1 && g3pc_flip_seat(7, 0) == -1);
}

static void test_clip_names(void)
{
    CHECK(!strcmp(g3pc_clip_name(G3PC_OPEN, 0), "CAR_open_LHS") && !strcmp(g3pc_clip_name(G3PC_OPEN, 1), "CAR_open_RHS"));
    CHECK(!strcmp(g3pc_clip_name(G3PC_GETIN, 0), "CAR_getin_LHS") && !strcmp(g3pc_clip_name(G3PC_PULLOUT, 1), "CAR_pullout_RHS"));
    CHECK(!strcmp(g3pc_clip_name(G3PC_GETOUT, 1), "CAR_getout_RHS") && !strcmp(g3pc_clip_name(G3PC_CLOSE, 0), "CAR_close_LHS"));
    CHECK(!strcmp(g3pc_clip_name(G3PC_JACKED, 0), "car_jackedLHS") && !strcmp(g3pc_clip_name(G3PC_JACKED, 1), "car_jackedRHS"));
    CHECK(!strcmp(g3pc_clip_name(G3PC_SIT, 0), "CAR_sit") && !strcmp(g3pc_clip_name(G3PC_SITP, 1), "CAR_sitp"));
    CHECK(!strcmp(g3pc_clip_name(G3PC_SHUFFLE, 0), "CAR_shuffle_RHS") && !strcmp(g3pc_clip_name(G3PC_SHUFFLE, 1), "CAR_shuffle_RHS"));
    CHECK(g3pc_clip_name(-1, 0) == NULL && g3pc_clip_name(G3PC_CLIPS, 0) == NULL);
}

static void test_seat_pos(const char *dir)
{
    static g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    float p[3];
    if (g3c_open(&c, dir, why, sizeof why)) { printf("FAIL fixture: %s\n", why); failures++; return; }
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL);
    if (m) {
        CHECK(g3pc_seat_pos(m, G3PC_SEAT_DRIVER, p) == 0 && NEAR(p[0], -0.40f, 1e-6f) && NEAR(p[1], 0.07f, 1e-6f) && NEAR(p[2], -0.26f, 1e-6f));
        CHECK(g3pc_seat_pos(m, G3PC_SEAT_FRONT, p) == 0 && NEAR(p[0], 0.40f, 1e-6f) && NEAR(p[1], 0.07f, 1e-6f) && NEAR(p[2], -0.26f, 1e-6f));
        CHECK(g3pc_seat_pos(m, G3PC_SEAT_BACK_R, p) == 0 && NEAR(p[0], 0.40f, 1e-6f) && NEAR(p[1], -0.90f, 1e-6f) && NEAR(p[2], -0.26f, 1e-6f));
        CHECK(g3pc_seat_pos(m, G3PC_SEAT_BACK_L, p) == 0 && NEAR(p[0], -0.40f, 1e-6f) && NEAR(p[1], -0.90f, 1e-6f) && NEAR(p[2], -0.26f, 1e-6f));
        CHECK(g3pc_seat_pos(m, G3PC_SEATS, p) == -1 && g3pc_seat_pos(NULL, G3PC_SEAT_FRONT, p) == -1);
    }
    g3c_close(&c);
}

static void test_seat_missing(void)
{
    static g3c_model_t m;
    float p[3];
    memset(&m, 0, sizeof m);
    CHECK(g3pc_seat_pos(&m, G3PC_SEAT_DRIVER, p) == -1 && g3pc_seat_pos(&m, G3PC_SEAT_FRONT, p) == -1);
    CHECK(g3pc_seat_pos(&m, G3PC_SEAT_BACK_L, p) == -1 && g3pc_seat_pos(&m, G3PC_SEAT_BACK_R, p) == -1);
    m.has_frontseat = 1; m.frontseat[0] = 0.4f;
    CHECK(g3pc_seat_pos(&m, G3PC_SEAT_FRONT, p) == 0 && g3pc_seat_pos(&m, G3PC_SEAT_DRIVER, p) == 0);
    CHECK(g3pc_seat_pos(&m, G3PC_SEAT_BACK_L, p) == -1 && g3pc_seat_pos(&m, G3PC_SEAT_BACK_R, p) == -1);
}

static void apply(const float m[12], const float v[3], float o[3])
{
    int i;
    for (i = 0; i < 3; i++) o[i] = m[4 * i] * v[0] + m[4 * i + 1] * v[1] + m[4 * i + 2] * v[2] + m[4 * i + 3];
}

static void test_door_swing(void)
{
    const float h[3] = { 0.8f, 1.2f, 0.1f }, q[3] = { 0.8f, 0.2f, 0.1f };   /* q = h + (0,-1,0) */
    const float r70 = 70.0f * 3.14159265358979f / 180.0f;
    float m[12], o[3];
    int i;
    g3pc_door_matrix(h, G3C_DOOR_LF, 1.0f, 70.0f, m);
    apply(m, q, o);
    CHECK(NEAR(o[0], h[0] - sinf(r70), 1e-5f) && NEAR(o[1], h[1] - cosf(r70), 1e-5f) && NEAR(o[2], h[2], 1e-6f));
    apply(m, h, o);
    CHECK(NEAR(o[0], h[0], 1e-6f) && NEAR(o[1], h[1], 1e-6f));
    g3pc_door_matrix(h, G3C_DOOR_RF, 1.0f, 70.0f, m);
    apply(m, q, o);
    CHECK(NEAR(o[0], h[0] + sinf(r70), 1e-5f) && NEAR(o[1], h[1] - cosf(r70), 1e-5f));
    g3pc_door_matrix(h, G3C_DOOR_LR, 1.0f, 70.0f, m);
    apply(m, q, o);
    CHECK(NEAR(o[0], h[0] - sinf(r70), 1e-5f));
    g3pc_door_matrix(h, G3C_DOOR_RR, 1.0f, 70.0f, m);
    apply(m, q, o);
    CHECK(NEAR(o[0], h[0] + sinf(r70), 1e-5f));
    g3pc_door_matrix(h, G3C_DOOR_LF, 0.0f, 70.0f, m);
    for (i = 0; i < 12; i++) CHECK(NEAR(m[i], (i % 5 == 0 && i < 11) ? 1.0f : 0.0f, 1e-6f));
    {
        float full[12], lo[12], hi[12], nan_[12];
        g3pc_door_matrix(h, G3C_DOOR_LF, 1.0f, 70.0f, full);
        g3pc_door_matrix(h, G3C_DOOR_LF, -1.0f, 70.0f, lo);
        g3pc_door_matrix(h, G3C_DOOR_LF, 2.0f, 70.0f, hi);
        g3pc_door_matrix(h, G3C_DOOR_LF, NAN, 70.0f, nan_);
        g3pc_door_matrix(h, G3C_DOOR_LF, 0.0f, 70.0f, m);
        CHECK(!memcmp(lo, m, sizeof m) && !memcmp(nan_, m, sizeof m) && !memcmp(hi, full, sizeof full));
    }
}

static void test_door_ease(void)
{
    float s = 0.0f;
    s = g3pc_door_ease(s, 1, 0.05f); CHECK(NEAR(s, 0.125f, 1e-6f));
    s = g3pc_door_ease(s, 1, 0.05f); CHECK(NEAR(s, 0.25f, 1e-6f));
    s = g3pc_door_ease(s, 1, 0.05f); CHECK(NEAR(s, 0.25f, 1e-6f));
    CHECK(NEAR(g3pc_door_ease(0.0f, 4, 0.1f), 0.75f, 1e-6f));
    s = g3pc_door_ease(1.0f, 3, 1.0f / 30.0f); CHECK(NEAR(s, 0.9167f, 1e-4f));
    s = g3pc_door_ease(s, 2, 1.0f / 30.0f); CHECK(NEAR(s, 0.75f, 1e-6f));
    CHECK(NEAR(g3pc_door_ease(-1.0f, 3, 0.05f), 0.75f, 1e-6f) && NEAR(g3pc_door_ease(-1.0f, 0, 0.05f), 0.0f, 1e-6f));
    CHECK(NEAR(g3pc_door_ease(0.9f, 9, 0.0f), 0.9f, 1e-6f) && NEAR(g3pc_door_ease(1.0f, 9, 0.1f), 1.0f, 1e-6f));
    CHECK(NEAR(g3pc_door_ease(0.5f, -3, 0.1f), 0.25f, 1e-6f));
    CHECK(NEAR(g3pc_door_ease(0.5f, 2, -5.0f), 0.5f, 1e-6f));    /* dt clamps to 0 */
}

static void test_door_phase(void)
{
    static const struct { int st, f, tk, per, pulled, clip; float phase; } t[] = {
        { 6, 0, 0, 4, 0, G3PC_OPEN, 0.0f },   { 6, 2, 2, 4, 0, G3PC_OPEN, 0.5f },    { 6, 4, 3, 3, 0, G3PC_OPEN, 1.0f },
        { 6, 9, 0, 3, 0, G3PC_PULLOUT, 0.0f }, { 6, 12, 3, 3, 1, G3PC_PULLOUT, 1.0f }, { 6, 4, 0, 2, 1, G3PC_GETIN, 0.0f },
        { 6, 8, 2, 2, 1, G3PC_GETIN, 1.0f },  { 6, 5, 0, 2, 0, G3PC_GETIN, 0.0f },   { 6, 8, 2, 2, 0, G3PC_GETIN, 1.0f },
        { 7, 0, 0, 3, 0, G3PC_GETOUT, 0.0f }, { 7, 4, 3, 3, 0, G3PC_GETOUT, 1.0f },  { 7, 5, 0, 2, 0, G3PC_CLOSE, 0.0f },
        { 7, 8, 2, 2, 0, G3PC_CLOSE, 1.0f },  { 9, 2, 0, 3, 0, G3PC_OPEN, 0.4f },    { 9, 9, 0, 0, 0, G3PC_PULLOUT, 1.0f },
    };
    static const int none[][3] = { { 6, 13, 0 }, { 7, 9, 0 }, { 9, 6, 0 }, { 2, 0, 0 }, { 6, -1, 0 }, { 6, 2, 1 } };
    unsigned i;
    int clip;
    float ph;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        clip = -9; ph = -9.0f;
        if (g3pc_door_phase(t[i].st, t[i].f, t[i].tk, t[i].per, t[i].pulled, &clip, &ph) != 0 || clip != t[i].clip || ph != t[i].phase) {
            printf("FAIL door_phase row %u: clip %d phase %.9g\n", i, clip, ph); failures++;
        }
    }
    for (i = 0; i < sizeof none / sizeof none[0]; i++) {
        clip = -9; ph = -9.0f;
        CHECK(g3pc_door_phase(none[i][0], none[i][1], 1, 3, none[i][2], &clip, &ph) == -1 && clip == -9 && ph == -9.0f);
    }
    g3pc_door_phase(6, 0, 5, 0, 0, &clip, &ph);                    /* per 0: u is 0 */
    CHECK(clip == G3PC_OPEN && ph == 0.0f);
    g3pc_door_phase(7, 0, 99, 3, 0, &clip, &ph);                   /* ticks past the frame clamp at 1 */
    CHECK(clip == G3PC_GETOUT && ph == 0.2f);
}

static void test_anchor(void)
{
    const float seat[3] = { 0.4f, 0.07f, -0.26f }, re[3] = { 0.79f, 0.30f, -0.46f };
    float a[3];
    g3pc_anchor(seat, re, a);
    CHECK(NEAR(a[0], -0.39f, 1e-6f) && NEAR(a[1], -0.23f, 1e-6f) && NEAR(a[2], 0.20f, 1e-6f));
}

static void test_key_scale(void)
{
    float c = 0.0f;
    CHECK(g3pc_key_scale(&c, 0.19f) == 0.19f && c == 0.19f);
    CHECK(g3pc_key_scale(&c, 0.1915f) == 0.19f && g3pc_key_scale(&c, 0.25f) == 0.19f && c == 0.19f);
    c = 0.0f;
    CHECK(g3pc_key_scale(&c, NAN) == 0.0f && c == 0.0f);
    CHECK(g3pc_key_scale(&c, -1.0f) == 0.0f && c == 0.0f);
    CHECK(g3pc_key_scale(&c, 0.0f) == 0.0f && g3pc_key_scale(&c, INFINITY) == 0.0f && c == 0.0f);
}

static void test_seated_key(void)
{
    CHECK(g3pc_seated_key(0x100, 0x200, 0x200) == 0x100);
    CHECK(g3pc_seated_key(0x100, 0x300, 0x200) == 0x200);
}

static void test_passenger_seats(void)
{
    const uint32_t p1 = 0x1000, p2 = 0x2000, p3 = 0x3000;
    uint32_t ped[3] = { p3, p1, p2 };
    int pref[3] = { G3PC_SEAT_FRONT, G3PC_SEAT_BACK_L, -1 }, out[3];
    static const int perm[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
    uint32_t pp[3]; int pf[3], o2[3], k, j;
    uint32_t big[30]; int bpref[30], bout[30], n3 = 0;
    CHECK(g3pc_passenger_seats(ped, pref, 3, 1, out) == 3);
    CHECK(out[0] == G3PC_SEAT_BACK_R && out[1] == G3PC_SEAT_BACK_L && out[2] == G3PC_SEAT_FRONT);
    for (k = 0; k < 6; k++) {
        for (j = 0; j < 3; j++) { pp[j] = ped[perm[k][j]]; pf[j] = pref[perm[k][j]]; }
        CHECK(g3pc_passenger_seats(pp, pf, 3, 1, o2) == 3);
        for (j = 0; j < 3; j++) CHECK(o2[j] == out[perm[k][j]]);
    }
    CHECK(g3pc_passenger_seats(ped, pref, 3, 0, out) == 1);
    CHECK(out[0] == -1 && out[1] == G3PC_SEAT_FRONT && out[2] == -1);      /* the lowest pointer, p1, wanted a back seat */
    for (j = 0; j < 30; j++) { big[j] = 0x5000u + (uint32_t)(29 - j) * 16u; bpref[j] = G3PC_SEAT_FRONT; }
    CHECK(g3pc_passenger_seats(big, bpref, 30, 1, bout) == 3);
    for (j = 0; j < 30; j++) if (bout[j] >= 0) n3++;
    CHECK(n3 == 3 && bout[29] == G3PC_SEAT_FRONT && bout[28] == G3PC_SEAT_BACK_R && bout[27] == G3PC_SEAT_BACK_L);
    for (j = 0; j < 27; j++) CHECK(bout[j] == -1);
    CHECK(g3pc_passenger_seats(big, bpref, 0, 1, bout) == 0 && g3pc_passenger_seats(big, bpref, -4, 1, bout) == 0);
}

static int has_index(const char *dir)
{
    char p[1024];
    struct stat st;
    snprintf(p, sizeof p, "%s/index.txt", dir);
    return !stat(p, &st);
}

static void test_real_clips_present(const g3p_cache_t *c)
{
    int cl, r;
    for (cl = 0; cl < G3PC_CLIPS; cl++)
        for (r = 0; r < 2; r++)
            if (!g3p_anim(c, g3pc_clip_name(cl, r))) { printf("FAIL missing clip %s\n", g3pc_clip_name(cl, r)); failures++; }
}

static const g3p_model_t *ped_model(const g3p_cache_t *c)
{
    const g3p_model_t *m = g3p_model(c, "cop");
    return m ? m : (c->nmodels ? &c->models[0] : NULL);
}

static void clip_end(const g3p_model_t *m, const g3p_anim_t *a, float out[3])
{
    g3p_root_at(m, a, a->duration, G3P_HOLD, out);
}

static void test_real_anchor_sides(const g3p_cache_t *pc, const g3c_cache_t *cc)
{
    static const char *const cars[] = { "kuruma", "police" };
    const g3p_model_t *pm = ped_model(pc);
    int k;
    for (k = 0; k < 2; k++) {
        const g3c_model_t *m = g3c_model(cc, cars[k]);
        const g3p_anim_t *gl = g3p_anim(pc, g3pc_clip_name(G3PC_GETIN, 0)), *gr = g3p_anim(pc, g3pc_clip_name(G3PC_GETIN, 1));
        float sd[3], sf[3], el[3], er[3], ad[3], af[3];
        CHECK(m && pm && gl && gr);
        if (!(m && pm && gl && gr)) continue;
        CHECK(g3pc_seat_pos(m, G3PC_SEAT_DRIVER, sd) == 0 && g3pc_seat_pos(m, G3PC_SEAT_FRONT, sf) == 0);
        clip_end(pm, gl, el); clip_end(pm, gr, er);
        g3pc_anchor(sd, el, ad); g3pc_anchor(sf, er, af);
        printf("%s: driver seat x %.3f, A(DRIVER,LHS) x %.3f; front seat x %.3f, A(FRONT,RHS) x %.3f\n", cars[k], sd[0], ad[0], sf[0], af[0]);
        CHECK(ad[0] < sd[0] - 0.4f);
        CHECK(af[0] > sf[0] + 0.4f);
    }
}

static void test_real_close_outside(const g3p_cache_t *pc)
{
    const g3p_model_t *pm = ped_model(pc);
    const g3p_anim_t *cl = g3p_anim(pc, "CAR_close_LHS"), *go = g3p_anim(pc, "CAR_getout_LHS");
    float a[3], b[3], d;
    CHECK(pm && cl && go);
    if (!(pm && cl && go)) return;
    g3p_root_at(pm, cl, 0.0f, G3P_HOLD, a);
    clip_end(pm, go, b);
    d = sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    printf("close_LHS first root (%.3f %.3f %.3f), getout_LHS last (%.3f %.3f %.3f), distance %.3f\n", a[0], a[1], a[2], b[0], b[1], b[2], d);
    CHECK(d < 0.25f);
}

static void test_real_shuffle_spans(const g3p_cache_t *pc, const g3c_cache_t *cc)
{
    const g3p_model_t *pm = ped_model(pc);
    const g3p_anim_t *sh = g3p_anim(pc, "CAR_shuffle_RHS");
    const g3c_model_t *m = g3c_model(cc, "kuruma");
    float sd[3], sf[3], re[3], r0[3], a[3], d;
    CHECK(pm && sh && m);
    if (!(pm && sh && m)) return;
    CHECK(g3pc_seat_pos(m, G3PC_SEAT_DRIVER, sd) == 0 && g3pc_seat_pos(m, G3PC_SEAT_FRONT, sf) == 0);
    clip_end(pm, sh, re);
    g3p_root_at(pm, sh, 0.0f, G3P_HOLD, r0);
    g3pc_anchor(sd, re, a);
    d = sqrtf((a[0] + r0[0] - sf[0]) * (a[0] + r0[0] - sf[0]) + (a[1] + r0[1] - sf[1]) * (a[1] + r0[1] - sf[1]) +
              (a[2] + r0[2] - sf[2]) * (a[2] + r0[2] - sf[2]));
    printf("shuffle: A+first root (%.3f %.3f %.3f), front seat (%.3f %.3f %.3f), distance %.3f\n",
           a[0] + r0[0], a[1] + r0[1], a[2] + r0[2], sf[0], sf[1], sf[2], d);
    CHECK(d < 0.3f);
}

int main(int argc, char **argv)
{
    test_door_map();
    test_door_map_marker();
    test_seat_of_door();
    test_flip();
    test_clip_names();
    if (argc > 1) test_seat_pos(argv[1]); else { printf("FAIL no fixture folder\n"); failures++; }
    test_seat_missing();
    test_door_swing();
    test_door_ease();
    test_door_phase();
    test_anchor();
    test_key_scale();
    test_seated_key();
    test_passenger_seats();
    if (argc > 3 && has_index(argv[2]) && has_index(argv[3])) {
        static g3p_cache_t pc;
        static g3c_cache_t cc;
        char why[256];
        if (g3p_open(&pc, argv[2], why, sizeof why)) { printf("FAIL peds cache: %s\n", why); failures++; }
        else if (g3c_open(&cc, argv[3], why, sizeof why)) { printf("FAIL cars cache: %s\n", why); failures++; g3p_close(&pc); }
        else {
            test_real_clips_present(&pc);
            test_real_anchor_sides(&pc, &cc);
            test_real_close_outside(&pc);
            test_real_shuffle_spans(&pc, &cc);
            g3c_close(&cc);
            g3p_close(&pc);
        }
    } else printf("skip: no real peds and cars caches\n");
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("gta2_peds3d_car: ok\n");
    return 0;
}
