/* GTA III sky for GTA2's 3D view: the sky cache loader, the time cycle mix and
 * the clock. See gta2_sky.h; the cache format is documented in
 * tools/gta3_xbox/cache.py (g3sky), whose readers this mirrors check for check.
 * All fields are little-endian and unpadded, so they are read with memcpy. */
#include "gta2_sky.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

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

static uint32_t u32at(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static float f32at(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

/* a NUL-terminated name in a field of n bytes, copied; -1 when there is no NUL */
static int name_at(char *dst, const uint8_t *p, size_t n)
{
    if (!memchr(p, 0, n)) return -1;
    memcpy(dst, p, n);
    return 0;
}

/* ---- index.txt ------------------------------------------------------------ */

static int parse_index(const char *dir, char sha[65], char *why, size_t wn)
{
    static const char *const want[3] = { "timecyc timecyc.bin", "lights lights.bin", "rain rain.txt" };
    uint8_t *buf;
    size_t len, pos = 0;
    int i;
    if (read_whole(dir, "index.txt", &buf, &len, why, wn)) return -1;
    if (len > 4096 || memchr(buf, 0, len)) {
        fail(why, wn, "index.txt: %s", len > 4096 ? "too large" : "holds a NUL byte");
        goto bad;
    }
    if (len && buf[len - 1] == '\n') len--;
    for (i = 0; i < 4; i++) {
        size_t end = pos, ll;
        char tmp[256];
        if (pos > len) {
            fail(why, wn, "index.txt: a cut cache (fewer than 4 lines)");
            goto bad;
        }
        while (end < len && buf[end] != '\n') end++;
        ll = end - pos;
        if (ll >= sizeof tmp) {
            fail(why, wn, "index.txt line %d: too long", i + 1);
            goto bad;
        }
        memcpy(tmp, buf + pos, ll);
        tmp[ll] = 0;
        if (i == 0) {
            if (strncmp(tmp, "g3sky 1 ", 8) || strlen(tmp + 8) != 64 || strchr(tmp + 8, ' ')) {
                fail(why, wn, "index.txt: first line is not 'g3sky 1 <sha256>' (an old, new or foreign cache?)");
                goto bad;
            }
            memcpy(sha, tmp + 8, 65);
        } else if (strcmp(tmp, want[i - 1])) {
            fail(why, wn, "index.txt line %d: not '%s' (a cut cache?)", i + 1, want[i - 1]);
            goto bad;
        }
        pos = end + 1;
    }
    if (pos <= len) {
        fail(why, wn, "index.txt: lines past the rain file");
        goto bad;
    }
    free(buf);
    return 0;
bad:
    free(buf);
    return -1;
}

/* ---- timecyc.bin ---------------------------------------------------------- */

static int load_timecyc(g3s_cache_t *c, const char *dir, char *why, size_t wn)
{
    uint8_t *buf;
    size_t len;
    uint32_t w, h, k;
    if (read_whole(dir, "timecyc.bin", &buf, &len, why, wn)) return -1;
    if (len < 20) {
        fail(why, wn, "timecyc.bin: truncated: 20 bytes wanted at offset 0, %zu there", len);
        goto bad;
    }
    if (memcmp(buf, "G3TC", 4) || u32at(buf + 4) != 1 || u32at(buf + 8) != G3S_WEATHERS
        || u32at(buf + 12) != G3S_HOURS || u32at(buf + 16) != G3S_COLS) {
        fail(why, wn, "timecyc.bin: not a v1 4x24x40 time cycle");
        goto bad;
    }
    if (len != 20 + sizeof c->rows) {
        fail(why, wn, "timecyc.bin: %s (%zu bytes, %zu wanted)", len < 20 + sizeof c->rows ? "truncated" : "bytes past the end",
             len, 20 + sizeof c->rows);
        goto bad;
    }
    for (w = 0; w < G3S_WEATHERS; w++)
        for (h = 0; h < G3S_HOURS; h++)
            for (k = 0; k < G3S_COLS; k++) {
                float v = f32at(buf + 20 + 4 * ((w * G3S_HOURS + h) * G3S_COLS + k));
                if (!isfinite(v)) {
                    fail(why, wn, "timecyc.bin: weather %u hour %u column %u is not finite", w, h, k);
                    goto bad;
                }
                c->rows[w][h].c[k] = v;
            }
    free(buf);
    return 0;
bad:
    free(buf);
    return -1;
}

/* ---- lights.bin ----------------------------------------------------------- */

#define LIGHT_SIZE 116

typedef struct { g3s_light_t l; uint32_t order; } keyed_t;

static int cmp_keyed(const void *a, const void *b)
{
    const keyed_t *x = a, *y = b;
    int d = strcasecmp(x->l.model, y->l.model);  /* GTA III's model names are matched in any case */
    if (d) return d;
    return x->order > y->order ? 1 : x->order < y->order ? -1 : 0;
}

static int load_lights(g3s_cache_t *c, const char *dir, char *why, size_t wn)
{
    uint8_t *buf;
    size_t len;
    uint32_t i, count, nm = 0;
    keyed_t *tmp = NULL;
    if (read_whole(dir, "lights.bin", &buf, &len, why, wn)) return -1;
    if (len < 12) {
        fail(why, wn, "lights.bin: truncated: 12 bytes wanted at offset 0, %zu there", len);
        goto bad;
    }
    if (memcmp(buf, "G3LT", 4) || u32at(buf + 4) != 1) {
        fail(why, wn, "lights.bin: not a v1 light file");
        goto bad;
    }
    count = u32at(buf + 8);
    if ((uint64_t)count * LIGHT_SIZE != len - 12) {
        fail(why, wn, "lights.bin: %s (%u lights of %d bytes, %zu bytes after the header)",
             (uint64_t)count * LIGHT_SIZE > len - 12 ? "truncated" : "bytes past the end", count, LIGHT_SIZE, len - 12);
        goto bad;
    }
    tmp = calloc(count ? count : 1, sizeof *tmp);
    c->lights = calloc(count ? count : 1, sizeof *c->lights);
    c->models = calloc(count ? count : 1, sizeof *c->models);
    if (!tmp || !c->lights || !c->models) {
        fail(why, wn, "lights.bin: out of memory");
        goto bad;
    }
    for (i = 0; i < count; i++) {
        const uint8_t *p = buf + 12 + (size_t)i * LIGHT_SIZE;
        g3s_light_t *l = &tmp[i].l;
        tmp[i].order = i;
        if (name_at(l->model, p, 24) || name_at(l->corona, p + 40, 24) || name_at(l->shadow, p + 64, 24)) {
            fail(why, wn, "lights.bin: light %u has a name that is not NUL-terminated", i);
            goto bad;
        }
        l->pos[0] = f32at(p + 24), l->pos[1] = f32at(p + 28), l->pos[2] = f32at(p + 32);
        memcpy(l->rgba, p + 36, 4);
        l->corona_far = f32at(p + 88), l->range = f32at(p + 92), l->corona_size = f32at(p + 96);
        l->shadow_size = f32at(p + 100);
        l->shadow_intensity = u32at(p + 104), l->flash = u32at(p + 108), l->flags = u32at(p + 112);
        if (!l->model[0] || !isfinite(l->pos[0]) || !isfinite(l->pos[1]) || !isfinite(l->pos[2])
            || !isfinite(l->corona_far) || !isfinite(l->range) || !isfinite(l->corona_size) || !isfinite(l->shadow_size)) {
            fail(why, wn, "lights.bin: light %u has no model name or a value that is not finite", i);
            goto bad;
        }
    }
    qsort(tmp, count, sizeof *tmp, cmp_keyed);          /* a model's lights together, file order within */
    for (i = 0; i < count; i++) {
        c->lights[i] = tmp[i].l;
        if (!nm || strcasecmp(c->models[nm - 1].name, tmp[i].l.model)) {
            strcpy(c->models[nm].name, tmp[i].l.model);
            c->models[nm].first = i;
            c->models[nm++].count = 0;
        }
        c->models[nm - 1].count++;
    }
    c->nlights = count;
    c->nmodels = nm;
    free(tmp);
    free(buf);
    return 0;
bad:
    free(tmp);
    free(buf);
    free(c->lights);
    free(c->models);
    c->lights = NULL;
    c->models = NULL;
    return -1;
}

uint32_t g3s_lights(const g3s_cache_t *c, const char *model, const g3s_light_t **out)
{
    uint32_t lo = 0, hi;
    if (out) *out = NULL;
    if (!c || !model || !c->nmodels) return 0;
    hi = c->nmodels;
    while (lo < hi) {                                   /* the models are sorted by name, in any case */
        uint32_t mid = (lo + hi) / 2;
        int d = strcasecmp(c->models[mid].name, model);
        if (!d) {
            if (out) *out = c->lights + c->models[mid].first;
            return c->models[mid].count;
        }
        if (d < 0) lo = mid + 1; else hi = mid;
    }
    return 0;
}

/* ---- rain.txt ------------------------------------------------------------- */

static int parse_f(const char *s, float *out)
{
    char *e;
    double v;
    errno = 0;
    v = strtod(s, &e);
    if (e == s || *e || errno || !isfinite(v) || v < 0 || v > 1e9) return -1;
    *out = (float)v;
    return 0;
}

static int load_rain(g3s_cache_t *c, const char *dir, char *why, size_t wn)
{
    static const char *const names[G3S_MAX_RAIN] = { "RAINDROP", "RAINDROP_SMALL", "RAIN_SPLASH", "RAIN_SPLASH_BIGGROW",
                                                    "RAIN_SPLASHUP" };
    uint8_t *buf;
    size_t len, pos = 0;
    int i;
    if (read_whole(dir, "rain.txt", &buf, &len, why, wn)) return -1;
    if (len > (1u << 16) || memchr(buf, 0, len)) {
        fail(why, wn, "rain.txt: %s", len > (1u << 16) ? "too large" : "holds a NUL byte");
        goto bad;
    }
    if (len && buf[len - 1] == '\n') len--;
    for (i = 0; i < G3S_MAX_RAIN; i++) {
        size_t end = pos, ll;
        char tmp[512], *f[8], *q, *t, *save = NULL;
        int nf = 0, ok;
        g3s_rain_t *r = &c->rain[i];
        if (pos > len) {
            fail(why, wn, "rain.txt: %d lines, %d wanted (a cut cache?)", i, G3S_MAX_RAIN);
            goto bad;
        }
        while (end < len && buf[end] != '\n') end++;
        ll = end - pos;
        if (ll >= sizeof tmp) {
            fail(why, wn, "rain.txt line %d: too long", i + 1);
            goto bad;
        }
        memcpy(tmp, buf + pos, ll);
        tmp[ll] = 0;
        pos = end + 1;
        for (q = tmp;; q++) {
            if (nf == 8) { nf = 9; break; }
            f[nf++] = q;
            q = strchr(q, ' ');
            if (!q) break;
            *q = 0;
        }
        if (nf != 8 || strcmp(f[0], "particle") || strcmp(f[2], "size") || strcmp(f[4], "life") || strcmp(f[6], "tex")
            || strcmp(f[1], names[i]) || strlen(f[1]) >= G3S_NAME) {
            fail(why, wn, "rain.txt line %d: not 'particle %s size <n> life <n> tex <names>'", i + 1, names[i]);
            goto bad;
        }
        strcpy(r->name, f[1]);
        ok = !parse_f(f[3], &r->size) && !parse_f(f[5], &r->life);
        r->ntex = 0;
        if (ok && f[7][0]) {
            if (f[7][0] == ',' || f[7][strlen(f[7]) - 1] == ',' || strstr(f[7], ",,")) ok = 0;
            for (t = strtok_r(f[7], ",", &save); ok && t; t = strtok_r(NULL, ",", &save)) {
                if (r->ntex == G3S_MAX_RAIN_TEX || strlen(t) >= G3S_NAME) ok = 0;
                else strcpy(r->tex[r->ntex++], t);
            }
        }
        if (!ok) {
            fail(why, wn, "rain.txt line %d: a bad number or texture list", i + 1);
            goto bad;
        }
    }
    if (pos <= len) {
        fail(why, wn, "rain.txt: lines past the %d particles", G3S_MAX_RAIN);
        goto bad;
    }
    c->nrain = G3S_MAX_RAIN;
    free(buf);
    return 0;
bad:
    free(buf);
    memset(c->rain, 0, sizeof c->rain);
    return -1;
}

/* ---- the cache ------------------------------------------------------------ */

void g3s_close(g3s_cache_t *c)
{
    if (!c) return;
    free(c->lights);
    free(c->models);
    g3t_free(&c->tex);
    memset(c, 0, sizeof *c);
}

int g3s_open(g3s_cache_t *c, const char *dir, char *why, size_t n)
{
    memset(c, 0, sizeof *c);
    if (why && n) why[0] = 0;
    if (!dir) {
        fail(why, n, "no sky cache folder given");
        return -1;
    }
    if (parse_index(dir, c->sha256, why, n) || load_timecyc(c, dir, why, n) || load_lights(c, dir, why, n)
        || load_rain(c, dir, why, n) || g3t_load(&c->tex, dir, why, n)) {
        g3s_close(c);
        return -1;
    }
    return 0;
}

/* ---- the clock and the mix ------------------------------------------------ */

static float wrap_hour(double h)
{
    h = fmod(h, 24.0);
    if (h < 0) h += 24.0;
    if (!(h < 24.0)) h = 0;
    return (float)h;
}

static int clamp_weather(int w) { return w < 0 ? 0 : w >= G3S_WEATHERS ? G3S_WEATHERS - 1 : w; }

void g3s_mix(const g3s_cache_t *c, float hour, int from, int to, float mix, g3s_row_t *out)
{
    float h = isfinite(hour) ? wrap_hour(hour) : 0.0f;
    /* wrap_hour checks < 24 in double: a hair under 0 (or under 24) rounds to 24.0f in float. Row 23 then goes to
     * row 0 by the whole fraction, which is row 0, and rows[w][24] is never read. */
    int h0 = (int)floorf(h) > G3S_HOURS - 1 ? G3S_HOURS - 1 : (int)floorf(h), h1 = (h0 + 1) % G3S_HOURS, k;
    float f = h - (float)h0;
    int w[2];
    float v[2][G3S_COLS];
    int i;
    w[0] = clamp_weather(from), w[1] = clamp_weather(to);
    for (i = 0; i < 2; i++)
        for (k = 0; k < G3S_COLS; k++) {
            float a = c->rows[w[i]][h0].c[k], b = c->rows[w[i]][h1].c[k];
            v[i][k] = a + (b - a) * f;
        }
    for (k = 0; k < G3S_COLS; k++) out->c[k] = v[0][k] + (v[1][k] - v[0][k]) * mix;
}

static double luminance(const g3s_row_t *r)
{
    double rgb[3];
    int i;
    for (i = 0; i < 3; i++) rgb[i] = (double)r->c[G3S_AMB + i] + (double)r->c[G3S_DIR + i];
    return 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2];
}

float g3s_hour_level(const g3s_cache_t *c, float a)
{
    g3s_row_t r;
    double noon, limit;
    int m;
    g3s_mix(c, 12.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    noon = luminance(&r);
    if (!(a < 1.0f)) return 12.0f;
    limit = (double)a * noon;
    for (m = 12 * 60 + 1; m <= 24 * 60; m++) {
        g3s_mix(c, (float)m / 60.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
        if (luminance(&r) <= limit) return (float)(m % (24 * 60)) / 60.0f;
    }
    return 0.0f;
}

float g3s_hour_run(float start, double game_s)
{
    return wrap_hour((double)start + game_s / 60.0);
}

float g3s_hour_mac(const struct tm *t)
{
    return (float)t->tm_hour + (float)t->tm_min / 60.0f + (float)t->tm_sec / 3600.0f;
}

int g3s_parse_env(const char *s, float *hour, int *weather)
{
    static const char *const names[G3S_WEATHERS] = { "sunny", "cloudy", "rain", "fog" };
    char *e;
    double h;
    int w;
    if (!s || !strspn(s, "0123456789.") || s[strspn(s, "0123456789.")] != ',') return -1;   /* plain decimals only */
    errno = 0;
    h = strtod(s, &e);
    if (e == s || errno || *e != ',' || !isfinite(h) || h < 0 || h > 24) return -1;
    for (w = 0; w < G3S_WEATHERS; w++)
        if (!strcmp(e + 1, names[w])) break;
    if (w == G3S_WEATHERS) return -1;
    *hour = (float)h;
    *weather = w;
    return 0;
}

void g3s_fog_blocks(const g3s_row_t *r, float out[2])
{
    out[0] = r->c[G3S_FOG_ST] * V3D_PED_BLOCKS_PER_UNIT;
    out[1] = r->c[G3S_FAR_CLP] * V3D_PED_BLOCKS_PER_UNIT;
}

float g3s_game_light(float scene)
{
    float a;
    if (isnan(scene)) return 1.0f;
    a = scene / G3S_DAY_SCENE;
    return a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
}

int g3s_tone(const g3s_cache_t *c, const g3s_row_t *now, float a, int level_source, float out[3])
{
    int i, brighter = 0;
    out[0] = out[1] = out[2] = 1.0f;
    if (!c || !now || level_source) return 0;
    for (i = 0; i < 3; i++) {
        const g3s_row_t *noon = &c->rows[G3S_SUNNY][12];
        float n = noon->c[G3S_AMB + i] + noon->c[G3S_DIR + i], t, e;
        if (!(n > 0.0f)) continue;
        t = (now->c[G3S_AMB + i] + now->c[G3S_DIR + i]) / n;
        if (t > a) brighter = 1;
        if (!(a > 0.0f)) continue;
        e = t / a;
        out[i] = e < 0.0f ? 0.0f : e < 1.0f ? e : 1.0f;
    }
    return brighter;
}

float g3s_shadow_strength(const g3s_row_t *now, float classic)
{
    float s;
    if (!now) return classic;
    s = now->c[G3S_SHDW] / 255.0f;
    return s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
}

float g3s_weight(int from, int to, float mix, int w)
{
    return (w == from ? 1.0f - mix : 0.0f) + (w == to ? mix : 0.0f);
}

float v3d_sky_horizon_ndc(const float vp[16], const float eye[3], const float fwd[3])
{
    float p[3], y, w;
    p[0] = eye[0] + 1000.0f * fwd[0], p[1] = eye[1] + 1000.0f * fwd[1], p[2] = eye[2];
    y = vp[1] * p[0] + vp[5] * p[1] + vp[9] * p[2] + vp[13];
    w = vp[3] * p[0] + vp[7] * p[1] + vp[11] * p[2] + vp[15];
    if (isnan(w) || isnan(y) || isnan(fwd[2])) return 1e6f;   /* not a camera: only SkyBot */
    if (!(w > 1e-6f)) return fwd[2] < 0 ? 1e6f : -1e6f;
    y /= w;
    if (isnan(y)) return 1e6f;
    return y > 1e6f ? 1e6f : y < -1e6f ? -1e6f : y;
}

float v3d_sky_grad(float y, float horizon)
{
    float t = (y - horizon) / V3D_SKY_BAND;
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

void g3s_sun_dir(float hour, float out[3])
{
    static const float k_pi = 3.14159265358979f;
    float h = fmodf(hour, 24.0f), el, hx = -0.4f, hy = -0.3f, l = sqrtf(hx * hx + hy * hy), c;
    if (isnan(h)) h = 12.0f;
    if (h < 0.0f) h += 24.0f;
    el = (k_pi * 0.5f) * sinf(k_pi * (h - 6.0f) / 12.0f);
    c = cosf(el);
    out[0] = hx / l * c, out[1] = hy / l * c, out[2] = sinf(el);
}

void g3s_night_sky(float hour, float foggy, float cover, float *moon, float *stars)
{
    float h = fmodf(hour, 24.0f), m = 0.0f, s = 0.0f, k;
    if (isnan(h)) h = 12.0f;
    if (h < 0.0f) h += 24.0f;
    if (h < 6.0f) m = 1.0f - fabsf(h - 3.0f) / 3.0f;
    if (h >= 23.0f || h < 5.0f) s = 1.0f;
    else if (h >= 22.0f) s = h - 22.0f;
    else if (h >= 5.0f && h < 6.0f) s = 6.0f - h;
    if (isnan(foggy)) foggy = 0.0f;
    if (isnan(cover)) cover = 0.0f;
    k = 1.0f - (foggy > cover ? foggy : cover);
    k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
    *moon = m * k, *stars = s * k;
}

int g3s_sky_blend(const char *texture)
{
    static const char *const add[] = { "corona", "coronastar", "coronamoon", "cloud1", "cloud2", "cloud3", "cloudhilit" };
    unsigned i;
    if (!texture) return G3S_BLEND_NONE;
    for (i = 0; i < sizeof add / sizeof *add; i++)
        if (!strcasecmp(texture, add[i])) return G3S_BLEND_ADD;
    return !strcasecmp(texture, "cloudmasked") ? G3S_BLEND_ALPHA : G3S_BLEND_NONE;
}

void g3s_low_clouds(const g3s_row_t *r, float foggy, float cover, float rgb[3])
{
    float k;
    int i;
    if (isnan(foggy)) foggy = 0.0f;
    if (isnan(cover)) cover = 0.0f;
    k = 1.0f - (foggy > cover ? foggy : cover);
    k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
    for (i = 0; i < 3; i++) {
        float v = r ? r->c[G3S_LOW_CLOUDS + i] / 255.0f * k : 0.0f;
        rgb[i] = !(v > 0.0f) ? 0.0f : v > 1.0f ? 1.0f : v;
    }
}

/* ---- the night ------------------------------------------------------------ */

int g3s_night(float hour)
{
    float h = fmodf(hour, 24.0f);
    if (isnan(h)) return 0;
    if (h < 0.0f) h += 24.0f;
    return h >= (float)G3S_NIGHT_FROM || h < (float)G3S_NIGHT_TO;
}

static int flicker(uint32_t ms, uint32_t s)
{
    return ((ms ^ s) & 0x60u) != 0 || (((ms >> 11) ^ s) & 3u) != 0;
}

int g3s_lamp_on(uint32_t flash, float hour, float wet, uint32_t ms, uint32_t index, uint8_t seed)
{
    int night = g3s_night(hour);
    switch (flash) {
    case 0: return 1;
    case 1: return night;
    case 2: return flicker(ms, seed);
    case 3: return (night || wet > 0.5f) && flicker(ms, seed);
    case 4: case 5: return (flash == 4 || night) && ((ms + 128u * index) & 0x200u) != 0;
    case 6: case 7: return (flash == 6 || night) && ((ms + 256u * index) & 0x400u) != 0;
    case 8: case 9: return (flash == 8 || night) && ((ms + 512u * index) & 0x800u) != 0;
    case 10: case 11:
        if (flash == 11 && !night) return 0;
        return seed > 16 || flicker(ms, (uint32_t)seed * 8u);
    default: return 0;                                  /* 12 the traffic light's (Task 7); 13, 14 the bridge's; unknown */
    }
}

uint8_t g3s_seed(float x, float y)
{
    uint32_t a = (uint32_t)lrintf(x * 16.0f) * 73856093u, b = (uint32_t)lrintf(y * 16.0f) * 19349663u;
    return (uint8_t)((a ^ b) >> 24);
}

float g3s_corona_fade(float d, float far)
{
    float f;
    if (!(far > 0.0f)) return 0.0f;
    f = 2.0f - 2.0f * d / far;
    return f > 0.0f ? (f < 1.0f ? f : 1.0f) : 0.0f;     /* NaN d: 0 */
}

float g3s_corona_fog_scale(float foggy, float d)
{
    float u = d / V3D_PED_BLOCKS_PER_UNIT;              /* back to GTA III units */
    if (!(foggy > 0.0f)) return 1.0f;                   /* no fog, or NaN */
    u = u > 0.0f ? (u < 40.0f ? u : 40.0f) : 0.0f;
    return 1.0f + foggy * u / 40.0f;
}

float g3s_pool_alpha(uint32_t intensity, const g3s_row_t *r)
{
    float a;
    if (!r) return 0.0f;
    a = (float)intensity / 255.0f * r->c[G3S_SPR_BGHT];
    return a > 0.0f ? (a < 1.0f ? a : 1.0f) : 0.0f;
}

int g3s_signal_corona(int lamp, const g3s_row_t *r, float rgb[3], float *size)
{
    static const float col[3][3] = { { 1.0f, 0.0f, 0.0f }, { 1.0f, 128.0f / 255.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };
    float k;
    if (lamp < 0 || lamp > 2 || !r || !rgb || !size) return -1;
    k = r->c[G3S_SPR_BGHT] * 0.7f;
    for (int i = 0; i < 3; i++) rgb[i] = col[lamp][i] * k;
    *size = 1.75f * r->c[G3S_SPR_SZ] * 0.1888f;
    return 0;
}

float g3s_signal_pool(const g3s_row_t *r)
{
    float a;
    if (!r) return 0.0f;
    a = r->c[G3S_LIGHT_ON_GROUND] / 8.0f;
    return a > 0.0f ? (a < 1.0f ? a : 1.0f) : 0.0f;
}

/* ---- the weather: the rain's cover and the change between weathers -------- */

int g3s_covered(const v3d_dmap_t *m, float x, float y, float z)
{
    int bx, by, k;
    if (!m || isnan(x) || isnan(y) || isnan(z) || x < 0.0f || y < 0.0f || x >= 256.0f || y >= 256.0f) return 0;
    bx = (int)x, by = (int)y;
    k = z <= 0.0f ? 0 : z >= 8.0f ? 8 : (int)ceilf(z);   /* the first level wholly above z */
    for (; k < 8; k++) {
        const uint8_t *b = v3d_block(m, bx, by, k);
        unsigned lid, t;
        if (!b) continue;
        lid = (unsigned)b[8] | (unsigned)b[9] << 8;
        t = lid & 0x3FFu;
        if (t != 0 && t != 1023) return 1;
    }
    return 0;
}

float g3s_ground_z(const v3d_dmap_t *m, float x, float y, float z)
{
    int bx, by, k;
    float fx, fy;
    if (!m || isnan(x) || isnan(y) || isnan(z) || x < 0.0f || y < 0.0f || x >= 256.0f || y >= 256.0f) return 0.0f;
    bx = (int)x, by = (int)y, fx = x - (float)bx, fy = y - (float)by;
    k = z >= 8.0f ? 7 : (int)floorf(z) - 1;              /* the highest level wholly under z */
    for (; k >= 0; k--) {
        const uint8_t *b = v3d_block(m, bx, by, k);
        unsigned t;
        int code;
        float lo, hi, u;
        if (!b) continue;
        t = ((unsigned)b[8] | (unsigned)b[9] << 8) & 0x3FFu;
        if ((t == 0 || t == 1023) && !(b[11] & 3)) continue;   /* no lid and not solid ground: air or a bare wall */
        code = b[11] >> 2;
        switch (v3d_slope(code, &lo, &hi)) {             /* 0 up (high edge -y), 1 down, 2 left (-x), 3 right */
        case 0: u = 1.0f - fy; break;
        case 1: u = fy; break;
        case 2: u = 1.0f - fx; break;
        case 3: u = fx; break;
        default: return (float)(k + 1);
        }
        return (float)k + lo + (hi - lo) * u;
    }
    return 0.0f;
}

float g3s_weather_step(float mix, float dt)
{
    float m = mix + fmaxf(dt, 0.0f) / V3D_WEATHER_BLEND_S;   /* fmaxf(NaN, 0) is 0 */
    return m < 1.0f ? m : 1.0f;
}

void g3s_weather_change(int *from, int *to, float *mix, int want)
{
    if (want == *to) return;
    if (*mix >= 0.5f) *from = *to;
    *to = want, *mix = 0.0f;
}

float g3s_rain_wrap(float r01, float c, float half)
{
    float p = 2.0f * half, lo = c - half, d;
    if (!(half > 0.0f) || isnan(r01) || isnan(c)) return c;
    d = fmodf(r01 * p - lo, p);                         /* the lattice point's offset from the box's low edge */
    if (d < 0.0f) d += p;
    if (d >= p) d = 0.0f;                               /* -tiny + p rounds to p */
    return lo + d;
}

float g3s_rain_rand(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(*s >> 8) / 16777216.0f;
}

uint32_t g3s_rain_seed(uint32_t seed, uint32_t index, int64_t life)
{
    uint32_t s = seed ^ (index * 0x9E3779B9u) ^ ((uint32_t)life * 0x85EBCA6Bu) ^ ((uint32_t)((uint64_t)life >> 32) * 0xC2B2AE35u);
    for (int i = 0; i < 3; i++) (void)g3s_rain_rand(&s);
    return s;
}
