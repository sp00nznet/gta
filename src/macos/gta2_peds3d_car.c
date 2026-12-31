/* GTA III people in cars: see gta2_peds3d_car.h. */
#include "gta2_peds3d_car.h"

#include <math.h>
#include <string.h>

static float clampf(float v, float lo, float hi)
{
    if (!(v >= lo)) return lo;      /* NaN too */
    return v > hi ? hi : v;
}

const char *g3pc_clip_name(int clip, int right)
{
    static const char *const names[G3PC_CLIPS][2] = {
        { "CAR_open_LHS", "CAR_open_RHS" },       { "CAR_getin_LHS", "CAR_getin_RHS" },
        { "CAR_pullout_LHS", "CAR_pullout_RHS" }, { "CAR_getout_LHS", "CAR_getout_RHS" },
        { "CAR_close_LHS", "CAR_close_RHS" },     { "car_jackedLHS", "car_jackedRHS" },
        { "CAR_sit", "CAR_sit" },                 { "CAR_sitp", "CAR_sitp" },
        { "CAR_shuffle_RHS", "CAR_shuffle_RHS" },
    };
    if (clip < 0 || clip >= G3PC_CLIPS) return NULL;
    return names[clip][right ? 1 : 0];
}

int g3pc_door_map(int n, const int8_t rx[], const int8_t ry[], int d)
{
    int x, rear = 0, i;
    if (d < 0 || d >= n) return -1;
    x = rx[d];
    if (x == 0 || x >= 48 || x <= -48) return -1;
    for (i = 0; i < n; i++)
        if (i != d && rx[i] != 0 && rx[i] < 48 && rx[i] > -48 && (rx[i] > 0) == (x > 0) && ry[i] > ry[d]) rear = 1;
    if (x > 0) return rear ? G3C_DOOR_LR : G3C_DOOR_LF;
    return rear ? G3C_DOOR_RR : G3C_DOOR_RF;
}

int g3pc_seat_of_door(int g3door)
{
    switch (g3door) {
    case G3C_DOOR_LF: return G3PC_SEAT_DRIVER;
    case G3C_DOOR_RF: return G3PC_SEAT_FRONT;
    case G3C_DOOR_LR: return G3PC_SEAT_BACK_L;
    case G3C_DOOR_RR: return G3PC_SEAT_BACK_R;
    default: return -1;
    }
}

int g3pc_seat_pos(const g3c_model_t *m, int seat, float out[3])
{
    const float *p;
    float sx = 1.0f;
    if (!m) return -1;
    switch (seat) {
    case G3PC_SEAT_DRIVER: sx = -1.0f; /* fall through */
    case G3PC_SEAT_FRONT: if (!m->has_frontseat) return -1; p = m->frontseat; break;
    case G3PC_SEAT_BACK_L: sx = -1.0f; /* fall through */
    case G3PC_SEAT_BACK_R: if (!m->has_backseat) return -1; p = m->backseat; break;
    default: return -1;
    }
    out[0] = sx * p[0]; out[1] = p[1]; out[2] = p[2];
    return 0;
}

int g3pc_flip_door(int g3door, int flip)
{
    if (g3door < G3C_DOOR_LF || g3door > G3C_DOOR_RR) return -1;
    return flip ? G3C_DOOR_RR - g3door : g3door;
}

int g3pc_flip_seat(int seat, int flip)
{
    if (seat < G3PC_SEAT_DRIVER || seat > G3PC_SEAT_BACK_R) return -1;
    return flip ? G3PC_SEAT_BACK_R - seat : seat;
}

int g3pc_side_of_seat(int seat)
{
    switch (seat) {
    case G3PC_SEAT_DRIVER: case G3PC_SEAT_BACK_L: return 0;
    case G3PC_SEAT_FRONT: case G3PC_SEAT_BACK_R: return 1;
    default: return -1;
    }
}

