/* The corona queue and brightness rule (gta2_view3d_corona.c). Silent unless something fails. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "gta2_view3d_corona.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-6f)

static v3d_corona_t mk(float x, float intensity) {
    v3d_corona_t c = { { x, 2, 3 }, 0.5f, { 1, 0.5f, 0.25f }, intensity };
    return c;
}

static void test_push_and_clear(v3d_corona_queue_t *q) {
    v3d_corona_clear(q);
    v3d_corona_t a = mk(1, 0.8f), b = mk(2, 1);
    CHECK(v3d_corona_push(q, 0, &a) == 0);
    CHECK(v3d_corona_push(q, 0, &b) == 0);
    CHECK(v3d_corona_push(q, 3, &b) == 0);
    CHECK(q->n[0] == 2 && q->n[3] == 1 && q->n[1] == 0 && q->lost == 0);
    CHECK(q->c[0][0].pos[0] == 1 && q->c[0][1].pos[0] == 2 && q->c[3][0].pos[0] == 2);
    CHECK(NEAR(q->c[0][0].intensity, 0.8f) && NEAR(q->c[0][0].rgb[1], 0.5f) && NEAR(q->c[0][0].size, 0.5f));
    v3d_corona_clear(q);
    CHECK(q->n[0] == 0 && q->n[3] == 0 && q->lost == 0);
}

static void test_queue_full(v3d_corona_queue_t *q) {
    v3d_corona_clear(q);
    v3d_corona_t c = mk(1, 1);
    int bad = 0;
    for (int i = 0; i < V3D_CORONA_MAX + 3; i++) bad += v3d_corona_push(q, 2, &c) == -1;
    CHECK(bad == 3 && q->lost == 3 && q->n[2] == V3D_CORONA_MAX);
    CHECK(v3d_corona_push(q, 1, &c) == 0 && q->n[1] == 1);   /* another slot is not full */
}

static void test_bad_slot(v3d_corona_queue_t *q) {
    v3d_corona_clear(q);
    v3d_corona_t c = mk(1, 1);
    CHECK(v3d_corona_push(q, -1, &c) == -1);
    CHECK(v3d_corona_push(q, V3D_CORONA_TEX, &c) == -1);
    CHECK(q->lost == 2);
    for (int s = 0; s < V3D_CORONA_TEX; s++) CHECK(q->n[s] == 0);
}

static void test_zero_intensity(v3d_corona_queue_t *q) {
    v3d_corona_clear(q);
    v3d_corona_t z = mk(1, 0), n = mk(1, -0.5f), nan = mk(1, NAN);
    CHECK(v3d_corona_push(q, 0, &z) == -1);
    CHECK(v3d_corona_push(q, 0, &n) == -1);
    CHECK(v3d_corona_push(q, 0, &nan) == -1);
    CHECK(q->n[0] == 0 && q->lost == 3);
}

static void test_bright_ambient(void) {
    CHECK(NEAR(v3d_corona_bright_ambient(1.0f), 0.3f));
    CHECK(NEAR(v3d_corona_bright_ambient(0.5f), 0.5f));
    CHECK(NEAR(v3d_corona_bright_ambient(0.0f), 1.0f));
    CHECK(NEAR(v3d_corona_bright_ambient(1.4f), 0.3f));
    CHECK(NEAR(v3d_corona_bright_ambient(-0.2f), 1.0f));
    CHECK(NEAR(v3d_corona_bright_ambient(NAN), 0.3f));
}

int main(void) {
    v3d_corona_queue_t *q = calloc(1, sizeof *q);        /* 3.5 MB: not the stack */
    if (!q) return 1;
    CHECK(sizeof(v3d_corona_t) == 32);
    test_push_and_clear(q);
    test_queue_full(q);
    test_bad_slot(q);
    test_zero_intensity(q);
    test_bright_ambient();
    free(q);
    return failures ? 1 : 0;
}
