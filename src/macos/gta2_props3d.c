/* GTA III street props for GTA2's 3D view: props cache loader, table,
 * placement and object pose. See gta2_props3d.h; the cache format is
 * documented in tools/gta3_xbox/cache.py (g3props), whose read_prop and
 * read_props_index this mirrors check for check (and a few more: finite
 * floats, a whole atomic). All fields are little-endian and unpadded, so
 * they are read with memcpy (the host is little-endian ARM64). */
#include "gta2_props3d.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gta2_view3d_peds.h"       /* V3D_PED_BLOCKS_PER_UNIT */

static void fail(char *why, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void fail(char *why, size_t n, const char *fmt, ...)
{
    va_list ap;
    if (!why || !n) return;
    va_start(ap, fmt);
    vsnprintf(why, n, fmt, ap);
    va_end(ap);
}

/* ---- reading a file whole ------------------------------------------------ */

typedef struct {
    const uint8_t *d;
    size_t len, at;
    const char *name;
} rd_t;

static int read_whole(const char *dir, const char *file, uint8_t **buf, size_t *len, char *why, size_t wn)
{
    char path[4096];
    FILE *f;
    long sz;
    uint8_t *b;
    if (snprintf(path, sizeof path, "%s/%s", dir, file) >= (int)sizeof path) {
        fail(why, wn, "%s: path too long", file);
        return -1;
    }
    f = fopen(path, "rb");
    if (!f) {
        fail(why, wn, "%s: cannot open (%s)", file, strerror(errno));
        return -1;
    }
    if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        fail(why, wn, "%s: cannot size it", file);
        fclose(f);
        return -1;
    }
    b = malloc((size_t)sz ? (size_t)sz : 1);
    if (!b) {
        fail(why, wn, "%s: out of memory for %ld bytes", file, sz);
        fclose(f);
        return -1;
    }
    if (fread(b, 1, (size_t)sz, f) != (size_t)sz) {
        fail(why, wn, "%s: read error", file);
        free(b);
        fclose(f);
        return -1;
    }
    fclose(f);
    *buf = b;
    *len = (size_t)sz;
    return 0;
}

/* the next n bytes of r, or -1 */
static int take(rd_t *r, uint64_t n, const uint8_t **p, char *why, size_t wn)
{
    if ((uint64_t)r->at + n > r->len) {
        fail(why, wn, "%s: truncated: %llu bytes wanted at offset %zu, %zu there", r->name,
             (unsigned long long)n, r->at, r->len - r->at);
        return -1;
    }
    *p = r->d + r->at;
    r->at += (size_t)n;
    return 0;
}

