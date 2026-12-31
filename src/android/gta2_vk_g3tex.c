/*
 * gta2_vk_g3tex.c - Android Vulkan 3D shared texture & buffer helpers (see gta2_vk_g3tex.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_vk_g3tex.h"

int v3d_vk_bind_ubo(vkh_cmd_t *cmd, int binding, const void *data, size_t len) {
    VkBuffer buf;
    VkDeviceSize off;
    void *p = vkh_transient(cmd, len, V3D_VK_UBO_ALIGN, &buf, &off);
    if (!p) return -1;
    memcpy(p, data, len);
    vkh_set_buf(cmd, binding, buf, off, len);
    return 0;
}

int v3d_vk_bind_ssbo(vkh_cmd_t *cmd, int binding, const void *data, size_t len) {
    return v3d_vk_bind_ubo(cmd, binding, data, len);   /* the same slice: the layout's binding says which kind */
}

vkh_buf_t *v3d_vk_buf_upload(const void *data, size_t bytes, VkBufferUsageFlags usage) {
    if (!data || !bytes) return NULL;
    vkh_buf_t *b = vkh_buf_new(bytes, usage, VKH_HOST_WRITE);
    if (!b) return NULL;
    memcpy(vkh_buf_map(b), data, bytes);
    return b;
}

/* ---- Software BC1 (DXT1), BC2 (DXT3), BC3 (DXT5) to BGRA8 decoder ---- */

static void unpack_565(uint16_t c, uint8_t rgb[3]) {
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    rgb[0] = (uint8_t)((r << 3) | (r >> 2));
    rgb[1] = (uint8_t)((g << 2) | (g >> 4));
    rgb[2] = (uint8_t)((b << 3) | (b >> 2));
}

static void decode_bc_color(const uint8_t *blk, int bc1_alpha, uint8_t c[4][4]) {
    uint16_t c0 = (uint16_t)(blk[0] | (blk[1] << 8));
    uint16_t c1 = (uint16_t)(blk[2] | (blk[3] << 8));
    uint8_t r0[3], r1[3];
    unpack_565(c0, r0);
    unpack_565(c1, r1);
    c[0][0] = r0[2]; c[0][1] = r0[1]; c[0][2] = r0[0]; c[0][3] = 255;
    c[1][0] = r1[2]; c[1][1] = r1[1]; c[1][2] = r1[0]; c[1][3] = 255;
    if (!bc1_alpha || c0 > c1) {
        for (int k = 0; k < 3; k++) {
            c[2][k] = (uint8_t)((2 * c[0][k] + c[1][k] + 1) / 3);
            c[3][k] = (uint8_t)((c[0][k] + 2 * c[1][k] + 1) / 3);
        }
        c[2][3] = 255;
        c[3][3] = 255;
    } else {
        for (int k = 0; k < 3; k++) {
            c[2][k] = (uint8_t)((c[0][k] + c[1][k]) / 2);
            c[3][k] = 0;
        }
        c[2][3] = 255;
        c[3][3] = 0;
    }
}

static void decode_bc_level(const uint8_t *src, uint32_t w, uint32_t h, int fmt, uint8_t *dst) {
    uint32_t bx_n = (w + 3) / 4, by_n = (h + 3) / 4;
    size_t bsz = fmt == 1 ? 8 : 16;
    for (uint32_t by = 0; by < by_n; by++) {
        for (uint32_t bx = 0; bx < bx_n; bx++) {
            const uint8_t *blk = src + ((size_t)by * bx_n + bx) * bsz;
            uint8_t col[4][4];
            const uint8_t *cblk = fmt == 1 ? blk : blk + 8;
            decode_bc_color(cblk, fmt == 1, col);
            uint32_t bits = (uint32_t)cblk[4] | ((uint32_t)cblk[5] << 8) |
                            ((uint32_t)cblk[6] << 16) | ((uint32_t)cblk[7] << 24);
            uint8_t a_pal[8];
            uint64_t a_bits = 0;
            if (fmt == 3) {
                a_pal[0] = blk[0];
                a_pal[1] = blk[1];
                if (a_pal[0] > a_pal[1]) {
                    for (int i = 1; i <= 6; i++)
                        a_pal[i + 1] = (uint8_t)(((7 - i) * a_pal[0] + i * a_pal[1] + 3) / 7);
                } else {
                    for (int i = 1; i <= 4; i++)
                        a_pal[i + 1] = (uint8_t)(((5 - i) * a_pal[0] + i * a_pal[1] + 2) / 5);
                    a_pal[6] = 0;
                    a_pal[7] = 255;
                }
                for (int i = 0; i < 6; i++) a_bits |= (uint64_t)blk[2 + i] << (8 * i);
            }
            for (uint32_t py = 0; py < 4; py++) {
                uint32_t y = by * 4 + py;
                for (uint32_t px = 0; px < 4; px++) {
                    uint32_t x = bx * 4 + px;
                    uint32_t idx = py * 4 + px;
                    uint32_t ci = (bits >> (2 * idx)) & 3u;
                    uint8_t a = col[ci][3];
                    if (fmt == 2) {
                        uint8_t nibble = (blk[idx / 2] >> (4 * (idx & 1))) & 0xFu;
                        a = (uint8_t)((nibble << 4) | nibble);
                    } else if (fmt == 3) {
                        a = a_pal[(a_bits >> (3 * idx)) & 7u];
                    }
                    if (x < w && y < h) {
                        uint8_t *o = dst + ((size_t)y * w + x) * 4;
                        o[0] = col[ci][0];
                        o[1] = col[ci][1];
                        o[2] = col[ci][2];
                        o[3] = a;
                    }
                }
            }
        }
    }
}

