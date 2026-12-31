/* Version resources and PE files built byte by byte for the version tests, laid out as rc.exe and link.exe
 * lay them out: a node's wLength runs to the end of its value or last child (not its padding), each part
 * DWORD-aligned from the node's start; a PE32 with one .rsrc section holding the resource tree. */
#ifndef GTA2_VERSION_BLOB_H
#define GTA2_VERSION_BLOB_H
#include <stdint.h>
#include <string.h>

typedef struct { uint8_t b[8192]; uint32_t n; } vblob;

static void vb_w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void vb_w32(uint8_t *p, uint32_t v) { vb_w16(p, v & 0xFFFFu); vb_w16(p + 2, v >> 16); }
static uint32_t vb_r16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t vb_r32(const uint8_t *p) { return vb_r16(p) | vb_r16(p + 2) << 16; }
static void vb_put16(vblob *o, uint32_t v) { vb_w16(o->b + o->n, v); o->n += 2; }
static void vb_pad4(vblob *o) { while (o->n & 3u) o->b[o->n++] = 0; }

/* A node's header, key and value; its children follow, then vb_end. wide: the 32-bit form. */
static uint32_t vb_begin(vblob *o, int wide, const char *key, int type, const void *value, uint32_t vlen_field,
                         uint32_t vbytes) {
    vb_pad4(o);
    uint32_t at = o->n;
    vb_put16(o, 0);
    vb_put16(o, vlen_field);
    if (wide) vb_put16(o, (uint32_t)type);
    for (const char *k = key;; k++) {
        if (wide) vb_put16(o, (uint8_t)*k); else o->b[o->n++] = (uint8_t)*k;
        if (!*k) break;
    }
    vb_pad4(o);
    if (vbytes) memcpy(o->b + o->n, value, vbytes), o->n += vbytes;
    return at;
}
static void vb_end(vblob *o, uint32_t at) { vb_w16(o->b + at, o->n - at); }

/* A string leaf: UTF-16 with its NUL (the 32-bit form, wValueLength in characters) or ANSI (16-bit, in bytes). */
static void vb_text(vblob *o, int wide, const char *key, const char *s) {
    uint8_t v[512];
    uint32_t chars = (uint32_t)strlen(s) + 1, bytes = wide ? 2 * chars : chars;
    for (uint32_t i = 0; i < chars; i++) {
        if (wide) vb_w16(v + 2 * i, (uint8_t)s[i]); else v[i] = (uint8_t)s[i];
    }
    vb_end(o, vb_begin(o, wide, key, 1, v, chars, bytes));
}

/* VS_FIXEDFILEINFO with these versions. */
static void vb_fixed(uint8_t f[52], uint32_t file_ms, uint32_t file_ls, uint32_t prod_ms, uint32_t prod_ls) {
    memset(f, 0, 52);
    vb_w32(f, 0xFEEF04BDu);
    vb_w32(f + 4, 0x00010000u);
    vb_w32(f + 8, file_ms); vb_w32(f + 12, file_ls);
    vb_w32(f + 16, prod_ms); vb_w32(f + 20, prod_ls);
    vb_w32(f + 24, 0x3F);         /* dwFileFlagsMask */
    vb_w32(f + 32, 0x00040004u);  /* VOS_NT_WINDOWS32 */
    vb_w32(f + 36, 1);            /* VFT_APP */
}

/* A whole VS_VERSIONINFO: the fixed info for major.minor, a string table 040904B0 (or 040904E4 in the 16-bit
 * form) with CompanyName and ProductVersion, and (32-bit) VarFileInfo\Translation 0409 04B0. */
static void vb_version(vblob *o, int wide, uint32_t major, uint32_t minor, const char *product_version) {
    uint8_t fixed[52], tr[4];
    o->n = 0;
    vb_fixed(fixed, major << 16 | minor, 0, major << 16 | minor, 0);
    uint32_t root = vb_begin(o, wide, "VS_VERSION_INFO", 0, fixed, 52, 52);
    uint32_t sfi = vb_begin(o, wide, "StringFileInfo", 1, NULL, 0, 0);
    uint32_t table = vb_begin(o, wide, wide ? "040904B0" : "040904E4", 1, NULL, 0, 0);
    vb_text(o, wide, "CompanyName", "DMA Design");
    vb_text(o, wide, "ProductVersion", product_version);
    vb_end(o, table);
    vb_end(o, sfi);
    if (wide) {
        uint32_t vfi = vb_begin(o, wide, "VarFileInfo", 1, NULL, 0, 0);
        vb_w16(tr, 0x0409); vb_w16(tr + 2, 0x04B0);
        vb_end(o, vb_begin(o, wide, "Translation", 0, tr, 4, 4));
        vb_end(o, vfi);
    }
    vb_end(o, root);
}