static uint32_t u32at(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16at(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static float f32at(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

/* ---- <name>.g3o ----------------------------------------------------------- */

#define PROP_HEAD 32
#define LIGHT_SIZE 28
#define VERTEX_SIZE 24
#define SUB_SIZE 20

static void free_model(g3o_model_t *m)
{
    uint32_t i;
    if (!m->shared) {
        for (i = 0; i < m->natomics; i++) {
            free(m->atomics[i].verts);
            free(m->atomics[i].idx);
            free(m->atomics[i].subs);
        }
        free(m->lights);
    }
    memset(m, 0, sizeof *m);
}

static int load_atomic(g3o_atomic_t *a, rd_t *r, uint32_t ntex, char *why, size_t wn)
{
    const uint8_t *p;
    uint32_t i;
    if (take(r, 16, &p, why, wn)) return -1;
    a->role = u32at(p);
    a->nverts = u32at(p + 4);
    a->nidx = u32at(p + 8);
    a->nsub = u32at(p + 12);
    if (a->role > 1) {
        fail(why, wn, "%s: atomic role %u is not 0 or 1", r->name, a->role);
        return -1;
    }
    if (a->nverts > 0x10000u) {
        fail(why, wn, "%s: %u vertices, more than u16 indices reach", r->name, a->nverts);
        return -1;
    }
    if (a->nidx % 3) {
        fail(why, wn, "%s: %u indices are not whole triangles", r->name, a->nidx);
        return -1;
    }
    if (take(r, (uint64_t)a->nverts * VERTEX_SIZE, &p, why, wn)) return -1;
    a->verts = calloc(a->nverts ? a->nverts : 1, sizeof *a->verts);
    if (!a->verts) { fail(why, wn, "%s: out of memory", r->name); return -1; }
    for (i = 0; i < a->nverts; i++, p += VERTEX_SIZE) {
        g3o_vertex_t *v = &a->verts[i];
        v->pos[0] = f32at(p), v->pos[1] = f32at(p + 4), v->pos[2] = f32at(p + 8);
        v->uv[0] = f32at(p + 12), v->uv[1] = f32at(p + 16);
        memcpy(v->prelight, p + 20, 4);
        if (!isfinite(v->pos[0]) || !isfinite(v->pos[1]) || !isfinite(v->pos[2]) || !isfinite(v->uv[0])
            || !isfinite(v->uv[1])) {
            fail(why, wn, "%s: vertex %u is not finite", r->name, i);
            return -1;
        }
    }
    a->prelit = g3o_atomic_prelit(a);
    if (take(r, (uint64_t)a->nidx * 2, &p, why, wn)) return -1;
    a->idx = calloc(a->nidx ? a->nidx : 1, sizeof *a->idx);
    if (!a->idx) { fail(why, wn, "%s: out of memory", r->name); return -1; }
    for (i = 0; i < a->nidx; i++) {
        a->idx[i] = u16at(p + 2 * i);
        if (a->idx[i] >= a->nverts) {
            fail(why, wn, "%s: index %u is past its %u vertices", r->name, a->idx[i], a->nverts);
            return -1;
        }
    }
    if (take(r, (uint64_t)a->nsub * SUB_SIZE, &p, why, wn)) return -1;
    a->subs = calloc(a->nsub ? a->nsub : 1, sizeof *a->subs);
    if (!a->subs) { fail(why, wn, "%s: out of memory", r->name); return -1; }
    for (i = 0; i < a->nsub; i++, p += SUB_SIZE) {
        g3c_sub_t *s = &a->subs[i];
        s->first = u32at(p), s->count = u32at(p + 4), s->tex = u32at(p + 8);
        s->paint = p[12], s->envmap = p[13];
        memcpy(s->rgba, p + 16, 4);
        if (s->paint || s->envmap) {
            fail(why, wn, "%s: sub-mesh %u has paint %u, envmap %u", r->name, i, s->paint, s->envmap);
            return -1;
        }
        if (s->first % 3 || s->count % 3 || (uint64_t)s->first + s->count > a->nidx) {
            fail(why, wn, "%s: sub-mesh %u+%u is outside its %u indices", r->name, s->first, s->count, a->nidx);
            return -1;
        }
        if (s->tex != G3C_NO_TEXTURE && s->tex >= ntex) {
            fail(why, wn, "%s: sub-mesh texture %u of %u", r->name, s->tex, ntex);
            return -1;
        }
    }
    return 0;
}

static int load_model(g3o_model_t *m, const char *dir, const char *file, uint32_t ntex, char *why, size_t wn)
{
    uint8_t *buf;
    size_t len;
    rd_t r;
    const uint8_t *p;
    uint32_t i, na;
    memset(m, 0, sizeof *m);
    m->whole = m->damaged = -1;
    if (read_whole(dir, file, &buf, &len, why, wn)) return -1;
    r.d = buf, r.len = len, r.at = 0, r.name = file;
    if (take(&r, PROP_HEAD, &p, why, wn)) goto bad;
    if (memcmp(p, "G3OB", 4) || u32at(p + 4) != 1) {
        fail(why, wn, "%s: not a v1 prop model (magic %02x%02x%02x%02x, version %u)", file, p[0], p[1], p[2], p[3],
             u32at(p + 4));
        goto bad;
    }
    for (i = 0; i < 3; i++) {
        m->bbox_min[i] = f32at(p + 8 + 4 * i);
        m->bbox_max[i] = f32at(p + 20 + 4 * i);
        if (!isfinite(m->bbox_min[i]) || !isfinite(m->bbox_max[i]) || m->bbox_min[i] > m->bbox_max[i]) {
            fail(why, wn, "%s: the bounding box is not finite and ordered", file);
            goto bad;
        }
    }
    if (take(&r, 4, &p, why, wn)) goto bad;
    m->nlights = u32at(p);
    if (m->nlights > G3O_MAX_LIGHTS) {
        fail(why, wn, "%s: %u lights, at most %d", file, m->nlights, G3O_MAX_LIGHTS);
        m->nlights = 0;
        goto bad;
    }
    if (take(&r, (uint64_t)m->nlights * LIGHT_SIZE, &p, why, wn)) { m->nlights = 0; goto bad; }
    m->lights = calloc(m->nlights ? m->nlights : 1, sizeof *m->lights);
    if (!m->lights) { fail(why, wn, "%s: out of memory", file); m->nlights = 0; goto bad; }
    for (i = 0; i < m->nlights; i++, p += LIGHT_SIZE) {
        g3o_light_t *l = &m->lights[i];
        l->pos[0] = f32at(p), l->pos[1] = f32at(p + 4), l->pos[2] = f32at(p + 8);
        memcpy(l->rgba, p + 12, 4);
        l->corona_size = f32at(p + 16), l->range = f32at(p + 20), l->flash = u32at(p + 24);
        if (!isfinite(l->pos[0]) || !isfinite(l->pos[1]) || !isfinite(l->pos[2])) {
            fail(why, wn, "%s: light %u is not finite", file, i);
            goto bad;
        }
    }
    if (take(&r, 4, &p, why, wn)) goto bad;
    na = u32at(p);
    if (na < 1 || na > G3O_MAX_ATOMICS) {
        fail(why, wn, "%s: %u atomics, 1 or 2 wanted", file, na);
        goto bad;
    }
    for (i = 0; i < na; i++) {
        g3o_atomic_t *a = &m->atomics[i];
        m->natomics = i + 1;                            /* free_model frees what is allocated so far */
        if (load_atomic(a, &r, ntex, why, wn)) goto bad;
        if (a->role == 0 ? m->whole >= 0 : m->damaged >= 0) {
            fail(why, wn, "%s: two atomics of role %u", file, a->role);
            goto bad;
        }
        if (a->role == 0) m->whole = (int)i; else m->damaged = (int)i;
    }
    if (m->whole < 0) {
        fail(why, wn, "%s: no whole atomic", file);
        goto bad;
    }
    if (r.at != r.len) {
        fail(why, wn, "%s: %zu bytes past the end of the data at offset %zu", file, r.len - r.at, r.at);
        goto bad;
    }
    free(buf);
    return 0;
bad:
    free_model(m);
    free(buf);
    return -1;
}

/* ---- index.txt, the cache ------------------------------------------------- */

typedef struct {
    char name[G3O_NAME];
    char file[64];
} idx_entry_t;

/* split s on single spaces into at most max fields, an empty field kept; the count, max + 1 when there are more */
static int split_spaces(char *s, char **f, int max)
{
    int nf = 0;
    for (;;) {
        char *q;
        if (nf == max) return max + 1;
        f[nf++] = s;
        q = strchr(s, ' ');
        if (!q) return nf;
        *q = 0;
        s = q + 1;
    }
}

static int parse_index(const char *dir, char sha[65], idx_entry_t **out, uint32_t *n, char *why, size_t wn)
{
    uint8_t *buf;
    size_t len, pos = 0, nlines = 1, i;
    idx_entry_t *list = NULL;
    uint32_t cnt = 0;
    if (read_whole(dir, "index.txt", &buf, &len, why, wn)) return -1;
    if (len > (1u << 20)) {
        fail(why, wn, "index.txt: %zu bytes is too large", len);
        goto bad;
    }
    if (memchr(buf, 0, len)) {
        fail(why, wn, "index.txt: holds a NUL byte");
        goto bad;
    }
    if (len && buf[len - 1] == '\n') len--;              /* the final newline */
    if (!len) {
        fail(why, wn, "index.txt: empty (not 'g3props 1 <sha256>')");
        goto bad;
    }
    for (i = 0; i < len; i++) nlines += buf[i] == '\n';
    list = calloc(nlines, sizeof *list);
    if (!list) {
        fail(why, wn, "index.txt: out of memory");
        goto bad;
    }
    for (i = 0; i < nlines; i++) {
        size_t end = pos, ll;
        char tmp[512], *f[4];
        int nf;
        while (end < len && buf[end] != '\n') end++;
        ll = end - pos;
        if (ll >= sizeof tmp) {
            fail(why, wn, "index.txt line %zu: too long", i + 1);
            goto bad;
        }
        memcpy(tmp, buf + pos, ll);
        tmp[ll] = 0;
        pos = end + 1;
        nf = split_spaces(tmp, f, 3);
        if (i == 0) {
            if (nf != 3 || strcmp(f[0], "g3props") || strcmp(f[1], "1") || strlen(f[2]) != 64) {
                fail(why, wn, "index.txt: first line is not 'g3props 1 <sha256>' (an old, new or foreign cache?)");
                goto bad;
            }
            memcpy(sha, f[2], 65);
            continue;
        }
        if (nf != 3 || strcmp(f[0], "prop") || !f[1][0] || !f[2][0] || strchr(f[2], '/')
            || strlen(f[1]) >= sizeof list->name || strlen(f[2]) >= sizeof list->file) {
            fail(why, wn, "index.txt line %zu: not 'prop <name> <file>' (a cut cache?)", i + 1);
            goto bad;
        }
        for (uint32_t j = 0; j < cnt; j++)
            if (!strcmp(list[j].name, f[1])) {
                fail(why, wn, "index.txt line %zu: the name %s is listed twice", i + 1, f[1]);
                goto bad;
            }
        strcpy(list[cnt].name, f[1]);
        strcpy(list[cnt].file, f[2]);
        cnt++;
    }
    free(buf);
    *out = list;
    *n = cnt;
    return 0;
bad:
    free(list);
    free(buf);
    return -1;
}

void g3o_close(g3o_cache_t *c)
{
    uint32_t i;
    if (!c) return;
    for (i = 0; i < c->nmodels; i++) free_model(&c->models[i]);
    free(c->models);
    {
        g3t_set_t ts = { c->ntextures, c->textures, c->tex_blob };
        g3t_free(&ts);
    }
    memset(c, 0, sizeof *c);
}

int g3o_open(g3o_cache_t *c, const char *dir, char *why, size_t n)
{
    idx_entry_t *list = NULL;
    uint32_t count = 0, i;
    memset(c, 0, sizeof *c);
    if (why && n) why[0] = 0;
    if (!dir) {
        fail(why, n, "no props cache folder given");
        return -1;
    }
    if (parse_index(dir, c->sha256, &list, &count, why, n)) goto bad;
    {
        g3t_set_t ts;
        if (g3t_load(&ts, dir, why, n)) goto bad;
        c->ntextures = ts.ntextures;
        c->textures = ts.textures;
        c->tex_blob = ts.blob;
    }
    c->models = calloc(count ? count : 1, sizeof *c->models);
    if (!c->models) {
        fail(why, n, "out of memory");
        goto bad;
    }
    for (i = 0; i < count; i++) {
        g3o_model_t *m = &c->models[i];
        uint32_t j;
        c->nmodels = i + 1;
        for (j = 0; j < i && strcmp(list[j].file, list[i].file); j++) {}
        if (j < i) {                                    /* a file an earlier line named: read once, its parts shared */
            *m = c->models[j];
            m->shared = 1;
        } else if (load_model(m, dir, list[i].file, c->ntextures, why, n)) goto bad;
        memcpy(m->name, list[i].name, sizeof m->name);
    }
    free(list);
    return 0;
bad:
    free(list);
    g3o_close(c);
    return -1;
}

const g3o_model_t *g3o_model(const g3o_cache_t *c, const char *name)
{
    uint32_t i;
    if (!c || !name) return NULL;
    for (i = 0; i < c->nmodels; i++)
        if (!strcmp(c->models[i].name, name)) return &c->models[i];
    return NULL;
}

/* ---- the table ------------------------------------------------------------ */

#define MAX_TOKENS 64

static int parse_f(const char *s, float lo, float hi, float *out)
{
    char *e;
    double v;
    errno = 0;
    v = strtod(s, &e);
    if (e == s || *e || errno || !isfinite(v) || v < lo || v > hi) return -1;
    *out = (float)v;
    return 0;
}

static int parse_i(const char *s, int lo, int hi, int *out)
{
    char *e;
    long v;
    errno = 0;
    v = strtol(s, &e, 10);
    if (e == s || *e || errno || v < lo || v > hi) return -1;
    *out = (int)v;
    return 0;
}

/* a comma list of model names into r */
static int parse_models(char *s, g3o_tile_rule_t *r)
{
    char *save = NULL, *m;
    r->nmodels = 0;
    if (!s[0] || s[0] == ',' || s[strlen(s) - 1] == ',' || strstr(s, ",,")) return -1;
    for (m = strtok_r(s, ",", &save); m; m = strtok_r(NULL, ",", &save)) {
        if (r->nmodels == G3O_MAX_MODELS || strlen(m) >= G3O_NAME) return -1;
        strcpy(r->models[r->nmodels++], m);
    }
    return r->nmodels ? 0 : -1;
}

static int parse_below(char *s, g3o_tile_rule_t *r)
{
    char *save = NULL, *m;
    r->nbelow = 0;
    if (!s[0] || s[0] == ',' || s[strlen(s) - 1] == ',' || strstr(s, ",,")) return -1;
    for (m = strtok_r(s, ",", &save); m; m = strtok_r(NULL, ",", &save)) {
        int v;
        if (r->nbelow == G3O_MAX_BELOW || parse_i(m, 1, 1022, &v)) return -1;
        r->below[r->nbelow++] = (uint16_t)v;
    }
    return 0;
}

/* a whole token that reads as a number (in or out of a range) */
static int is_number(const char *s)
{
    char *e;
    (void)strtod(s, &e);
    return e != s && !*e;
}

/* one tile line's tokens; the error text into err */
static int parse_tile_line(char **tok, int nt, g3o_tile_rule_t *r, char *err, size_t en)
{
    int i, got_at = 0, got_pole = 0, got_below = 0, got_yaw = 0, got_heads = 0;
    memset(r, 0, sizeof *r);
    if (nt < 6) { fail(err, en, "tile: wanted '<style> <tile> <one|pair|patch> <model[,model]> <lamp|trunk> ...'"); return -1; }
    if (strcmp(tok[1], "wil") && strcmp(tok[1], "ste") && strcmp(tok[1], "bil")) {
        fail(err, en, "style '%s' is not wil, ste or bil", tok[1]);
        return -1;
    }
    strcpy(r->style, tok[1]);
    if (parse_i(tok[2], 1, 1022, &r->tile)) { fail(err, en, "tile '%s' is not 1..1022", tok[2]); return -1; }
    if (!strcmp(tok[3], "one")) r->group = G3O_ONE;
    else if (!strcmp(tok[3], "pair")) r->group = G3O_PAIR;
    else if (!strcmp(tok[3], "patch")) r->group = G3O_PATCH;
    else { fail(err, en, "'%s' is not one, pair or patch", tok[3]); return -1; }
    if (parse_models(tok[4], r)) { fail(err, en, "bad model list (1..%d names of under %d characters)", G3O_MAX_MODELS, G3O_NAME); return -1; }
    if (!strcmp(tok[5], "lamp")) r->role = G3O_LAMP;
    else if (!strcmp(tok[5], "trunk")) r->role = G3O_TRUNK;
    else { fail(err, en, "'%s' is not lamp or trunk", tok[5]); return -1; }
    if ((r->role == G3O_LAMP) == (r->group == G3O_PATCH)) {
        fail(err, en, "a lamp goes with one or pair, a trunk with patch");
        return -1;
    }
    for (i = 6; i < nt;) {
        if (!strcmp(tok[i], "at") || !strcmp(tok[i], "pole")) {
            int isat = tok[i][0] == 'a';
            float *dst = isat ? r->at : r->pole;
            float lo = isat ? 0.0f : -1.0f, hi = isat ? 1.0f : 2.0f;
            if (i + 2 >= nt) { fail(err, en, "%s wants two numbers", tok[i]); return -1; }
            if (isat ? got_at++ : got_pole++) { fail(err, en, "%s given twice", tok[i]); return -1; }
            if (parse_f(tok[i + 1], lo, hi, &dst[0]) || parse_f(tok[i + 2], lo, hi, &dst[1])) {
                fail(err, en, "%s '%s %s' is not two numbers in %g..%g", tok[i], tok[i + 1], tok[i + 2], (double)lo, (double)hi);
                return -1;
            }
            i += 3;
        } else if (!strcmp(tok[i], "below") || !strcmp(tok[i], "yaw")) {
            if (i + 1 >= nt) { fail(err, en, "%s wants a value", tok[i]); return -1; }
            if (tok[i][0] == 'b') {
                if (got_below++) { fail(err, en, "below given twice"); return -1; }
                if (parse_below(tok[i + 1], r)) { fail(err, en, "bad below list '%s' (1..%d tiles)", tok[i + 1], G3O_MAX_BELOW); return -1; }
            } else {
                if (got_yaw++) { fail(err, en, "yaw given twice"); return -1; }
                if (parse_f(tok[i + 1], -360.0f, 360.0f, &r->yaw)) { fail(err, en, "yaw '%s' is not -360..360", tok[i + 1]); return -1; }
            }
            i += 2;
        } else if (!strcmp(tok[i], "heads")) {             /* a hung lamp's head points: one or two (u, v) in 0..1 */
            if (got_heads++) { fail(err, en, "heads given twice"); return -1; }
            for (i++; i < nt && is_number(tok[i]); i += 2) {
                if (r->nheads == 2) { fail(err, en, "heads takes at most two points"); return -1; }
                if (i + 1 >= nt || !is_number(tok[i + 1])) { fail(err, en, "heads wants its points as pairs of numbers"); return -1; }
                if (parse_f(tok[i], 0.0f, 1.0f, &r->heads[r->nheads][0]) || parse_f(tok[i + 1], 0.0f, 1.0f, &r->heads[r->nheads][1])) {
                    fail(err, en, "heads '%s %s' is not two numbers in 0..1", tok[i], tok[i + 1]);
                    return -1;
                }
                r->nheads++;
            }
            if (!r->nheads) { fail(err, en, "heads wants one or two points"); return -1; }
        } else {
            fail(err, en, "unknown word '%s'", tok[i]);
            return -1;
        }
    }
    if (r->role == G3O_LAMP && !(got_at && got_pole)) { fail(err, en, "a lamp needs at and pole"); return -1; }
    if (r->role == G3O_TRUNK && (got_at || got_pole || got_below || got_heads)) {
        fail(err, en, "a trunk takes no at, pole, below or heads");
        return -1;
    }
    if (r->nheads == 2 && r->group != G3O_ONE) { fail(err, en, "two heads points on a one line only (a pair hangs one head)"); return -1; }
    return 0;
}

static int parse_obj_line(char **tok, int nt, g3o_obj_rule_t *r, char *err, size_t en)
{
    static const char *const poses[] = { "whole", "damaged", "falling", "lying", "hide", "signal", "spin", "decal" };
    int i, none;
    memset(r, 0, sizeof *r);
    if (nt != 4 && nt != 6) { fail(err, en, "object: wanted '<gta2model> <gta3model> <pose> [yaw <deg>]'"); return -1; }
    if (parse_i(tok[1], 0, 65535, &r->gta2model)) { fail(err, en, "object model '%s' is not 0..65535", tok[1]); return -1; }
    if (!tok[2][0] || strlen(tok[2]) >= G3O_NAME) { fail(err, en, "model name '%s' is too long", tok[2]); return -1; }
    strcpy(r->model, tok[2]);
    r->pose = -1;
    for (i = 0; i < (int)(sizeof poses / sizeof poses[0]); i++)
        if (!strcmp(tok[3], poses[i])) r->pose = i;
    if (r->pose < 0) { fail(err, en, "'%s' is not whole, damaged, falling, lying, hide, signal, spin or decal", tok[3]); return -1; }
    none = !strcmp(r->model, "-");                      /* no model: what decal and hide draw */
    if (r->pose == G3O_OBJ_DECAL && !none) { fail(err, en, "a decal is GTA2's own sprite: its model is '-', not '%s'", r->model); return -1; }
    if (none && r->pose != G3O_OBJ_DECAL && r->pose != G3O_OBJ_HIDE) { fail(err, en, "a %s object needs a model, not '-'", tok[3]); return -1; }
    if (nt == 6) {
        if (strcmp(tok[4], "yaw")) { fail(err, en, "unknown word '%s'", tok[4]); return -1; }
        if (parse_f(tok[5], -360.0f, 360.0f, &r->yaw)) { fail(err, en, "yaw '%s' is not -360..360", tok[5]); return -1; }
        if (r->pose == G3O_OBJ_HIDE || r->pose == G3O_OBJ_SIGNAL || r->pose == G3O_OBJ_SPIN || r->pose == G3O_OBJ_DECAL) {
            fail(err, en, "a %s object takes no yaw", tok[3]);
            return -1;
        }
    }
    return 0;
}

void g3o_table_free(g3o_table_t *t)
{
    if (!t) return;
    free(t->tiles);
    free(t->objs);
    memset(t, 0, sizeof *t);
}

const g3o_tile_rule_t *g3o_tile_rule(const g3o_table_t *t, const char *style, int tile)
{
    uint32_t i;
    if (!t || !style) return NULL;
    for (i = 0; i < t->ntiles; i++)
        if (t->tiles[i].tile == tile && !strcmp(t->tiles[i].style, style)) return &t->tiles[i];
    return NULL;
}

const g3o_obj_rule_t *g3o_obj_rule(const g3o_table_t *t, int gta2model)
{
    uint32_t i;
    if (!t) return NULL;
    for (i = 0; i < t->nobjs; i++)
        if (t->objs[i].gta2model == gta2model) return &t->objs[i];
    return NULL;
}

int g3o_table_load(g3o_table_t *t, const char *path, char *why, size_t wn)
{
    FILE *f;
    char buf[4096], err[256];
    uint32_t captiles = 0, capobjs = 0;
    int line = 0;
    memset(t, 0, sizeof *t);
    if (why && wn) why[0] = 0;
    if (!path) { fail(why, wn, "no props table path given"); return -1; }
    f = fopen(path, "r");
    if (!f) { fail(why, wn, "%s: cannot open (%s)", path, strerror(errno)); return -1; }
    while (fgets(buf, sizeof buf, f)) {
        char *tok[MAX_TOKENS + 1], *h, *s, *save = NULL;
        int nt = 0;
        line++;
        if (!strchr(buf, '\n') && !feof(f)) { fail(why, wn, "%s line %d: too long", path, line); goto bad; }
        if ((h = strchr(buf, '#'))) *h = 0;
        for (s = strtok_r(buf, " \t\r\n", &save); s; s = strtok_r(NULL, " \t\r\n", &save)) {
            if (nt == MAX_TOKENS) { nt = MAX_TOKENS + 1; break; }
            tok[nt++] = s;
        }
        if (!nt) continue;
        if (nt > MAX_TOKENS) { fail(why, wn, "%s line %d: too many words", path, line); goto bad; }
        if (!strcmp(tok[0], "tile")) {
            g3o_tile_rule_t r;
            if (parse_tile_line(tok, nt, &r, err, sizeof err)) { fail(why, wn, "%s line %d: %s", path, line, err); goto bad; }
            if (g3o_tile_rule(t, r.style, r.tile)) {
                fail(why, wn, "%s line %d: tile %s %d is listed twice", path, line, r.style, r.tile);
                goto bad;
            }
            if (t->ntiles == captiles) {
                void *n2 = realloc(t->tiles, (captiles ? captiles * 2 : 16) * sizeof *t->tiles);
                if (!n2) { fail(why, wn, "%s line %d: out of memory", path, line); goto bad; }
                t->tiles = n2;
                captiles = captiles ? captiles * 2 : 16;
            }
            t->tiles[t->ntiles++] = r;
        } else if (!strcmp(tok[0], "object")) {
            g3o_obj_rule_t r;
            if (parse_obj_line(tok, nt, &r, err, sizeof err)) { fail(why, wn, "%s line %d: %s", path, line, err); goto bad; }
            if (g3o_obj_rule(t, r.gta2model)) {
                fail(why, wn, "%s line %d: object %d is listed twice", path, line, r.gta2model);
                goto bad;
            }
            if (t->nobjs == capobjs) {
                void *n2 = realloc(t->objs, (capobjs ? capobjs * 2 : 16) * sizeof *t->objs);
                if (!n2) { fail(why, wn, "%s line %d: out of memory", path, line); goto bad; }
                t->objs = n2;
                capobjs = capobjs ? capobjs * 2 : 16;
            }
            t->objs[t->nobjs++] = r;
        } else {
            fail(why, wn, "%s line %d: '%s' is not tile or object", path, line, tok[0]);
            goto bad;
        }
    }
    if (ferror(f)) { fail(why, wn, "%s: read error", path); goto bad; }
    fclose(f);
    return 0;
bad:
    fclose(f);
    g3o_table_free(t);
    return -1;
}

/* ---- the loose objects ---------------------------------------------------- */

int g3o_object_pose(const g3o_table_t *t, const g3o_cache_t *c, int gta2model, float fall, g3o_pose_t *out)
{
    const g3o_obj_rule_t *r = g3o_obj_rule(t, gta2model);
    const g3o_model_t *m;
    static const float QUARTER = 1.57079632679f;
    if (!r || !out) return 0;
    memset(out, 0, sizeof *out);
    if (r->pose == G3O_OBJ_HIDE || r->pose == G3O_OBJ_DECAL) {   /* no model to find */
        out->hide = r->pose == G3O_OBJ_HIDE;
        out->decal = r->pose == G3O_OBJ_DECAL;
        return 1;
    }
    m = g3o_model(c, r->model);
    if (!m) return 0;
    out->model = m;
    out->atomic = m->whole;
    out->yaw = r->yaw * 3.14159265358979f / 180.0f;
    out->signal = r->pose == G3O_OBJ_SIGNAL;
    out->spin = r->pose == G3O_OBJ_SPIN;
    out->scale = 1.0f;
    switch (r->pose) {
    case G3O_OBJ_DAMAGED:
        if (m->damaged >= 0) out->atomic = m->damaged;
        break;
    case G3O_OBJ_LYING:
        if (m->damaged >= 0) out->atomic = m->damaged;
        out->tilt = QUARTER;
        break;
    case G3O_OBJ_FALLING:
        if (m->damaged >= 0) out->atomic = m->damaged;
        if (!(fall > 0.0f)) fall = 0.0f;                /* also a NaN */
        if (fall > 1.0f) fall = 1.0f;
        out->tilt = QUARTER * fall;
        break;
    default:
        break;
    }
    out->unlit = out->atomic >= 0 && out->atomic < (int)m->natomics && !m->atomics[out->atomic].prelit;
    return 1;
}

void g3o_spin(double t, float *yaw, float *lift)
{
    double ph = fmod(t / G3O_SPIN_PERIOD, 1.0);     /* the turn's and the bob's phase, 0..1, in double: hours of
                                                        the clock keep the float's resolution */
    if (!(ph >= 0.0)) ph = ph < 0.0 ? ph + 1.0 : 0.0;  /* a clock before 0, or a NaN */
    if (yaw) *yaw = (float)(ph * 6.283185307179586);
    if (lift) *lift = G3O_SPIN_BOB * 0.5f * (1.0f - cosf((float)(ph * 6.283185307179586)));
}

void g3o_object_footprint(const g3o_model_t *md, const float m[12], float spread, float drop, float c[2], float *z,
                          float *heading, float half[2])
{
    float f[2] = { m[1], m[5] }, r[2], lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f }, zmin = 1e30f, l;
    int k;
    if (hypotf(m[1], m[5]) < 0.5f * hypotf(hypotf(m[1], m[5]), m[9]))   /* +Y stands up (a model tipped over): the */
        f[0] = -m[4], f[1] = m[0];                                    /* length is along +X turned a quarter back */
    l = hypotf(f[0], f[1]);
    if (l <= 0) f[0] = 0, f[1] = -1, l = 1;                          /* no horizontal axis: north */
    f[0] /= l, f[1] /= l;
    r[0] = -f[1], r[1] = f[0];                                       /* the right of forward (x east, y south) */
    for (k = 0; k < 8; k++) {
        float p[3] = { k & 1 ? md->bbox_max[0] : md->bbox_min[0], k & 2 ? md->bbox_max[1] : md->bbox_min[1],
                       k & 4 ? md->bbox_max[2] : md->bbox_min[2] }, w[3], a, b;
        int i;
        for (i = 0; i < 3; i++) w[i] = m[4 * i] * p[0] + m[4 * i + 1] * p[1] + m[4 * i + 2] * p[2] + m[4 * i + 3];
        a = w[0] * f[0] + w[1] * f[1], b = w[0] * r[0] + w[1] * r[1];
        if (a < lo[0]) lo[0] = a;
        if (a > hi[0]) hi[0] = a;
        if (b < lo[1]) lo[1] = b;
        if (b > hi[1]) hi[1] = b;
        if (w[2] < zmin) zmin = w[2];
    }
    {
        float ma = 0.5f * (lo[0] + hi[0]), mb = 0.5f * (lo[1] + hi[1]);
        c[0] = ma * f[0] + mb * r[0], c[1] = ma * f[1] + mb * r[1];
    }
    *heading = atan2f(f[0], -f[1]);                                  /* forward is (sin h, -cos h) */
    half[0] = 0.5f * (hi[0] - lo[0]) * spread, half[1] = 0.5f * (hi[1] - lo[1]) * spread;
    *z = zmin - drop + fminf(hypotf(half[0], half[1]), G3O_SHADOW_RISE);   /* the floor, raised by the corner's reach */
}

/* ---- placement ------------------------------------------------------------ */

#define NCELL (256 * 256 * 8)
#define EPS 1e-4f

enum { R_OK, R_ROAD, R_SOLID, R_OFFMAP, R_NOGROUND, R_HEIGHT, R_NOMODEL, R_REACH, R_WALL };   /* = G3O_FIT_*, in that order */
enum { R_FULL = -1 };                                   /* the pool cannot hold them */
_Static_assert(R_REACH == G3O_FIT_REACH && R_ROAD == G3O_FIT_ROAD && R_NOMODEL == G3O_FIT_NOMODEL && R_WALL == G3O_FIT_WALL,
               "the fit reasons are the placement's");

static uint32_t cell_id(int x, int y, int z) { return ((uint32_t)y * 256 + (uint32_t)x) * 8 + (uint32_t)z; }

int g3o_place_init(g3o_place_t *p, uint32_t max_instances)
{
    memset(p, 0, sizeof *p);
    p->inst = calloc(max_instances ? max_instances : 1, sizeof *p->inst);
    p->skip = calloc(NCELL, 1);
    p->state = calloc(NCELL, 1);
    p->queue = calloc(NCELL, sizeof *p->queue);
    p->pole_left = calloc(256 * 256, 1);
    p->below = calloc(max_instances ? max_instances : 1, sizeof *p->below);
    if (!p->inst || !p->skip || !p->state || !p->queue || !p->pole_left || !p->below) {
        g3o_place_free(p);
        return -1;
    }
    p->cap = max_instances;
    return 0;
}

void g3o_place_free(g3o_place_t *p)
{
    if (!p) return;
    free(p->inst);
    free(p->skip);
    free(p->state);
    free(p->queue);
    free(p->pole_left);
    free(p->below);
    memset(p, 0, sizeof *p);
}

int g3o_skip(void *pp, int x, int y, int z, int kind)
{
    const g3o_place_t *p = pp;
    if (!p || !p->skip || (unsigned)x > 255 || (unsigned)y > 255 || (unsigned)z > 7 || (unsigned)kind > 4) return 0;
    return p->skip[cell_id(x, y, z)] >> kind & 1;
}

static void hide(g3o_place_t *p, int x, int y, int z, int kind)
{
    if ((unsigned)x < 256 && (unsigned)y < 256 && (unsigned)z < 8) p->skip[cell_id(x, y, z)] |= (uint8_t)(1u << kind);
}

/* A lid's height of a slope block at fx, fy: the same formula as slope_at in gta2_view3d_map.c. */
static float slope_h(int code, float fx, float fy)
{
    float lo, hi;
    int dir = v3d_slope(code, &lo, &hi);
    float t = dir == 0 ? 1 - fy : dir == 1 ? fy : dir == 2 ? 1 - fx : fx;
    return lo + (hi - lo) * t;
}

/* The lid word of a floating lid's block (its tile 1..1022), else -1: four sides of tile 0, slope 0, ground type 0.
 * Whether the column has ground under it is floating_ok. */
static int floating_word(const v3d_dmap_t *m, int x, int y, int z)
{
    const uint8_t *b = v3d_block(m, x, y, z);
    unsigned lid;
    int e;
    if (!b || b[11]) return -1;
    for (e = 0; e < 4; e++)
        if (u16at(b + 2 * e) & 0x3FF) return -1;
    lid = u16at(b + 8);
    if ((lid & 0x3FF) == 0 || (lid & 0x3FF) == 1023) return -1;
    return (int)lid;
}

/* Above the column's ground: the ground is the first block from the bottom with a lid and a ground type of 1..3
 * (the rule of the census in gta2_view3d.m's props check, which counted wil 2465, ste 5700, bil 4205). */
static int floating_ok(const v3d_dmap_t *m, int x, int y, int z)
{
    int lv;
    for (lv = 0; lv < z; lv++) {
        const uint8_t *b = v3d_block(m, x, y, lv);
        if (b && (u16at(b + 8) & 0x3FF) && (b[11] & 3)) return 1;
    }
    return 0;
}

/* The word at a floating lid with ground under it, else -1. */
static int floating_lid(const v3d_dmap_t *m, int x, int y, int z)
{
    int w = floating_word(m, x, y, z);
    return w >= 0 && floating_ok(m, x, y, z) ? w : -1;
}

/* where the tile's point (u, v) (before the face's flip and rotation, as xform in gta2_view3d_map.c applies them
 * to the lid's corners: mirror u first, then turn r times by (u, v) -> (v, 1 - u)) lies on the block's lid, in
 * blocks from the block's NW corner: the inverse, undoing the turns and then the mirror. */
static void tile_to_block(unsigned word, const float uv[2], float out[2])
{
    float u = uv[0], v = uv[1];
    int k, r = (int)(word >> 14 & 3);
    for (k = 0; k < r; k++) { float t = u; u = 1.0f - v; v = t; }
    if (word & 0x2000) u = 1.0f - u;
    out[0] = u, out[1] = v;
}

static unsigned cell_hash(int x, int y, int z)
{
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    return h;
}

/* world = M (model point): model +Y is north (world -y), turned by theta in the world's (x, y) numbers, scaled,
 * and moved by t. */
static void make_matrix(float m[12], float theta, float s, const float t[3])
{
    float c = cosf(theta), sn = sinf(theta);
    m[0] = s * c,  m[1] = s * sn, m[2] = 0,  m[3] = t[0];
    m[4] = s * sn, m[5] = -s * c, m[6] = 0,  m[7] = t[1];
    m[8] = 0,      m[9] = 0,      m[10] = s, m[11] = t[2];
}

static void turn(float theta, const float v[2], float o[2])
{
    float c = cosf(theta), sn = sinf(theta);
    o[0] = c * v[0] - sn * v[1];
    o[1] = sn * v[0] + c * v[1];
}

/* The ground at (px, py) for a prop at level zl: its height, and the reason it cannot stand there (R_OK when it
 * can): outside the map, no ground, a road, or a solid block between the ground and the level zl in that column.
 * v3d_ground_z looks two levels down only, so it is asked level after level (the first ground from zl + 0.5
 * down); the block it found is then looked up for its ground type. Pavement and field only. */
static int ground_foot(const v3d_dmap_t *m, float px, float py, int zl, float *g, int *fxo, int *fyo, int *glvl)
{
    int lv, L, fx, fy, found = -1, type = 0;
    if (!(px >= 0 && py >= 0 && px < 256 && py < 256)) return R_OFFMAP;
    fx = (int)px, fy = (int)py;
    *fxo = fx, *fyo = fy;
    for (lv = zl; lv >= 0; lv--)
        if (v3d_ground_z(m, px, py, (float)lv, g) == 0) break;
    if (lv < 0) return R_NOGROUND;
    {
        float fxr = px - floorf(px), fyr = py - floorf(py);
        int top = (int)floorf(*g + EPS);
        if (top > 7) top = 7;
        for (L = top; L >= 0 && L >= (int)floorf(*g) - 1; L--) {
            const uint8_t *b = v3d_block(m, fx, fy, L);
            int code;
            float h;
            if (!b || !(b[11] & 3)) continue;
            code = b[11] >> 2;
            h = (float)L + (code >= 1 && code <= 44 ? slope_h(code, fxr, fyr) : 1.0f);
            if (fabsf(h - *g) < EPS) { found = L; type = b[11] & 3; break; }
        }
    }
    if (found < 0) return R_NOGROUND;
    *glvl = found;
    if (type == 1) return R_ROAD;                       /* ground types: 0 air, 1 road, 2 pavement, 3 field */
    for (L = found + 1; L <= zl && L < 8; L++) {
        const uint8_t *b = v3d_block(m, fx, fy, L);
        if (b && (b[11] & 3)) return R_SOLID;
    }
    return R_OK;
}

typedef struct {
    int n;                          /* 1 or 2 tiles */
    int x[2], y[2], z;
    unsigned word[2];
} grp_t;

static const g3o_model_t *pick_model(const g3o_tile_rule_t *r, const g3o_cache_t *c, int x, int y, int z)
{
    return g3o_model(c, r->models[cell_hash(x, y, z) % (unsigned)r->nmodels]);
}

/* The mean of md's lights (model space): the light reference of a lamp's fit, its turn and its hung head. */
static void light_mean(const g3o_model_t *md, float L[3])
{
    L[0] = L[1] = L[2] = 0;
    for (uint32_t k = 0; k < md->nlights; k++)
        for (int j = 0; j < 3; j++) L[j] += md->lights[k].pos[j] / (float)md->nlights;
}

/* The lamp's turn (fit_lamp's; a hung lamp's too, Task 11): theta, the rule's yaw added, with the group's lamp point A,
 * its pole point P, the light reference L (model space) and its offset lw from the model's origin in the world's xy
 * before the turn. */
static float lamp_turn(const g3o_tile_rule_t *r, const g3o_model_t *md, const grp_t *g, float A[2], float P[2], float L[3],
                       float lw[2])
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    float at[2][2], pole[2][2], dir[2], theta;
    int k;
    A[0] = A[1] = P[0] = P[1] = 0;
    for (k = 0; k < g->n; k++) {
        float q[2];
        tile_to_block(g->word[k], r->at, q);
        at[k][0] = (float)g->x[k] + q[0], at[k][1] = (float)g->y[k] + q[1];
        tile_to_block(g->word[k], r->pole, q);
        pole[k][0] = (float)g->x[k] + q[0], pole[k][1] = (float)g->y[k] + q[1];
        A[0] += at[k][0] / (float)g->n, A[1] += at[k][1] / (float)g->n;
        P[0] += pole[k][0] / (float)g->n, P[1] += pole[k][1] / (float)g->n;
    }
    dir[0] = A[0] - P[0], dir[1] = A[1] - P[1];
    light_mean(md, L);                                  /* the light the lamp point is for: the mean of the model's */
    lw[0] = L[0] * s, lw[1] = -L[1] * s;                /* the light's offset from the model's origin in the world's xy, before the turn */
    theta = hypotf(dir[0], dir[1]) < 1e-6f || hypotf(lw[0], lw[1]) < 1e-6f ? 0.0f : atan2f(dir[1], dir[0]) - atan2f(lw[1], lw[0]);
    if (md->nlights == 2 && g->n == 2) {                /* two lights on two points: the lights' line along the points' */
        const g3o_light_t *a = &md->lights[0], *b = &md->lights[1];
        float ls[2] = { (b->pos[0] - a->pos[0]) * s, -(b->pos[1] - a->pos[1]) * s };
        float ps[2] = { at[1][0] - at[0][0], at[1][1] - at[0][1] };
        if (hypotf(ls[0], ls[1]) > EPS && hypotf(ps[0], ps[1]) > EPS) {
            float t0 = atan2f(ps[1], ps[0]) - atan2f(ls[1], ls[0]), t1 = t0 + 3.14159265358979f, v0[2], v1[2];
            turn(t0, lw, v0);
            turn(t1, lw, v1);
            theta = hypotf(A[0] - v1[0] - P[0], A[1] - v1[1] - P[1]) < hypotf(A[0] - v0[0] - P[0], A[1] - v0[1] - P[1]) - 1e-5f
                    ? t1 : t0;
        }
    }
    return theta + r->yaw * 3.14159265358979f / 180.0f;
}

/* The lamp's fit. R_OK with the instance's matrix, else the reason.
 *  - The light reference is the mean of ALL the model's lights; the lamp point A is the mean of the group's at points.
 *  - The model's base Q is A minus the model's turned arm (the light reference's offset from the origin). The foot
 *    checks (offmap, no ground, road, solid) and the ground height are at Q, where the GTA III pole really stands.
 *    A lamp whose Q is more than a block from the tile's own pole point P is refused (R_REACH).
 *  - The `below` hide stays at P's column (GTA2's own pole, the one that is hidden): *bfx is its cell and *bglvl
 *    its ground's level, *bfx -1 when P has no ground to hide a pole from.
 *  - Two lights on a pair: the turn that puts the lights' line along the two at points, of the two (a half turn
 *    apart) the one whose Q is nearer P; a tie (symmetric lights: Q = A both ways) takes the first, so it is
 *    deterministic. */
static int fit_lamp(const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_model_t *md, const grp_t *g, float mat[12],
                    int *bfx, int *bfy, int *bglvl)
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    float A[2], P[2], L[3], lw[2], theta, t[3], rl[2], Q[2];
    float ground, lightz;
    int rc, qx, qy, qlvl;
    theta = lamp_turn(r, md, g, A, P, L, lw);
    turn(theta, lw, rl);
    Q[0] = A[0] - rl[0], Q[1] = A[1] - rl[1];
    if (hypotf(Q[0] - P[0], Q[1] - P[1]) > 1.0f + EPS) return R_REACH;
    rc = ground_foot(m, Q[0], Q[1], g->z, &ground, &qx, &qy, &qlvl);
    if (rc != R_OK) return rc;
    t[0] = Q[0], t[1] = Q[1], t[2] = ground - s * md->bbox_min[2];
    lightz = t[2] + s * L[2];
    if (fabsf(lightz - (float)(g->z + 1)) > 1.0f + EPS) return R_HEIGHT;   /* the lid's surface is z + 1 */
    make_matrix(mat, theta, s, t);
    {
        float pg;
        int px, py, pl = 0, prc = ground_foot(m, P[0], P[1], g->z, &pg, &px, &py, &pl);
        *bfx = prc == R_OFFMAP || prc == R_NOGROUND ? -1 : px, *bfy = py, *bglvl = pl;
    }
    return R_OK;
}

