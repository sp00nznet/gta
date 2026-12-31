/* gta2_view3d_cam.c: the chase camera of GTA2 in 3D. See the header for the frames and units. */
#include <math.h>
#include <string.h>
#include "gta2_view3d_cam.h"

#define PI_F 3.14159265358979323846f
#define FOOT_BACK 4.0f
#define FOOT_UP 1.5f
#define CAR_BACK0 5.0f
#define CAR_BACK1 7.0f
#define CAR_UP 2.0f
#define CAR_MAX_SPEED 10.0f      /* blocks per second at which the car distance tops out */
#define LOOK_AHEAD 1.0f
#define TAU_POS 0.15
#define TAU_YAW 0.2
#define SNAP_DIST 3.0f
#define MARCH_STEP 0.1f
#define MARCH_MARGIN 0.2f
#define PIVOT_UP 1.0f            /* head height: the collision ray starts here, and the eye stays at least this high */
#define NEAR_Z 0.05f
#define FAR_Z 200.0f
#define CAM3_PIVOT_FOOT 0.4f
#define CAM3_PIVOT_CAR PIVOT_UP
#define CAM3_PITCH0 (15.0f * PI_F / 180.0f)
#define CAM3_PITCH_MAX (60.0f * PI_F / 180.0f)
#define CAM3_HOLD 1.5f           /* seconds of no turn input before the car's view springs back */
#define CAM3_BACK 0.5f           /* seconds the spring-back takes */
static const float CAM3_FOOT[3] = { 1.2f, 2.0f, 4.0f };
static const float CAM3_CAR[3] = { 3.0f, -1.0f, 9.0f };   /* -1: today's 5..7 by speed */

/* The place the camera settles at for yaw, before collision. */
static void settled(const v3d_target_t *t, float yaw, float eye[3], float look[3]) {
    float back = FOOT_BACK, up = FOOT_UP;
    if (t->in_car) {
        float k = t->speed / CAR_MAX_SPEED;
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        back = CAR_BACK0 + (CAR_BACK1 - CAR_BACK0) * k;
        up = CAR_UP;
    }
    float fx = sinf(yaw), fy = -cosf(yaw);
    eye[0] = t->x - fx * back; eye[1] = t->y - fy * back; eye[2] = t->z + up;
    look[0] = t->x + fx * LOOK_AHEAD; look[1] = t->y + fy * LOOK_AHEAD; look[2] = t->z;
}

/* The pivot the boom turns on: at head height over the target, or the
 * target itself where that is inside the map (a low ceiling). */
static void pivot_of(const v3d_target_t *t, v3d_solid_fn solid, void *ctx, float up, float p[3]) {
    p[0] = t->x; p[1] = t->y; p[2] = t->z + up;
    if (solid && solid(ctx, p[0], p[1], p[2])) p[2] = t->z;
}

/* March from the pivot to the eye in steps; stop short of the first solid
 * sample. Returns the fraction of the boom left (1: nothing in the way). The
 * eye is never put under the pivot: with a wall right behind, the boom
 * shortens to the pivot and the eye stays at head height, over the target
 * (Task 5's half picture came from a ray cast from the feet, which brought
 * the eye down to them and the view level). */
static float collide(const float p[3], float eye[3], v3d_solid_fn solid, void *ctx) {
    if (eye[2] < p[2]) eye[2] = p[2];
    if (!solid) return 1;
    float d[3] = { eye[0] - p[0], eye[1] - p[1], eye[2] - p[2] };
    float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len <= 0) return 1;
    int n = (int)(len / MARCH_STEP);
    for (int i = 1; i <= n + 1; i++) {
        float s = i * MARCH_STEP;
        if (s > len) s = len;
        if (solid(ctx, p[0] + d[0] * s / len, p[1] + d[1] * s / len, p[2] + d[2] * s / len)) {
            s = i * MARCH_STEP - MARCH_MARGIN;
            if (s < 0) s = 0;
            for (int k = 0; k < 3; k++) eye[k] = p[k] + d[k] * s / len;
            return s / len;
        }
        if (s >= len) break;
    }
    return 1;
}

