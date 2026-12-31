/* Version resources as version.dll reads them (gta2_version.h). Every read is
 * bounded by the bytes given: a malformed file or block is an error, never a
 * read past its end. */
#include <string.h>
#include "gta2_version.h"

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }
static uint32_t al4(uint32_t x) { return (x + 3u) & ~3u; }

/* ---- the PE file's resource tree ---- */

typedef struct {
    const uint8_t *f;
    size_t n, sec;      /* the file; the section table's offset */
    uint32_t nsec;
} pe_file;

/* A span of len bytes at rva, inside one section's raw data: its file offset. */
static int rva_span(const pe_file *pe, uint32_t rva, uint32_t len, size_t *off) {
    for (uint32_t i = 0; i < pe->nsec; i++) {
        const uint8_t *s = pe->f + pe->sec + 40u * i;
        uint32_t va = rd32(s + 12), raw_size = rd32(s + 16), raw = rd32(s + 20);
        if (rva < va || rva - va >= raw_size) continue;
        uint64_t at = (uint64_t)raw + (rva - va);
        if ((uint64_t)(rva - va) + len > raw_size || at + len > pe->n) return 0;
        *off = (size_t)at;
        return 1;
    }
    return 0;
}

#define NOT_FOUND 0xFFFFFFFFu

/* The resource directory at dir (an offset into the tree of tree_n bytes):
 * the offset word of its entry with integer ID want, or NOT_FOUND. *bad set
 * when the directory leaves the tree. */
static uint32_t dir_id(const uint8_t *tree, uint32_t tree_n, uint32_t dir, uint32_t want, int *bad) {
    if (dir > tree_n || tree_n - dir < 16) { *bad = 1; return NOT_FOUND; }
    uint32_t count = rd16(tree + dir + 12) + rd16(tree + dir + 14);
    if ((uint64_t)dir + 16 + 8ull * count > tree_n) { *bad = 1; return NOT_FOUND; }
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t *e = tree + dir + 16 + 8u * k;
        if (!(rd32(e) & 0x80000000u) && rd32(e) == want) return rd32(e + 4);
    }
    return NOT_FOUND;
}

/* The language FindResource takes when none is asked for: neutral, then US
 * English, then English of any country, then the first entry. */
static uint32_t dir_lang(const uint8_t *tree, uint32_t tree_n, uint32_t dir, int *bad) {
    uint32_t got = dir_id(tree, tree_n, dir, 0x0000u, bad);
    if (got == NOT_FOUND && !*bad) got = dir_id(tree, tree_n, dir, 0x0409u, bad);
    if (got != NOT_FOUND || *bad) return got;
    uint32_t count = rd16(tree + dir + 12) + rd16(tree + dir + 14);
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t *e = tree + dir + 16 + 8u * k;
        if (!(rd32(e) & 0x80000000u) && (rd32(e) & 0x3FFu) == 0x09u) return rd32(e + 4);
    }
    return count ? rd32(tree + dir + 16 + 4) : NOT_FOUND;
}

uint32_t gta2_ver_find(const uint8_t *f, size_t n, size_t *off, uint32_t *size) {
    if (!f || n < 0x40 || f[0] != 'M' || f[1] != 'Z') return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    uint32_t nt = rd32(f + 0x3C);
    if ((uint64_t)nt + 24 > n || memcmp(f + nt, "PE\0\0", 4)) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    pe_file pe = { f, n, 0, rd16(f + nt + 6) };
    uint32_t opt = nt + 24, opt_size = rd16(f + nt + 20), magic, dirs_at;
    if ((uint64_t)opt + opt_size > n || opt_size < 2) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    magic = rd16(f + opt);
    if (magic == 0x10Bu) dirs_at = 92;               /* PE32: NumberOfRvaAndSizes, then the directories */
    else if (magic == 0x20Bu) dirs_at = 108;         /* PE32+ */
    else return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    pe.sec = (size_t)opt + opt_size;
    if ((uint64_t)pe.sec + 40ull * pe.nsec > n) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    if (opt_size < dirs_at + 4 + 3 * 8 || rd32(f + opt + dirs_at) < 3) return GTA2_VER_ERROR_RESOURCE_DATA_NOT_FOUND;
    uint32_t rsrc = rd32(f + opt + dirs_at + 4 + 2 * 8), rsrc_size = rd32(f + opt + dirs_at + 4 + 2 * 8 + 4);
    if (!rsrc || !rsrc_size) return GTA2_VER_ERROR_RESOURCE_DATA_NOT_FOUND;
    size_t root;
    if (!rva_span(&pe, rsrc, rsrc_size, &root)) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    const uint8_t *tree = f + root;
    int bad = 0;
    uint32_t type = dir_id(tree, rsrc_size, 0, GTA2_VER_RT_VERSION, &bad);
    if (bad) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    if (type == NOT_FOUND || !(type & 0x80000000u)) return GTA2_VER_ERROR_RESOURCE_TYPE_NOT_FOUND;
    uint32_t name = dir_id(tree, rsrc_size, type & 0x7FFFFFFFu, GTA2_VER_VS_VERSION_INFO, &bad);
    if (bad) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    if (name == NOT_FOUND || !(name & 0x80000000u)) return GTA2_VER_ERROR_RESOURCE_NAME_NOT_FOUND;
    uint32_t lang = dir_lang(tree, rsrc_size, name & 0x7FFFFFFFu, &bad);
    if (bad) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    if (lang == NOT_FOUND || (lang & 0x80000000u)) return GTA2_VER_ERROR_RESOURCE_NAME_NOT_FOUND;
    if (lang > rsrc_size || rsrc_size - lang < 16) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    uint32_t data = rd32(tree + lang), data_size = rd32(tree + lang + 4);   /* IMAGE_RESOURCE_DATA_ENTRY */
    if (!rva_span(&pe, data, data_size, off)) return GTA2_VER_ERROR_BAD_EXE_FORMAT;
    *size = data_size;
    return 0;
}