static void count_reason(g3o_place_t *p, int rc)
{
    switch (rc) {
    case R_ROAD: p->road++; break;
    case R_SOLID: p->solid++; break;
    case R_OFFMAP: p->offmap++; break;
    case R_NOGROUND: p->noground++; break;
    case R_HEIGHT: p->height++; break;
    case R_NOMODEL: p->nomodel++; break;
    case R_REACH: p->reach++; break;
    case R_WALL: p->wall++; break;
    default: break;
    }
}

static uint16_t chunk_of(int x, int y) { return (uint16_t)((y >> 4) * 16 + (x >> 4)); }

/* The column of the group's pole point P (the mean of its tiles' pole points, as fit_lamp takes it): 1, or 0 off the map. */
static int pole_cell(const g3o_tile_rule_t *r, const grp_t *g, int *cx, int *cy)
{
    float P[2] = { 0, 0 };
    int k;
    for (k = 0; k < g->n; k++) {
        float q[2];
        tile_to_block(g->word[k], r->pole, q);
        P[0] += ((float)g->x[k] + q[0]) / (float)g->n, P[1] += ((float)g->y[k] + q[1]) / (float)g->n;
    }
    if (!(P[0] >= 0 && P[1] >= 0 && P[0] < 256 && P[1] < 256)) return 0;
    *cx = (int)P[0], *cy = (int)P[1];
    return 1;
}