int v3d_cam_update(v3d_cam_t *c, const v3d_target_t *t, double dt_s, v3d_solid_fn solid, void *ctx) {
    float dx = t->x - c->tgt[0], dy = t->y - c->tgt[1], dz = t->z - c->tgt[2];
    int snap = !c->have || sqrtf(dx * dx + dy * dy + dz * dz) >= SNAP_DIST;
    float yaw, eye[3], look[3];
    if (!snap && !(dt_s > 0)) {
        /* The game time stands (paused, the quit prompt): the camera holds
         * where it is, easing or not; only the collision runs, should the map
         * have closed in. A jump (a respawn) still snaps, above. */
        float piv[3];
        pivot_of(t, solid, ctx, PIVOT_UP, piv);
        collide(piv, c->eye, solid, ctx);
        c->tgt[0] = t->x; c->tgt[1] = t->y; c->tgt[2] = t->z;
        return 0;
    }
    if (snap) {
        yaw = t->heading;
    } else {
        float d = remainderf(t->heading - c->yaw, 2 * PI_F);
        yaw = c->yaw + d * (float)(1.0 - exp(-dt_s / TAU_YAW));
    }
    float piv[3];
    pivot_of(t, solid, ctx, PIVOT_UP, piv);
    settled(t, yaw, eye, look);
    /* A shortened boom looks down at the target rather than ahead of it: at
     * the pivot itself the eye is over the target, looking at its feet. */
    float k = collide(piv, eye, solid, ctx);
    const float tp[3] = { t->x, t->y, t->z };
    for (int i = 0; i < 3; i++) look[i] = tp[i] + (look[i] - tp[i]) * k;
    if (snap) {
        memcpy(c->eye, eye, sizeof eye); memcpy(c->look, look, sizeof look);
    } else {
        float a = (float)(1.0 - exp(-dt_s / TAU_POS));
        for (int i = 0; i < 3; i++) {
            c->eye[i] += (eye[i] - c->eye[i]) * a;
            c->look[i] += (look[i] - c->look[i]) * a;
        }
    }
    collide(piv, c->eye, solid, ctx);   /* the ray from the pivot to the shown eye stays clear */
    c->yaw = yaw;
    c->tgt[0] = t->x; c->tgt[1] = t->y; c->tgt[2] = t->z;
    c->have = 1;
    return snap;
}

/* GTA III's camera. */
static float car_back(const v3d_target_t *t) {
    float k = t->speed / CAR_MAX_SPEED;
    k = k < 0 ? 0 : k > 1 ? 1 : k;
    return CAR_BACK0 + (CAR_BACK1 - CAR_BACK0) * k;
}

