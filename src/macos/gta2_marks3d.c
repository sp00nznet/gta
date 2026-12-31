/* The marks cache loader: see gta2_marks3d.h. */
#include "gta2_marks3d.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const tex_names[G3K_TEXS] = { "zonewhite64", "radardisc", "radar_centre", "radar_north" };
#define INDEX_MAX 65536

static void fail(char *why, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void fail(char *why, size_t n, const char *fmt, ...)
{
    va_list ap;
    if (!why || !n) return;
    va_start(ap, fmt);
    vsnprintf(why, n, fmt, ap);
    va_end(ap);
}

static int is_hex64(const char *s)
{
    int i;
    for (i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return s[64] == 0;
}

/* One line "model <name> <file>": the file of the model `want`, copied into file (NULL: not listed). */
static int index_file(char *text, const char *want, char *file, size_t fn)
{
    char *line = text, *next;
    int found = 0;
    while (line && *line) {
        char *f[4];
        int nf = 0;
        char *p, *sv;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        for (p = strtok_r(line, " ", &sv); p && nf < 4; p = strtok_r(NULL, " ", &sv)) f[nf++] = p;
        if (nf == 3 && !strcmp(f[0], "model") && !strcmp(f[1], want) && !strchr(f[2], '/') && strlen(f[2]) < fn
            && !found) {
            strcpy(file, f[2]);
            found = 1;
        }
        line = next;
    }
    return found;
}

int g3k_open(g3k_cache_t *c, const char *dir, char *why, size_t n)
{
    static const char *const model_names[2] = { "arrow", "zonecylb" };
    char path[4096], head[96], file[256], mwhy[200];
    char *text = NULL, *copy = NULL;
    FILE *f;
    size_t len, i;
    int k, which;

    memset(c, 0, sizeof *c);
    for (k = 0; k < G3K_TEXS; k++) c->tex_index[k] = -1;

    if (snprintf(path, sizeof path, "%s/index.txt", dir) >= (int)sizeof path) {
        fail(why, n, "index.txt: path too long");
        return -1;
    }
    f = fopen(path, "rb");
    if (!f) {
        fail(why, n, "index.txt: cannot open (%s)", strerror(errno));
        return -1;
    }
    text = malloc(INDEX_MAX + 1);
    if (!text) {
        fclose(f);
        fail(why, n, "index.txt: out of memory");
        return -1;
    }
    len = fread(text, 1, INDEX_MAX + 1, f);
    fclose(f);
    if (len > INDEX_MAX || memchr(text, 0, len)) {
        fail(why, n, "index.txt: %s", len > INDEX_MAX ? "too large" : "holds a NUL byte");
        goto bad;
    }
    text[len] = 0;
    /* the first line: g3marks 1 <64 hex> */
    for (i = 0; i < sizeof head - 1 && text[i] && text[i] != '\n'; i++) head[i] = text[i];
    head[i] = 0;
    if (strlen(head) != 8 + 2 + 64 || strncmp(head, "g3marks ", 8) || head[9] != ' ' || !is_hex64(head + 10)) {
        fail(why, n, "index.txt: first line is not 'g3marks 1 <sha256>'");
        goto bad;
    }
    if (head[8] != '1') {
        fail(why, n, "index.txt: version %c, this reader reads 1", head[8]);
        goto bad;
    }
    memcpy(c->sha256, head + 10, 64);
    c->sha256[64] = 0;

    if (g3t_load(&c->tex, dir, why, n)) goto bad;
    for (k = 0; k < G3K_TEXS; k++)
        for (i = 0; i < c->tex.ntextures; i++)
            if (!strcmp(c->tex.textures[i].name, tex_names[k])) {
                c->tex_index[k] = (int)i;
                break;
            }

    for (which = 0; which < 2; which++) {
        g3c_model_t *m = which ? &c->cyl : &c->arrow;
        int *have = which ? &c->have_cyl : &c->have_arrow;
        copy = malloc(len + 1);
        if (!copy) {
            fail(why, n, "index.txt: out of memory");
            goto bad;
        }
        memcpy(copy, text, len + 1);
        if (index_file(copy, model_names[which], file, sizeof file)) {
            mwhy[0] = 0;
            if (g3c_model_load(m, dir, file, c->tex.ntextures, mwhy, sizeof mwhy) == 0) *have = 1;
            else fail(why, n, "%s", mwhy);          /* kept as the reason; the piece stays missing */
        }
        free(copy);
        copy = NULL;
    }
    free(text);
    return 0;
bad:
    free(copy);
    free(text);
    g3k_close(c);
    return -1;
}

void g3k_close(g3k_cache_t *c)
{
    int k;
    if (!c) return;
    g3c_model_free(&c->arrow);
    g3c_model_free(&c->cyl);
    g3t_free(&c->tex);
    memset(c, 0, sizeof *c);
    for (k = 0; k < G3K_TEXS; k++) c->tex_index[k] = -1;
}

int g3k_missing(const g3k_cache_t *c, char *out, size_t n)
{
    int count = 0, k;
    size_t at = 0;
    const char *names[2 + G3K_TEXS];
    int have[2 + G3K_TEXS];
    names[0] = "arrow"; have[0] = c->have_arrow;
    names[1] = "zonecylb"; have[1] = c->have_cyl;
    for (k = 0; k < G3K_TEXS; k++) { names[2 + k] = tex_names[k]; have[2 + k] = c->tex_index[k] >= 0; }
    if (out && n) out[0] = 0;
    for (k = 0; k < 2 + G3K_TEXS; k++) {
        if (have[k]) continue;
        if (out && n) {
            int w = snprintf(out + at, n - at, "%s%s", count ? ", " : "", names[k]);
            if (w > 0) at = at + (size_t)w < n ? at + (size_t)w : n - 1;
        }
        count++;
    }
    return count;
}