/* GTA2's pole: its column's sides of the rule's listed tiles, from the ground's next level to the lamp's. */
static void hide_below(g3o_place_t *p, const v3d_dmap_t *m, const g3o_below_t *b)
{
    int j, e, k;
    for (j = b->z0; j <= b->z1; j++) {
        const uint8_t *blk = v3d_block(m, b->x, b->y, j);
        if (!blk) continue;
        for (e = 0; e < 4; e++) {
            unsigned tile = u16at(blk + 2 * e) & 0x3FF;
            for (k = 0; k < b->rule->nbelow; k++)
                if (b->rule->below[k] == tile) { hide(p, b->x, b->y, j, V3D_LEFT + e); break; }
        }
    }
}

/* ---- through a drawn face (Task 10) ----
 * A face the lamp's model would pass through: a plain block's side at its edge (left x, right x + 1, top y, bottom
 * y + 1; levels z to z + 1) or its flat lid (z + 1), as gta2_view3d_map.c's box_sides and lid draw them (codes 0, 62
 * and 63; a slope's, a diagonal's or a partial block's faces are not looked at). Not the group's own lids (the lamp
 * hides them) nor another floating lid of the rule's tile (a neighbouring lamp card, hidden when its own lamp stands:
 * wil's 203 pairs back to back at (171-172, 198-199)), not a side of one of the rule's `below` tiles (GTA2's pole, hidden with it), nor a face an earlier
 * placement hid. */
typedef struct {
    int axis;                       /* the plane: 0 x = c, 1 y = c, 2 z = c (a lid) */
    float c, a0, b0;                /* the face: [a0, a0 + 1] x [b0, b0 + 1] in the plane's other two axes, in order */
} face_t;

#define MAX_FACES 64

static int has_tile_word(unsigned w) { unsigned t = w & 0x3FF; return t != 0 && t != 1023; }

static int below_tile(const g3o_tile_rule_t *r, unsigned tile)
{
    int k;
    for (k = 0; k < r->nbelow; k++)
        if (r->below[k] == tile) return 1;
    return 0;
}

static int own_lid(const grp_t *g, int x, int y, int z)
{
    int k;
    for (k = 0; k < g->n; k++)
        if (g->x[k] == x && g->y[k] == y && g->z == z) return 1;
    return 0;
}