int v3d_cam_update_gta3(v3d_cam_t *c, const v3d_target_t *t, const v3d_cam_in_t *in, double dt_s, v3d_solid_fn solid, void *ctx) {
    float dx = t->x - c->tgt[0], dy = t->y - c->tgt[1], dz = t->z - c->tgt[2];
    int snap = !c->have || sqrtf(dx * dx + dy * dy + dz * dz) >= SNAP_DIST;
    int idx = in->dist < 0 ? 0 : in->dist > 2 ? 2 : in->dist;
    int look = in->look;
    if (!t->in_car && look != V3D_LOOK_BEHIND) look = V3D_LOOK_NONE;
    if (!c->gta3) {
        c->base = c->yaw; c->tether[0] = c->eye[0]; c->tether[1] = c->eye[1];
        c->pitch = CAM3_PITCH0; c->orbit = c->orbit0 = c->idle = 0;
        c->lookmode = look; c->gta3 = 1;
    }
    float piv[3];
    pivot_of(t, solid, ctx, t->in_car ? CAM3_PIVOT_CAR : CAM3_PIVOT_FOOT, piv);
    if (!snap && !(dt_s > 0)) {
        collide(piv, c->eye, solid, ctx);
        c->tgt[0] = t->x; c->tgt[1] = t->y; c->tgt[2] = t->z;
        return 0;
    }
    int place = snap || look != c->lookmode;
    c->pitch += in->d_pitch;
    c->pitch = c->pitch < 0 ? 0 : c->pitch > CAM3_PITCH_MAX ? CAM3_PITCH_MAX : c->pitch;
    float rise = tanf(c->pitch), vy, eye[3], lk[3];
    if (!t->in_car) {
        float D = CAM3_FOOT[idx], h;
        float ex = t->x - c->tether[0], ey = t->y - c->tether[1];
        if (snap) h = t->heading;
        else if (sqrtf(ex * ex + ey * ey) < 1e-4f) h = c->base;
        else h = atan2f(ex, -ey);
        if (in->set_yaw) { h = in->yaw; place = 1; }
        if (in->centre) { h = t->heading; place = 1; }
        if (!snap) h += in->d_yaw;
        c->base = h;
        c->tether[0] = t->x - sinf(h) * D; c->tether[1] = t->y + cosf(h) * D;
        float sgn = look == V3D_LOOK_BEHIND ? -1.0f : 1.0f;
        eye[0] = t->x - sgn * sinf(h) * D; eye[1] = t->y + sgn * cosf(h) * D; eye[2] = piv[2] + D * rise;
        vy = look == V3D_LOOK_BEHIND ? h + PI_F : h;
        memcpy(lk, piv, sizeof lk);
    } else {
        float D = CAM3_CAR[idx] < 0 ? car_back(t) : CAM3_CAR[idx];
        if (snap) c->base = t->heading;
        else c->base += remainderf(t->heading - c->base, 2 * PI_F) * (float)(1.0 - exp(-dt_s / TAU_YAW));
        if (snap) c->orbit = c->orbit0 = c->idle = 0;
        else {
            float prev = c->idle;
            if (in->d_yaw != 0) { c->orbit += in->d_yaw; c->idle = 0; }
            else c->idle += (float)dt_s;
            if (c->idle > CAM3_HOLD) {
                if (prev <= CAM3_HOLD) c->orbit0 = c->orbit;
                float f = 1 - (c->idle - CAM3_HOLD) / CAM3_BACK;
                c->orbit = c->orbit0 * (f < 0 ? 0 : f);
            }
        }
        if (in->centre) { c->orbit = c->orbit0 = 0; place = 1; }
        static const float off[4] = { 0, -PI_F / 2, PI_F / 2, PI_F };
        vy = c->base + c->orbit + off[look & 3];
        float fx = sinf(vy), fy = -cosf(vy);
        eye[0] = t->x - fx * D; eye[1] = t->y - fy * D; eye[2] = piv[2] + D * rise;
        lk[0] = t->x + fx * LOOK_AHEAD; lk[1] = t->y + fy * LOOK_AHEAD; lk[2] = t->z;
        c->tether[0] = eye[0]; c->tether[1] = eye[1];   /* the rope's eye, should the player step out */
    }
    float k = collide(piv, eye, solid, ctx);
    if (t->in_car) {
        const float tp[3] = { t->x, t->y, t->z };
        for (int i = 0; i < 3; i++) lk[i] = tp[i] + (lk[i] - tp[i]) * k;
    } else {
        lk[2] = t->z + (piv[2] - t->z) * k;   /* a shortened boom looks down at the target, as today's */
    }
    if (place) {
        memcpy(c->eye, eye, sizeof eye); memcpy(c->look, lk, sizeof lk);
    } else {
        float a = (float)(1.0 - exp(-dt_s / TAU_POS));
        for (int i = 0; i < 3; i++) { c->eye[i] += (eye[i] - c->eye[i]) * a; c->look[i] += (lk[i] - c->look[i]) * a; }
    }
    float k2 = collide(piv, c->eye, solid, ctx);
    float hx = c->look[0] - c->eye[0], hy = c->look[1] - c->eye[1];
    /* The view's yaw, which the controls translator walks by: vy, the boom's own direction, on foot and whenever
     * a wall shortens the boom (k, k2 under a quarter). There the smoothed look can lag behind a target the
     * collision pulled the eye up to, and c->look - c->eye then points backwards: a yaw read off it flipped by
     * 180 degrees and spun the walking. In a car, past those, the shown direction as before. */
    c->yaw = (!t->in_car || k < 0.25f || k2 < 0.25f || hx * hx + hy * hy <= 0.25f) ? vy : atan2f(hx, -hy);
    c->lookmode = look;
    c->tgt[0] = t->x; c->tgt[1] = t->y; c->tgt[2] = t->z;
    c->have = 1;
    return snap;
}

