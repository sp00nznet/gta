/* The fall, death and get-up rules of GTA III people in GTA2's 3D view. See gta2_peds3d_fall.h. */
#include "gta2_peds3d_fall.h"

#include <math.h>
#include <stddef.h>

const char *const g3pf_fwd_cand[] = { "KO_shot_front", "KO_shot_stom", "KD_back", "FALL_collapse" };
const int g3pf_fwd_ncand = (int)(sizeof g3pf_fwd_cand / sizeof g3pf_fwd_cand[0]);
const char *const g3pf_back_cand[] = { "KO_shot_front", "KO_shot_stom", "KD_front", "KO_skid_back" };
const int g3pf_back_ncand = (int)(sizeof g3pf_back_cand / sizeof g3pf_back_cand[0]);

const char *g3pf_role_clip(int role)
{
    switch (role) {
    case G3PF_KNOCK: return "KD_front";
    case G3PF_DIVE: return "EV_dive";
    case G3PF_COWER: return "handsCOWER";
    case G3PF_GETUP: return "Getup";
    case G3PF_GETUP_FRONT: return "Getup_front";
    default: return NULL;
    }
}

static int bone_index(const g3p_model_t *m, const char *name)
{
    uint32_t i;
    for (i = 0; i < m->nbones && i < G3P_MAX_BONES; i++) {
        const char *a = m->bones[i].name, *b = name;
        while (*a && *b && ((*a | 0x20) == (*b | 0x20))) a++, b++;
        if (!*a && !*b) return (int)i;
    }
    return -1;
}

int g3pf_end_facing(const g3p_model_t *m, const g3p_anim_t *stand, const g3p_anim_t *a)
{
    g3p_locals_t l;
    float ws[G3P_MAX_BONES][12], we[G3P_MAX_BONES][12], d[3], z;
    int b;
    if (!m || !stand || !a || m->nbones == 0) return 0;
    b = bone_index(m, "Smid");
    if (b < 0) b = 0;
    g3p_locals(m, stand, 0.0f, G3P_HOLD, &l);
    g3p_locals_pose(m, &l, G3P_ROOT_DROP_XY, NULL, ws);
    g3p_locals(m, a, a->duration, G3P_HOLD, &l);
    g3p_locals_pose(m, &l, G3P_ROOT_DROP_XY, NULL, we);
    /* R_stand^T * (0,1,0) is the second row of R_stand */
    d[0] = ws[b][4], d[1] = ws[b][5], d[2] = ws[b][6];
    z = we[b][8] * d[0] + we[b][9] * d[1] + we[b][10] * d[2];
    return z > 0.5f ? 1 : z < -0.5f ? -1 : 0;
}

const g3p_anim_t *g3pf_pick(const g3p_model_t *m, const g3p_anim_t *stand, int want, const g3p_anim_t *const cand[],
                            int n)
{
    int i;
    if (want != 1 && want != -1) return NULL;
    for (i = 0; i < n; i++)
        if (cand[i] && g3pf_end_facing(m, stand, cand[i]) == want) return cand[i];
    return NULL;
}

static float clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

static void put(g3pf_out_t *o, int role, float phase, int mode)
{
    o->role = role, o->phase = phase, o->mode = mode;
}