/* The drawn faces in the cells the box lo..hi (world) touches, at most MAX_FACES (the rest not looked at). */
static int faces_near(const g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const grp_t *g, const float lo[3],
                      const float hi[3], face_t *f)
{
    int n = 0, X, Y, Z, e;
    int x0 = (int)floorf(lo[0]), x1 = (int)floorf(hi[0]), y0 = (int)floorf(lo[1]), y1 = (int)floorf(hi[1]);
    int z0 = (int)floorf(lo[2]) - 1, z1 = (int)floorf(hi[2]);
    if (z0 < 0) z0 = 0;
    if (z1 > 7) z1 = 7;
    for (Y = y0; Y <= y1; Y++)
        for (X = x0; X <= x1; X++)
            for (Z = z0; Z <= z1; Z++) {
                const uint8_t *b = v3d_block(m, X, Y, Z);
                int code;
                if (!b) continue;
                code = b[11] >> 2;
                if (code != 0 && code < 62) continue;
                if (has_tile_word(u16at(b + 8)) && !own_lid(g, X, Y, Z) &&
                    !((u16at(b + 8) & 0x3FF) == (unsigned)r->tile && floating_word(m, X, Y, Z) >= 0) && !g3o_skip((void *)p, X, Y, Z, V3D_LID) &&
                    (float)(Z + 1) > lo[2] && (float)(Z + 1) < hi[2] && n < MAX_FACES)
                    f[n++] = (face_t){ 2, (float)(Z + 1), (float)X, (float)Y };
                for (e = 0; e < 4; e++) {
                    unsigned w = u16at(b + 2 * e);
                    if (!has_tile_word(w) || below_tile(r, w & 0x3FF) || g3o_skip((void *)p, X, Y, Z, V3D_LEFT + e) || n >= MAX_FACES)
                        continue;
                    if (e < 2) f[n++] = (face_t){ 0, (float)(X + e), (float)Y, (float)Z };
                    else f[n++] = (face_t){ 1, (float)(Y + e - 2), (float)X, (float)Z };
                }
            }
    return n;
}

/* Does the triangle w cross the face f inside its square (a hair in from its edges)? Its cut by f's plane, a segment,
 * clipped to the square (Liang-Barsky). */
static int tri_crosses(const float w[3][3], const face_t *f)
{
    static const int OA[3] = { 1, 0, 0 }, OB[3] = { 2, 2, 1 };       /* the plane's other two axes */
    float d[3], pt[3][2], t0 = 0, t1 = 1;
    int j, np = 0, pos = 0, neg = 0, a = OA[f->axis], b = OB[f->axis];
    for (j = 0; j < 3; j++) {
        d[j] = w[j][f->axis] - f->c;
        pos |= d[j] > EPS, neg |= d[j] < -EPS;
    }
    if (!pos || !neg) return 0;
    for (j = 0; j < 3 && np < 2; j++) {
        int k = (j + 1) % 3;
        if ((d[j] > 0) == (d[k] > 0) || fabsf(d[j] - d[k]) < 1e-9f) continue;
        float t = d[j] / (d[j] - d[k]);
        pt[np][0] = w[j][a] + (w[k][a] - w[j][a]) * t, pt[np][1] = w[j][b] + (w[k][b] - w[j][b]) * t;
        np++;
    }
    if (np < 2) return 0;
    {
        const float m = 1e-3f, lo[2] = { f->a0 + m, f->b0 + m }, hi[2] = { f->a0 + 1 - m, f->b0 + 1 - m };
        float dl[2] = { pt[1][0] - pt[0][0], pt[1][1] - pt[0][1] };
        for (j = 0; j < 2; j++) {
            float pp[2] = { -dl[j], dl[j] }, q[2] = { pt[0][j] - lo[j], hi[j] - pt[0][j] };
            for (int s = 0; s < 2; s++) {
                if (fabsf(pp[s]) < 1e-9f) {
                    if (q[s] < 0) return 0;
                } else {
                    float r = q[s] / pp[s];
                    if (pp[s] < 0) { if (r > t1) return 0; if (r > t0) t0 = r; }
                    else { if (r < t0) return 0; if (r < t1) t1 = r; }
                }
            }
        }
    }
    return t0 <= t1;
}

/* ---- a lamp's head (Task 10's hung traffic heads; Task 11's hung lamps) ----
 * The head is the triangles whose three vertices lie within the box of the model's lights grown by G3O_HEAD_GROW.
 * g3o_head_tris, g3o_head_box and through_face's head check take them by head_bounds and head_tri, sub by sub. */

/* The box of md's lights grown by G3O_HEAD_GROW (model units): 0 when md has no lights. */
static int head_bounds(const g3o_model_t *md, float lo[3], float hi[3])
{
    if (!md->nlights) return 0;
    for (int j = 0; j < 3; j++) lo[j] = 1e30f, hi[j] = -1e30f;
    for (uint32_t k = 0; k < md->nlights; k++)
        for (int j = 0; j < 3; j++) lo[j] = fminf(lo[j], md->lights[k].pos[j]), hi[j] = fmaxf(hi[j], md->lights[k].pos[j]);
    for (int j = 0; j < 3; j++) lo[j] -= G3O_HEAD_GROW, hi[j] += G3O_HEAD_GROW;
    return 1;
}

/* Whether the triangle at a->idx[i], [i + 1], [i + 2] is the head's: its three vertices within lo..hi. */
static int head_tri(const g3o_atomic_t *a, uint32_t i, const float lo[3], const float hi[3])
{
    for (int c = 0; c < 3; c++) {
        uint32_t vi = a->idx[i + c];
        if (vi >= a->nverts) return 0;
        for (int j = 0; j < 3; j++)
            if (!(a->verts[vi].pos[j] >= lo[j] && a->verts[vi].pos[j] <= hi[j])) return 0;
    }
    return 1;
}

/* The triangles of sub si, as the head's loops walk them: i from first, while a whole triangle fits in the sub and in the
 * atomic. */
#define FOR_SUB_TRIS(a, si, i) \
    for (uint32_t i = (a)->subs[si].first; i + 2 < (a)->subs[si].first + (a)->subs[si].count && i + 2 < (a)->nidx; i += 3)

/* Whether the triangle at->idx[t..] at mat goes more than G3O_THROUGH past one of the faces f it crosses (past a side away
 * from ref, the world xy the lamp holds on to: the model's origin, or a hung head's light; above a lid). */
static int tri_through(const g3o_atomic_t *at, uint32_t t, const float mat[12], const float ref[2], const face_t *f, int nf)
{
    float w[3][3];
    int k, i;
    for (k = 0; k < 3; k++) {
        const float *q = at->verts[at->idx[t + k]].pos;
        for (i = 0; i < 3; i++) w[k][i] = mat[4 * i] * q[0] + mat[4 * i + 1] * q[1] + mat[4 * i + 2] * q[2] + mat[4 * i + 3];
    }
    for (i = 0; i < nf; i++) {
        float far = f[i].axis == 2 ? 1.0f : ref[f[i].axis] < f[i].c ? 1.0f : -1.0f, depth = 0;
        if (!tri_crosses(w, &f[i])) continue;
        for (k = 0; k < 3; k++) depth = fmaxf(depth, far * (w[k][f[i].axis] - f[i].c));
        if (depth > G3O_THROUGH) return 1;
    }
    return 0;
}

/* R_WALL when the lamp's model, at mat, goes more than G3O_THROUGH past a drawn face it crosses: past a side away from
 * its base, above a lid; else R_OK. Looked at only where the model's box meets a drawn face. head: the head's triangles
 * alone (a hung lamp, Task 11), looked at where their box meets a face, past a side away from the head's light (Task 11's
 * review, Minor 3: the origin is the absent GTA III pole's foot, which may lie across the face from the head). */
static int through_face(const g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const grp_t *g,
                        const g3o_model_t *md, int atomic, const float mat[12], int head)
{
    const g3o_atomic_t *at = &md->atomics[atomic];
    face_t f[MAX_FACES];
    float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }, blo[3], bhi[3], glo[3], ghi[3], ref[2] = { mat[3], mat[7] };
    int nf, k, i;
    if (!head) memcpy(blo, md->bbox_min, sizeof blo), memcpy(bhi, md->bbox_max, sizeof bhi);
    else if (!g3o_head_box(md, atomic, blo, bhi) || !head_bounds(md, glo, ghi)) return R_OK;   /* no head: nothing to cross */
    for (k = 0; k < 8; k++) {
        float q[3] = { k & 1 ? bhi[0] : blo[0], k & 2 ? bhi[1] : blo[1], k & 4 ? bhi[2] : blo[2] };
        for (i = 0; i < 3; i++) {
            float v = mat[4 * i] * q[0] + mat[4 * i + 1] * q[1] + mat[4 * i + 2] * q[2] + mat[4 * i + 3];
            if (v < lo[i]) lo[i] = v;
            if (v > hi[i]) hi[i] = v;
        }
    }
    nf = faces_near(p, m, r, g, lo, hi, f);
    if (!nf) return R_OK;
    if (!head) {
        for (uint32_t t = 0; t + 2 < at->nidx; t += 3)
            if (tri_through(at, t, mat, ref, f, nf)) return R_WALL;
        return R_OK;
    }
    {
        float L[3];
        light_mean(md, L);
        for (i = 0; i < 2; i++) ref[i] = mat[4 * i] * L[0] + mat[4 * i + 1] * L[1] + mat[4 * i + 2] * L[2] + mat[4 * i + 3];
    }
    for (uint32_t si = 0; si < at->nsub; si++)
        FOR_SUB_TRIS(at, si, t)
            if (head_tri(at, t, glo, ghi) && tri_through(at, t, mat, ref, f, nf)) return R_WALL;
    return R_OK;
}

/* Where a hung head's top goes (Task 12): the lid's surface z + 1 (Task 11's), the block's bottom z (under a beam), or an
 * open slope's lowest height over the head's footprint. */
enum { HANG_LID, HANG_UNDER, HANG_SLOPE };

static int nheads(const g3o_tile_rule_t *r) { return r->nheads ? r->nheads : 1; }

/* A lamp hangs its head at its place (the owner's "3D pendurado", Task 11, and "Embaixo da viga", Task 12): turned as the
 * fit turns it (lamp_turn), its lights' mean on each head point (the rule's heads, else at; a pair's: the mean of its
 * tiles'), the top of its head at anchor's height. A `heads` line hangs its two heads on every hung tile, a no-ground
 * lid's and a solid block's included. Each instance's light is light (0..3), or the lamp tile's own (bits 10-11 of its
 * lid word) when light < 0. All its heads go in, or none: R_OK, the instances added and its lids hidden, with no `below`
 * entry (GTA2's pole stays); else nothing changes and the reason is returned: R_NOMODEL (no head triangle), R_WALL (a
 * head would go through a drawn face) or R_FULL (the pool cannot hold all its heads). The caller counts. */
static int hang_lamp(g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_model_t *md, const grp_t *g,
                     int anchor, int light)
{
    float A[2], P[2], L[3], lw[2], theta, mats[2][12], lo[3], hi[3];
    int nh = nheads(r), h, k;
    if (!g3o_head_box(md, md->whole, lo, hi)) return R_NOMODEL;
    theta = lamp_turn(r, md, g, A, P, L, lw);
    for (h = 0; h < nh; h++) {
        float pt[2] = { A[0], A[1] }, top = anchor == HANG_UNDER ? (float)g->z : (float)(g->z + 1);
        if (r->nheads) {
            pt[0] = pt[1] = 0;
            for (k = 0; k < g->n; k++) {
                float q[2];
                tile_to_block(g->word[k], r->heads[h], q);
                pt[0] += ((float)g->x[k] + q[0]) / (float)g->n, pt[1] += ((float)g->y[k] + q[1]) / (float)g->n;
            }
        }
        if (g3o_lamp_hang(md, md->whole, theta, pt, top, mats[h]) != R_OK) return R_NOMODEL;
        if (anchor == HANG_SLOPE) {                         /* the slope's lid over the turned head box's four xy corners */
            const uint8_t *b = v3d_block(m, g->x[0], g->y[0], g->z);
            int code = b ? b[11] >> 2 : 0;
            float low = 1.0f;
            for (k = 0; k < 4 && code >= 1 && code <= 44; k++) {
                float q[2] = { k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1] }, w[2];
                for (int i = 0; i < 2; i++) w[i] = mats[h][4 * i] * q[0] + mats[h][4 * i + 1] * q[1] + mats[h][4 * i + 3];
                w[0] = fminf(fmaxf(w[0] - (float)g->x[0], 0.0f), 1.0f), w[1] = fminf(fmaxf(w[1] - (float)g->y[0], 0.0f), 1.0f);
                low = fminf(low, slope_h(code, w[0], w[1]));
            }
            g3o_lamp_hang(md, md->whole, theta, pt, (float)g->z + low, mats[h]);
        }
        if (through_face(p, m, r, g, md, md->whole, mats[h], 1) != R_OK) return R_WALL;
    }
    if (p->n + (uint32_t)nh > p->cap) return R_FULL;
    for (h = 0; h < nh; h++) {
        g3o_inst_t *in = &p->inst[p->n++];
        memset(in, 0, sizeof *in);
        in->model = md;
        in->atomic = md->whole;
        memcpy(in->m, mats[h], sizeof mats[h]);
        in->chunk = chunk_of(g->x[0], g->y[0]);
        in->chunk2 = chunk_of(g->x[g->n - 1], g->y[g->n - 1]);
        in->hung = 1;
        in->light = (uint8_t)(light < 0 ? g->word[0] >> 10 & 3 : (unsigned)light & 3);
    }
    for (k = 0; k < g->n; k++) hide(p, g->x[k], g->y[k], g->z, V3D_LID);
    return R_OK;
}

