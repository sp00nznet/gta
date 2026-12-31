/* GTA III people for GTA2's 3D view: peds cache loader, tables, pose, pool.
 * See gta2_peds3d.h; the format is documented in tools/gta3_xbox/cache.py,
 * whose read_ped/read_anims/read_peds_index this mirrors check for check
 * (and a few more the pose relies on: finite boxes, durations and keys, key
 * times that do not go back). All fields are little-endian and unpadded, so
 * they are read with memcpy (the host is little-endian ARM64). */
#include "gta2_peds3d.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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

static int end_exact(const rd_t *r, char *why, size_t wn)
{
    if (r->at != r->len) {
        fail(why, wn, "%s: %zu bytes past the end of the data at offset %zu", r->name, r->len - r->at, r->at);
        return -1;
    }
    return 0;
}

static uint32_t u32at(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int32_t i32at(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16at(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static float f32at(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

/* a char[size] name that must hold a NUL; copied into out (>= size) */
static int name_at(const rd_t *r, const uint8_t *p, size_t size, char *out, char *why, size_t wn)
{
    if (!memchr(p, 0, size)) {
        fail(why, wn, "%s: a name before offset %zu is not NUL-terminated", r->name, r->at);
        return -1;
    }
    memcpy(out, p, size);
    return 0;
}

/* ---- <name>.g3p ----------------------------------------------------------- */

#define PED_HEAD 36
#define BONE_SIZE 124
#define PART_HEAD 88
#define VERTEX_SIZE 44
#define SUB_SIZE 20

static void free_model(g3p_model_t *m)
{
    uint32_t i;
    if (m->parts && !m->shared) {
        for (i = 0; i < m->nparts; i++) {
            free(m->parts[i].verts);
            free(m->parts[i].idx);
            free(m->parts[i].subs);
        }
        free(m->parts);
    }
    memset(m, 0, sizeof *m);
}

static int load_part(g3p_part_t *pt, rd_t *r, uint32_t nbones, uint32_t ntex, char *why, size_t wn)
{
    const char *file = r->name;
    const uint8_t *p;
    uint32_t nv, ni, ns, k, j;
    size_t at = r->at;
    if (need(r, PART_HEAD, why, wn)) return -1;
    p = r->d + r->at;
    if (name_at(r, p, 24, pt->name, why, wn)) return -1;
    pt->bone = i32at(p + 24);
    for (k = 0; k < 12; k++) pt->m[k] = f32at(p + 28 + 4 * k);
    nv = u32at(p + 76); ni = u32at(p + 80); ns = u32at(p + 84);
    r->at += PART_HEAD;
    if (pt->bone < -1 || pt->bone >= (int64_t)nbones) {
        fail(why, wn, "%s: part '%s' at %zu: bone %d of %u", file, pt->name, at, pt->bone, nbones);
        return -1;
    }
    if (need(r, (uint64_t)nv * VERTEX_SIZE + (uint64_t)ni * 2 + (uint64_t)ns * SUB_SIZE, why, wn)) return -1;
    if (nv > 0x10000u || ni % 3) {
        fail(why, wn, "%s: part '%s' at %zu: %u vertices, %u indices (not whole triangles)", file, pt->name,
             at, nv, ni);
        return -1;
    }
    pt->verts = malloc(nv ? (size_t)nv * sizeof *pt->verts : 1);
    pt->idx = malloc(ni ? (size_t)ni * 2 : 1);
    pt->subs = malloc(ns ? (size_t)ns * sizeof *pt->subs : 1);
    if (!pt->verts || !pt->idx || !pt->subs) {
        fail(why, wn, "%s: out of memory", file);
        return -1;
    }
    pt->nverts = nv; pt->nidx = ni; pt->nsub = ns;
    for (k = 0; k < nv; k++) {
        const uint8_t *v = r->d + r->at + (size_t)k * VERTEX_SIZE;
        g3p_vertex_t *o = &pt->verts[k];
        unsigned sum = 0;
        for (j = 0; j < 3; j++) {
            o->pos[j] = f32at(v + 4 * j);
            o->nrm[j] = f32at(v + 12 + 4 * j);
        }
        o->uv[0] = f32at(v + 24);
        o->uv[1] = f32at(v + 28);
        memcpy(o->prelight, v + 32, 4);
        memcpy(o->w, v + 36, 4);
        memcpy(o->bone, v + 40, 4);
        for (j = 0; j < 4; j++) {
            sum += o->w[j];
            if (o->bone[j] >= nbones) sum = 0x10000;
        }
        if (sum != 255) {
            fail(why, wn, "%s: part '%s' at %zu: vertex %u has weights %u %u %u %u, bones %u %u %u %u", file,
                 pt->name, at, k, o->w[0], o->w[1], o->w[2], o->w[3], o->bone[0], o->bone[1], o->bone[2],
                 o->bone[3]);
            return -1;
        }
    }
    r->at += (size_t)nv * VERTEX_SIZE;
    for (k = 0; k < ni; k++) {
        pt->idx[k] = u16at(r->d + r->at + 2 * (size_t)k);
        if (pt->idx[k] >= nv) {
            fail(why, wn, "%s: part '%s' at %zu: an index past its %u vertices", file, pt->name, at, nv);
            return -1;
        }
    }
    r->at += (size_t)ni * 2;
    for (k = 0; k < ns; k++) {
        const uint8_t *s = r->d + r->at + (size_t)k * SUB_SIZE;
        g3c_sub_t *o = &pt->subs[k];
        o->first = u32at(s);
        o->count = u32at(s + 4);
        o->tex = u32at(s + 8);
        o->paint = s[12];
        o->envmap = s[13];
        memcpy(o->rgba, s + 16, 4);
        if (o->paint || o->envmap) {
            fail(why, wn, "%s: part '%s' at %zu: sub-mesh paint %u, envmap %u", file, pt->name, at, o->paint,
                 o->envmap);
            return -1;
        }
        if (o->first % 3 || o->count % 3 || (uint64_t)o->first + o->count > ni) {
            fail(why, wn, "%s: part '%s' at %zu: sub-mesh %u+%u outside its %u indices", file, pt->name, at,
                 o->first, o->count, ni);
            return -1;
        }
        if (o->tex != G3C_NO_TEXTURE && o->tex >= ntex) {
            fail(why, wn, "%s: part '%s' at %zu: texture %u of %u", file, pt->name, at, o->tex, ntex);
            return -1;
        }
    }
    r->at += (size_t)ns * SUB_SIZE;
    return 0;
}

static int load_model(g3p_model_t *m, const char *dir, const char *file, uint32_t ntex, char *why, size_t wn)
{
    uint8_t *buf = NULL;
    size_t len;
    rd_t r;
    const uint8_t *p;
    uint32_t i, k, nbones, nparts;
    int rc = -1;

    if (read_whole(dir, file, &buf, &len, why, wn)) return -1;
    r.d = buf; r.len = len; r.at = 0; r.name = file;
    if (need(&r, PED_HEAD, why, wn)) goto out;
    p = r.d;
    if (memcmp(p, "G3PD", 4) || u32at(p + 4) != 1) {
        fail(why, wn, "%s: not a v1 ped model (an old, new or foreign cache?)", file);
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
    nbones = u32at(p + 32);
    r.at = PED_HEAD;
    if (!nbones || nbones > G3P_MAX_BONES) {
        fail(why, wn, "%s: %u bones, 1..%d wanted", file, nbones, G3P_MAX_BONES);
        goto out;
    }
    if (need(&r, (uint64_t)nbones * BONE_SIZE, why, wn)) goto out;
    for (i = 0; i < nbones; i++) {
        g3p_bone_t *b = &m->bones[i];
        p = r.d + r.at;
        if (name_at(&r, p, 24, b->name, why, wn)) goto out;
        b->parent = i32at(p + 24);
        if (b->parent < -1 || b->parent >= (int64_t)i) {
            fail(why, wn, "%s: bone %u has parent %d", file, i, b->parent);
            goto out;
        }
        for (k = 0; k < 12; k++) {
            b->local[k] = f32at(p + 28 + 4 * k);
            b->inv[k] = f32at(p + 76 + 4 * k);
        }
        r.at += BONE_SIZE;
    }
    m->nbones = nbones;
    if (need(&r, 4, why, wn)) goto out;
    nparts = u32at(r.d + r.at);
    r.at += 4;
    if ((uint64_t)nparts * PART_HEAD > len - r.at) {
        fail(why, wn, "%s: truncated: %u parts cannot fit in the %zu bytes left", file, nparts, len - r.at);
        goto out;
    }
    m->parts = calloc(nparts ? nparts : 1, sizeof *m->parts);
    if (!m->parts) {
        fail(why, wn, "%s: out of memory", file);
        goto out;
    }
    for (i = 0; i < nparts; i++) {
        m->nparts = i + 1;
        if (load_part(&m->parts[i], &r, nbones, ntex, why, wn)) goto out;
    }
    rc = end_exact(&r, why, wn);
out:
    free(buf);
    return rc;
}

/* ---- anims.bin ------------------------------------------------------------ */

static void free_anims(g3p_cache_t *c)
{
    uint32_t i, k;
    if (!c->anims) return;
    for (i = 0; i < c->nanims; i++) {
        g3p_anim_t *a = &c->anims[i];
        if (!a->tracks) continue;
        for (k = 0; k < a->ntracks; k++) free(a->tracks[k].keys);
        free(a->tracks);
    }
    free(c->anims);
    c->anims = NULL;
    c->nanims = 0;
}

static int load_track(g3p_track_t *tr, rd_t *r, const char *aname, char *why, size_t wn)
{
    const uint8_t *p;
    uint32_t nkeys, trans, k, j, ksize;
    if (need(r, 32, why, wn)) return -1;
    p = r->d + r->at;
    if (name_at(r, p, 24, tr->bone, why, wn)) return -1;
    nkeys = u32at(p + 24);
    trans = u32at(p + 28);
    r->at += 32;
    if (trans > 1) {
        fail(why, wn, "anims.bin: animation '%s': has_trans %u", aname, trans);
        return -1;
    }
    ksize = trans ? 32 : 20;
    if (need(r, (uint64_t)nkeys * ksize, why, wn)) return -1;
    tr->keys = calloc(nkeys ? nkeys : 1, sizeof *tr->keys);
    if (!tr->keys) {
        fail(why, wn, "anims.bin: out of memory");
        return -1;
    }
    tr->nkeys = nkeys;
    tr->has_trans = trans;
    for (k = 0; k < nkeys; k++) {
        const uint8_t *q = r->d + r->at + (size_t)k * ksize;
        g3p_key_t *o = &tr->keys[k];
        int ok;
        o->time = f32at(q);
        ok = isfinite(o->time) && (k == 0 || o->time >= tr->keys[k - 1].time);
        for (j = 0; j < 4; j++) {
            o->q[j] = f32at(q + 4 + 4 * j);
            ok = ok && isfinite(o->q[j]);
        }
        for (j = 0; j < 3; j++) {
            o->t[j] = trans ? f32at(q + 20 + 4 * j) : 0.0f;
            ok = ok && isfinite(o->t[j]);
        }
        if (!ok) {
            fail(why, wn, "anims.bin: animation '%s', bone '%s': key %u is not finite or goes back in time",
                 aname, tr->bone, k);
            return -1;
        }
    }
    r->at += (size_t)nkeys * ksize;
    return 0;
}

static int load_anims(g3p_cache_t *c, const char *dir, char *why, size_t wn)
{
    uint8_t *buf = NULL;
    size_t len;
    rd_t r;
    uint32_t i, k, count;
    int rc = -1;
    if (read_whole(dir, "anims.bin", &buf, &len, why, wn)) return -1;
    r.d = buf; r.len = len; r.at = 0; r.name = "anims.bin";
    if (need(&r, 12, why, wn)) goto out;
    if (memcmp(r.d, "G3AN", 4) || u32at(r.d + 4) != 1) {
        fail(why, wn, "anims.bin: not a v1 animation file (an old, new or foreign cache?)");
        goto out;
    }
    count = u32at(r.d + 8);
    r.at = 12;
    if ((uint64_t)count * 32 > len - r.at) {
        fail(why, wn, "anims.bin: truncated: %u animations cannot fit in %zu bytes", count, len);
        goto out;
    }
    c->anims = calloc(count ? count : 1, sizeof *c->anims);
    if (!c->anims) {
        fail(why, wn, "anims.bin: out of memory");
        goto out;
    }
    for (i = 0; i < count; i++) {
        g3p_anim_t *a = &c->anims[i];
        const uint8_t *p;
        uint32_t ntracks;
        c->nanims = i + 1;
        if (need(&r, 32, why, wn)) goto out;
        p = r.d + r.at;
        if (name_at(&r, p, 24, a->name, why, wn)) goto out;
        a->duration = f32at(p + 24);
        ntracks = u32at(p + 28);
        r.at += 32;
        if (!isfinite(a->duration) || a->duration < 0.0f) {
            fail(why, wn, "anims.bin: animation '%s': duration %g", a->name, (double)a->duration);
            goto out;
        }
        if ((uint64_t)ntracks * 32 > len - r.at) {
            fail(why, wn, "anims.bin: truncated: animation '%s': %u tracks cannot fit in the %zu bytes left",
                 a->name, ntracks, len - r.at);
            goto out;
        }
        a->tracks = calloc(ntracks ? ntracks : 1, sizeof *a->tracks);
        if (!a->tracks) {
            fail(why, wn, "anims.bin: out of memory");
            goto out;
        }
        for (k = 0; k < ntracks; k++) {
            a->ntracks = k + 1;
            if (load_track(&a->tracks[k], &r, a->name, why, wn)) goto out;
        }
    }
    rc = end_exact(&r, why, wn);
out:
    free(buf);
    return rc;
}

/* ---- index.txt and the folder --------------------------------------------- */

typedef struct { char name[32]; char file[256]; char group[24]; } idx_entry_t;

/* "g3peds 1 <sha256>", "ped <name> <file> <group>"..., "anims anims.bin" as the last line
 * (its newline optional). Fields are split on single spaces, as tools/gta3_xbox/cache.py does. */
static int parse_index(const char *dir, char sha[65], idx_entry_t **out, uint32_t *n, char *why, size_t wn)
{
    uint8_t *buf;
    size_t len, pos = 0, cnt = 0, nlines = 0, i;
    idx_entry_t *list = NULL;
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
    if (len > (1u << 20)) {
        fail(why, wn, "index.txt: %zu bytes is too large", len);
        goto bad;
    }
    if (memchr(buf, 0, len)) {
        fail(why, wn, "index.txt: holds a NUL byte");
        goto bad;
    }
    if (len && buf[len - 1] == '\n') len--;          /* the final newline */
    for (i = 0; i < len; i++) nlines += buf[i] == '\n';
    nlines++;
    if (nlines < 2) {
        fail(why, wn, "index.txt: not 'g3peds 1 <sha256>' then 'anims anims.bin'");
        goto bad;
    }
    list = calloc(nlines - 2 ? nlines - 2 : 1, sizeof *list);
    if (!list) {
        fail(why, wn, "index.txt: out of memory");
        goto bad;
    }
    for (i = 0; i < nlines; i++) {
        size_t end = pos, ll;
        char tmp[1024], *f[5], *s, *q;
        int nf = 0;
        while (end < len && buf[end] != '\n') end++;
        ll = end - pos;
        if (ll >= sizeof tmp) {
            fail(why, wn, "index.txt line %zu: too long", i + 1);
            goto bad;
        }
        memcpy(tmp, buf + pos, ll);
        tmp[ll] = 0;
        pos = end + 1;
        if (i == nlines - 1) {
            if (strcmp(tmp, "anims anims.bin")) {
                fail(why, wn, "index.txt: the last line is '%s', not 'anims anims.bin' (a partial cache?)", tmp);
                goto bad;
            }
            break;
        }
        /* split on single spaces; an empty field is kept (and is an error) */
        for (s = tmp;;) {
            if (nf == 5) break;
            f[nf++] = s;
            q = strchr(s, ' ');
            if (!q) break;
            *q = 0;
            s = q + 1;
        }
        if (i == 0) {
            if (nf != 3 || strcmp(f[0], "g3peds") || strcmp(f[1], "1") || strlen(f[2]) != 64) {
                fail(why, wn, "index.txt: first line is not 'g3peds 1 <sha256>' (an old, new or foreign cache?)");
                goto bad;
            }
            memcpy(sha, f[2], 65);
            continue;
        }
        if (nf != 4 || strcmp(f[0], "ped") || !f[1][0] || !f[2][0] || !f[3][0] || strchr(f[2], '/')
            || strlen(f[1]) >= sizeof list->name || strlen(f[2]) >= sizeof list->file
            || strlen(f[3]) >= sizeof list->group) {
            fail(why, wn, "index.txt line %zu: not 'ped <name> <file> <group>'", i + 1);
            goto bad;
        }
        strcpy(list[cnt].name, f[1]);
        strcpy(list[cnt].file, f[2]);
        strcpy(list[cnt].group, f[3]);
        cnt++;
    }
    free(buf);
    *out = list;
    *n = (uint32_t)cnt;
    return 0;
bad:
    free(buf);
    free(list);
    return -1;
}

void g3p_close(g3p_cache_t *c)
{
    uint32_t i;
    if (!c) return;
    if (c->models) {
        for (i = 0; i < c->nmodels; i++) free_model(&c->models[i]);
        free(c->models);
    }
    free_anims(c);
    {
        g3t_set_t ts = { c->ntextures, c->textures, c->tex_blob };
        g3t_free(&ts);
    }
    memset(c, 0, sizeof *c);
}

int g3p_open(g3p_cache_t *c, const char *dir, char *why, size_t n)
{
    idx_entry_t *list = NULL;
    uint32_t count = 0, i;
    memset(c, 0, sizeof *c);
    if (why && n) why[0] = 0;
    if (!dir) {
        fail(why, n, "no peds cache folder given");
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
    if (load_anims(c, dir, why, n)) goto bad;
    c->models = calloc(count ? count : 1, sizeof *c->models);
    if (!c->models) {
        fail(why, n, "out of memory");
        goto bad;
    }
    for (i = 0; i < count; i++) {
        g3p_model_t *m = &c->models[i];
        uint32_t j;
        c->nmodels = i + 1;
        for (j = 0; j < i && strcmp(list[j].file, list[i].file); j++) {}
        if (j < i) {                                /* a file an earlier line named: read once, its parts shared */
            *m = c->models[j];
            m->shared = 1;
        } else if (load_model(m, dir, list[i].file, c->ntextures, why, n)) goto bad;
        memcpy(m->name, list[i].name, sizeof m->name);
        memcpy(m->group, list[i].group, sizeof m->group);
    }
    free(list);
    return 0;
bad:
    free(list);
    g3p_close(c);
    return -1;
}

const g3p_model_t *g3p_model(const g3p_cache_t *c, const char *name)
{
    uint32_t i;
    if (!c || !name) return NULL;
    for (i = 0; i < c->nmodels; i++)
        if (!strcmp(c->models[i].name, name)) return &c->models[i];
    return NULL;
}

const g3p_anim_t *g3p_anim(const g3p_cache_t *c, const char *name)
{
    uint32_t i;
    if (!c || !name) return NULL;
    for (i = 0; i < c->nanims; i++)
        if (!strcmp(c->anims[i].name, name)) return &c->anims[i];
    return NULL;
}

int g3p_missing(const g3p_cache_t *c, const char *const names[], int n, char *buf, size_t len)
{
    size_t at = 0;
    int i, count = 0, cut = 0;
    if (buf && len) buf[0] = 0;
    if (!names) return 0;
    for (i = 0; i < n; i++) {
        if (!names[i] || g3p_anim(c, names[i])) continue;
        if (count++ && !cut && buf && len) {
            int w = snprintf(buf + at, len - at, ", %s", names[i]);
            if (w < 0 || (size_t)w >= len - at) cut = 1; else at += (size_t)w;
        } else if (!cut && buf && len) {
            int w = snprintf(buf, len, "%s", names[i]);
            if (w < 0 || (size_t)w >= len) cut = 1; else at = (size_t)w;
        }
    }
    if (cut && len >= 4) memcpy(buf + len - 4, "...", 4);      /* the list did not fit: it ends in "..." */
    return count;
}

/* ---- the text files: one line at a time, '#' comments, tokens ------------- */

typedef struct {
    FILE *f;
    const char *path;
    int line;
    char buf[4096];
    char *tok[64];
    int nt;                         /* 65: more than 64 tokens */
} lines_t;

/* 1 a line (maybe of no tokens), 0 the end, -1 a line too long */
static int next_line(lines_t *l, char *why, size_t wn)
{
    char *h, *s, *save = NULL;
    if (!fgets(l->buf, sizeof l->buf, l->f)) return 0;
    l->line++;
    if (!strchr(l->buf, '\n') && !feof(l->f)) {
        fail(why, wn, "%s line %d: too long", l->path, l->line);
        return -1;
    }
    if ((h = strchr(l->buf, '#'))) *h = 0;
    l->nt = 0;
    for (s = strtok_r(l->buf, " \t\r\n", &save); s; s = strtok_r(NULL, " \t\r\n", &save)) {
        if (l->nt == 64) { l->nt = 65; break; }
        l->tok[l->nt++] = s;
    }
    return 1;
}

/* ---- the peds table -------------------------------------------------------- */

#define KEY_NONE 255
#define KEY_PLAYER 256
#define KEY_DEFAULT 257

int g3p_table_load(g3p_table_t *t, const char *path, char *why, size_t n)
{
    lines_t l;
    int rc;
    memset(t, 0, sizeof *t);
    memset(&l, 0, sizeof l);
    l.path = path;
    l.f = path ? fopen(path, "r") : NULL;
    if (!l.f) {
        fail(why, n, "%s: cannot open (%s)", path ? path : "(no table)", strerror(errno));
        return -1;
    }
    while ((rc = next_line(&l, why, n)) == 1) {
        int key, k, set = 3;
        const char *s = l.tok[0];
        char kb[16];
        if (!l.nt) continue;
        if (l.nt < 2 || l.nt > 64) {
            fail(why, n, "%s line %d: want '<remap 0..254|none|player|default>[@set 0..2] <model> [<model>...]'", path, l.line);
            goto bad;
        }
        {
            const char *at = strchr(s, '@');
            if (at) {
                size_t kl = (size_t)(at - s);
                if (kl >= sizeof kb || at[1] < '0' || at[1] > '2' || at[2]) {
                    fail(why, n, "%s line %d: '%s' has a bad set (want @0, @1 or @2)", path, l.line, s);
                    goto bad;
                }
                memcpy(kb, s, kl);
                kb[kl] = 0;
                set = at[1] - '0';
                s = kb;
            }
        }
        if (!strcmp(s, "none")) key = KEY_NONE;
        else if (!strcmp(s, "player")) {
            if (set != 3) {
                fail(why, n, "%s line %d: player takes no set", path, l.line);
                goto bad;
            }
            key = KEY_PLAYER;
        } else if (!strcmp(s, "default")) {
            key = KEY_DEFAULT;
            if (set == 3) set = 0;                  /* a plain default is the civilians' */
        }
        else {
            size_t d = strspn(s, "0123456789");
            key = (d && !s[d] && d <= 3) ? atoi(s) : -1;
            if (key < 0 || key > 254) {
                fail(why, n, "%s line %d: '%s' is not a remap 0..254, none, player or default", path, l.line, s);
                goto bad;
            }
        }
        if (t->count[set][key]) {
            fail(why, n, "%s line %d: '%s' appears twice", path, l.line, s);
            goto bad;
        }
        if (t->nnames + (uint32_t)(l.nt - 1) > G3P_TABLE_NAMES) {
            fail(why, n, "%s line %d: more than %d model names in the table", path, l.line, G3P_TABLE_NAMES);
            goto bad;
        }
        for (k = 1; k < l.nt; k++)
            if (strlen(l.tok[k]) >= G3P_NAME) {
                fail(why, n, "%s line %d: model name '%s' is too long", path, l.line, l.tok[k]);
                goto bad;
            }
        t->first[set][key] = (uint16_t)t->nnames;
        t->count[set][key] = (uint16_t)(l.nt - 1);
        for (k = 1; k < l.nt; k++) strcpy(t->names[t->nnames++], l.tok[k]);
    }
    if (rc < 0) goto bad;
    fclose(l.f);
    return 0;
bad:
    fclose(l.f);
    memset(t, 0, sizeof *t);
    return -1;
}

static uint32_t mix32(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

const char *g3p_table_pick(const g3p_table_t *t, int remap, int set, int is_player, uint32_t ped_ptr)
{
    int ks = -1, kk = -1;
    if (!t) return NULL;
    if (is_player) { ks = 3; kk = KEY_PLAYER; }
    else {
        int r = remap >= 0 && remap <= 255;
        int s = set >= 0 && set <= 2;
        if (r && s && t->count[set][remap]) { ks = set; kk = remap; }
        else if (r && t->count[3][remap]) { ks = 3; kk = remap; }
        else if (s && t->count[set][KEY_DEFAULT]) { ks = set; kk = KEY_DEFAULT; }
    }
    if (kk < 0 || !t->count[ks][kk]) return NULL;
    return t->names[t->first[ks][kk] + mix32(ped_ptr) % t->count[ks][kk]];
}

/* ---- the animation groups ------------------------------------------------- */

int g3p_groups_load(g3p_groups_t *g, const char *path, char *why, size_t n)
{
    static const char *const keys[G3P_CLIPS] = { "idle=", "walk=", "run=", "sprint=" };
    lines_t l;
    int rc;
    memset(g, 0, sizeof *g);
    memset(&l, 0, sizeof l);
    l.path = path;
    l.f = path ? fopen(path, "r") : NULL;
    if (!l.f) {
        fail(why, n, "%s: cannot open (%s)", path ? path : "(no groups)", strerror(errno));
        return -1;
    }
    while ((rc = next_line(&l, why, n)) == 1) {
        int k, c, have = 0;
        if (!l.nt) continue;
        if (l.nt != 1 + G3P_CLIPS || strlen(l.tok[0]) >= sizeof g->group[0]) {
            fail(why, n, "%s line %d: want '<group> walk=<anim> run=<anim> sprint=<anim> idle=<anim>'", path, l.line);
            goto bad;
        }
        if (g3p_group_clip(g, l.tok[0], G3P_IDLE)) {
            fail(why, n, "%s line %d: group '%s' appears twice", path, l.line, l.tok[0]);
            goto bad;
        }
        if (g->n == G3P_MAX_GROUPS) {
            fail(why, n, "%s line %d: more than %d groups", path, l.line, G3P_MAX_GROUPS);
            goto bad;
        }
        for (k = 1; k < l.nt; k++) {
            const char *v = NULL;
            for (c = 0; c < G3P_CLIPS; c++)
                if (!strncmp(l.tok[k], keys[c], strlen(keys[c]))) { v = l.tok[k] + strlen(keys[c]); break; }
            if (!v || !*v || strlen(v) >= sizeof g->clip[0][0] || (have & (1 << c))) {
                fail(why, n, "%s line %d: '%s' is not a new walk=, run=, sprint= or idle= with a name", path,
                     l.line, l.tok[k]);
                goto bad;
            }
            have |= 1 << c;
            strcpy(g->clip[g->n][c], v);
        }
        strcpy(g->group[g->n++], l.tok[0]);
    }
    if (rc < 0) goto bad;
    fclose(l.f);
    return 0;
bad:
    fclose(l.f);
    memset(g, 0, sizeof *g);
    return -1;
}

const char *g3p_group_clip(const g3p_groups_t *g, const char *group, int clip)
{
    uint32_t i;
    if (!g || !group || clip < 0 || clip >= G3P_CLIPS) return NULL;
    for (i = 0; i < g->n; i++)
        if (!strcmp(g->group[i], group)) return g->clip[i][clip];
    return NULL;
}

/* ---- the clip and its pace ------------------------------------------------ */

int g3p_choose(float speed, float walk_min, float run_min)
{
    if (!(speed >= walk_min)) return G3P_IDLE;
    if (speed < run_min) return G3P_WALK;
    return G3P_RUN;
}

int g3p_choose_hyst(int prev, float speed, float walk_min, float run_min, float margin)
{
    int c = g3p_choose(speed, walk_min, run_min);
    if (!(margin > 0.0f)) return c;
    if (prev == G3P_RUN && c != G3P_RUN && speed >= run_min - margin) return G3P_RUN;
    if (prev >= G3P_WALK && c == G3P_IDLE && speed >= walk_min - margin) return G3P_WALK;
    return c;
}

float g3p_anim_stride(const g3p_anim_t *a)
{
    uint32_t i;
    if (!a) return 0.0f;
    for (i = 0; i < a->ntracks; i++) {
        const g3p_track_t *t = &a->tracks[i];
        float dt;
        if (!t->has_trans || t->nkeys < 2) continue;
        dt = t->keys[t->nkeys - 1].time - t->keys[0].time;
        return dt > 0.0f ? (t->keys[t->nkeys - 1].t[1] - t->keys[0].t[1]) / dt : 0.0f;
    }
    return 0.0f;
}

/* ---- the pose ------------------------------------------------------------- */

static void quat_norm(float q[4])
{
    float n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (!(n > 1e-12f) || !isfinite(n)) {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
        return;
    }
    n = 1.0f / sqrtf(n);
    for (int i = 0; i < 4; i++) q[i] *= n;
}

/* a and b unit; the short way round */
static void slerp(const float a[4], const float b[4], float f, float o[4])
{
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = 1.0f, wa, wb;
    int i;
    if (d < 0.0f) { d = -d; s = -1.0f; }
    if (d > 0.9995f) {
        wa = 1.0f - f;
        wb = f;
    } else {
        float th = acosf(d), st = sinf(th);
        wa = sinf((1.0f - f) * th) / st;
        wb = sinf(f * th) / st;
    }
    for (i = 0; i < 4; i++) o[i] = wa * a[i] + s * wb * b[i];
    quat_norm(o);
}

/* the rotation of a 3x4 matrix's 3x3 part (Shepperd), as tests/gta3_xbox_peds_read_test.py */
static void quat_from_matrix(const float m[12], float q[4])
{
    float r00 = m[0], r01 = m[1], r02 = m[2], r10 = m[4], r11 = m[5], r12 = m[6], r20 = m[8], r21 = m[9],
          r22 = m[10], tr = r00 + r11 + r22, s;
    if (tr > 0.0f) {
        s = sqrtf(tr + 1.0f) * 2.0f;
        q[0] = (r21 - r12) / s; q[1] = (r02 - r20) / s; q[2] = (r10 - r01) / s; q[3] = 0.25f * s;
    } else if (r00 >= r11 && r00 >= r22) {
        s = sqrtf(1.0f + r00 - r11 - r22) * 2.0f;
        q[0] = 0.25f * s; q[1] = (r01 + r10) / s; q[2] = (r02 + r20) / s; q[3] = (r21 - r12) / s;
    } else if (r11 >= r22) {
        s = sqrtf(1.0f + r11 - r00 - r22) * 2.0f;
        q[0] = (r01 + r10) / s; q[1] = 0.25f * s; q[2] = (r12 + r21) / s; q[3] = (r02 - r20) / s;
    } else {
        s = sqrtf(1.0f + r22 - r00 - r11) * 2.0f;
        q[0] = (r02 + r20) / s; q[1] = (r12 + r21) / s; q[2] = 0.25f * s; q[3] = (r10 - r01) / s;
    }
    quat_norm(q);
}

/* a unit quaternion and a translation to a 3x4 matrix */
static void quat_to_matrix(const float q[4], const float t[3], float m[12])
{
    float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1.0f - 2.0f * (y * y + z * z); m[1] = 2.0f * (x * y - z * w); m[2] = 2.0f * (x * z + y * w);
    m[4] = 2.0f * (x * y + z * w); m[5] = 1.0f - 2.0f * (x * x + z * z); m[6] = 2.0f * (y * z - x * w);
    m[8] = 2.0f * (x * z - y * w); m[9] = 2.0f * (y * z + x * w); m[10] = 1.0f - 2.0f * (x * x + y * y);
    m[3] = t[0]; m[7] = t[1]; m[11] = t[2];
}

static void mat_mul(const float a[12], const float b[12], float o[12])
{
    int i, j;
    for (i = 0; i < 3; i++) {
        const float *r = a + 4 * i;
        for (j = 0; j < 4; j++) o[4 * i + j] = r[0] * b[j] + r[1] * b[4 + j] + r[2] * b[8 + j];
        o[4 * i + 3] += r[3];
    }
}

static const float ident[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };

/* the track of anim for bone i named name (the same index first: the usual order), NULL if none
 * or it has no keys */
static const g3p_track_t *find_track(const g3p_anim_t *a, uint32_t i, const char *name)
{
    uint32_t k;
    if (!a) return NULL;
    if (i < a->ntracks && !strcasecmp(a->tracks[i].bone, name)) return a->tracks[i].nkeys ? &a->tracks[i] : NULL;
    for (k = 0; k < a->ntracks; k++)
        if (!strcasecmp(a->tracks[k].bone, name)) return a->tracks[k].nkeys ? &a->tracks[k] : NULL;
    return NULL;
}

/* the clip's time looped into 0..duration */
static float loop_time(const g3p_anim_t *a, float t)
{
    if (!a || !isfinite(t) || !(a->duration > 0.0f)) return 0.0f;
    t = fmodf(t, a->duration);
    if (t < 0.0f) t += a->duration;
    return t;
}

/* rotation (unit) and translation of a track at t */
static void sample(const g3p_track_t *tr, float t, float q[4], float p[3])
{
    const g3p_key_t *k = tr->keys;
    uint32_t n = tr->nkeys, lo, hi;
    int i;
    if (n == 1 || t <= k[0].time) {
        memcpy(q, k[0].q, 16); memcpy(p, k[0].t, 12); quat_norm(q);
        return;
    }
    if (t >= k[n - 1].time) {
        memcpy(q, k[n - 1].q, 16); memcpy(p, k[n - 1].t, 12); quat_norm(q);
        return;
    }
    lo = 0; hi = n - 1;                      /* k[lo].time <= t < k[hi].time */
    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;
        if (k[mid].time <= t) lo = mid; else hi = mid;
    }
    {
        float f = (t - k[lo].time) / (k[hi].time - k[lo].time), a[4], b[4];
        memcpy(a, k[lo].q, 16); memcpy(b, k[hi].q, 16);
        quat_norm(a); quat_norm(b);
        slerp(a, b, f, q);
        for (i = 0; i < 3; i++) p[i] = k[lo].t[i] + f * (k[hi].t[i] - k[lo].t[i]);
    }
}

/* one clip's rotation and translation for a bone, the bind standing in for what the clip lacks */
static void layer(const g3p_track_t *tr, float t, int root, const float bind_q[4], const float bind_t[3],
                  float q[4], float p[3])
{
    if (tr) sample(tr, t, q, p); else memcpy(q, bind_q, 16);
    /* only the root's track translation counts; the others keep their bind */
    if (!tr || !root || !tr->has_trans) memcpy(p, bind_t, 12);
}

void g3p_pose_blend(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
                    const g3p_anim_t *c, float tc, float blend, float cmix, int drop_root_xy,
                    float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12])
{
    float world[G3P_MAX_BONES][12];
    uint32_t i, nb = m ? m->nbones : 0;
    if (!b || !(blend > 0.0f)) { b = c = NULL; blend = 0.0f; }
    if (blend > 1.0f) blend = 1.0f;
    if (!c || !(cmix > 0.0f)) { c = NULL; cmix = 0.0f; }
    if (cmix > 1.0f) cmix = 1.0f;
    t = loop_time(a, t);
    tb = loop_time(b, tb);
    tc = loop_time(c, tc);
    if (nb > G3P_MAX_BONES) nb = G3P_MAX_BONES;
    for (i = 0; i < nb; i++) {
        const g3p_bone_t *bone = &m->bones[i];
        const g3p_track_t *ta = find_track(a, i, bone->name), *tbk = find_track(b, i, bone->name),
                          *tck = find_track(c, i, bone->name);
        float local[12];
        int root = i == 0;
        if (!ta && !tbk && !tck) {
            memcpy(local, bone->local, sizeof local);
        } else {
            float bind_q[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, qa[4], qb[4], qc[4], q[4], pa[3], pb[3], pc[3], p[3];
            const float bind_t[3] = { bone->local[3], bone->local[7], bone->local[11] };
            int k;
            if (!ta || !tbk || !tck) quat_from_matrix(bone->local, bind_q);
            layer(ta, t, root, bind_q, bind_t, qa, pa);
            layer(tbk, tb, root, bind_q, bind_t, qb, pb);
            if (c) {                                /* the old pose is itself a mix of b and c */
                float qm[4];
                layer(tck, tc, root, bind_q, bind_t, qc, pc);
                slerp(qb, qc, cmix, qm);
                memcpy(qb, qm, sizeof qb);
                for (k = 0; k < 3; k++) pb[k] += cmix * (pc[k] - pb[k]);
            }
            if (blend > 0.0f) slerp(qa, qb, blend, q); else memcpy(q, qa, sizeof q);
            for (k = 0; k < 3; k++) p[k] = pa[k] + blend * (pb[k] - pa[k]);
            quat_to_matrix(q, p, local);
        }
        if (root && drop_root_xy) local[3] = local[7] = 0.0f;
        if (bone->parent < 0) memcpy(world[i], local, sizeof local);
        else mat_mul(world[bone->parent], local, world[i]);
    }
    for (i = nb; i < G3P_MAX_BONES; i++) memcpy(world[i], ident, sizeof ident);
    if (out_palette) {
        for (i = 0; i < nb; i++) mat_mul(world[i], m->bones[i].inv, out_palette[i]);
        for (i = nb; i < G3P_MAX_BONES; i++) memcpy(out_palette[i], ident, sizeof ident);
    }
    if (out_world) memcpy(out_world, world, sizeof world);
}

void g3p_pose_full(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
                   float blend, int drop_root_xy, float out_palette[G3P_MAX_BONES][12],
                   float out_world[G3P_MAX_BONES][12])
{
    g3p_pose_blend(m, a, t, b, tb, NULL, 0.0f, blend, 0.0f, drop_root_xy, out_palette, out_world);
}

void g3p_pose_slot(const g3p_model_t *m, const g3p_slot_t *s, const g3p_anim_t *const anim[G3P_CLIPS],
                   int drop_root_xy, float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12])
{
    int cur = s ? s->clip : -1, p1 = s ? s->prev_clip : -1, p2 = s ? s->prev2_clip : -1;
    if (cur < 0 || cur >= G3P_CLIPS) cur = -1;
    if (p1 < 0 || p1 >= G3P_CLIPS) p1 = p2 = -1;
    if (p2 < 0 || p2 >= G3P_CLIPS) p2 = -1;
    g3p_pose_blend(m, cur >= 0 ? anim[cur] : NULL, s ? s->t : 0.0f, p1 >= 0 ? anim[p1] : NULL, s ? s->prev_t : 0.0f,
                   p2 >= 0 ? anim[p2] : NULL, s ? s->prev2_t : 0.0f, s ? s->blend : 0.0f, s ? s->prev2_mix : 0.0f,
                   drop_root_xy, out_palette, out_world);
}

void g3p_pose(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
              float blend, int drop_root_xy, float out_palette[G3P_MAX_BONES][12])
{
    g3p_pose_full(m, a, t, b, tb, blend, drop_root_xy, out_palette, NULL);
}

void g3p_rigid_matrix(const float bone_world[12], const float m[12], float out[12])
{
    mat_mul(bone_world, m, out);
}

void g3p_world_matrix(float heading, const float pos[3], float foot, float scale, float w[12])
{
    float fx = sinf(heading), fy = -cosf(heading), rx = -fy, ry = fx;
    float m[12] = { scale * rx, scale * fx, 0.0f, pos[0], scale * ry, scale * fy, 0.0f, pos[1],
                    0.0f, 0.0f, scale, pos[2] + foot * scale };
    memcpy(w, m, sizeof m);
}

/* ---- stage 2: one-shot clips, held frames, per-bone layers, root modes ------ */

/* the clip's time in mode: looped as the stage-1 pose does, or held in 0..duration (the last key holds); NaN is 0 */
static float mode_time(const g3p_anim_t *a, float t, int mode)
{
    if (t != t) t = 0.0f;
    if (mode != G3P_HOLD) return loop_time(a, t);
    if (!a || !(a->duration > 0.0f) || !(t > 0.0f)) return 0.0f;
    return t < a->duration ? t : a->duration;
}

static uint32_t bone_count(const g3p_model_t *m)
{
    uint32_t nb = m ? m->nbones : 0;
    return nb > G3P_MAX_BONES ? G3P_MAX_BONES : nb;
}

void g3p_locals(const g3p_model_t *m, const g3p_anim_t *a, float t, int mode, g3p_locals_t *out)
{
    uint32_t i, nb = bone_count(m);
    if (!out) return;
    t = mode_time(a, t, mode);
    for (i = 0; i < nb; i++) {
        const g3p_bone_t *bone = &m->bones[i];
        const g3p_track_t *tr = find_track(a, i, bone->name);
        float bind_q[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        const float bind_t[3] = { bone->local[3], bone->local[7], bone->local[11] };
        if (!tr) quat_from_matrix(bone->local, bind_q);
        layer(tr, t, i == 0, bind_q, bind_t, out->q[i], out->t[i]);
    }
    for (i = nb; i < G3P_MAX_BONES; i++) {
        out->q[i][0] = out->q[i][1] = out->q[i][2] = 0.0f;
        out->q[i][3] = 1.0f;
        out->t[i][0] = out->t[i][1] = out->t[i][2] = 0.0f;
    }
}

void g3p_locals_mix(const g3p_model_t *m, g3p_locals_t *dst, const g3p_locals_t *src, float w, uint32_t mask)
{
    uint32_t i, nb = bone_count(m);
    if (!dst || !src || !(w > 0.0f)) return;
    if (w > 1.0f) w = 1.0f;
    for (i = 0; i < nb; i++) {
        float q[4];
        int k;
        if (!(mask >> i & 1u)) continue;
        slerp(dst->q[i], src->q[i], w, q);
        memcpy(dst->q[i], q, sizeof q);
        for (k = 0; k < 3; k++) dst->t[i][k] += w * (src->t[i][k] - dst->t[i][k]);
    }
}

void g3p_locals_pose(const g3p_model_t *m, const g3p_locals_t *l, int root, float out_palette[G3P_MAX_BONES][12],
                     float out_world[G3P_MAX_BONES][12])
{
    float world[G3P_MAX_BONES][12];
    uint32_t i, nb = l ? bone_count(m) : 0;
    for (i = 0; i < nb; i++) {
        const g3p_bone_t *bone = &m->bones[i];
        float local[12];
        quat_to_matrix(l->q[i], l->t[i], local);
        if (i == 0 && root != G3P_ROOT_KEEP) local[3] = local[7] = 0.0f;
        if (bone->parent < 0) memcpy(world[i], local, sizeof local);
        else mat_mul(world[bone->parent], local, world[i]);
    }
    for (i = nb; i < G3P_MAX_BONES; i++) memcpy(world[i], ident, sizeof ident);
    if (out_palette) {
        for (i = 0; i < nb; i++) mat_mul(world[i], m->bones[i].inv, out_palette[i]);
        for (i = nb; i < G3P_MAX_BONES; i++) memcpy(out_palette[i], ident, sizeof ident);
    }
    if (out_world) memcpy(out_world, world, sizeof world);
}

uint32_t g3p_anim_mask(const g3p_model_t *m, const g3p_anim_t *a)
{
    uint32_t i, nb = bone_count(m), mask = 0;
    for (i = 0; i < nb; i++)
        if (find_track(a, i, m->bones[i].name)) mask |= 1u << i;
    return mask;
}

uint32_t g3p_subtree_mask(const g3p_model_t *m, const char *bone)
{
    uint32_t i, j, nb = bone_count(m), mask;
    if (!bone) return 0;
    for (j = 0; j < nb && strcasecmp(m->bones[j].name, bone); j++) {}
    if (j == nb) return 0;
    mask = 1u << j;
    for (i = j + 1; i < nb; i++) {                  /* a parent is always an earlier bone */
        int32_t p = m->bones[i].parent;
        if (p >= 0 && (uint32_t)p < nb && (mask >> p & 1u)) mask |= 1u << i;
    }
    return mask;
}

float g3p_once_time(const g3p_anim_t *a, float phase)
{
    if (!a || !(phase > 0.0f)) return 0.0f;
    if (phase > 1.0f) phase = 1.0f;
    return phase * a->duration;
}

float g3p_game_phase(int frame, float ticks_in_frame, int ticks_per_frame, int nframes)
{
    float f, p;
    if (nframes <= 0 || ticks_per_frame <= 0 || frame < 0) return -1.0f;
    f = ticks_in_frame / (float)ticks_per_frame;
    if (!(f > 0.0f)) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    p = ((float)frame + f) / (float)nframes;
    return p > 1.0f ? 1.0f : p;
}

void g3p_root_at(const g3p_model_t *m, const g3p_anim_t *a, float t, int mode, float out[3])
{
    const g3p_track_t *tr;
    float q[4];
    if (!out) return;
    out[0] = out[1] = out[2] = 0.0f;
    if (!a || !bone_count(m)) return;
    tr = find_track(a, 0, m->bones[0].name);    /* bone 0's, as g3p_locals and layer() take it */
    if (!tr || !tr->has_trans) return;
    sample(tr, mode_time(a, t, mode), q, out);
}

/* ---- the pool ------------------------------------------------------------- */

#define FADE_S 0.15f
#define DT_MAX 0.1f

void g3p_pool_init(g3p_pool_t *p, uint32_t frames_per_s)
{
    memset(p, 0, sizeof *p);
    p->frames_per_s = frames_per_s ? frames_per_s : 30;
}

static void slot_reset(g3p_slot_t *s, uint32_t ped, const char *model)
{
    memset(s, 0, sizeof *s);
    s->ped = ped;
    snprintf(s->model, sizeof s->model, "%s", model);
    s->clip = -1;
    s->prev_clip = s->prev2_clip = -1;
    s->rate = s->prev_rate = s->prev2_rate = 1.0f;
}

static int stale(const g3p_pool_t *p, const g3p_slot_t *s, uint64_t frame)
{
    return frame > s->frame && frame - s->frame > 2ull * (p->frames_per_s ? p->frames_per_s : 30);
}

g3p_slot_t *g3p_pool_get(g3p_pool_t *p, uint32_t ped, const char *model, const float pos[3], uint64_t frame)
{
    g3p_slot_t *s = NULL, *freeslot = NULL;
    uint32_t i;
    if (!p || !ped) return NULL;
    if (!model) model = "";
    for (i = 0; i < G3P_POOL; i++) {
        if (p->slots[i].ped == ped) { s = &p->slots[i]; break; }
        if (!freeslot && !p->slots[i].ped) freeslot = &p->slots[i];
    }
    if (s) {
        int reset = strncmp(s->model, model, sizeof s->model - 1) || stale(p, s, frame);
        if (!reset && pos && s->have_pos) {
            float dx = pos[0] - s->pos[0], dy = pos[1] - s->pos[1], dz = pos[2] - s->pos[2];
            reset = dx * dx + dy * dy + dz * dz > 1.0f;
        }
        if (reset) slot_reset(s, ped, model);
    } else {
        if (!freeslot) {
            for (i = 0; i < G3P_POOL; i++)
                if (stale(p, &p->slots[i], frame)) {
                    p->slots[i].ped = 0;
                    if (!freeslot) freeslot = &p->slots[i];
                }
            if (!freeslot) {
                p->full++;
                return NULL;
            }
        }
        s = freeslot;
        slot_reset(s, ped, model);
    }
    if (pos) memcpy(s->pos, pos, sizeof s->pos), s->have_pos = 1;
    s->frame = frame;
    return s;
}

#define SPEED_EASE (1.0f / 3.0f)

float g3p_speed_note(g3p_slot_t *s, const float pos[3], uint64_t tick, uint32_t ticks_per_s)
{
    uint64_t d;
    if (!s || !pos) return s ? s->speed : 0.0f;
    if (!ticks_per_s) ticks_per_s = 30;
    if (s->spd_n && tick == s->spd_tick) return s->speed;
    d = tick - s->spd_tick;
    if (s->spd_n && tick > s->spd_tick && d <= 2) {
        float dx = pos[0] - s->spd_pos[0], dy = pos[1] - s->spd_pos[1];
        float v = sqrtf(dx * dx + dy * dy) * (float)ticks_per_s / (float)d;
        if (isfinite(v)) s->speed = s->spd_n == 1 ? v : s->speed + (v - s->speed) * SPEED_EASE;
        s->spd_n++;
    } else {
        s->spd_n = 1;                               /* a first place, or a gap: measured from here */
    }
    memcpy(s->spd_pos, pos, sizeof s->spd_pos);
    s->spd_tick = tick;
    return s->speed;
}

static int is_cycle(int clip) { return clip == G3P_WALK || clip == G3P_RUN || clip == G3P_SPRINT; }

void g3p_step(g3p_slot_t *s, int clip, float speed, float stride, float scale, float dt, const float dur[G3P_CLIPS])
{
    float rate = 1.0f, d = stride * scale;
    if (!s) return;
    if (!(dt > 0.0f)) dt = 0.0f;
    if (dt > DT_MAX) dt = DT_MAX;
    if (clip != G3P_IDLE && d > 0.0f && isfinite(d) && isfinite(speed)) {
        rate = speed / d;
        if (!(rate >= 0.5f)) rate = 0.5f;
        if (rate > 2.0f) rate = 2.0f;
    }
    if (clip != s->clip) {
        if (s->clip < 0) {                          /* the first clip: no fade */
            s->prev_clip = s->prev2_clip = -1;
            s->prev_t = 0.0f;
            s->blend = 0.0f;
            s->t = 0.0f;
        } else if (s->prev_clip >= 0 && s->prev2_clip < 0 && clip == s->prev_clip) {
            /* back to the clip still fading out: it takes over where it is, the fade turned round */
            int c = s->clip;
            float t = s->t, r = s->rate;
            s->clip = s->prev_clip, s->t = s->prev_t, s->rate = s->prev_rate;
            s->prev_clip = c, s->prev_t = t, s->prev_rate = r;
            s->blend = 1.0f - s->blend;
        } else {
            /* The pose on screen now (the current clip and the ones fading out, each with its weight) becomes
             * the old pose and fades out whole, so the new clip starts at weight 0 and nothing jumps. The old
             * pose keeps its two heaviest clips (a third mid-fade is the common case: idle -> walk -> run). */
            struct { int c; float t, r, w; } L[3];
            int n = 0, i, j, a1, a2;
            float t = 0.0f, w1, w2;
            if (s->prev_clip < 0) {
                L[n].c = s->clip, L[n].t = s->t, L[n].r = s->rate, L[n].w = 1.0f, n++;
            } else {
                float bl = s->blend < 0.0f ? 0.0f : s->blend > 1.0f ? 1.0f : s->blend;
                float m = s->prev2_clip >= 0 ? s->prev2_mix : 0.0f;
                L[n].c = s->clip, L[n].t = s->t, L[n].r = s->rate, L[n].w = 1.0f - bl, n++;
                L[n].c = s->prev_clip, L[n].t = s->prev_t, L[n].r = s->prev_rate, L[n].w = bl * (1.0f - m), n++;
                if (s->prev2_clip >= 0)
                    L[n].c = s->prev2_clip, L[n].t = s->prev2_t, L[n].r = s->prev2_rate, L[n].w = bl * m, n++;
            }
            a1 = 0;                                 /* the heaviest, then the next */
            for (i = 1; i < n; i++) if (L[i].w > L[a1].w) a1 = i;
            a2 = -1;
            for (j = 0; j < n; j++) if (j != a1 && (a2 < 0 || L[j].w > L[a2].w)) a2 = j;
            w1 = L[a1].w, w2 = a2 >= 0 ? L[a2].w : 0.0f;
            s->prev_clip = L[a1].c, s->prev_t = L[a1].t, s->prev_rate = L[a1].r;
            if (a2 >= 0 && w1 + w2 > 1e-6f) {
                s->prev2_clip = L[a2].c, s->prev2_t = L[a2].t, s->prev2_rate = L[a2].r;
                s->prev2_mix = w2 / (w1 + w2);
            } else {
                s->prev2_clip = -1, s->prev2_t = 0.0f, s->prev2_rate = 1.0f, s->prev2_mix = 0.0f;
            }
            s->blend = 1.0f;
            if (dur && is_cycle(clip) && is_cycle(s->prev_clip) && dur[s->prev_clip] > 0.0f && dur[clip] > 0.0f
                && isfinite(s->prev_t)) {
                float f = fmodf(s->prev_t / dur[s->prev_clip], 1.0f);
                if (f < 0.0f) f += 1.0f;
                t = f * dur[clip];                  /* the same point of the cycle: the feet stay in step */
            }
            s->t = t;
        }
        s->clip = clip;
    }
    s->rate = rate;
    s->t += dt * rate;
    if (s->prev_clip >= 0) {
        s->prev_t += dt * s->prev_rate;
        if (s->prev2_clip >= 0) s->prev2_t += dt * s->prev2_rate;
        s->blend -= dt / FADE_S;
        if (s->blend <= 1e-4f) {
            s->blend = 0.0f;
            s->prev_clip = s->prev2_clip = -1;
        }
    }
}

float g3p_scale_step(g3p_slot_t *s, float target, float dt)
{
    float f;
    if (!(target > 0.0f) || !isfinite(target)) return s ? s->scale : 0.0f;   /* 0: not set yet */
    if (!s) return target;
    if (!(dt > 0.0f)) dt = 0.0f;
    if (dt > DT_MAX) dt = DT_MAX;
    if (!(s->scale_to > 0.0f)) {                    /* not set yet: the first call snaps */
        s->scale = s->scale_from = s->scale_to = target;
        s->scale_age = G3P_SCALE_BLEND_S;
        return s->scale;
    }
    if (target != s->scale_to) {                    /* a new target: from where it is now */
        s->scale_from = s->scale;
        s->scale_to = target;
        s->scale_age = 0.0f;
    }
    if (s->scale_age < G3P_SCALE_BLEND_S) {
        s->scale_age += dt;
        f = s->scale_age / G3P_SCALE_BLEND_S;
        s->scale = f >= 1.0f ? s->scale_to : s->scale_from + (s->scale_to - s->scale_from) * f;
    }
    return s->scale;
}

/* ---- stage 2: the action layer --------------------------------------------- */

static uint32_t hash_ptr(uint32_t h, const void *p)
{
    uint64_t v = (uint64_t)(uintptr_t)p;
    h = mix32(h ^ (uint32_t)v);
    return mix32(h ^ (uint32_t)(v >> 32) ^ 0x9e3779b9u);
}

uint32_t g3p_act_key(const g3p_act_t *a)
{
    uint32_t h = mix32(0x2545f491u ^ (uint32_t)(a ? a->root : 0));
    h = hash_ptr(h, a ? (const void *)a->a : NULL);
    h = hash_ptr(h ^ 0x68e31da4u, a ? (const void *)a->up : NULL);
    return h > G3P_ACT_LOCO ? h : h + 2u;           /* never 0, never the locomotion's key */
}

void g3p_slot_locals(const g3p_model_t *m, const g3p_slot_t *s, const g3p_anim_t *const anim[G3P_CLIPS],
                     g3p_locals_t *out)
{
    int cur = s ? s->clip : -1, p1 = s ? s->prev_clip : -1, p2 = s ? s->prev2_clip : -1;
    const g3p_anim_t *b, *c;
    float blend = s ? s->blend : 0.0f, cmix = s ? s->prev2_mix : 0.0f;
    if (!out) return;
    if (!anim) cur = p1 = p2 = -1;
    if (cur < 0 || cur >= G3P_CLIPS) cur = -1;          /* the clips and weights as g3p_pose_slot and g3p_pose_blend */
    if (p1 < 0 || p1 >= G3P_CLIPS) p1 = p2 = -1;
    if (p2 < 0 || p2 >= G3P_CLIPS) p2 = -1;
    g3p_locals(m, cur >= 0 ? anim[cur] : NULL, s ? s->t : 0.0f, G3P_LOOP, out);
    b = p1 >= 0 ? anim[p1] : NULL;
    c = p2 >= 0 ? anim[p2] : NULL;
    if (b && blend > 0.0f) {
        g3p_locals_t old;
        g3p_locals(m, b, s->prev_t, G3P_LOOP, &old);
        if (c && cmix > 0.0f) {                         /* the old pose is itself a mix of two clips */
            g3p_locals_t c2;
            g3p_locals(m, c, s->prev2_t, G3P_LOOP, &c2);
            g3p_locals_mix(m, &old, &c2, cmix, G3P_ALL_BONES);
        }
        g3p_locals_mix(m, out, &old, blend, G3P_ALL_BONES);
    }
}

void g3p_act_locals(const g3p_model_t *m, const g3p_act_t *act, g3p_locals_t *out)
{
    if (!out) return;
    if (!act) {
        g3p_locals(m, NULL, 0.0f, G3P_HOLD, out);
        return;
    }
    g3p_locals(m, act->a, act->t, act->mode, out);
    if (act->up) {
        g3p_locals_t up;
        g3p_locals(m, act->up, act->up_t, act->up_mode, &up);
        g3p_locals_mix(m, out, &up, 1.0f, g3p_anim_mask(m, act->up) & g3p_subtree_mask(m, "Smid"));
    }
}

void g3p_act_step(g3p_slot_t *s, uint32_t key, float dt)
{
    if (!s) return;
    if (!(dt > 0.0f)) dt = 0.0f;
    if (dt > DT_MAX) dt = DT_MAX;
    if (key != s->act_key) {
        if (s->act_have) {                              /* fade from what is on screen now */
            s->act_from = s->act_last;
            memcpy(s->w_from, s->w_last, sizeof s->w_from);
            s->act_fade = 1.0f;
        }
        s->act_key = key;
        s->act_age = 0.0f;
        return;
    }
    if (s->act_fade > 0.0f) {
        s->act_fade -= dt / FADE_S;
        if (s->act_fade <= 1e-4f) s->act_fade = 0.0f;
    }
    s->act_age += dt;
}

void g3p_act_finish(const g3p_model_t *m, g3p_slot_t *s, const g3p_locals_t *now, int root, const float w_now[12],
                    float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12], float out_w[12])
{
    g3p_locals_t l;
    float fade = s && s->act_have ? s->act_fade : 0.0f, w[12];
    assert(now);                                    /* the caller's pose; without one nothing is written */
    if (!now) return;
    l = *now;
    if (root == G3P_ROOT_DROP_XY) l.t[0][0] = l.t[0][1] = 0.0f;
    if (fade > 0.0f) g3p_locals_mix(m, &l, &s->act_from, fade, G3P_ALL_BONES);
    if (s) {
        s->act_last = l;
        s->act_have = 1;
    }
    g3p_locals_pose(m, &l, G3P_ROOT_KEEP, out_palette, out_world);
    if (!w_now) return;
    if (fade > 0.0f) g3p_world_mix(s->w_from, w_now, 1.0f - fade, w);
    else memcpy(w, w_now, sizeof w);
    if (s) memcpy(s->w_last, w, sizeof w);
    if (out_w) memcpy(out_w, w, sizeof w);
}

int g3p_act_hold(const g3p_model_t *m, g3p_slot_t *s, const float w_now[12],
                 float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12])
{
    if (!s || !s->act_have) return -1;
    /* what is on screen now (the pose held, at w_now) is what any fade goes on from: a fade in progress, or the next
     * change's (which g3p_act_step takes from act_last and w_last) */
    s->act_from = s->act_last;
    if (w_now) {
        memcpy(s->w_last, w_now, sizeof s->w_last);
        memcpy(s->w_from, w_now, sizeof s->w_from);
    } else {
        memcpy(s->w_from, s->w_last, sizeof s->w_from);
    }
    g3p_locals_pose(m, &s->act_last, G3P_ROOT_KEEP, out_palette, out_world);
    return 0;
}

static float det3(const float m[12])
{
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
}

void g3p_world_mix(const float a[12], const float b[12], float w, float out[12])
{
    float ma[12], mb[12], qa[4], qb[4], q[4], t[3], sa, sb, sc;
    int k, mirror;
    if (!(w > 0.0f)) { memcpy(out, a, 12 * sizeof *out); return; }    /* NaN too */
    if (w >= 1.0f) { memcpy(out, b, 12 * sizeof *out); return; }
    mirror = det3(a) < 0.0f;
    sa = sqrtf(a[0] * a[0] + a[4] * a[4] + a[8] * a[8]);
    sb = sqrtf(b[0] * b[0] + b[4] * b[4] + b[8] * b[8]);
    if (mirror != (det3(b) < 0.0f) || !(sa > 1e-12f) || !(sb > 1e-12f) || !isfinite(sa) || !isfinite(sb)) {
        memcpy(out, w >= 0.5f ? b : a, 12 * sizeof *out);   /* no rotation between them: the nearer end */
        return;
    }
    memcpy(ma, a, sizeof ma);
    memcpy(mb, b, sizeof mb);
    for (k = 0; k < 12; k += 4) {
        if (mirror) ma[k + 1] = -ma[k + 1], mb[k + 1] = -mb[k + 1];   /* the model-y column: a mirror made a rotation */
        ma[k] /= sa, ma[k + 1] /= sa, ma[k + 2] /= sa;
        mb[k] /= sb, mb[k + 1] /= sb, mb[k + 2] /= sb;
    }
    quat_from_matrix(ma, qa);
    quat_from_matrix(mb, qb);
    slerp(qa, qb, w, q);
    for (k = 0; k < 3; k++) t[k] = a[4 * k + 3] + w * (b[4 * k + 3] - a[4 * k + 3]);
    quat_to_matrix(q, t, out);
    sc = sa + w * (sb - sa);
    for (k = 0; k < 12; k += 4) {
        out[k] *= sc, out[k + 1] *= sc, out[k + 2] *= sc;
        if (mirror) out[k + 1] = -out[k + 1];
    }
}