int g3pf_action(const g3pf_in_t *in, g3pf_out_t *out)
{
    float u, fall;
    int st;
    if (!in || !out) return G3PF_NOT_MINE;
    st = in->st;
    u = in->per > 0 ? clamp01((float)in->tk / (float)in->per) : 0.0f;
    fall = clamp01((float)in->tk / (float)G3PF_FALL_TICKS);
    put(out, -1, 0.0f, G3P_HOLD);
    switch (st) {
    case 8:
        put(out, G3PF_KNOCK, clamp01(((float)in->f + u) / 4.0f), G3P_HOLD);
        return G3PF_DRAW;
    case 12:
        if ((in->flags & 0x1000000u) || in->psub == 26) {
            put(out, G3PF_COWER, -1.0f, G3P_LOOP);
        } else {
            int f = in->psub == 15 ? 0 : in->f;     /* a run-over starts the dive from its first frame */
            put(out, G3PF_DIVE, clamp01(((float)f + u) / 9.0f), G3P_HOLD);
        }
        return G3PF_DRAW;
    case 15:
        put(out, G3PF_FWD, fall, G3P_HOLD);
        return G3PF_DRAW;
    case 16:
        put(out, G3PF_BACK, fall, G3P_HOLD);
        return G3PF_DRAW;
    case 10: case 13: case 14: case 19: case 20: case 21: {
        int def = st == 10 ? G3PF_KNOCK : (st == 14 || st == 20) ? G3PF_BACK : G3PF_FWD;
        if (in->prev_done && in->prev_role >= 0 && in->prev_role < G3PF_ROLES)
            put(out, in->prev_role, 1.0f, G3P_HOLD);
        else if (in->slot_new)
            put(out, def, 1.0f, G3P_HOLD);
        else
            put(out, def, fall, G3P_HOLD);
        return G3PF_DRAW;
    }
    case 11: case 17: case 18:
        return G3PF_HOLD_LAST;
    default:
        return (st >= 22 || st < 0) ? G3PF_HOLD_LAST : G3PF_NOT_MINE;
    }
}

int g3pf_dead(int pst, int hp) { return pst == 9 && hp == 0; }

int g3pf_getup_role(int facing) { return facing < 0 ? G3PF_GETUP_FRONT : G3PF_GETUP; }

int g3pf_lying(int st) { return st == 10 || st == 13 || st == 14 || st == 19 || st == 20 || st == 21; }

/* user[1]: bits 0..3 the role + 1 (0: none), bit 4 done, bit 5 lay, bits 6..7 the facing + 1 */
uint32_t g3pf_mem_pack(const g3pf_mem_t *m)
{
    int f;
    if (!m || m->role < 0 || m->role >= G3PF_ROLES) return 0;
    f = m->facing < 0 ? 0 : m->facing > 0 ? 2 : 1;
    return (uint32_t)(m->role + 1) | (m->done ? 0x10u : 0u) | (m->lay ? 0x20u : 0u) | (uint32_t)f << 6;
}

g3pf_mem_t g3pf_mem_unpack(uint32_t u)
{
    g3pf_mem_t m = { -1, 0, 0, 0 };
    int r = (int)(u & 0xFu) - 1;
    if (r < 0 || r >= G3PF_ROLES) return m;
    m.role = r, m.done = (u & 0x10u) != 0, m.lay = (u & 0x20u) != 0, m.facing = (int)(u >> 6 & 3u) - 1;
    return m;
}

static int upright_role(int role) { return role == G3PF_COWER || role == G3PF_GETUP || role == G3PF_GETUP_FRONT; }

g3pf_mem_t g3pf_mem_after(int st, const g3pf_out_t *out, int facing)
{
    g3pf_mem_t m = { -1, 0, 0, 0 };
    if (!out || out->role < 0 || out->role >= G3PF_ROLES) return m;
    m.role = out->role;
    m.done = out->mode == G3P_HOLD && out->phase >= 0.99f;
    m.lay = !upright_role(out->role) && (g3pf_lying(st) || m.done);
    m.facing = facing < 0 ? -1 : facing > 0 ? 1 : 0;
    return m;
}

int g3pf_getup_next(const g3pf_mem_t *mem, int same, float age)
{
    if (!mem || !same || mem->role < 0 || mem->role >= G3PF_ROLES) return G3PF_UP_NONE;
    if (mem->role == G3PF_GETUP || mem->role == G3PF_GETUP_FRONT) return age < G3PF_GETUP_S ? G3PF_UP_GOING : G3PF_UP_NONE;
    return mem->lay ? G3PF_UP_START : G3PF_UP_NONE;
}

void g3pf_in_prev(g3pf_in_t *in, const g3pf_mem_t *mem, int same, int jacked)
{
    if (!in) return;
    int on_ground = mem && same && mem->lay;        /* a get-up or the cowering ended upright: nothing to lie at */
    in->prev_role = on_ground ? mem->role : -1;
    in->prev_done = on_ground && mem->done;
    if (jacked && g3pf_lying(in->st)) in->prev_role = G3PF_KNOCK, in->prev_done = 1;
}