/* A lamp: placed, its lid hidden and its pole's sides kept for later (hide_below, once every lamp is judged); or not
 * standing (the fit's reason counted; nocol: its column has no ground, no fit judged), its head then hung (hang_lamp, at
 * the lid's surface, the tile's light) or its tile kept, and its pole point's column keeps GTA2's pole for every lamp
 * (Ruling L: a lamp card or a hung head is never left without its pole). */
static void place_lamp(g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_cache_t *c, const grp_t *g,
                       int nocol)
{
    enum { NOT_JUDGED = -2 };
    const g3o_model_t *md = pick_model(r, c, g->x[0], g->y[0], g->z);
    float mat[12];
    int fx = 0, fy = 0, glvl = 0, rc = R_OK, k, pcx = 0, pcy = 0;
    if (!md || !md->nlights) p->nomodel++, rc = R_NOMODEL;
    else if (p->n >= p->cap) p->full++, rc = R_FULL;
    else if (nocol) rc = NOT_JUDGED;
    else if ((rc = fit_lamp(m, r, md, g, mat, &fx, &fy, &glvl)) != R_OK) count_reason(p, rc);
    else if ((rc = through_face(p, m, r, g, md, md->whole, mat, 0)) != R_OK) count_reason(p, rc);
    if (rc != R_OK) {
        if (rc != R_NOMODEL && rc != R_FULL) {
            int h = hang_lamp(p, m, r, md, g, HANG_LID, -1);
            if (h == R_OK) p->hung++, p->hung_heads += (uint32_t)nheads(r), p->hung_nocol += nocol != 0;
            else if (h == R_WALL) p->keep_wall++;
            else if (h == R_FULL) p->full++;
            else p->keep_nohead++;
        }
        if (pole_cell(r, g, &pcx, &pcy)) p->pole_left[pcy * 256 + pcx] = 1;
        return;
    }
    {
        g3o_inst_t *in = &p->inst[p->n++];
        memset(in, 0, sizeof *in);
        in->model = md;
        in->atomic = md->whole;
        memcpy(in->m, mat, sizeof mat);
        in->chunk = chunk_of(g->x[0], g->y[0]);
        in->chunk2 = chunk_of(g->x[g->n - 1], g->y[g->n - 1]);
        p->placed++;
    }
    for (k = 0; k < g->n; k++) hide(p, g->x[k], g->y[k], g->z, V3D_LID);
    if (fx >= 0 && r->nbelow) {
        g3o_below_t *b = &p->below[p->nbelow++];        /* at most one a placed lamp: below has cap entries */
        b->rule = r, b->x = (uint8_t)fx, b->y = (uint8_t)fy, b->z0 = (uint8_t)(glvl + 1), b->z1 = (uint8_t)g->z;
    }
}

/* ---- the lamps on solid blocks (Task 12, the owner's "Embaixo da viga") ---- */

#define FLAT_BIT 0x1000u                                /* a face word's flat bit: its picture on transparent texels */

/* Room under the block (x, y, z) for a head hung at its bottom: the level under it is air, or a block of ground type 0
 * with no lid tile and a plain shape (code 0, 62 or 63): side faces only. */
static int room_under(const v3d_dmap_t *m, int x, int y, int z)
{
    const uint8_t *b;
    int code;
    if (z < 1) return 0;
    b = v3d_block(m, x, y, z - 1);
    if (!b) return 1;
    code = b[11] >> 2;
    return (b[11] & 3) == 0 && !has_tile_word(u16at(b + 8)) && (code == 0 || code == 62 || code == 63);
}

/* The road's light under (px, py) (Task 10's hung traffic heads' rule): bits 10-11 of the lid word of the ground there,
 * road, pavement or field, from the level zl down (ground_foot); 0 with no ground. The block's own level: a flat block's
 * top is over zl + 0.5, so the lamp's own block is never its ground. */
static int road_light(const v3d_dmap_t *m, float px, float py, int zl)
{
    float gz;
    int fx, fy, glvl = 0, rc = ground_foot(m, px, py, zl, &gz, &fx, &fy, &glvl);
    const uint8_t *b = rc == R_OFFMAP || rc == R_NOGROUND ? NULL : v3d_block(m, fx, fy, glvl);
    return b ? (int)(u16at(b + 8) >> 10 & 3) : 0;
}

/* A lamp rule's lid at (x, y, z) on a block that floating_word refuses (drawn sides, a slope or a ground type): its heads
 * hung, never standing, one per tile or a `heads` line's two (no pairing), xy and turn as hang_lamp's. In order:
 *  1. the opaque test: a lamp lid with no flat bit has a real surface under the lamp (nf_opaque, kept);
 *  2. the model: missing, no lights or no head triangle (nf_nomodel, kept);
 *  3. the class: no drawn side and ground type 0 is an open slope (codes 1-44, HANG_SLOPE) or an open lid (HANG_LID);
 *     every drawn side one of the rule's `below` tiles and ground type 0 is GTA2's pole column's own top (HANG_LID);
 *     anything else is a beam or a block, hung under it (HANG_UNDER) when room_under says so;
 *  4. a beam or block with no room under it, or whose head would cross a drawn face there, hangs under its own top
 *     (HANG_LID) when GTA2 draws it see-through: ground type 0, every drawn side flat or the reverse of a flat side;
 *     else nf_noroom (kept), as is any head that would cross a drawn face at its anchor;
 *  5. the counts: nf, and nf_under or nf_top with nf_heads, or the reason kept (R_FULL: nf_full).
 * Its pole point's column keeps GTA2's pole (Ruling L), hung or kept; no `below` entry. Its light is the road's under its
 * first head point (every head point lies in the lamp's own cell, so its column is the others'). Returns the heads
 * hung, 0 when its tile stays. */
static int nf_lamp(g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_cache_t *c, int x, int y, int z)
{
    const uint8_t *b = v3d_block(m, x, y, z);
    unsigned word = u16at(b + 8);
    const grp_t g = { 1, { x, 0 }, { y, 0 }, z, { word, 0 } };
    const g3o_model_t *md;
    float lo[3], hi[3], q[2];
    int pcx, pcy, e, drawn = 0, poles = 0, seethru = (b[11] & 3) == 0, anchor, rc, light, code = b[11] >> 2;
    p->nf++;
    if (pole_cell(r, &g, &pcx, &pcy)) p->pole_left[pcy * 256 + pcx] = 1;
    if (!(word & FLAT_BIT)) { p->nf_opaque++; return 0; }
    md = pick_model(r, c, x, y, z);
    if (!md || !md->nlights || !g3o_head_box(md, md->whole, lo, hi)) { p->nf_nomodel++; return 0; }
    for (e = 0; e < 4; e++) {
        unsigned w = u16at(b + 2 * e), o = u16at(b + 2 * (e ^ 1));   /* the side and its opposite: L-R, T-B */
        if (!has_tile_word(w)) continue;
        drawn++;
        poles += below_tile(r, w & 0x3FF);
        if (!(w & FLAT_BIT) && !(has_tile_word(o) && (o & FLAT_BIT))) seethru = 0;
    }
    if (!drawn && !(b[11] & 3)) anchor = code >= 1 && code <= 44 ? HANG_SLOPE : HANG_LID;
    else if (drawn && poles == drawn && !(b[11] & 3)) anchor = HANG_LID;
    else anchor = room_under(m, x, y, z) ? HANG_UNDER : -1;
    tile_to_block(word, r->nheads ? r->heads[0] : r->at, q);
    light = road_light(m, (float)x + q[0], (float)y + q[1], z);
    rc = anchor < 0 ? R_WALL : hang_lamp(p, m, r, md, &g, anchor, light);
    if (rc == R_WALL && (anchor == HANG_UNDER || anchor < 0) && seethru) rc = hang_lamp(p, m, r, md, &g, anchor = HANG_LID, light);
    if (rc == R_OK) {
        if (anchor == HANG_UNDER) p->nf_under++;
        else p->nf_top++;
        p->nf_heads += (uint32_t)nheads(r);
        return nheads(r);
    }
    if (rc == R_FULL) p->nf_full++;
    else p->nf_noroom++;                                      /* R_WALL: R_NOMODEL cannot be, the head was measured above */
    return 0;
}

/* One tree of a patch: its trunk on the block corner (cx, cy), the crown's centre, at the level z. R_OK, and with commit
 * the instance is added. The foot is checked in the block south-east of the corner, as ground_foot takes it. */
static int place_tree(g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_cache_t *c, int cx, int cy,
                      int z, int commit)
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    const g3o_model_t *md = pick_model(r, c, cx, cy, z);
    float g, t[3], mat[12];
    int fx, fy, glvl, rc;
    if (!md) return R_NOMODEL;
    rc = ground_foot(m, (float)cx, (float)cy, z, &g, &fx, &fy, &glvl);
    if (rc != R_OK) return rc;
    if (commit) {
        g3o_inst_t *in = &p->inst[p->n++];
        t[0] = (float)cx, t[1] = (float)cy, t[2] = g - s * md->bbox_min[2];
        make_matrix(mat, r->yaw * 3.14159265358979f / 180.0f, s, t);
        memset(in, 0, sizeof *in);
        in->model = md;
        in->atomic = md->whole;
        memcpy(in->m, mat, sizeof mat);
        in->chunk = in->chunk2 = chunk_of(cx, cy);
        p->placed++;
    }
    return R_OK;
}

/* The crown corner of the canopy tile at (x, y, z): the block corner the crown's centre falls on. The canopy picture
 * is a quarter crown centred on the tile's bottom-right corner (u 1, v 1); the face's flip and rotation take that
 * corner to one of the block's four. */
static void crown_corner(const v3d_dmap_t *m, int x, int y, int z, int *cx, int *cy)
{
    static const float C[2] = { 1.0f, 1.0f };
    float o[2];
    tile_to_block((unsigned)floating_word(m, x, y, z), C, o);
    *cx = x + (o[0] > 0.5f), *cy = y + (o[1] > 0.5f);
}

/* The tiles of the current patch (state 2) among the four blocks round the corner (cx, cy) whose crown corner it is;
 * *first is set when (x, y) is the first of them (NW, NE, SW, SE). */
static int crown_tiles(const g3o_place_t *p, const v3d_dmap_t *m, int cx, int cy, int z, int x, int y, int *first)
{
    int k, cnt = 0, ax, ay;
    *first = 0;
    for (k = 0; k < 4; k++) {
        int tx = cx - 1 + (k & 1), ty = cy - 1 + (k >> 1);
        if (tx < 0 || ty < 0 || tx > 255 || ty > 255 || p->state[cell_id(tx, ty, z)] != 2) continue;
        crown_corner(m, tx, ty, z, &ax, &ay);
        if (ax != cx || ay != cy) continue;
        if (!cnt++) *first = tx == x && ty == y;
    }
    return cnt;
}

/* The patch in p->queue[0..n). A crown is a block corner that at least two of the patch's tiles have as their crown
 * corner (GTA2 draws a tree as four tiles round it; the real maps have crowns of 4, 3 and 2 tiles and none of 1). Each
 * crown gets one tree, its trunk on the corner, placed by the crown's first tile. A tile that shares its crown corner
 * with no other tile is a stray: the patch is not all crowns, so it keeps its tiles (*stray counts them, and no tree is
 * checked). Pass 1 (commit 0) checks the feet and counts each refused tree's reason; pass 2 places. */
static int patch_trees(g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_cache_t *c, uint32_t n,
                       int commit, uint32_t *ntrees, uint32_t *stray)
{
    uint32_t i, refused = 0;
    int pass;
    *ntrees = *stray = 0;
    for (pass = 0; pass < 2; pass++)                       /* strays first: then the trees, only when there are none */
        for (i = 0; i < n; i++) {
            uint32_t id = p->queue[i];
            int z = (int)(id & 7), x = (int)((id >> 3) & 255), y = (int)(id >> 11), cx, cy, first;
            crown_corner(m, x, y, z, &cx, &cy);
            if (crown_tiles(p, m, cx, cy, z, x, y, &first) < 2) {
                if (!pass) (*stray)++;
                continue;
            }
            if (!pass || *stray || !first) continue;
            (*ntrees)++;
            if (commit) place_tree(p, m, r, c, cx, cy, z, 1);
            else {
                int rc = place_tree(p, m, r, c, cx, cy, z, 0);
                if (rc != R_OK) { count_reason(p, rc); refused++; }
            }
        }
    return (int)refused;
}

