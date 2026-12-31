/* GTA III car models for GTA2's 3D view: cache loader, table, per-car maths.
 * See gta2_cars3d.h; the format is documented in tools/gta3_xbox/cache.py,
 * whose read() this mirrors check for check. All fields are little-endian and
 * unpadded, so they are read with memcpy (the host is little-endian ARM64). */
#include "gta2_cars3d.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stdarg.h>

/* The cache versions this loader reads; tests/gta3_xbox_cache_test.py checks the
 * converter writes one of them. */
#define G3C_VERSIONS "1 2 3"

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

static int need(rd_t *r, uint64_t n, char *why, size_t wn)
{
    if ((uint64_t)r->at + n > r->len) {
        fail(why, wn, "%s: truncated: %llu bytes wanted at offset %zu, %zu there", r->name,
             (unsigned long long)n, r->at, r->len - r->at);
        return -1;
    }
    return 0;
}

static uint32_t u32at(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16at(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static float f32at(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

/* a char[size] name that must hold a NUL; copied into out (>= size) */
static int name_at(rd_t *r, const uint8_t *p, size_t size, char *out, char *why, size_t wn)
{
    if (!memchr(p, 0, size)) {
        fail(why, wn, "%s: a name before offset %zu is not NUL-terminated", r->name, r->at);
        return -1;
    }
    memcpy(out, p, size);
    return 0;
}

/* ---- <name>.g3m ---------------------------------------------------------- */

static void free_model(g3c_model_t *m)
{
    uint32_t i;
    if (m->parts) {
        for (i = 0; i < m->nparts; i++) {
            free(m->parts[i].verts);
            free(m->parts[i].idx);
            free(m->parts[i].subs);
        }
        free(m->parts);
    }
    memset(m, 0, sizeof *m);
}

static int load_model(g3c_model_t *m, const char *dir, const char *file, uint32_t ntex, uint32_t version,
                      char *why, size_t wn)
{
    uint8_t *buf = NULL;
    size_t len;
    rd_t r;
    const uint8_t *p;
    uint32_t i, k, nparts, ncol, npts;
    int rc = -1;

    if (read_whole(dir, file, &buf, &len, why, wn)) return -1;
    r.d = buf; r.len = len; r.at = 0; r.name = file;
    if (need(&r, 40, why, wn)) goto out;
    p = r.d;
    if (memcmp(p, "G3MD", 4) || u32at(p + 4) != version) {
        fail(why, wn, "%s: not a v%u model (the index is v%u)", file, version, version);
        goto out;
    }
    for (i = 0; i < 3; i++) {
        m->bbox_min[i] = f32at(p + 8 + 4 * i);
        m->bbox_max[i] = f32at(p + 20 + 4 * i);
        if (!isfinite(m->bbox_min[i]) || !isfinite(m->bbox_max[i]) || m->bbox_min[i] > m->bbox_max[i]) {
            fail(why, wn, "%s: bounding box axis %u is not finite or has min above max", file, i);
            goto out;
        }
    }
    nparts = u32at(p + 32);
    ncol = u32at(p + 36);
    r.at = 40;
    if (ncol > G3C_MAX_COLPAIRS) {
        fail(why, wn, "%s: %u colour pairs, at most %d", file, ncol, G3C_MAX_COLPAIRS);
        goto out;
    }
    if (need(&r, (uint64_t)ncol * 6, why, wn)) goto out;
    for (i = 0; i < ncol; i++)
        for (k = 0; k < 6; k++) m->colpairs[i][k / 3][k % 3] = r.d[r.at + i * 6 + k];
    m->ncolpairs = ncol;
    r.at += (size_t)ncol * 6;

    if (need(&r, 32, why, wn)) goto out;
    p = r.d + r.at;
    if (name_at(&r, p, 24, m->wheel_name, why, wn)) goto out;
    m->wheel_scale = f32at(p + 24);
    npts = u32at(p + 28);
    r.at += 32;
    if ((uint64_t)npts * 36 > len - r.at) {
        fail(why, wn, "%s: truncated: %u wheel points cannot fit in the %zu bytes left", file, npts, len - r.at);
        goto out;
    }
    for (i = 0; i < npts; i++) {
        g3c_point_t pt;
        float *dst = NULL;
        int *has = NULL;
        p = r.d + r.at;
        if (name_at(&r, p, 24, pt.name, why, wn)) goto out;
        for (k = 0; k < 3; k++) pt.pos[k] = f32at(p + 24 + 4 * k);
        if (!strncmp(pt.name, "wheel_", 6)) {
            if (m->nwheels >= G3C_MAX_WHEEL_POINTS) {
                fail(why, wn, "%s: more than %d wheel points", file, G3C_MAX_WHEEL_POINTS);
                goto out;
            }
            m->wheels[m->nwheels++] = pt;
        } else if (!strcmp(pt.name, "headlights")) {
            dst = m->headlights; has = &m->has_headlights;
        } else if (!strcmp(pt.name, "taillights")) {
            dst = m->taillights; has = &m->has_taillights;
        }
        if (dst) {
            memcpy(dst, pt.pos, sizeof pt.pos);
            *has = 1;
        }
        r.at += 36;
    }

    if (version >= 2) {
        uint32_t nfx;
        if (need(&r, 4, why, wn)) goto out;
        nfx = u32at(r.d + r.at);
        r.at += 4;
        if ((uint64_t)nfx * 36 > len - r.at) {
            fail(why, wn, "%s: truncated: %u effect points cannot fit in the %zu bytes left", file, nfx, len - r.at);
            goto out;
        }
        for (i = 0; i < nfx; i++) {
            char nm[24];
            p = r.d + r.at;
            if (name_at(&r, p, 24, nm, why, wn)) goto out;
            if (!strcmp(nm, "engine") || !strcmp(nm, "exhaust")) {
                int ex = nm[1] == 'x';
                float *dst = ex ? m->exhaust : m->engine;
                for (k = 0; k < 3; k++) dst[k] = f32at(p + 24 + 4 * k);
                if (ex) m->has_exhaust = 1; else m->has_engine = 1;
            } else if (!strcmp(nm, "muzzle") && !m->has_muzzle) {
                for (k = 0; k < 3; k++) m->muzzle[k] = f32at(p + 24 + 4 * k);
                m->has_muzzle = isfinite(m->muzzle[0]) && isfinite(m->muzzle[1]) && isfinite(m->muzzle[2]);   /* else none */
            }
            r.at += 36;
        }
    }

    if (version == 3) {                 /* the people points: seats and door hinges */
        static const char *const dn[G3C_DOORS] = { "door_lf_dummy", "door_rf_dummy", "door_lr_dummy", "door_rr_dummy" };
        uint32_t npeople;
        if (need(&r, 4, why, wn)) goto out;
        npeople = u32at(r.d + r.at);
        r.at += 4;
        if ((uint64_t)npeople * 36 > len - r.at) {
            fail(why, wn, "%s: truncated: %u people points cannot fit in the %zu bytes left", file, npeople,
                 len - r.at);
            goto out;
        }
        for (i = 0; i < npeople; i++) {
            char nm[24];
            float *dst = NULL;
            p = r.d + r.at;
            if (name_at(&r, p, 24, nm, why, wn)) goto out;
            if (!strcmp(nm, "ped_frontseat") && !m->has_frontseat) { dst = m->frontseat; m->has_frontseat = 1; }
            else if (!strcmp(nm, "ped_backseat") && !m->has_backseat) { dst = m->backseat; m->has_backseat = 1; }
            else
                for (k = 0; k < G3C_DOORS; k++)
                    if (!strcmp(nm, dn[k]) && !(m->door_mask & (1u << k))) {
                        dst = m->door[k];
                        m->door_mask |= 1u << k;
                    }
            if (dst)                    /* any other name is skipped, as unknown fx names are */
                for (k = 0; k < 3; k++) dst[k] = f32at(p + 24 + 4 * k);
            r.at += 36;
        }
    }

    /* every part is at least 84 bytes (92 from v2) */
    if ((uint64_t)nparts * (version >= 2 ? 92 : 84) > len - r.at) {
        fail(why, wn, "%s: truncated: %u parts cannot fit in the %zu bytes left", file, nparts, len - r.at);
        goto out;
    }
    m->parts = calloc(nparts ? nparts : 1, sizeof *m->parts);
    if (!m->parts) {
        fail(why, wn, "%s: out of memory", file);
        goto out;
    }
    for (i = 0; i < nparts; i++) {
        g3c_part_t *pt = &m->parts[i];
        uint32_t nv, ni, ns;
        size_t at = r.at;
        m->nparts = i + 1;
        if (need(&r, 84, why, wn)) goto out;
        p = r.d + r.at;
        if (name_at(&r, p, 24, pt->name, why, wn)) goto out;
        for (k = 0; k < 12; k++) pt->m[k] = f32at(p + 24 + 4 * k);
        nv = u32at(p + 72); ni = u32at(p + 76); ns = u32at(p + 80);
        r.at += 84;
        pt->pair = -1;
        if (version >= 2) {
            int32_t pair;
            if (need(&r, 8, why, wn)) goto out;
            memcpy(&pair, r.d + r.at + 4, 4);
            if (r.d[r.at] > 1 || pair < -1 || pair >= (int64_t)nparts) {
                fail(why, wn, "%s: part '%s' at %zu: dam %u, pair %d of %u parts", file, pt->name, at,
                     r.d[r.at], pair, nparts);
                goto out;
            }
            pt->dam = r.d[r.at];
            pt->pair = pair;
            r.at += 8;
        }
        if (need(&r, (uint64_t)nv * 36 + (uint64_t)ni * 2 + (uint64_t)ns * 20, why, wn)) goto out;
        if (nv > 0x10000u || ni % 3) {
            fail(why, wn, "%s: part '%s' at %zu: %u vertices, %u indices (not whole triangles)", file,
                 pt->name, at, nv, ni);
            goto out;
        }
        pt->nverts = nv; pt->nidx = ni; pt->nsub = ns;
        pt->verts = malloc(nv ? (size_t)nv * sizeof *pt->verts : 1);
        pt->idx = malloc(ni ? (size_t)ni * 2 : 1);
        pt->subs = malloc(ns ? (size_t)ns * sizeof *pt->subs : 1);
        if (!pt->verts || !pt->idx || !pt->subs) {
            fail(why, wn, "%s: out of memory", file);
            goto out;
        }
        for (k = 0; k < nv; k++) {
            const uint8_t *v = r.d + r.at + (size_t)k * 36;
            g3c_vertex_t *o = &pt->verts[k];
            uint32_t j;
            for (j = 0; j < 3; j++) {
                o->pos[j] = f32at(v + 4 * j);
                o->nrm[j] = f32at(v + 12 + 4 * j);
            }
            o->uv[0] = f32at(v + 24);
            o->uv[1] = f32at(v + 28);
            memcpy(o->prelight, v + 32, 4);
        }
        r.at += (size_t)nv * 36;
        for (k = 0; k < ni; k++) {
            pt->idx[k] = u16at(r.d + r.at + 2 * (size_t)k);
            if (pt->idx[k] >= nv) {
                fail(why, wn, "%s: part '%s' at %zu: an index past its %u vertices", file, pt->name, at, nv);
                goto out;
            }
        }
        r.at += (size_t)ni * 2;
        for (k = 0; k < ns; k++) {
            const uint8_t *s = r.d + r.at + (size_t)k * 20;
            g3c_sub_t *o = &pt->subs[k];
            o->first = u32at(s);
            o->count = u32at(s + 4);
            o->tex = u32at(s + 8);
            o->paint = s[12];
            o->envmap = s[13];
            memcpy(o->rgba, s + 16, 4);
            if (o->first % 3 || o->count % 3 || (uint64_t)o->first + o->count > ni) {
                fail(why, wn, "%s: part '%s' at %zu: sub-mesh %u+%u outside its %u indices", file, pt->name,
                     at, o->first, o->count, ni);
                goto out;
            }
            if (o->paint > 2 || o->envmap > 1) {
                fail(why, wn, "%s: part '%s' at %zu: sub-mesh paint %u, envmap %u", file, pt->name, at,
                     o->paint, o->envmap);
                goto out;
            }
            if (o->tex != G3C_NO_TEXTURE && o->tex >= ntex) {
                fail(why, wn, "%s: part '%s' at %zu: texture %u of %u", file, pt->name, at, o->tex, ntex);
                goto out;
            }
        }
        r.at += (size_t)ns * 20;
    }
    if (r.at != len) {
        fail(why, wn, "%s: %zu bytes past the end of the data at offset %zu", file, len - r.at, r.at);
        goto out;
    }
    rc = 0;
out:
    free(buf);
    return rc;
}

/* ---- index.txt and the folder -------------------------------------------- */

typedef struct { char kind;           /* c car, w wheel, k weapon */
                  char name[64]; char file[256]; } idx_entry_t;

typedef struct { char role[16]; char tex[32]; } fx_line_t;

static int parse_index(const char *dir, char sha[65], uint32_t *version, idx_entry_t **out, uint32_t *n,
                       fx_line_t **fxo, uint32_t *nfxo, char *why, size_t wn)
{
    uint8_t *buf;
    size_t len, pos = 0, cap = 0, cnt = 0;
    idx_entry_t *list = NULL;
    fx_line_t *fxl = NULL;
    size_t fcnt = 0, fcap = 0;
    int line = 0;
    char path[4096];
    FILE *probe;

    snprintf(path, sizeof path, "%s/index.txt", dir);
    probe = fopen(path, "rb");
    if (!probe) {
        fail(why, wn, "%s: no index.txt", dir);
        return -1;
    }
    fclose(probe);
    if (read_whole(dir, "index.txt", &buf, &len, why, wn)) return -1;
    if (len > (16u << 20)) {
        fail(why, wn, "index.txt: %zu bytes is too large", len);
        free(buf);
        return -1;
    }
    while (pos < len) {
        size_t end = pos;
        char *f[4];
        char tmp[1024];
        int nf = 0;
        size_t ll;
        char *s, *q;
        while (end < len && buf[end] != '\n') end++;
        ll = end - pos;
        line++;
        if (ll >= sizeof tmp) {
            fail(why, wn, "index.txt line %d: too long", line);
            goto bad;
        }
        memcpy(tmp, buf + pos, ll);
        tmp[ll] = 0;
        pos = end + 1;
        /* split on single spaces; empty fields and extra fields are errors */
        s = tmp;
        for (;;) {
            if (nf == 4) { nf = 5; break; }
            f[nf++] = s;
            q = strchr(s, ' ');
            if (!q) break;
            *q = 0;
            s = q + 1;
        }
        if (line == 1) {
            if (nf != 3 || strcmp(f[0], "g3cars") || (strcmp(f[1], "1") && strcmp(f[1], "2") && strcmp(f[1], "3"))
                || strlen(f[2]) != 64) {
                fail(why, wn, "index.txt: first line is not 'g3cars 1, 2 or 3 <sha256>' (an old, new or foreign cache?)");
                goto bad;
            }
            *version = (uint32_t)(f[1][0] - '0');
            memcpy(sha, f[2], 65);
            continue;
        }
        if (*version >= 2 && nf == 3 && !strcmp(f[0], "fx")) {
            if (strcmp(f[1], "smoke") && strcmp(f[1], "fire") && strcmp(f[1], "explosion") && strcmp(f[1], "flame")) {
                fail(why, wn, "index.txt line %d: fx role '%s' is not smoke, fire, explosion or flame", line, f[1]);
                goto bad;
            }
            if (!f[2][0] || strlen(f[2]) >= sizeof fxl->tex) {
                fail(why, wn, "index.txt line %d: bad fx texture name", line);
                goto bad;
            }
            if (fcnt == fcap) {
                size_t nc = fcap ? fcap * 2 : 16;
                fx_line_t *nl = realloc(fxl, nc * sizeof *fxl);
                if (!nl) { fail(why, wn, "index.txt: out of memory"); goto bad; }
                fxl = nl;
                fcap = nc;
            }
            strcpy(fxl[fcnt].role, f[1]);
            strcpy(fxl[fcnt].tex, f[2]);
            fcnt++;
            continue;
        }
        if (nf != 3 || (strcmp(f[0], "car") && strcmp(f[0], "wheel") && (*version < 3 || strcmp(f[0], "weapon")))
            || !f[1][0] || !f[2][0]
            || strchr(f[2], '/') || strlen(f[1]) >= sizeof list->name || strlen(f[2]) >= sizeof list->file) {
            fail(why, wn, "index.txt line %d: not 'car|wheel%s <name> <file>'", line,
                 *version >= 3 ? "|weapon" : "");
            goto bad;
        }
        if (cnt == cap) {
            size_t nc = cap ? cap * 2 : 16;
            idx_entry_t *nl = realloc(list, nc * sizeof *list);
            if (!nl) { fail(why, wn, "index.txt: out of memory"); goto bad; }
            list = nl;
            cap = nc;
        }
        list[cnt].kind = f[0][0] == 'w' && f[0][1] == 'e' ? 'k' : f[0][0];
        strcpy(list[cnt].name, f[1]);
        strcpy(list[cnt].file, f[2]);
        cnt++;
    }
    if (!line) {
        fail(why, wn, "index.txt: empty");
        goto bad;
    }
    free(buf);
    /* file order: the file lists cars, then wheels, then weapons */
    *out = list;
    *n = (uint32_t)cnt;
    *fxo = fxl;
    *nfxo = (uint32_t)fcnt;
    return 0;
bad:
    free(buf);
    free(list);
    free(fxl);
    return -1;
}

void g3c_close(g3c_cache_t *c)
{
    uint32_t i;
    if (!c) return;
    if (c->models) {
        for (i = 0; i < c->nmodels; i++) free_model(&c->models[i]);
        free(c->models);
    }
    {
        g3t_set_t ts = { c->ntextures, c->textures, c->tex_blob };
        g3t_free(&ts);
    }
    memset(c, 0, sizeof *c);
}

int g3c_open(g3c_cache_t *c, const char *dir, char *why, size_t whylen)
{
    idx_entry_t *list = NULL;
    fx_line_t *fxl = NULL;
    uint32_t n = 0, nfx = 0, i;
    memset(c, 0, sizeof *c);
    if (why && whylen) why[0] = 0;
    if (parse_index(dir, c->sha256, &c->version, &list, &n, &fxl, &nfx, why, whylen)) goto bad;
    {
        g3t_set_t ts;
        if (g3t_load(&ts, dir, why, whylen)) goto bad;
        c->ntextures = ts.ntextures;
        c->textures = ts.textures;
        c->tex_blob = ts.blob;
    }
    for (i = 0; i < nfx; i++) {
        static const char *const roles[G3C_FX_ROLES] = { "smoke", "fire", "explosion", "flame" };
        uint32_t role = 0, t;
        while (strcmp(fxl[i].role, roles[role])) role++;     /* parse_index vouched for the role */
        for (t = 0; t < c->ntextures && strcmp(c->textures[t].name, fxl[i].tex); t++) {}
        if (t == c->ntextures) {
            fail(why, whylen, "index.txt: fx %s texture '%s' is not in textures.bin", fxl[i].role, fxl[i].tex);
            goto bad;
        }
        if (c->nfx_tex[role] < G3C_MAX_FX_TEX) c->fx_tex[role][c->nfx_tex[role]++] = t;
    }

    c->models = calloc(n ? n : 1, sizeof *c->models);
    if (!c->models) {
        fail(why, whylen, "out of memory");
        goto bad;
    }
    for (i = 0; i < n; i++) {
        g3c_model_t *m = &c->models[i];
        c->nmodels = i + 1;
        if (load_model(m, dir, list[i].file, c->ntextures, c->version, why, whylen)) goto bad;
        memcpy(m->name, list[i].name, sizeof m->name);
        m->role = list[i].kind == 'k' ? G3C_ROLE_WEAPON : list[i].kind == 'w' ? G3C_ROLE_WHEEL : G3C_ROLE_CAR;
    }
    free(list);
    free(fxl);
    return 0;
bad:
    free(list);
    free(fxl);
    g3c_close(c);
    return -1;
}

const g3c_model_t *g3c_model(const g3c_cache_t *c, const char *name)
{
    uint32_t i;
    if (!c || !name) return NULL;
    for (i = 0; i < c->nmodels; i++)
        if (c->models[i].role != G3C_ROLE_WEAPON && !strcmp(c->models[i].name, name)) return &c->models[i];
    return NULL;
}

const g3c_model_t *g3c_weapon(const g3c_cache_t *c, const char *name)
{
    uint32_t i;
    if (!c || !name) return NULL;
    for (i = 0; i < c->nmodels; i++)
        if (c->models[i].role == G3C_ROLE_WEAPON && !strcmp(c->models[i].name, name)) return &c->models[i];
    return NULL;
}

/* ---- the table ----------------------------------------------------------- */

void g3c_table_free(g3c_table_t *t)
{
    if (!t) return;
    free(t->e);
    t->e = NULL;
    t->n = 0;
}

int g3c_table_load(g3c_table_t *t, const char *path, char *why, size_t whylen)
{
    FILE *f;
    char ln[512];
    int line = 0;
    size_t cap = 0;
    t->e = NULL;
    t->n = 0;
    f = fopen(path, "r");
    if (!f) {
        fail(why, whylen, "%s: cannot open (%s)", path, strerror(errno));
        return -1;
    }
    while (fgets(ln, sizeof ln, f)) {
        char *tok[8], *s, *save = NULL, *h;
        int nt = 0, j;
        g3c_entry_t e;
        char *end;
        long key;
        line++;
        if (!strchr(ln, '\n') && !feof(f)) {
            fail(why, whylen, "%s line %d: too long", path, line);
            goto bad;
        }
        if ((h = strchr(ln, '#'))) *h = 0;
        for (s = strtok_r(ln, " \t\r\n", &save); s; s = strtok_r(NULL, " \t\r\n", &save)) {
            if (nt == 8) { nt = 9; break; }
            tok[nt++] = s;
        }
        if (!nt) continue;
        if (nt < 2 || nt > 7) {
            fail(why, whylen, "%s line %d: want '<gta2-key> <gta3name|none> [scale=<f>] [flip] [burnt] [or=<gta3name>] [at=front|back]'", path, line);
            goto bad;
        }
        memset(&e, 0, sizeof e);
        e.scale = 1.0f;
        key = strtol(tok[0], &end, 10);
        if (*end || end == tok[0] || key < 0 || key > 0x7fffffff) {
            fail(why, whylen, "%s line %d: '%s' is not a car key", path, line, tok[0]);
            goto bad;
        }
        e.key = (int)key;
        if (strlen(tok[1]) >= sizeof e.name) {
            fail(why, whylen, "%s line %d: model name too long", path, line);
            goto bad;
        }
        if (!strcmp(tok[1], "none")) e.none = 1;
        else strcpy(e.name, tok[1]);
        for (j = 2; j < nt; j++) {
            if (!strncmp(tok[j], "scale=", 6)) {
                float v = strtof(tok[j] + 6, &end);
                if (*end || end == tok[j] + 6 || !(v > 0.0f) || !isfinite(v)) {
                    fail(why, whylen, "%s line %d: bad scale '%s'", path, line, tok[j]);
                    goto bad;
                }
                e.scale = v;
            } else if (!strcmp(tok[j], "flip")) {
                e.flip = 1;
            } else if (!strcmp(tok[j], "burnt")) {
                e.burnt = 1;
            } else if (!strncmp(tok[j], "or=", 3)) {
                const char *a = tok[j] + 3;
                if (e.alt[0] || !*a || strlen(a) >= sizeof e.alt || !strcmp(a, "none") || e.none) {
                    fail(why, whylen, "%s line %d: bad or= '%s' (a model name, not none, on a model line)", path, line, tok[j]);
                    goto bad;
                }
                strcpy(e.alt, a);
            } else if (!strncmp(tok[j], "at=", 3)) {
                if (e.at) {
                    fail(why, whylen, "%s line %d: at= twice", path, line);
                    goto bad;
                }
                if (!strcmp(tok[j] + 3, "front")) e.at = 1;
                else if (!strcmp(tok[j] + 3, "back")) e.at = -1;
                else {
                    fail(why, whylen, "%s line %d: bad at= '%s' (front or back)", path, line, tok[j]);
                    goto bad;
                }
            } else {
                fail(why, whylen, "%s line %d: unknown option '%s'", path, line, tok[j]);
                goto bad;
            }
        }
        if (g3c_table_get(t, e.key)) {
            fail(why, whylen, "%s line %d: car %d appears twice", path, line, e.key);
            goto bad;
        }
        if (t->n == cap) {
            size_t nc = cap ? cap * 2 : 32;
            g3c_entry_t *ne = realloc(t->e, nc * sizeof *ne);
            if (!ne) { fail(why, whylen, "%s: out of memory", path); goto bad; }
            t->e = ne;
            cap = nc;
        }
        t->e[t->n++] = e;
    }
    fclose(f);
    return 0;
bad:
    fclose(f);
    g3c_table_free(t);
    return -1;
}

const g3c_model_t *g3c_entry_model(const g3c_cache_t *c, const g3c_entry_t *e, int *used_alt)
{
    const g3c_model_t *m;
    if (used_alt) *used_alt = 0;
    if (!c || !e || e->none) return NULL;
    if ((m = g3c_model(c, e->name))) return m;
    if (e->alt[0] && (m = g3c_model(c, e->alt))) {
        if (used_alt) *used_alt = 1;
        return m;
    }
    return NULL;
}

float g3c_at_shift(const g3c_entry_t *e, float sprite_len)
{
    if (!e || !e->at) return 0.0f;
    return 0.5f * sprite_len * (1.0f - e->scale) * (float)e->at;
}

float g3c_entry_scale(const g3c_entry_t *e, int used_alt)
{
    return !e || used_alt ? 1.0f : e->scale;
}

float g3c_entry_at_shift(const g3c_entry_t *e, float sprite_len, int used_alt)
{
    return used_alt ? 0.0f : g3c_at_shift(e, sprite_len);
}

const g3c_entry_t *g3c_table_get(const g3c_table_t *t, int key)
{
    size_t i;
    if (!t) return NULL;
    for (i = 0; i < t->n; i++)
        if (t->e[i].key == key) return &t->e[i];
    return NULL;
}

/* ---- the per-car maths --------------------------------------------------- */

int g3c_car_state(uint16_t damage, uint8_t stage)
{
    if (damage == 0x7D01) return G3C_WRECKED;   /* blown up (sub_0040F890) */
    if (stage == 3) return G3C_SMOKING;          /* stage: car+0x8C (sub_00427180) */
    if (stage >= 4) return G3C_BURNING;
    return G3C_INTACT;
}

int g3c_part_drawn(const g3c_model_t *m, uint32_t i, int state)
{
    const g3c_part_t *p, *q, *ok;
    int use_dam;
    if (!m || i >= m->nparts) return 0;
    p = &m->parts[i];
    if (p->pair < 0 || (uint32_t)p->pair >= m->nparts || (uint32_t)p->pair == i) return !p->dam;
    q = &m->parts[p->pair];
    if (q->pair != (int32_t)i || q->dam == p->dam) return !p->dam;
    ok = p->dam ? q : p;
    switch (state) {
    case G3C_BURNING:
    case G3C_WRECKED:
        use_dam = 1;
        break;
    case G3C_SMOKING:
        use_dam = !strncmp(ok->name, "bonnet", 6) || !strncmp(ok->name, "bump_front", 10);
        break;
    default:
        use_dam = 0;
        break;
    }
    return p->dam ? use_dam : !use_dam;
}

uint32_t g3c_dents_flip(uint32_t dents)
{
    uint32_t out = dents & ~(G3C_DENT_RR | G3C_DENT_RL | G3C_DENT_FL | G3C_DENT_FR);
    if (dents & G3C_DENT_FL) out |= G3C_DENT_RR;
    if (dents & G3C_DENT_RR) out |= G3C_DENT_FL;
    if (dents & G3C_DENT_FR) out |= G3C_DENT_RL;
    if (dents & G3C_DENT_RL) out |= G3C_DENT_FR;
    return out;
}

/* 1 if the corner rule of the ok part's name dents it under dents. */
static int dent_corner(const char *name, uint32_t d)
{
    static const struct { const char *prefix; uint32_t any, all; } rule[] = {
        { "wing_lf", G3C_DENT_FL, 0 }, { "wing_rf", G3C_DENT_FR, 0 },
        { "wing_lr", G3C_DENT_RL, 0 }, { "wing_rr", G3C_DENT_RR, 0 },
        { "bump_front", G3C_DENT_FL | G3C_DENT_FR, 0 }, { "bonnet", G3C_DENT_FL | G3C_DENT_FR, 0 },
        { "bump_rear", G3C_DENT_RL | G3C_DENT_RR, 0 }, { "boot", G3C_DENT_RL | G3C_DENT_RR, 0 },
        { "windscreen", G3C_DENT_SCREEN, 0 },
        { "door_lf", 0, G3C_DENT_FL | G3C_DENT_RL }, { "door_lr", 0, G3C_DENT_FL | G3C_DENT_RL },
        { "door_rf", 0, G3C_DENT_FR | G3C_DENT_RR }, { "door_rr", 0, G3C_DENT_FR | G3C_DENT_RR },
    };
    size_t k;
    for (k = 0; k < sizeof rule / sizeof rule[0]; k++) {
        if (strncmp(name, rule[k].prefix, strlen(rule[k].prefix))) continue;
        return rule[k].all ? (d & rule[k].all) == rule[k].all : (d & rule[k].any) != 0;
    }
    return 0;
}

int g3c_part_drawn_dented(const g3c_model_t *m, uint32_t i, int state, uint32_t dents)
{
    const g3c_part_t *p, *q, *ok;
    uint32_t oki;
    int use_dam;
    if (!m || i >= m->nparts) return 0;
    p = &m->parts[i];
    if (p->pair < 0 || (uint32_t)p->pair >= m->nparts || (uint32_t)p->pair == i) return !p->dam;
    q = &m->parts[p->pair];
    if (q->pair != (int32_t)i || q->dam == p->dam) return !p->dam;
    ok = p->dam ? q : p;
    oki = p->dam ? (uint32_t)p->pair : i;
    use_dam = !g3c_part_drawn(m, oki, state) || dent_corner(ok->name, dents & G3C_DENT_MASK);
    return p->dam ? use_dam : !use_dam;
}

int g3c_charred(int state, int burnt_entry)
{
    return state == G3C_WRECKED || burnt_entry != 0;
}

int g3c_dent_state(int state, int burnt_entry)
{
    return burnt_entry ? G3C_WRECKED : state;
}

int g3c_emit_state(int state, int burnt_entry, uint8_t wreck_countdown)
{
    if (burnt_entry || (state == G3C_WRECKED && wreck_countdown != 0)) return G3C_INTACT;
    return state;
}

int g3c_retry_latch(int failed, int *seen_cars, int *seen_fx, int cars, int fx)
{
    if (cars != *seen_cars || fx != *seen_fx || (!cars && !fx)) failed = 0;
    *seen_cars = cars, *seen_fx = fx;
    return failed;
}

void g3c_fit(const g3c_model_t *m, float gta2_len, float flip, float out_m[12])
{
    float len = m->bbox_max[1] - m->bbox_min[1];
    float s = len > 0.0f ? gta2_len / len : 1.0f;
    float cx = 0.5f * (m->bbox_min[0] + m->bbox_max[0]);
    float cy = 0.5f * (m->bbox_min[1] + m->bbox_max[1]);
    float f = flip < 0.0f ? -1.0f : 1.0f;
    memset(out_m, 0, 12 * sizeof(float));
    out_m[0] = s * f;  out_m[3] = -s * f * cx;
    out_m[5] = s * f;  out_m[7] = -s * f * cy;
    out_m[10] = s;     out_m[11] = -s * m->bbox_min[2];
}

int g3c_pick_colour(const g3c_model_t *m, const uint8_t rgb[3], uint8_t prim[3], uint8_t sec[3])
{
    uint32_t i;
    int best = -1, bd = 0, k;
    for (i = 0; i < m->ncolpairs; i++) {
        int d = 0;
        for (k = 0; k < 3; k++) {
            int e = (int)m->colpairs[i][0][k] - (int)rgb[k];
            d += e * e;
        }
        if (best < 0 || d < bd) { best = (int)i; bd = d; }
    }
    if (best < 0) {
        for (k = 0; k < 3; k++) {
            prim[k] = rgb[k];
            sec[k] = (uint8_t)((rgb[k] * 3 + 2) / 4);
        }
        return -1;
    }
    for (k = 0; k < 3; k++) {
        prim[k] = m->colpairs[best][0][k];
        sec[k] = m->colpairs[best][1][k];
    }
    return best;
}

void g3c_wheels(float *spin, float *steer, float speed, float yaw_rate, float radius, float dt)
{
    if (spin && radius > 0.0f) *spin += speed * dt / radius;
    if (steer) {
        float s = yaw_rate * 0.35f;
        *steer = s > 0.6f ? 0.6f : s < -0.6f ? -0.6f : s;
    }
}

/* ---- one model, for the other GTA III caches that reuse the cars' .g3m v1 --- */

int g3c_model_load(g3c_model_t *m, const char *dir, const char *file, uint32_t ntextures, char *why, size_t n)
{
    memset(m, 0, sizeof *m);
    if (load_model(m, dir, file, ntextures, 1, why, n)) {
        free_model(m);
        return -1;
    }
    return 0;
}

void g3c_model_free(g3c_model_t *m)
{
    if (m) free_model(m);
}
