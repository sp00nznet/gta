/* One reader for the converter's textures.bin (G3TX v1), shared by the GTA III
 * cars, people and props loaders. See gta2_g3tex.h. The format is documented in
 * tools/gta3_xbox/cache.py. All fields are little-endian and unpadded, so they
 * are read with memcpy (the host is little-endian ARM64). */
#include "gta2_g3tex.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ---- textures.bin -------------------------------------------------------- */

static int mips_total(uint32_t fmt, uint32_t w, uint32_t h, uint32_t mips, uint64_t *total)
{
    uint64_t sum = 0;
    uint32_t i;
    if (fmt > 3) return -1;
    for (i = 0; i < mips; i++) {
        if (fmt == 0)
            sum += (uint64_t)w * h * 4;
        else {
            uint64_t bw = (w + 3) / 4, bh = (h + 3) / 4;
            sum += (bw ? bw : 1) * (bh ? bh : 1) * (fmt == 1 ? 8 : 16);
        }
        w = w / 2 ? w / 2 : 1;
        h = h / 2 ? h / 2 : 1;
    }
    *total = sum;
    return 0;
}

static int load_textures(g3t_set_t *c, const char *dir, char *why, size_t wn)
{
    size_t len;
    rd_t r = { 0, 0, 0, "textures.bin" };
    uint32_t i, count;
    if (read_whole(dir, "textures.bin", &c->blob, &len, why, wn)) return -1;
    r.d = c->blob;
    r.len = len;
    if (need(&r, 12, why, wn)) return -1;
    if (memcmp(r.d, "G3TX", 4) || u32at(r.d + 4) != 1) {
        fail(why, wn, "textures.bin: not a v1 texture file");
        return -1;
    }
    count = u32at(r.d + 8);
    r.at = 12;
    if ((uint64_t)count * 48 > len - r.at) {
        fail(why, wn, "textures.bin: truncated: %u textures cannot fit in %zu bytes", count, len);
        return -1;
    }
    c->textures = calloc(count ? count : 1, sizeof *c->textures);
    if (!c->textures) {
        fail(why, wn, "textures.bin: out of memory");
        return -1;
    }
    for (i = 0; i < count; i++) {
        const uint8_t *p;
        g3c_texture_t *t = &c->textures[i];
        uint64_t total;
        size_t at = r.at;
        if (need(&r, 48, why, wn)) return -1;
        p = r.d + r.at;
        if (name_at(&r, p, 32, t->name, why, wn)) return -1;
        t->format = u32at(p + 32);
        t->w = u16at(p + 36);
        t->h = u16at(p + 38);
        t->mips = u16at(p + 40);
        t->flags = u16at(p + 42);
        t->bytes = u32at(p + 44);
        if (!t->w || !t->h || !t->mips) {
            fail(why, wn, "textures.bin: texture '%s' at %zu is %ux%u with %u levels", t->name, at, t->w,
                 t->h, t->mips);
            return -1;
        }
        if (mips_total(t->format, t->w, t->h, t->mips, &total)) {
            fail(why, wn, "textures.bin: texture '%s' at %zu has format %u, not 0..3", t->name, at, t->format);
            return -1;
        }
        if (total != t->bytes) {
            fail(why, wn, "textures.bin: texture '%s' at %zu has %u bytes, its levels want %llu", t->name,
                 at, t->bytes, (unsigned long long)total);
            return -1;
        }
        r.at += 48;
        if (need(&r, t->bytes, why, wn)) return -1;
        t->data = r.d + r.at;
        r.at += t->bytes;
        c->ntextures = i + 1;
    }
    if (r.at != len) {
        fail(why, wn, "textures.bin: %zu bytes past the end of the data at offset %zu", len - r.at, r.at);
        return -1;
    }
    return 0;
}

int g3t_load(g3t_set_t *s, const char *dir, char *why, size_t n)
{
    memset(s, 0, sizeof *s);
    if (load_textures(s, dir, why, n)) {
        g3t_free(s);
        return -1;
    }
    return 0;
}

void g3t_free(g3t_set_t *s)
{
    if (!s) return;
    free(s->textures);
    free(s->blob);
    memset(s, 0, sizeof *s);
}