/* GTA2's spire on a canopy lid (x, y, z): the block over it, a 3-sided diagonal slope (codes 49-52, lid tile 1023) that
 * rises to the crown's centre (gta2_view3d_map.c's mode 2: its sloped face is drawn as its left or right side, its walls
 * as the sides on the edges at its top corner); all four of its side kinds are hidden with the lid. Anything else
 * there is left. */
static void hide_spire(g3o_place_t *p, const v3d_dmap_t *m, int x, int y, int z)
{
    const uint8_t *b = z < 7 ? v3d_block(m, x, y, z + 1) : NULL;
    int code, e;
    if (!b) return;
    code = b[11] >> 2;
    if (code < 49 || code > 52 || (u16at(b + 8) & 0x3FF) != 1023) return;
    for (e = 0; e < 4; e++) hide(p, x, y, z + 1, V3D_LEFT + e);
}

static void place_patch(g3o_place_t *p, const v3d_dmap_t *m, const g3o_tile_rule_t *r, const g3o_cache_t *c, uint32_t n)
{
    uint32_t ntrees, stray, i;
    int refused = patch_trees(p, m, r, c, n, 0, &ntrees, &stray);
    if (stray) { p->patch_stray++; return; }
    if (!ntrees) return;
    if (refused) { p->patch_partial++; return; }
    if (p->n + ntrees > p->cap) { p->full++; return; }
    patch_trees(p, m, r, c, n, 1, &ntrees, &stray);
    for (i = 0; i < n; i++) {
        uint32_t id = p->queue[i];
        hide(p, (int)((id >> 3) & 255), (int)(id >> 11), (int)(id & 7), V3D_LID);
        hide_spire(p, m, (int)((id >> 3) & 255), (int)(id >> 11), (int)(id & 7));
    }
}

int g3o_place_map(g3o_place_t *p, const v3d_dmap_t *m, const g3o_table_t *t, const char *style, const g3o_cache_t *c)
{
    int x, y, z;
    if (!p || !p->skip) return 0;
    memset(p->skip, 0, NCELL);
    memset(p->state, 0, NCELL);
    memset(p->pole_left, 0, 256 * 256);
    p->n = p->placed = p->road = p->solid = p->offmap = p->noground = p->height = p->nomodel = p->reach = p->wall = p->patch_partial = p->patch_stray = p->full = 0;
    p->pole_kept = p->nbelow = 0;
    p->hung = p->hung_heads = p->hung_nocol = p->keep_nohead = p->keep_wall = 0;
    p->nf = p->nf_under = p->nf_top = p->nf_heads = p->nf_noroom = p->nf_opaque = p->nf_nomodel = p->nf_full = p->nf_deep = 0;
    if (!m || !t || !style || !c) return 0;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++)
            for (z = 0; z < 8; z++) {
                int w = floating_word(m, x, y, z);
                const g3o_tile_rule_t *r;
                grp_t g;
                if (w < 0 || p->state[cell_id(x, y, z)]) continue;
                r = g3o_tile_rule(t, style, w & 0x3FF);
                if (!r) continue;
                if (!floating_ok(m, x, y, z)) {             /* no ground in the column: a lamp hangs alone (Task 11), */
                    if (r->group == G3O_PATCH) continue;    /* a canopy is left */
                    g.n = 1, g.x[0] = x, g.y[0] = y, g.z = z, g.word[0] = (unsigned)w;
                    p->state[cell_id(x, y, z)] = 1;
                    place_lamp(p, m, r, c, &g, 1);
                    continue;
                }
                if (r->group == G3O_PATCH) {
                    uint32_t head = 0, tail = 0;
                    p->queue[tail++] = cell_id(x, y, z);
                    p->state[cell_id(x, y, z)] = 2;
                    while (head < tail) {                   /* 4-connected, one level, the same rule */
                        uint32_t id = p->queue[head++];
                        int cx = (int)((id >> 3) & 255), cy = (int)(id >> 11), k;
                        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
                        for (k = 0; k < 4; k++) {
                            int nx = cx + DX[k], ny = cy + DY[k], nw;
                            if ((unsigned)nx > 255 || (unsigned)ny > 255 || p->state[cell_id(nx, ny, z)]) continue;
                            nw = floating_lid(m, nx, ny, z);
                            if (nw < 0 || g3o_tile_rule(t, style, nw & 0x3FF) != r) continue;
                            p->state[cell_id(nx, ny, z)] = 2;
                            p->queue[tail++] = cell_id(nx, ny, z);
                        }
                    }
                    place_patch(p, m, r, c, tail);
                    for (uint32_t i = 0; i < tail; i++) p->state[p->queue[i]] = 3;
                    continue;
                }
                g.n = 1, g.x[0] = x, g.y[0] = y, g.z = z, g.word[0] = (unsigned)w;
                p->state[cell_id(x, y, z)] = 1;
                if (r->group == G3O_PAIR) {                 /* the east neighbour of the same tile, else the south one */
                    static const int PX[2] = { 1, 0 }, PY[2] = { 0, 1 };
                    for (int k = 0; k < 2; k++) {
                        int nx = x + PX[k], ny = y + PY[k], nw;
                        if (nx > 255 || ny > 255 || p->state[cell_id(nx, ny, z)]) continue;
                        nw = floating_lid(m, nx, ny, z);
                        if (nw < 0 || (nw & 0x3FF) != (w & 0x3FF)) continue;
                        p->state[cell_id(nx, ny, z)] = 1;
                        g.n = 2, g.x[1] = nx, g.y[1] = ny, g.word[1] = (unsigned)nw;
                        break;
                    }
                }
                place_lamp(p, m, r, c, &g, 0);
            }
    /* Task 12: the lamp tiles on solid blocks, after every floating lid is judged, so that Task 11's lamps are placed,
     * hung and kept exactly as without them (no face they hide is seen by a floating lamp's wall check) */
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++)
            for (z = 0; z < 8; z++) {
                const uint8_t *b = v3d_block(m, x, y, z);
                const g3o_tile_rule_t *r;
                if (!b || !has_tile_word(u16at(b + 8)) || floating_word(m, x, y, z) >= 0) continue;
                r = g3o_tile_rule(t, style, u16at(b + 8) & 0x3FF);
                if (r && r->role == G3O_LAMP) nf_lamp(p, m, r, c, x, y, z);
            }
    for (uint32_t i = 0; i < p->nbelow; i++) {        /* Ruling L: the pole goes only when every lamp whose pole point is in it was placed */
        if (p->pole_left[p->below[i].y * 256 + p->below[i].x]) p->pole_kept++;
        else hide_below(p, m, &p->below[i]);
    }
    for (uint32_t i = 0; i < p->n; i++) {             /* the hung heads whose light is too high over the ground for a pool */
        const g3o_inst_t *in = &p->inst[i];
        float L[3], w[3], gz;
        if (!in->hung) continue;
        light_mean(in->model, L);
        for (int k = 0; k < 3; k++) w[k] = in->m[4 * k] * L[0] + in->m[4 * k + 1] * L[1] + in->m[4 * k + 2] * L[2] + in->m[4 * k + 3];
        if (v3d_ground_z(m, w[0], w[1], w[2], &gz) != 0) p->nf_deep++;
    }
    return (int)p->n;
}

/* ---- a loose object's matrix, a traffic light's fit ------------------------- */

const char *g3o_fit_reason(int rc)
{
    static const char *const n[G3O_FIT_NREASONS] = { "ok", "road", "solid", "off the map", "no ground", "height", "no model", "reach",
                                                                "wall" };
    return rc >= 0 && rc < G3O_FIT_NREASONS ? n[rc] : "?";
}

void g3o_object_matrix(const g3o_pose_t *p, const float pos[3], float heading, float m[12])
{
    const float s = V3D_PED_BLOCKS_PER_UNIT * (p->scale > 0 ? p->scale : 1.0f);   /* a pickup's g3o_spin_scale */
    const g3o_model_t *md = p->model;
    float cy = cosf(p->yaw), sy = sinf(p->yaw), ct = cosf(p->tilt), st = sinf(p->tilt), py = -1e30f, pz = md->bbox_min[2];
    float a[12], b[12], t[3] = { pos[0], pos[1], pos[2] };
    int k, r, cidx;
    for (k = 0; k < 4; k++) {                           /* the turned box's largest +Y: the edge it tips over */
        float x = k & 1 ? md->bbox_max[0] : md->bbox_min[0], y = k & 2 ? md->bbox_max[1] : md->bbox_min[1];
        float yy = sy * x + cy * y;
        if (yy > py) py = yy;
    }
    /* a = tilt (about the X axis through (., py, pz), the top toward +Y) after yaw (about Z), then the bottom to 0 */
    a[0] = cy,       a[1] = -sy,      a[2] = 0,   a[3] = 0;
    a[4] = ct * sy,  a[5] = ct * cy,  a[6] = st,  a[7] = py - ct * py - st * pz;
    a[8] = -st * sy, a[9] = -st * cy, a[10] = ct, a[11] = pz + st * py - ct * pz - pz;
    make_matrix(b, heading, s, t);                      /* model +Y along the heading's forward, scaled, at pos */
    for (r = 0; r < 3; r++)
        for (cidx = 0; cidx < 4; cidx++)
            m[4 * r + cidx] = b[4 * r] * a[cidx] + b[4 * r + 1] * a[4 + cidx] + b[4 * r + 2] * a[8 + cidx] + (cidx == 3 ? b[4 * r + 3] : 0.0f);
}

/* Whether a pole can stand at p (and 0.1 block either way along dir, off any kerb): pavement or field, no solid
 * block over it up to level zl, on the map. */
static int pole_stands(const v3d_dmap_t *map, const float p[2], const float dir[2], int zl)
{
    float g;
    int fx, fy, gl, k;
    for (k = -1; k <= 1; k++) {
        float q[2] = { p[0] + 0.1f * (float)k * dir[0], p[1] + 0.1f * (float)k * dir[1] };
        if (ground_foot(map, q[0], q[1], zl, &g, &fx, &fy, &gl) != R_OK) return 0;
    }
    return 1;
}

/* A signal's pole (the mean of its lowest vertices, B) and lights (their mean, L), and the arm from B to L in the world's
 * xy at turn 0 (lw, blocks): 0 when the model has no lights, no pole or no arm. */
static int signal_arm(const g3o_model_t *md, const g3o_atomic_t *a, float B[2], float L[3], float lw[2])
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    int nb = 0;
    B[0] = B[1] = L[0] = L[1] = L[2] = 0;
    if (!md->nlights) return 0;
    for (uint32_t i = 0; i < a->nverts; i++)            /* the pole: the mean of the lowest vertices */
        if (a->verts[i].pos[2] <= md->bbox_min[2] + 0.25f) B[0] += a->verts[i].pos[0], B[1] += a->verts[i].pos[1], nb++;
    if (!nb) return 0;
    B[0] /= (float)nb, B[1] /= (float)nb;
    for (uint32_t k = 0; k < md->nlights; k++)
        for (int j = 0; j < 3; j++) L[j] += md->lights[k].pos[j] / (float)md->nlights;
    lw[0] = (L[0] - B[0]) * s, lw[1] = -(L[1] - B[1]) * s;   /* the model's arm in the world's xy at turn 0 */
    return hypotf(lw[0], lw[1]) >= 1e-6f;
}

/* The head facing the signal's way, placed by m: the mean of the lights on the signal's side of the heads' middle (the
 * middle itself when none is). */
static void signal_head(const g3o_model_t *md, const float m[12], float heading, float head[3])
{
    float f[2] = { sinf(heading), -cosf(heading) }, H[3] = { 0, 0, 0 }, n = 0;
    for (uint32_t k = 0; k < md->nlights; k++) {
        const float *q = md->lights[k].pos;
        for (int j = 0; j < 3; j++) H[j] += (m[4 * j] * q[0] + m[4 * j + 1] * q[1] + m[4 * j + 2] * q[2] + m[4 * j + 3]) / (float)md->nlights;
    }
    head[0] = head[1] = head[2] = 0;
    for (uint32_t k = 0; k < md->nlights; k++) {        /* the lights on the signal's side of the heads' middle */
        const float *q = md->lights[k].pos;
        float w[3] = { m[0] * q[0] + m[1] * q[1] + m[2] * q[2] + m[3], m[4] * q[0] + m[5] * q[1] + m[6] * q[2] + m[7],
                       m[8] * q[0] + m[9] * q[1] + m[10] * q[2] + m[11] };
        if ((w[0] - H[0]) * f[0] + (w[1] - H[1]) * f[1] <= 1e-4f) continue;
        for (int j = 0; j < 3; j++) head[j] += w[j];
        n++;
    }
    if (n > 0) for (int j = 0; j < 3; j++) head[j] /= n;
    else memcpy(head, H, sizeof H);
}

