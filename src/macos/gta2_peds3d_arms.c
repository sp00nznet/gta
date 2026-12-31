/* GTA III people for GTA2's 3D view, combat: see gta2_peds3d_arms.h. */
#include "gta2_peds3d_arms.h"

#include <math.h>
#include <string.h>
#include <strings.h>

static const char punch_up[] = "FIGHTppunch", punch_base[] = "FIGHTpunch";   /* moving; standing */

static const char *const set_clips[G3PA_SETS][G3P_CLIPS] = {
    /* GROUP */   { NULL, NULL, NULL, NULL },
    /* 1ARMED */  { "idle_armed", NULL, "run_1armed", NULL },
    /* ARMED */   { "idle_armed", NULL, "run_armed", NULL },
    /* ROCKET */  { "idle_rocket", "walk_rocket", "run_rocket", NULL },
};

const char *g3pa_set_clip(int set, int clip)
{
    if (set < 0 || set >= G3PA_SETS || clip < 0 || clip >= G3P_CLIPS) return NULL;
    return set_clips[set][clip];
}

static const g3pa_weapon_t weapons[] = {
    {  0, "colt45",  "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    {  1, "uzi",     "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    {  2, "rocket",  "WEAPON_sniper",    G3PA_SET_ROCKET, 0 },
    {  3, "colt45",  "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    {  4, "molotov", "WEAPON_throw",     G3PA_SET_GROUP,  1 },
    {  5, "grenade", "WEAPON_throw",     G3PA_SET_GROUP,  1 },
    {  6, "shotgun", "WEAPON_pump",      G3PA_SET_ARMED,  0 },
    {  7, "bat",     "WEAPON_bat_h",     G3PA_SET_GROUP,  0 },
    {  8, "flame",   "WEAPON_pump",      G3PA_SET_ARMED,  0 },
    {  9, "uzi",     "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
    { 10, "colt45",  "WEAPON_hgun_body", G3PA_SET_1ARMED, 0 },
};

const g3pa_weapon_t *g3pa_weapon(int type)
{
    return type >= 0 && type < (int)(sizeof weapons / sizeof weapons[0]) ? &weapons[type] : NULL;
}

static void empty(g3pa_out_t *o)
{
    memset(o, 0, sizeof *o);
    o->base_phase = o->up_phase = -1.0f;
    o->set = G3PA_SET_GROUP;
    o->reason = G3PA_OK;
}

int g3pa_action(const g3pa_in_t *in, g3pa_out_t *out)
{
    const g3pa_weapon_t *w = g3pa_weapon(in->weapon);
    empty(out);
    if (in->st == 4) {
        int per = in->per > 0 ? in->per : 3;
        float k = (float)in->tk / (float)per, p;
        if (!(k > 0.0f)) k = 0.0f;
        if (k > 1.0f) k = 1.0f;
        p = ((float)in->f + k) / 8.0f;
        if (w && w->thrown) {
            out->upper = w->upper;
            out->up_phase = p;
            out->model = w->model;
        } else if (in->moving != G3P_IDLE) {
            out->upper = punch_up;
            out->up_phase = p;
        } else {
            out->base = punch_base;
            out->base_phase = p;
        }
        return G3PA_DRAW;
    }
    if (in->st == 3 || ((in->st == 0 || in->st == 1 || in->st == 2) && (in->flags & 0x800u))) {
        if (in->weapon == -1) return G3PA_NOT_MINE;
        if (!w) {
            out->reason = G3PA_UNKNOWN_TYPE;
            return G3PA_NOT_MINE;
        }
        out->model = w->model;
        if (!w->thrown) {
            out->set = w->set;
            out->upper = w->upper;      /* looped: up_phase stays -1 */
        }
        return G3PA_DRAW;
    }
    return G3PA_NOT_MINE;
}

int g3pa_hand_matrix(const g3p_model_t *m, const float world[G3P_MAX_BONES][12], float out[12])
{
    uint32_t b, i;
    if (!m || !world || !out) return -1;
    for (b = 0; b < m->nbones && b < G3P_MAX_BONES; b++)
        if (!strcasecmp(m->bones[b].name, "SRhand")) break;
    if (b >= m->nbones || b >= G3P_MAX_BONES) return -1;
    for (i = 0; i < m->nparts; i++)
        if (m->parts[i].bone == (int32_t)b) {
            g3p_rigid_matrix(world[b], m->parts[i].m, out);
            return 0;
        }
    memcpy(out, world[b], 12 * sizeof(float));
    return 0;
}

/* name joins names[0..*n) unless it is there already or they are full. */
static void name_once(const char *names[], int max, int *n, const char *name)
{
    int k;
    if (!name) return;
    for (k = 0; k < *n; k++)
        if (!strcmp(names[k], name)) return;
    if (*n < max) names[(*n)++] = name;
}

int g3pa_clip_names(const char *names[], int max)
{
    int n = 0, t, set, c;
    const g3pa_weapon_t *w;
    if (!names || max <= 0) return 0;
    if (max > G3PA_MAX_CLIPS) max = G3PA_MAX_CLIPS;
    for (t = 0; (w = g3pa_weapon(t)) != NULL; t++) name_once(names, max, &n, w->upper);
    name_once(names, max, &n, punch_up);
    name_once(names, max, &n, punch_base);
    for (set = 0; set < G3PA_SETS; set++)
        for (c = 0; c < G3P_CLIPS; c++) name_once(names, max, &n, set_clips[set][c]);
    return n;
}

int g3pa_is_upper(const char *name)
{
    const g3pa_weapon_t *w;
    int t;
    if (!name) return 0;
    if (!strcmp(name, punch_up)) return 1;
    for (t = 0; (w = g3pa_weapon(t)) != NULL; t++)
        if (w->upper && !strcmp(name, w->upper)) return 1;
    return 0;
}

uint32_t g3pa_upper_mask(const g3p_model_t *m, const g3p_anim_t *a)
{
    if (!m || !a) return 0;
    return g3p_anim_mask(m, a) & g3p_subtree_mask(m, "Smid");
}

uint32_t g3pa_key(const g3p_act_t *act, int set)
{
    static const g3p_act_t none;
    uint32_t key;
    if (!act) act = &none;
    if (set < 0 || set >= G3PA_SETS) set = G3PA_SET_GROUP;
    if (!act->a && !act->up && set == G3PA_SET_GROUP) return G3P_ACT_LOCO;
    key = g3p_act_key(act) ^ ((uint32_t)(set + 1) * 0x9E3779B1u);
    return key == 0 || key == G3P_ACT_LOCO ? 2u : key;
}

int g3pa_set_note(uint32_t *mem, int set)
{
    int was;
    if (!mem) return -1;
    if (set < 0 || set >= G3PA_SETS) set = G3PA_SET_GROUP;
    was = *mem >= 1u && *mem <= (uint32_t)G3PA_SETS ? (int)*mem - 1 : G3PA_SET_GROUP;
    *mem = (uint32_t)set + 1u;
    return was != set ? was : -1;
}

void g3pa_set_carry(g3p_slot_t *s, const float from_dur[G3P_CLIPS], const float to_dur[G3P_CLIPS])
{
    if (!s || !from_dur || !to_dur || s->clip < 0 || s->clip >= G3P_CLIPS) return;
    if (from_dur[s->clip] > 0.0f && to_dur[s->clip] > 0.0f && isfinite(s->t)) {
        float f = fmodf(s->t / from_dur[s->clip], 1.0f);
        if (f < 0.0f) f += 1.0f;
        s->t = f * to_dur[s->clip];
    }
    s->prev_clip = s->prev2_clip = -1;
    s->blend = 0.0f;
    s->prev2_mix = 0.0f;
}

int g3pa_weapon_reason(int cache_state, int have_model, int have_hand)
{
    if (cache_state == 0) return G3PA_W_NO_CACHE;
    if (cache_state < 0) return G3PA_W_OLD_CACHE;
    if (!have_model) return G3PA_W_NO_MODEL;
    if (!have_hand) return G3PA_W_NO_HAND;
    return G3PA_W_DRAWN;
}