void v3d_cam_matrices(const v3d_cam_t *c, float aspect, float fovy_deg, float view[16], float proj[16]) {
    float f[3], r[3], u[3], l;
    for (int i = 0; i < 3; i++) f[i] = c->look[i] - c->eye[i];
    l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (l < 1e-6f) { f[0] = sinf(c->yaw); f[1] = -cosf(c->yaw); f[2] = 0; l = 1; }
    for (int i = 0; i < 3; i++) f[i] /= l;
    /* right = up x f with the plain component formulas: for a camera facing north (0,-1,0) that is
     * east (+x), so the picture is not mirrored although the world is left-handed. */
    r[0] = 0 * f[2] - 1 * f[1]; r[1] = 1 * f[0] - 0 * f[2]; r[2] = 0;
    l = sqrtf(r[0] * r[0] + r[1] * r[1]);
    if (l < 1e-6f) { r[0] = cosf(c->yaw); r[1] = sinf(c->yaw); l = 1; }   /* looking straight up or down */
    r[0] /= l; r[1] /= l;
    u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
    const float *rows[3] = { r, u, f };
    memset(view, 0, 16 * sizeof(float));
    for (int row = 0; row < 3; row++) {
        for (int k = 0; k < 3; k++) view[k * 4 + row] = rows[row][k];
        view[12 + row] = -(rows[row][0] * c->eye[0] + rows[row][1] * c->eye[1] + rows[row][2] * c->eye[2]);
    }
    view[15] = 1;
    float t = 1.0f / tanf(fovy_deg * (PI_F / 180.0f) * 0.5f);
    memset(proj, 0, 16 * sizeof(float));
    proj[0] = t / aspect; proj[5] = t;
    proj[10] = FAR_Z / (FAR_Z - NEAR_Z); proj[11] = 1;
    proj[14] = -FAR_Z * NEAR_Z / (FAR_Z - NEAR_Z);
}

/* The game's Ang16 a faces (sin a, +cos a), y south: 0 south, 360 east, 720
 * north, 1080 west. Its tables are sin and cos of i * 2pi/1440 (0x5D3938
 * built at 0x0040F390, 0x5D6718 at 0x0040E6B0, the constants pi and 1/720 at
 * 0x56E7C0 and 0x56E7D8), read by sub_0040F500 and sub_0040F520, and its
 * polar step sub_0041E210 makes (r sin a, r cos a) (x at +0, y at +4). The
 * heading here faces (sin h, -cos h), so h = pi - a: the same direction, and
 * a turn to the right (Ang16 down) turns h up, clockwise. */
float v3d_heading_of_ang16(uint16_t a) {
    return (float)((720 + 1440 - a % 1440) % 1440) * (2.0f * PI_F / 1440.0f);
}

uint16_t v3d_ang16_of_heading(float h) {
    long r = lround((double)h * 1440.0 / (2.0 * 3.14159265358979323846));
    long a = (720 - r) % 1440;
    return (uint16_t)(a < 0 ? a + 1440 : a);
}