int g3o_signal_fit(const v3d_dmap_t *map, const g3o_model_t *md, int atomic, const float pos[3], float heading, float m[12],
                   float head[3])
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    const g3o_atomic_t *a;
    float dr[2] = { -cosf(heading), -sinf(heading) }, B[2], L[3];
    float best_e = 2.0f, best_a[2] = { 0, 0 }, P[2], lw[2], bw[2], rb[2], theta, t[3], g, hz, arm;
    int k, zl = (int)floorf(pos[2]), fx, fy, gl, found = 0;
    if (!map || !md || atomic < 0 || atomic >= (int)md->natomics) return R_NOMODEL;
    a = &md->atomics[atomic];
    if (!signal_arm(md, a, B, L, lw)) return R_NOMODEL;
    arm = hypotf(lw[0], lw[1]);
    if (zl < 0) zl = 0;
    if (zl > 7) zl = 7;
    /* The arm runs across the signal's facing, either way (ad, the way from the pole to the heads). The heads hang at
     * pos + e * ad, the pole at pos - (arm - e) * ad: the smallest |e| (up to a block) where the pole stands wins; a
     * tie, the heads on the driver's right of pos (the lanes the signal faces), then ad = the driver's right. */
    for (int step = 0; step <= 50 && !found; step++) {
        float best_side = 0;
        for (int sg = 0; sg < 2; sg++) {                /* e = +step, then -step (0.02 block a step) */
            float e = (sg ? -0.02f : 0.02f) * (float)step;
            if (step == 0 && sg) continue;
            for (k = 0; k < 2; k++) {                   /* ad = the driver's right first, then its left */
                float ad[2] = { k ? -dr[0] : dr[0], k ? -dr[1] : dr[1] }, q[2] = { pos[0] - (arm - e) * ad[0], pos[1] - (arm - e) * ad[1] };
                float side = e * (ad[0] * dr[0] + ad[1] * dr[1]);   /* > 0: the heads on the driver's right of pos */
                if (!pole_stands(map, q, ad, zl)) continue;
                if (!found || (side > 0 && best_side <= 0)) best_e = e, best_a[0] = ad[0], best_a[1] = ad[1], best_side = side;
                found = 1;
            }
        }
    }
    if (!found) return R_REACH;
    P[0] = pos[0] - (arm - best_e) * best_a[0], P[1] = pos[1] - (arm - best_e) * best_a[1];
    theta = atan2f(best_a[1], best_a[0]) - atan2f(lw[1], lw[0]);
    bw[0] = B[0] * s, bw[1] = -B[1] * s;
    turn(theta, bw, rb);
    if (ground_foot(map, P[0], P[1], zl, &g, &fx, &fy, &gl) != R_OK) return R_NOGROUND;   /* checked above: cannot be */
    t[0] = P[0] - rb[0], t[1] = P[1] - rb[1], t[2] = g - s * md->bbox_min[2];
    make_matrix(m, theta, s, t);
    hz = t[2] + s * L[2];
    if (fabsf(hz - pos[2]) > 1.0f + EPS) return R_HEIGHT;
    signal_head(md, m, heading, head);
    return R_OK;
}

int g3o_signal_lamp_of_frame(int frame)
{
    switch (frame) {
    case 549: return G3O_LAMP_TOP;                      /* red */
    case 551: return G3O_LAMP_MIDDLE;                   /* amber */
    case 550: return G3O_LAMP_BOTTOM;                   /* green */
    default: return -1;
    }
}

int g3o_signal_lamp(const g3o_model_t *md, const float m[12], float heading, int lamp, float out[12])
{
    float f[2] = { sinf(heading), -cosf(heading) }, H[2] = { 0, 0 }, w[3][3], tmp[3], r, a[2];
    int n = 0;
    if (!md || !md->nlights || lamp < G3O_LAMP_TOP || lamp > G3O_LAMP_BOTTOM) return 0;
    for (uint32_t k = 0; k < md->nlights; k++) {         /* the heads' middle, as g3o_signal_fit takes it */
        const float *q = md->lights[k].pos;
        H[0] += (m[0] * q[0] + m[1] * q[1] + m[2] * q[2] + m[3]) / (float)md->nlights;
        H[1] += (m[4] * q[0] + m[5] * q[1] + m[6] * q[2] + m[7]) / (float)md->nlights;
    }
    for (uint32_t k = 0; k < md->nlights; k++) {         /* the head facing the signal's way: its lights, top first */
        const float *q = md->lights[k].pos;
        float v[3] = { m[0] * q[0] + m[1] * q[1] + m[2] * q[2] + m[3], m[4] * q[0] + m[5] * q[1] + m[6] * q[2] + m[7],
                       m[8] * q[0] + m[9] * q[1] + m[10] * q[2] + m[11] };
        int j;
        if ((v[0] - H[0]) * f[0] + (v[1] - H[1]) * f[1] <= 1e-4f) continue;
        if (n == 3) return 0;
        for (j = n++; j > 0 && w[j - 1][2] < v[2]; j--) memcpy(w[j], w[j - 1], sizeof w[j]);
        memcpy(w[j], v, sizeof v);
    }
    if (n != 3) return 0;
    for (int k = 1; k < 3; k++)                         /* one above another: a column, the lamps apart */
        if (hypotf(w[k][0] - w[0][0], w[k][1] - w[0][1]) > 0.02f || w[k - 1][2] - w[k][2] < 1e-3f) return 0;
    r = 0.45f * (w[0][2] - w[2][2]) / 2;
    a[0] = -f[1], a[1] = f[0];                          /* across the facing, horizontal */
    memcpy(tmp, w[lamp], sizeof tmp);
    out[0] = r * a[0], out[1] = r * f[0], out[2] = 0, out[3] = tmp[0] + 0.01f * f[0];
    out[4] = r * a[1], out[5] = r * f[1], out[6] = 0, out[7] = tmp[1] + 0.01f * f[1];
    out[8] = 0,        out[9] = 0,        out[10] = r, out[11] = tmp[2];
    return 1;
}

/* ---- the pickups' size and light, the hung heads (Task 10, fix round 1) ---- */

float g3o_spin_scale(const g3o_model_t *md, float w, float h)
{
    float side, img = fmaxf(w, h);
    if (!md || !(w > 0) || !(h > 0) || !isfinite(img)) return 1.0f;
    side = fmaxf(md->bbox_max[0] - md->bbox_min[0], md->bbox_max[1] - md->bbox_min[1]) * V3D_PED_BLOCKS_PER_UNIT;
    if (!(side > 1e-6f)) return 1.0f;
    return img / side;
}

void g3o_spin_sizes_clear(g3o_spin_sizes_t *s)
{
    if (s) memset(s, 0, sizeof *s);
}

float g3o_spin_side(g3o_spin_sizes_t *s, int kind, float w, float h)
{
    float img = fmaxf(w, h);
    int ok = w > 0 && h > 0 && isfinite(img);
    if (!s || kind < 0 || kind >= G3O_KINDS) return img;
    if (ok && img > s->side[kind]) s->side[kind] = img;
    return s->side[kind];
}

int g3o_atomic_prelit(const g3o_atomic_t *a)
{
    if (!a || !a->verts) return 0;
    for (uint32_t i = 0; i < a->nverts; i++)
        if (a->verts[i].prelight[0] | a->verts[i].prelight[1] | a->verts[i].prelight[2]) return 1;
    return 0;
}

g3o_lit_t g3o_object_lit(const g3o_pose_t *p, float ambient, const float card[3])
{
    g3o_lit_t l = { ambient, 0.0f, { 1, 1, 1 } };
    if (p && p->spin) return (g3o_lit_t){ 0.0f, G3O_PICKUP_LIGHT, { 1, 1, 1 } };
    if (!p || !p->unlit || !card || !isfinite(card[0]) || !isfinite(card[1]) || !isfinite(card[2])) return l;
    l.ambient = 0.0f, l.self = 1.0f;                    /* the card's light, as the sprite shader gives it: texel x shade */
    for (int k = 0; k < 3; k++) l.rgb[k] = fminf(fmaxf(card[k], 0.0f), 1.0f);
    return l;
}

float g3o_lit_value(g3o_lit_t l, int k, float prelight, float shade)
{
    return l.self > 0 ? l.self * l.rgb[k] : (prelight + l.ambient) * shade;
}

int g3o_signal_hang(const g3o_model_t *md, int atomic, const float pos[3], float heading, float m[12], float head[3])
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    float dr[2] = { -cosf(heading), -sinf(heading) }, B[2], L[3], lw[2], lr[2], lm[2], theta, t[3];
    if (!md || atomic < 0 || atomic >= (int)md->natomics || !signal_arm(md, &md->atomics[atomic], B, L, lw)) return R_NOMODEL;
    theta = atan2f(dr[1], dr[0]) - atan2f(lw[1], lw[0]);   /* turned as the fit turns a tie: the arm toward dr */
    lm[0] = L[0] * s, lm[1] = -L[1] * s;
    turn(theta, lm, lr);
    t[0] = pos[0] - lr[0], t[1] = pos[1] - lr[1], t[2] = pos[2] - s * L[2];   /* the lights' middle on pos */
    make_matrix(m, theta, s, t);
    signal_head(md, m, heading, head);
    return R_OK;
}

uint32_t g3o_head_tris(const g3o_model_t *md, int atomic, uint32_t *idx, uint32_t cap, uint32_t *sub_first, uint32_t *sub_count)
{
    float lo[3], hi[3];
    const g3o_atomic_t *a;
    uint32_t n = 0;
    if (!md || !idx || atomic < 0 || atomic >= (int)md->natomics || !head_bounds(md, lo, hi)) return 0;
    a = &md->atomics[atomic];
    for (uint32_t si = 0; si < a->nsub; si++) {
        if (sub_first) sub_first[si] = n;
        FOR_SUB_TRIS(a, si, i) {
            if (!head_tri(a, i, lo, hi)) continue;
            if (n + 3 > cap) return 0;
            idx[n] = a->idx[i], idx[n + 1] = a->idx[i + 1], idx[n + 2] = a->idx[i + 2];
            n += 3;
        }
        if (sub_count) sub_count[si] = n - (sub_first ? sub_first[si] : 0);
    }
    return n;
}

uint32_t g3o_head_box(const g3o_model_t *md, int atomic, float lo[3], float hi[3])
{
    float glo[3], ghi[3], blo[3] = { 1e30f, 1e30f, 1e30f }, bhi[3] = { -1e30f, -1e30f, -1e30f };
    const g3o_atomic_t *a;
    uint32_t n = 0;
    if (!md || atomic < 0 || atomic >= (int)md->natomics || !head_bounds(md, glo, ghi)) return 0;
    a = &md->atomics[atomic];
    for (uint32_t si = 0; si < a->nsub; si++)
        FOR_SUB_TRIS(a, si, i) {
            if (!head_tri(a, i, glo, ghi)) continue;
            for (int c = 0; c < 3; c++)
                for (int j = 0; j < 3; j++) {
                    float v = a->verts[a->idx[i + c]].pos[j];
                    blo[j] = fminf(blo[j], v), bhi[j] = fmaxf(bhi[j], v);
                }
            n += 3;
        }
    if (n) memcpy(lo, blo, sizeof blo), memcpy(hi, bhi, sizeof bhi);
    return n;
}

int g3o_lamp_hang(const g3o_model_t *md, int atomic, float theta, const float at[2], float top, float m[12])
{
    const float s = V3D_PED_BLOCKS_PER_UNIT;
    float lo[3], hi[3], L[3], lm[2], lr[2], t[3];
    if (!md || !md->nlights || !g3o_head_box(md, atomic, lo, hi)) return R_NOMODEL;   /* checks the atomic too */
    light_mean(md, L);
    lm[0] = L[0] * s, lm[1] = -L[1] * s;                /* the lights' mean from the origin in the world's xy, before the turn */
    turn(theta, lm, lr);
    t[0] = at[0] - lr[0], t[1] = at[1] - lr[1], t[2] = top - s * hi[2];   /* the head's top on top */
    make_matrix(m, theta, s, t);
    return R_OK;
}

float g3o_object_floor(const v3d_dmap_t *map, const float pos[3])
{
    float g;
    int L, code;
    const uint8_t *b;
    if (!map || v3d_ground_z(map, pos[0], pos[1], pos[2], &g) != 0 || !(g > pos[2])) return pos[2];   /* up to z + 0.5 */
    /* Only a slope's surface (codes 1-44) raises it: a ramp, which GTA2's z does not follow. A flat lid does not: over
     * water the level-0 lid is ground (type 3 on nearly every water block), and an object sinking there stays sunk;
     * a slope is never at level 0 in the map format, so no water block is one. */
    L = (int)floorf(g - EPS);
    b = L >= 0 && L < 8 ? v3d_block(map, (int)pos[0], (int)pos[1], L) : NULL;
    code = b && (b[11] & 3) ? b[11] >> 2 : 0;
    if (code >= 1 && code <= 44 && fabsf((float)L + slope_h(code, pos[0] - floorf(pos[0]), pos[1] - floorf(pos[1])) - g) < EPS)
        return g;
    return pos[2];
}