vkh_tex_t *v3d_vk_tex_from_g3t(vkh_cmd_t *cmd, const g3c_texture_t *t, const char *who, int *again) {
    static const uint32_t block[4] = { 0, 8, 16, 16 };
    if (again) *again = 0;
    if (!cmd || !t || t->format > 3 || !t->w || !t->h || !t->data) return NULL;
    uint32_t full = 1;
    for (uint32_t s = t->w > t->h ? t->w : t->h; s > 1; s >>= 1) full++;
    uint32_t mips = t->mips ? t->mips : 1;
    if (mips > full) mips = full;
    vkh_tex_t *x = vkh_tex_new(VK_FORMAT_B8G8R8A8_UNORM, (int)t->w, (int)t->h, (int)mips, VKH_TEX_SAMPLED);
    if (!x) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] %s: texture %s (%ux%u) could not be made; drawn untextured\n",
                                     who, t->name, t->w, t->h);
        return NULL;
    }
    uint8_t *tmp = t->format ? malloc((size_t)t->w * t->h * 4) : NULL;
    if (t->format && !tmp) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] %s: no memory to decode texture %s (%ux%u); tried again later\n",
                                     who, t->name, t->w, t->h);
        vkh_tex_release(x);
        if (again) *again = 1;
        return NULL;
    }
    const uint8_t *p = t->data;
    uint32_t w = t->w, h = t->h;
    int up = 0;
    for (uint32_t l = 0; l < mips && up == 0; l++) {
        size_t row = t->format ? (size_t)((w + 3) / 4) * block[t->format] : (size_t)w * 4;
        size_t rows = t->format ? (size_t)((h + 3) / 4) : h;
        if (t->format) decode_bc_level(p, w, h, (int)t->format, tmp);
        up = vkh_tex_replace_level(cmd, x, 0, (int)l, 0, 0, (int)w, (int)h, t->format ? tmp : p, (size_t)w * 4);
        p += row * rows;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    free(tmp);
    if (up != 0) {                                   /* a level not staged (no staging room, the buffer closed): not kept */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] %s: texture %s (%ux%u) could not be uploaded; tried again later\n",
                                     who, t->name, t->w, t->h);
        vkh_tex_release(x);
        if (again) *again = 1;
        return NULL;
    }
    return x;
}

static vkh_tex_t *g_white;

vkh_tex_t *v3d_vk_white_tex(vkh_cmd_t *cmd) {
    if (g_white) return g_white;
    if (!cmd) return NULL;
    vkh_tex_t *x = vkh_tex_new(VK_FORMAT_B8G8R8A8_UNORM, 1, 1, 1, VKH_TEX_SAMPLED);
    static const uint32_t white = 0xFFFFFFFFu;
    if (!x || vkh_tex_replace(cmd, x, 0, 0, 1, 1, &white, 4) != 0) {   /* tried again at the next call */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] the 1x1 white texture could not be made; models wait for it\n");
        vkh_tex_release(x);
        return NULL;
    }
    return g_white = x;
}

void v3d_vk_g3tex_exit(void) {
    if (g_white) vkh_tex_release(g_white), g_white = NULL;
}