/* A resource for vb_pe, sorted by type, then name, then language. */
typedef struct { uint32_t type, name, lang; const uint8_t *data; uint32_t size; } vb_res;

/* A PE32 image file with these resources in .rsrc (VA 0x1000, file offset 0x200): its size. */
static uint32_t vb_pe(uint8_t *f, uint32_t cap, const vb_res *r, int nr) {
    memset(f, 0, cap);
    f[0] = 'M', f[1] = 'Z';
    vb_w32(f + 0x3C, 0x40);
    memcpy(f + 0x40, "PE\0\0", 4);
    vb_w16(f + 0x44, 0x14C);              /* i386 */
    vb_w16(f + 0x46, 1);                  /* one section */
    vb_w16(f + 0x54, 0xE0);               /* SizeOfOptionalHeader */
    vb_w16(f + 0x56, 0x102);
    uint8_t *opt = f + 0x58;
    vb_w16(opt, 0x10B);
    vb_w32(opt + 28, 0x400000);           /* ImageBase */
    vb_w32(opt + 92, 16);                 /* NumberOfRvaAndSizes */
    uint8_t *t = f + 0x200;
    uint32_t pos = 0, root = 0, dirs[16], ndirs = 0, entry[16], data[16];
    int nt = 0;
    for (int k = 0; k < nr; k++) nt += !k || r[k].type != r[k - 1].type;
    pos = 16 + 8u * (uint32_t)nt;
    vb_w16(t + root + 14, (uint32_t)nt);
    /* the type directories, then the name directories, then the data entries, then the data */
    int ti = -1;
    for (int k = 0; k < nr; k++) {
        if (k && r[k].type == r[k - 1].type) continue;
        int nn = 0;
        for (int j = k; j < nr && r[j].type == r[k].type; j++) nn += j == k || r[j].name != r[j - 1].name;
        ti++;
        vb_w32(t + root + 16 + 8 * ti, r[k].type);
        vb_w32(t + root + 20 + 8 * ti, 0x80000000u | pos);
        dirs[ndirs++] = pos;
        vb_w16(t + pos + 14, (uint32_t)nn);
        pos += 16 + 8u * (uint32_t)nn;
    }
    uint32_t name_dir[16];
    int nnd = 0;
    ti = -1;
    for (int k = 0; k < nr; k++) {
        if (!k || r[k].type != r[k - 1].type) ti++;   /* the next type's directory */
        if (k && r[k].type == r[k - 1].type && r[k].name == r[k - 1].name) continue;
        int nl = 0, ni = 0;
        for (int j = k; j < nr && r[j].type == r[k].type && r[j].name == r[k].name; j++) nl++;
        for (int j = k - 1; j >= 0 && r[j].type == r[k].type; j--) ni += r[j].name != r[j + 1].name;
        vb_w32(t + dirs[ti] + 16 + 8 * ni, r[k].name);
        vb_w32(t + dirs[ti] + 20 + 8 * ni, 0x80000000u | pos);
        name_dir[nnd++] = pos;
        vb_w16(t + pos + 14, (uint32_t)nl);
        pos += 16 + 8u * (uint32_t)nl;
    }
    for (int k = 0; k < nr; k++) entry[k] = pos, pos += 16;
    for (int k = 0; k < nr; k++) {
        pos = (pos + 3u) & ~3u;
        data[k] = pos;
        memcpy(t + pos, r[k].data, r[k].size);
        pos += r[k].size;
    }
    nnd = -1;
    for (int k = 0, li = 0; k < nr; k++, li++) {
        if (!k || r[k].type != r[k - 1].type || r[k].name != r[k - 1].name) nnd++, li = 0;
        vb_w32(t + name_dir[nnd] + 16 + 8 * li, r[k].lang);
        vb_w32(t + name_dir[nnd] + 20 + 8 * li, entry[k]);
        vb_w32(t + entry[k], 0x1000 + data[k]);
        vb_w32(t + entry[k] + 4, r[k].size);
        vb_w32(t + entry[k] + 8, 1252);
    }
    uint32_t raw = (pos + 0x1FFu) & ~0x1FFu;
    vb_w32(opt + 96 + 2 * 8, 0x1000);     /* DataDirectory[2], the resources */
    vb_w32(opt + 96 + 2 * 8 + 4, pos);
    uint8_t *sec = f + 0x58 + 0xE0;
    memcpy(sec, ".rsrc", 5);
    vb_w32(sec + 8, pos);
    vb_w32(sec + 12, 0x1000);
    vb_w32(sec + 16, raw);
    vb_w32(sec + 20, 0x200);
    vb_w32(sec + 36, 0x40000040u);
    return 0x200 + raw;
}

#endif