void g3pc_door_matrix(const float hinge[3], int g3door, float frac, float max_deg, float out[12])
{
    float sign, a, c, s;
    switch (g3door) {
    case G3C_DOOR_LF: case G3C_DOOR_LR: sign = -1.0f; break;
    case G3C_DOOR_RF: case G3C_DOOR_RR: sign = 1.0f; break;
    default: sign = 0.0f; break;
    }
    a = sign * clampf(frac, 0.0f, 1.0f) * max_deg * (3.14159265358979f / 180.0f);
    c = cosf(a); s = sinf(a);
    /* T(h) Rz T(-h): the rotation about z, and h - R h as the translation */
    out[0] = c;    out[1] = -s;   out[2] = 0.0f;  out[3] = hinge[0] - (c * hinge[0] - s * hinge[1]);
    out[4] = s;    out[5] = c;    out[6] = 0.0f;  out[7] = hinge[1] - (s * hinge[0] + c * hinge[1]);
    out[8] = 0.0f; out[9] = 0.0f; out[10] = 1.0f; out[11] = 0.0f;
}

float g3pc_door_ease(float shown, int frame, float dt)
{
    float target = (float)(frame < 0 ? 0 : frame > 4 ? 4 : frame) / 4.0f, step, v;
    if (!(shown >= 0.0f)) return target;
    step = G3PC_DOOR_RATE * clampf(dt, 0.0f, 0.1f);
    v = shown < target ? fminf(shown + step, target) : fmaxf(shown - step, target);
    return clampf(v, target - 0.25f, target + 0.25f);
}

int g3pc_door_phase(int st, int f, int tk, int per, int pulled, int *clip, float *phase)
{
    float u = per > 0 ? clampf((float)tk / (float)per, 0.0f, 1.0f) : 0.0f;
    int c; float p;
    if (st == 6) {
        if (f >= 9 && f <= 12) { c = G3PC_PULLOUT; p = ((float)(f - 9) + u) / 4.0f; }
        else if (f >= 0 && f <= 4 && !pulled) { c = G3PC_OPEN; p = ((float)f + u) / 5.0f; }
        else if (f >= 4 && f <= 8 && pulled) { c = G3PC_GETIN; p = ((float)(f - 4) + u) / 5.0f; }
        else if (f >= 5 && f <= 8 && !pulled) { c = G3PC_GETIN; p = ((float)(f - 5) + u) / 4.0f; }
        else return -1;
    } else if (st == 7) {
        if (f >= 0 && f <= 4) { c = G3PC_GETOUT; p = ((float)f + u) / 5.0f; }
        else if (f >= 5 && f <= 8) { c = G3PC_CLOSE; p = ((float)(f - 5) + u) / 4.0f; }
        else return -1;
    } else if (st == 9) {
        if (f >= 0 && f <= 4) { c = G3PC_OPEN; p = ((float)f + u) / 5.0f; }
        else if (f == 9) { c = G3PC_PULLOUT; p = 1.0f; }
        else return -1;
    } else return -1;
    *clip = c; *phase = p;
    return 0;
}

void g3pc_anchor(const float seat[3], const float root_end[3], float out[3])
{
    int i;
    for (i = 0; i < 3; i++) out[i] = seat[i] - root_end[i];
}

float g3pc_key_scale(float *cached, float now)
{
    if (*cached > 0.0f) return *cached;
    if (!isfinite(now) || !(now > 0.0f)) return 0.0f;
    *cached = now;
    return now;
}

uint32_t g3pc_seated_key(uint32_t ped, uint32_t ped_car, uint32_t car)
{
    return ped_car == car ? ped : car;
}

int g3pc_passenger_seats(const uint32_t ped[], const int pref[], int n, int has_back, int seat_out[])
{
    static const int order[3] = { G3PC_SEAT_FRONT, G3PC_SEAT_BACK_R, G3PC_SEAT_BACK_L };
    int used[G3PC_SEATS] = { 0 }, left = has_back ? 3 : 1, got = 0, i, k;
    for (i = 0; i < n; i++) seat_out[i] = -2;           /* -2: not seen yet */
    while (left > 0) {
        int best = -1, seat = -1;
        for (i = 0; i < n; i++)
            if (seat_out[i] == -2 && (best < 0 || ped[i] < ped[best])) best = i;
        if (best < 0) break;
        k = pref[best];
        if ((k == G3PC_SEAT_FRONT || (has_back && (k == G3PC_SEAT_BACK_L || k == G3PC_SEAT_BACK_R))) && !used[k]) seat = k;
        for (k = 0; seat < 0 && k < 3; k++)
            if ((order[k] == G3PC_SEAT_FRONT || has_back) && !used[order[k]]) seat = order[k];
        used[seat] = 1; seat_out[best] = seat; left--; got++;
    }
    for (i = 0; i < n; i++) if (seat_out[i] == -2) seat_out[i] = -1;
    return got;
}