/* ---- GetFileVersionInfoSizeA and GetFileVersionInfoA ---- */

uint32_t gta2_ver_info_size(uint32_t res_size) { return res_size * 2u + 4u; }

uint32_t gta2_ver_info_copy(const uint8_t *res, uint32_t res_size, uint8_t *out, uint32_t cap) {
    uint32_t n = res_size < cap ? res_size : cap;
    if (n) memcpy(out, res, n);
    if (n < 2 || (n >= 6 && gta2_ver_is16(out))) return n;
    uint32_t wl = rd16(out);
    if ((uint64_t)wl + 4 <= cap) memcpy(out + wl, "FE2X", 4);
    return n;
}

/* ---- VerQueryValue's walk ---- */

int gta2_ver_is16(const uint8_t *block) { return block[4] >= ' '; }

typedef struct {
    uint32_t end, key, keylen, value, children;
    uint32_t vlen;
    int type;
} ver_node;

/* The node at p, which must end by lim; 0 if it does not. */
static int node_at(const uint8_t *b, uint32_t p, uint32_t lim, int wide, ver_node *nd) {
    uint32_t hdr = wide ? 6u : 4u;
    if (p > lim || lim - p < hdr) return 0;
    uint32_t wl = rd16(b + p);
    if (wl < hdr || wl > lim - p) return 0;
    nd->end = p + wl;
    nd->vlen = rd16(b + p + 2);
    nd->type = wide ? (int)rd16(b + p + 4) : 0;
    nd->key = p + hdr;
    uint32_t k = nd->key, n = 0;
    if (wide) {
        while (nd->end - k >= 2 && rd16(b + k)) k += 2, n++;
        if (nd->end - k < 2) return 0;
        k += 2;
    } else {
        while (k < nd->end && b[k]) k++, n++;
        if (k >= nd->end) return 0;
        k++;
    }
    nd->keylen = n;
    nd->value = p + al4(k - p);                      /* DWORD-aligned from the node's start */
    uint64_t vbytes = wide && nd->type ? 2ull * nd->vlen : nd->vlen;
    uint64_t children = (uint64_t)nd->value + ((vbytes + 3) & ~3ull);
    nd->children = children < nd->end ? (uint32_t)children : nd->end;
    return 1;
}

/* Case folded as Windows compares keys: ASCII and Latin-1 letters. */
static uint32_t fold(uint32_t c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 0x20;
    return c;
}
static int key_is(const uint8_t *b, const ver_node *nd, int wide, const char *k, uint32_t klen) {
    if (nd->keylen != klen) return 0;
    for (uint32_t i = 0; i < klen; i++) {
        uint32_t c = wide ? rd16(b + nd->key + 2 * i) : b[nd->key + i];
        if (fold(c) != fold((uint8_t)k[i])) return 0;
    }
    return 1;
}

int gta2_ver_query(const uint8_t *b, uint32_t avail, const char *sub, uint32_t *off, uint32_t *len, int *text) {
    if (!b || avail < 6) return 0;
    int wide = !gta2_ver_is16(b);
    ver_node nd;
    if (!node_at(b, 0, avail, wide, &nd)) return 0;
    for (const char *p = sub ? sub : ""; *p;) {
        if (*p == '\\') { p++; continue; }
        const char *e = p;
        while (*e && *e != '\\') e++;
        uint32_t klen = (uint32_t)(e - p), c = nd.children;
        int found = 0;
        while (c < nd.end) {
            ver_node child;
            if (!node_at(b, c, nd.end, wide, &child)) return 0;
            if (key_is(b, &child, wide, p, klen)) { nd = child; found = 1; break; }
            c += al4(rd16(b + c));
        }
        if (!found) return 0;
        p = e;
    }
    *off = nd.value;
    *len = nd.vlen;
    *text = nd.type;
    return 1;
}

uint32_t gta2_ver_text_ansi(uint8_t *b, uint32_t off, uint32_t wchars) {
    uint32_t wl = rd16(b);
    if (off >= wl) return 0;
    uint32_t have = (wl - off) / 2u, n = wchars < have ? wchars : have;
    uint8_t *dst = b + wl + 4u + off;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = rd16(b + off + 2 * i);
        dst[i] = (uint8_t)(c < 256u ? c : '?');
    }
    return n;
}
