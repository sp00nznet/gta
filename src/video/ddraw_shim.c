/*
 * A DirectDraw good enough for GTA1.
 *
 * The game LoadLibraryA's ddraw.dll and calls DirectDrawCreate through the
 * pointer GetProcAddress returns, then drives everything through COM vtables.
 * Handing it the real ddraw.dll gets as far as EnumDisplayModes and stops: no
 * modern driver offers a 640x480x8 palettized mode, and the enumeration
 * callback the game passes is an address in the ORIGINAL image, so Windows
 * would be calling unlifted machine code.
 *
 * So we are DirectDraw. The objects and their vtables live in the game's own
 * address space, and every vtable slot holds a bridge cookie -- the same
 * mechanism the IAT imports use -- so the lifted dispatcher resolves a COM call
 * with no extra machinery. Slots we have not implemented still know their
 * argument count, so they log and unwind the simulated stack correctly instead
 * of silently desynchronising it.
 *
 * The frame is honest 8-bit: the game locks a 640x480 buffer and writes palette
 * indices, and we StretchDIBits it to the window with a 256-entry colour table.
 * GDI does the lookup; there is no reason for us to.
 */

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define RECOMP_GENERATED_CODE
#include "../engine/recomp_runtime.h"
#include <string.h>
#include <stdlib.h>
#include "../remaster/remaster.h"

#define DD_OK              0x00000000u
#define DDERR_UNSUPPORTED  0x80004001u
#define DDENUMRET_OK       1u

/* DDSURFACEDESC field offsets (dwSize 0x6C) */
#define SD_SIZE      0x00
#define SD_FLAGS     0x04
#define SD_HEIGHT    0x08
#define SD_WIDTH     0x0C
#define SD_PITCH     0x10
#define SD_BACKCOUNT 0x14
#define SD_SURFACE   0x24
#define SD_PIXFMT    0x48
#define SD_CAPS      0x68
#define SD_DESC_SIZE 0x6C

#define DDSD_CAPS            0x0001u
#define DDSD_HEIGHT          0x0002u
#define DDSD_WIDTH           0x0004u
#define DDSD_PITCH           0x0008u
#define DDSD_BACKBUFFERCOUNT 0x0020u
#define DDSD_LPSURFACE       0x0800u
#define DDSD_PIXELFORMAT     0x1000u

#define DDSCAPS_BACKBUFFER     0x0004u
#define DDSCAPS_PRIMARYSURFACE 0x0200u

#define DDPF_PALETTEINDEXED8 0x20u
#define DDPF_RGB             0x40u

#define SCREEN_W 640
#define SCREEN_H 480
/* GTA classifies enumerated modes by ddpfPixelFormat.dwRGBBitCount and only
 * recognises 16, 24 and 32 (sub_0048D4E0). An 8bpp mode is silently dropped,
 * which is why its 640x480 search found nothing. 16-bit 565 it is. */
#define SCREEN_BPP 16

enum { IF_DD, IF_SURFACE, IF_PALETTE, IF_CLIPPER, IF_COUNT };

/*
 * Arguments per vtable slot, `this` included. Unimplemented slots need this as
 * much as implemented ones: a stdcall callee owns its cleanup, and getting it
 * wrong desynchronises the simulated stack a long way from the cause.
 */
static const unsigned char k_argc[IF_COUNT][40] = {
    /* IDirectDraw: QI AddRef Release Compact | CreateClipper CreatePalette
     * CreateSurface DuplicateSurface | EnumDisplayModes EnumSurfaces
     * FlipToGDISurface GetCaps | GetDisplayMode GetFourCCCodes GetGDISurface
     * GetMonitorFrequency | GetScanLine GetVerticalBlankStatus Initialize
     * RestoreDisplayMode | SetCooperativeLevel SetDisplayMode
     * WaitForVerticalBlank */
    { 3,1,1,1, 4,5,4,3, 5,5,1,3, 2,3,2,2, 2,2,2,1, 3,4,3 },
    /* IDirectDrawSurface */
    { 3,1,1,2, 2,6,4,6, 3,3,4,3, 3,2,2,2, 3,2,2,3, 2,2,2,3, 1,5,2,1, 2,3,3,2, 2,6,2,3 },
    /* IDirectDrawPalette */
    { 3,1,1,2, 5,4,5 },
    /* IDirectDrawClipper */
    { 3,1,1,4, 2,3,2,3, 3 },
};
static const int k_slots[IF_COUNT] = { 23, 36, 7, 9 };
static const char *k_iface_name[IF_COUNT] = {
    "IDirectDraw", "IDirectDrawSurface", "IDirectDrawPalette", "IDirectDrawClipper"
};

/* bridge index -> the (interface, slot) it stands for */
static struct { unsigned char iface, slot; } g_method[512];
static u32 g_vtable[IF_COUNT];

static u32  g_dd_obj;
static u32  g_palette_obj;
static u32  g_clipper_obj;
static HWND g_hwnd;

#define MAX_SURFACES 32   /* ponytail: never freed; the game makes ~10, a freelist if it ever recreates them per mode change */
static struct {
    u32 obj;            /* VA of the COM object handed to the game */
    u32 bits;           /* VA of its 8bpp pixels */
    u32 w, h, caps, bpp;
    int is_primary;
    int paired;         /* next surface in its flipping chain (the last back buffer's is the primary), or -1 */
} g_surf[MAX_SURFACES];
static int g_surf_count;

static PALETTEENTRY g_pal[256];

/*
 * The depth the game actually asked for via SetDisplayMode. Surfaces have to
 * match it: GTA sets 640x480x8 and then writes palette indices, so allocating
 * and presenting them as 16-bit gets both the size and the format wrong.
 */
static u32 g_mode_bpp = SCREEN_BPP;
static u32 g_mode_w = SCREEN_W, g_mode_h = SCREEN_H;   /* a primary is the display mode's size */
static int g_dd_trace = -1;

extern u32 g_bridge_hit;
extern u32 recomp_alloc_bridge(const char *name, void (*handler)(void));

/*
 * Call a game function pointer (an enumeration callback) through the lifted
 * dispatcher, so nothing ever jumps into the original image.
 */
static u32 call_game(u32 va, const u32 *args, int n) {
    recomp_func_t fn = recomp_lookup(va);
    u32 saved_esp = esp, result;
    int i;

    if (!fn) {
        fprintf(stderr, "  DDRAW: callback 0x%08X is not lifted\n", va);
        return 0;
    }
    for (i = n - 1; i >= 0; i--) PUSH32(esp, args[i]);
    PUSH32(esp, RECOMP_RETADDR);
    fn();
    result = eax;
    esp = saved_esp;
    return result;
}

static int surf_index(u32 obj) {
    int i;
    for (i = 0; i < g_surf_count; i++) if (g_surf[i].obj == obj) return i;
    return -1;
}

static void write_surface_desc(u32 p, u32 w, u32 h, u32 bits, u32 caps, u32 bpp) {
    u32 i;
    for (i = 0; i < SD_DESC_SIZE; i += 4) MEM32(p + i) = 0;
    MEM32(p + SD_SIZE)    = SD_DESC_SIZE;
    MEM32(p + SD_FLAGS)   = DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PITCH |
                            DDSD_PIXELFORMAT | (bits ? DDSD_LPSURFACE : 0u);
    MEM32(p + SD_HEIGHT)  = h;
    MEM32(p + SD_WIDTH)   = w;
    MEM32(p + SD_PITCH)   = w * (bpp / 8);
    MEM32(p + SD_SURFACE) = bits;
    MEM32(p + SD_CAPS)    = caps;
    MEM32(p + SD_PIXFMT + 0x00) = 0x20;                            /* dwSize */
    MEM32(p + SD_PIXFMT + 0x04) = (bpp == 8) ? (DDPF_RGB | DDPF_PALETTEINDEXED8)
                                             : DDPF_RGB;
    MEM32(p + SD_PIXFMT + 0x0C) = bpp;                             /* dwRGBBitCount */
    if (bpp == 16) {                                               /* 5-6-5 */
        MEM32(p + SD_PIXFMT + 0x10) = 0xF800u;                     /* dwRBitMask */
        MEM32(p + SD_PIXFMT + 0x14) = 0x07E0u;                     /* dwGBitMask */
        MEM32(p + SD_PIXFMT + 0x18) = 0x001Fu;                     /* dwBBitMask */
    } else if (bpp == 32) {
        MEM32(p + SD_PIXFMT + 0x10) = 0x00FF0000u;
        MEM32(p + SD_PIXFMT + 0x14) = 0x0000FF00u;
        MEM32(p + SD_PIXFMT + 0x18) = 0x000000FFu;
    }
}

/*
 * Blt / BltFast. MGL renders into an offscreen surface and blits it to the
 * primary; with these returning DD_OK and doing nothing, the pixels are drawn
 * and then thrown away, so the screen can never show anything.
 *
 * Rectangles are optional (NULL means the whole surface) and a colour fill
 * carries no source surface at all, so both cases are handled explicitly.
 */
#define DDBLT_COLORFILL 0x00000400u
#define BLTFX_FILLCOLOR 0x50            /* DDBLTFX.dwFillColor */

static void read_rect(u32 p, int *l, int *t, int *r, int *b, int dw, int dh) {
    if (p) {
        *l = (int)MEM32(p + 0); *t = (int)MEM32(p + 4);
        *r = (int)MEM32(p + 8); *b = (int)MEM32(p + 12);
    } else {
        *l = 0; *t = 0; *r = dw; *b = dh;
    }
    if (*l < 0) *l = 0;
    if (*t < 0) *t = 0;
    if (*r > dw) *r = dw;
    if (*b > dh) *b = dh;
}

/* Copy src rect to dst rect, sampling nearest when the sizes differ. */
static void blit_rect(int di, int si, int dl, int dt, int dr, int db,
                      int sl, int st, int sr, int sb) {
    u32 bpp = g_surf[di].bpp / 8;
    u32 dpitch = g_surf[di].w * bpp, spitch = g_surf[si].w * bpp;
    unsigned char *d = (unsigned char *)(uintptr_t)ADDR(g_surf[di].bits);
    const unsigned char *s = (const unsigned char *)(uintptr_t)ADDR(g_surf[si].bits);
    int dw = dr - dl, dh = db - dt, sw = sr - sl, sh = sb - st, x, y;

    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    if (g_surf[si].bpp != g_surf[di].bpp) return;   /* no format conversion */

    for (y = 0; y < dh; y++) {
        int sy = st + (sh == dh ? y : y * sh / dh);
        unsigned char *drow = d + (size_t)(dt + y) * dpitch + (size_t)dl * bpp;
        const unsigned char *srow = s + (size_t)sy * spitch;
        if (sw == dw) {
            memcpy(drow, srow + (size_t)sl * bpp, (size_t)dw * bpp);
        } else {
            for (x = 0; x < dw; x++)
                memcpy(drow + (size_t)x * bpp,
                       srow + (size_t)(sl + x * sw / dw) * bpp, bpp);
        }
    }
}

static void fill_rect(int di, int l, int t, int r, int b, u32 colour) {
    u32 bpp = g_surf[di].bpp / 8, pitch = g_surf[di].w * bpp;
    unsigned char *d = (unsigned char *)(uintptr_t)ADDR(g_surf[di].bits);
    int x, y;
    for (y = t; y < b; y++) {
        unsigned char *row = d + (size_t)y * pitch;
        for (x = l; x < r; x++) {
            if (bpp == 1) row[x] = (unsigned char)colour;
            else ((unsigned short *)row)[x] = (unsigned short)colour;
        }
    }
}

static void dump_frame(int idx);   /* defined below; see GTA_DUMP_FRAMES */
static void shots_tick(int idx);   /* GTA_SHOTS */

/*
 * Put the surface on screen. GDI understands both formats directly: a 256-entry
 * colour table for 8bpp, or BI_BITFIELDS with 5-6-5 masks for 16bpp. Either way
 * the conversion is the display driver's job, not ours.
 */
static void present(int idx) {
    struct { BITMAPINFOHEADER h; DWORD c[256]; } bmi;   /* colour table or masks */
    HDC dc;
    RECT rc;
    int i;

    if (!g_hwnd || idx < 0 || !g_surf[idx].bits) return;
    shots_tick(idx);

    if (!g_rm.classic) {
        static DWORD pal32[256];
        if (g_surf[idx].bpp == 8)
            for (i = 0; i < 256; i++)
                pal32[i] = ((DWORD)g_pal[i].peRed << 16) | ((DWORD)g_pal[i].peGreen << 8) | g_pal[i].peBlue;
        present_frame f = { (void *)(uintptr_t)ADDR(g_surf[idx].bits), (int)g_surf[idx].w, (int)g_surf[idx].h,
                            (int)g_surf[idx].bpp, 0, (const uint32_t *)pal32, 0, 0 };
        if (present_show(g_hwnd, &f)) {   /* pcrecomp's presenter (src/remaster/present.c) */
            dump_frame(idx);
            return;
        }
    }

    memset(&bmi, 0, sizeof(bmi));
    bmi.h.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.h.biWidth       = (LONG)g_surf[idx].w;
    bmi.h.biHeight      = -(LONG)g_surf[idx].h;   /* top-down */
    bmi.h.biPlanes      = 1;
    bmi.h.biBitCount    = (WORD)g_surf[idx].bpp;

    if (g_surf[idx].bpp == 8) {
        RGBQUAD *pal = (RGBQUAD *)bmi.c;
        bmi.h.biCompression = BI_RGB;
        bmi.h.biClrUsed     = 256;
        for (i = 0; i < 256; i++) {
            pal[i].rgbRed   = g_pal[i].peRed;
            pal[i].rgbGreen = g_pal[i].peGreen;
            pal[i].rgbBlue  = g_pal[i].peBlue;
        }
    } else if (g_surf[idx].bpp == 16) {
        bmi.h.biCompression = BI_BITFIELDS;
        bmi.c[0] = 0xF800u;   /* red   */
        bmi.c[1] = 0x07E0u;   /* green */
        bmi.c[2] = 0x001Fu;   /* blue  */
    } else {
        bmi.h.biCompression = BI_RGB;
    }

    dc = GetDC(g_hwnd);
    if (!dc) return;
    GetClientRect(g_hwnd, &rc);
    if (rc.right <= 0)  rc.right  = (LONG)g_surf[idx].w;
    if (rc.bottom <= 0) rc.bottom = (LONG)g_surf[idx].h;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, 0, 0, rc.right, rc.bottom,
                  0, 0, (int)g_surf[idx].w, (int)g_surf[idx].h,
                  (void *)(uintptr_t)ADDR(g_surf[idx].bits),
                  (BITMAPINFO *)&bmi, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(g_hwnd, dc);
    dump_frame(idx);
}

/*
 * Write what we just presented to a .bmp. A window that appears and vanishes
 * proves nothing; a file on disk is evidence that real pixels came out of the
 * lifted renderer. Enabled with GTA_DUMP_FRAMES=n (first n frames).
 */
static int g_dump_left = -1;
static int g_frame_no;

static void write_bmp(int idx, const char *path);

static void dump_frame(int idx) {
    char path[64];
    if (g_dump_left < 0) {
        char buf[16];
        g_dump_left = GetEnvironmentVariableA("GTA_DUMP_FRAMES", buf, sizeof(buf))
                    ? atoi(buf) : 0;
    }
    if (g_dump_left <= 0) return;
    sprintf(path, "frame%03d.bmp", g_frame_no++);
    write_bmp(idx, path);
    g_dump_left--;
}

/* GTA_SHOTS=20,35,50: the presented surface at those seconds after the first
 * frame, as shot_<s>.bmp in the working directory (GTA_SHOT_DIR elsewhere).
 * The game's own pixels, whatever the window shows. */
static void shots_tick(int idx) {
    static char list[256];
    static int init, next;
    static DWORD t0;
    char path[MAX_PATH], dir[MAX_PATH];
    const char *p;
    int i, sec;
    if (!init) {
        init = 1;
        if (!GetEnvironmentVariableA("GTA_SHOTS", list, sizeof list)) list[0] = 0;
        t0 = GetTickCount();
    }
    if (!list[0]) return;
    sec = (int)((GetTickCount() - t0) / 1000);
    for (p = list, i = 0; *p; i++) {
        int t = atoi(p);
        if (i == next && sec >= t) {
            if (!GetEnvironmentVariableA("GTA_SHOT_DIR", dir, sizeof dir)) strcpy(dir, ".");
            sprintf(path, "%s\\shot_%03d.bmp", dir, t);
            write_bmp(idx, path);
            next++;
            return;
        }
        while (*p && *p != ',') p++;
        if (*p) p++;
    }
}

static void write_bmp(int idx, const char *path) {
    FILE *f;
    u32 w = g_surf[idx].w, h = g_surf[idx].h, bpp = g_surf[idx].bpp;
    u32 row = (w * 3 + 3) & ~3u;         /* 24-bit BMP rows are 4-byte aligned */
    u32 imgsize = row * h;
    unsigned char hdr[54];
    unsigned char *line;
    const unsigned char *src = (const unsigned char *)(uintptr_t)ADDR(g_surf[idx].bits);
    u32 x, y;
    int nonzero = 0;

    f = fopen(path, "wb");
    if (!f) return;
    line = (unsigned char *)malloc(row);
    if (!line) { fclose(f); return; }

    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    *(u32 *)(hdr + 2)  = 54 + imgsize;
    *(u32 *)(hdr + 10) = 54;
    *(u32 *)(hdr + 14) = 40;
    *(int *)(hdr + 18) = (int)w;
    *(int *)(hdr + 22) = (int)h;        /* positive: bottom-up, as BMP wants */
    *(unsigned short *)(hdr + 26) = 1;
    *(unsigned short *)(hdr + 28) = 24;
    *(u32 *)(hdr + 34) = imgsize;
    fwrite(hdr, 1, sizeof(hdr), f);

    for (y = 0; y < h; y++) {
        const unsigned char *s = src + (size_t)(h - 1 - y) * w * (bpp / 8);
        memset(line, 0, row);
        for (x = 0; x < w; x++) {
            unsigned char r, g, b;
            if (bpp == 8) {
                unsigned char v = s[x];
                r = g_pal[v].peRed; g = g_pal[v].peGreen; b = g_pal[v].peBlue;
            } else {
                unsigned short v = ((const unsigned short *)s)[x];
                r = (unsigned char)((v >> 11) << 3);
                g = (unsigned char)(((v >> 5) & 0x3F) << 2);
                b = (unsigned char)((v & 0x1F) << 3);
            }
            if (r | g | b) nonzero++;
            line[x * 3 + 0] = b; line[x * 3 + 1] = g; line[x * 3 + 2] = r;
        }
        fwrite(line, 1, row, f);
    }
    free(line);
    fclose(f);
    {   /* Distinguish "nothing drawn" from "drawn but the palette is black":
         * the game clears to index 0 and sets its palette later. */
        u32 n = w * h * (bpp / 8), k, nz = 0;
        for (k = 0; k < n; k++) if (src[k]) nz++;
        fprintf(stderr, "  DDRAW: %s raw non-zero bytes: %u of %u", path, nz, n);
        fputc(10, stderr);
    }
    fprintf(stderr, "  DDRAW: wrote %s (%ux%u %u-bit, %d non-black pixels)\n",
            path, w, h, bpp, nonzero);
}

/* DDCAPS field offsets we care about (dwSize 0x13C). */
#define DC_SIZE        0x00
#define DC_CAPS        0x04
#define DC_PALCAPS     0x18
#define DC_VIDMEMTOTAL 0x3C
#define DC_VIDMEMFREE  0x40

#define DDCAPS_BLT           0x00000040u
#define DDCAPS_GDI           0x00000400u
#define DDCAPS_BLTSTRETCH    0x00000200u
#define DDCAPS_PALETTE       0x00008000u
#define DDCAPS_BLTCOLORFILL  0x04000000u
#define DDCAPS_CANBLTSYSMEM  0x80000000u
/* DDCAPS_BANKSWITCHED (0x08000000) stays CLEAR on purpose: MGL takes its
 * banked-framebuffer path when it is set, and ours is linear. */

#define DDPCAPS_8BIT           0x00000004u
#define DDPCAPS_PRIMARYSURFACE 0x00000010u
#define DDPCAPS_ALLOW256       0x00000040u

static void fill_caps(u32 p) {
    u32 size = MEM32(p + DC_SIZE);
    u32 i;
    if (size < 0x20 || size > 0x400) size = 0x13C;   /* caller sets dwSize */
    for (i = 4; i < size; i += 4) MEM32(p + i) = 0;
    MEM32(p + DC_SIZE)        = size;
    MEM32(p + DC_CAPS)        = DDCAPS_BLT | DDCAPS_GDI | DDCAPS_BLTSTRETCH |
                                DDCAPS_PALETTE | DDCAPS_BLTCOLORFILL |
                                DDCAPS_CANBLTSYSMEM;
    MEM32(p + DC_PALCAPS)     = DDPCAPS_8BIT | DDPCAPS_PRIMARYSURFACE |
                                DDPCAPS_ALLOW256;
    /* MGL divides this by a mode's page size to count its pages, and drops a
     * mode with none: 4 MB was too little for anything past 1024x768x16, and the
     * table it rebuilds after a 4K mode set dropped modes with too few. */
    MEM32(p + DC_VIDMEMTOTAL) = 1536u * 1024u * 1024u;
    MEM32(p + DC_VIDMEMFREE)  = 1536u * 1024u * 1024u;
}

static u32 make_object(int iface) {
    u32 obj = recomp_scratch_alloc(8);
    MEM32(obj) = g_vtable[iface];
    return obj;
}

/* Surface memory. VA == host address, and the exe is not large-address-aware,
 * so VirtualAlloc lands where the game can reach it. A 3840x2160 primary with
 * seven back buffers is 130 MB: scratch is for small things. */
static u32 surface_alloc(u32 n) {
    void *p = VirtualAlloc(NULL, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    return p ? (u32)(uintptr_t)p : recomp_scratch_alloc(n);
}

static u32 create_surface(u32 desc_va) {
    u32 flags = MEM32(desc_va + SD_FLAGS);
    u32 caps  = MEM32(desc_va + SD_CAPS);
    u32 w     = (flags & DDSD_WIDTH)  ? MEM32(desc_va + SD_WIDTH)  : g_mode_w;
    u32 h     = (flags & DDSD_HEIGHT) ? MEM32(desc_va + SD_HEIGHT) : g_mode_h;
    u32 back  = (flags & DDSD_BACKBUFFERCOUNT) ? MEM32(desc_va + SD_BACKCOUNT) : 0;
    int i;

    /* Scratch is a bump allocator, so surfaces are never reclaimed: about a
     * dozen 640x480 buffers before it runs dry. Fine while the game creates
     * its surfaces once at startup; if it starts recreating them on every
     * mode change, give surfaces their own freelist. */
    if (g_surf_count >= MAX_SURFACES) return 0;
    i = g_surf_count++;
    g_surf[i].obj        = make_object(IF_SURFACE);
    g_surf[i].bpp        = g_mode_bpp;
    g_surf[i].bits       = surface_alloc(w * h * (g_mode_bpp / 8));
    g_surf[i].w          = w;
    g_surf[i].h          = h;
    g_surf[i].caps       = caps;
    g_surf[i].is_primary = (caps & DDSCAPS_PRIMARYSURFACE) != 0;
    g_surf[i].paired     = -1;

    fprintf(stderr, "  DDRAW: CreateSurface %ux%u caps=0x%X%s -> obj 0x%08X bits 0x%08X\n",
            w, h, caps, g_surf[i].is_primary ? " PRIMARY" : "",
            g_surf[i].obj, g_surf[i].bits);

    /* A complex primary asks for its back buffers in the same call: a ring,
     * primary -> back 1 -> ... -> back n -> primary. GTA's in-game renderer
     * asks for two and walks the ring with EnumAttachedSurfaces. */
    {
        int prev = i;
        while (back-- && g_surf_count < MAX_SURFACES) {
            int b = g_surf_count++;
            g_surf[b].obj        = make_object(IF_SURFACE);
            g_surf[b].bpp        = g_mode_bpp;
            g_surf[b].bits       = surface_alloc(w * h * (g_mode_bpp / 8));
            g_surf[b].w          = w;
            g_surf[b].h          = h;
            g_surf[b].caps       = DDSCAPS_BACKBUFFER;
            g_surf[b].is_primary = 0;
            g_surf[b].paired     = i;
            g_surf[prev].paired  = b;
            prev = b;
            fprintf(stderr, "  DDRAW:   + back buffer -> obj 0x%08X bits 0x%08X\n",
                    g_surf[b].obj, g_surf[b].bits);
        }
    }
    return g_surf[i].obj;
}

static void enum_display_modes(u32 ctx, u32 callback) {
    /*
     * MGL numbers its modes by resolution AND depth, and the game asks for a
     * specific number (0x13). Offering one depth registers only that slice of
     * the table, so advertise both 8- and 16-bit for each resolution and let
     * MGL's driver pick. What a real display driver lists: the 320-wide modes
     * used to be here too, and the in-game mode is entry 0 of the game's mode
     * table unless the player picks another in Options -- so it played at
     * 320x200. The remaster adds the widescreen modes (src/remaster/hires.c),
     * 16-bit only: the front end is 640x480x8.
     */
    u32 desc = recomp_scratch_alloc(SD_DESC_SIZE);
    int i, n = hires_mode_count(), sent = 0;

    for (i = 0; i < n; i++) {
        u32 args[2], w, h;
        int d;
        hires_mode(i, &w, &h);
        for (d = (i < 3 ? 0 : 1); d < 2; d++) {
            write_surface_desc(desc, w, h, 0, 0, d ? 16 : 8);
            args[0] = desc;
            args[1] = ctx;
            if (call_game(callback, args, 2) != DDENUMRET_OK) goto done;
            sent++;
        }
    }
done:
    fprintf(stderr, "  DDRAW: EnumDisplayModes offered %d modes\n", sent);
}

/* One handler behind every vtable slot; g_bridge_hit says which. */
static void shim_dispatch(void) {
    int iface = g_method[g_bridge_hit].iface;
    int slot  = g_method[g_bridge_hit].slot;
    u32 self  = ARG(1);
    int argc  = k_argc[iface][slot];
    u32 ret   = DD_OK;
    int si, i;

    /*
     * GTA_DDRAW_TRACE names the method, not just the interface. The bridge log
     * only says "IDirectDraw", and where MGL stops asking is the whole
     * diagnosis -- seeing Lock/Unlock/SetPalette arrive is how we know the
     * render path runs at all.
     */
    if (g_dd_trace < 0) {
        char buf[8];
        g_dd_trace = GetEnvironmentVariableA("GTA_DDRAW_TRACE", buf, sizeof(buf)) ? 1 : 0;
    }
    if (g_dd_trace)
        fprintf(stderr, "    DD %s::slot%d (0x%02X) from 0x%08X\n", k_iface_name[iface], slot, slot * 4, g_cur_func);

    switch (iface) {

    case IF_DD:
        switch (slot) {
        case 4:  /* CreateClipper(dwFlags, lplpDDClipper, pUnkOuter) */
            if (!g_clipper_obj) g_clipper_obj = make_object(IF_CLIPPER);
            MEM32(ARG(3)) = g_clipper_obj;
            break;
        case 5:  /* CreatePalette(dwFlags, lpColorTable, lplpDDPalette, pUnkOuter) */
            if (!g_palette_obj) g_palette_obj = make_object(IF_PALETTE);
            for (i = 0; i < 256; i++) {
                u32 e = ARG(3) + (u32)i * 4;
                g_pal[i].peRed   = MEM8(e);
                g_pal[i].peGreen = MEM8(e + 1);
                g_pal[i].peBlue  = MEM8(e + 2);
                g_pal[i].peFlags = 0;
            }
            MEM32(ARG(4)) = g_palette_obj;
            break;
        case 6:  /* CreateSurface(lpDDSurfaceDesc, lplpDDSurface, pUnkOuter) */
            {
                u32 s = create_surface(ARG(2));
                if (!s) ret = DDERR_UNSUPPORTED;
                else    MEM32(ARG(3)) = s;
            }
            break;
        case 8:  /* EnumDisplayModes(dwFlags, lpDDSurfaceDesc, ctx, callback) */
            enum_display_modes(ARG(4), ARG(5));
            break;
        case 11: /* GetCaps(lpDDDriverCaps, lpDDHELCaps) */
            /*
             * Not zeros: MGL reads these back and branches on them -- it tests
             * DDCAPS_BANKSWITCHED to decide between a banked and a linear
             * framebuffer, and consults the palette caps before driving an
             * 8-bit primary. Report a plain, capable, non-banked device.
             */
            if (ARG(2)) fill_caps(ARG(2));
            if (ARG(3)) fill_caps(ARG(3));
            break;
        case 20: /* SetCooperativeLevel(hWnd, dwFlags) */
            g_hwnd = (HWND)(uintptr_t)ARG(2);
            fprintf(stderr, "  DDRAW: SetCooperativeLevel hwnd=0x%08X flags=0x%X\n",
                    ARG(2), ARG(3));
            break;
        case 21: /* SetDisplayMode(dwWidth, dwHeight, dwBPP) */
            if (ARG(4) == 8 || ARG(4) == 16 || ARG(4) == 32) g_mode_bpp = ARG(4);
            if (ARG(2) && ARG(3)) { g_mode_w = ARG(2); g_mode_h = ARG(3); }
            fprintf(stderr, "  DDRAW: SetDisplayMode %ux%ux%u\n", ARG(2), ARG(3), ARG(4));
            break;
        default:
            fprintf(stderr, "  DDRAW: %s slot %d (0x%02X) unimplemented -> DD_OK\n",
                    k_iface_name[iface], slot, slot * 4);
            break;
        }
        break;

    case IF_SURFACE:
        si = surf_index(self);
        switch (slot) {
        case 5: {  /* Blt(lpDestRect, lpDDSrcSurface, lpSrcRect, dwFlags, lpDDBltFx) */
            int ss = surf_index(ARG(3));
            int dl, dt, dr, db, sl, st, sr, sb;
            if (si < 0) { ret = DDERR_UNSUPPORTED; break; }
            read_rect(ARG(2), &dl, &dt, &dr, &db, (int)g_surf[si].w, (int)g_surf[si].h);
            if (ARG(5) & DDBLT_COLORFILL) {
                fill_rect(si, dl, dt, dr, db, ARG(6) ? MEM32(ARG(6) + BLTFX_FILLCOLOR) : 0);
            } else if (ss >= 0) {
                read_rect(ARG(4), &sl, &st, &sr, &sb, (int)g_surf[ss].w, (int)g_surf[ss].h);
                blit_rect(si, ss, dl, dt, dr, db, sl, st, sr, sb);
            } else {
                ret = DDERR_UNSUPPORTED;
                break;
            }
            if (g_surf[si].is_primary) present(si);
            break;
        }
        case 7: {  /* BltFast(dwX, dwY, lpDDSrcSurface, lpSrcRect, dwTrans) */
            int ss = surf_index(ARG(4));
            int x = (int)ARG(2), y = (int)ARG(3), sl, st, sr, sb;
            if (si < 0 || ss < 0) { ret = DDERR_UNSUPPORTED; break; }
            read_rect(ARG(5), &sl, &st, &sr, &sb, (int)g_surf[ss].w, (int)g_surf[ss].h);
            blit_rect(si, ss, x, y, x + (sr - sl), y + (sb - st), sl, st, sr, sb);
            if (g_surf[si].is_primary) present(si);
            break;
        }
        case 9: { /* EnumAttachedSurfaces(lpContext, lpEnumSurfacesCallback)
                   * The game's in-game renderer (sub_00491BF0) finds its back
                   * buffer this way, through the callback at 0x491D30; with
                   * the callback never called it had no buffer to draw into. */
            int b = si >= 0 ? g_surf[si].paired : -1;
            if (b >= 0 && g_surf[b].is_primary) b = -1;     /* the ring's end: nothing further attached */
            if (b >= 0) {
                static u32 desc;    /* scratch is a bump allocator: one desc, reused */
                u32 args[3];
                if (!desc) desc = recomp_scratch_alloc(SD_DESC_SIZE);
                write_surface_desc(desc, g_surf[b].w, g_surf[b].h, g_surf[b].bits,
                                   g_surf[b].caps, g_surf[b].bpp);
                args[0] = g_surf[b].obj; args[1] = desc; args[2] = ARG(2);
                call_game(ARG(3), args, 3);
            }
            break;
        }
        case 11: /* Flip(lpDDSurfaceTargetOverride, dwFlags) */
            if (si >= 0) {
                /* Rotate the ring's bits: the front takes back 1's, each back
                 * the next one's, the last back the old front's. */
                int b = si;
                u32 t = g_surf[si].bits;
                while (g_surf[b].paired >= 0 && g_surf[b].paired != si) {
                    g_surf[b].bits = g_surf[g_surf[b].paired].bits;
                    b = g_surf[b].paired;
                }
                g_surf[b].bits = t;
                present(si);
            }
            break;
        case 12: /* GetAttachedSurface(lpDDSCaps, lplpDDAttachedSurface) */
            if (si >= 0 && g_surf[si].paired >= 0)
                MEM32(ARG(3)) = g_surf[g_surf[si].paired].obj;
            else
                ret = DDERR_UNSUPPORTED;
            break;
        case 22: /* GetSurfaceDesc(lpDDSurfaceDesc) */
            if (si >= 0)
                write_surface_desc(ARG(2), g_surf[si].w, g_surf[si].h,
                                   g_surf[si].bits, g_surf[si].caps, g_surf[si].bpp);
            break;
        case 24: /* IsLost -- never */
            break;
        case 25: /* Lock(lpDestRect, lpDDSurfaceDesc, dwFlags, hEvent) */
            if (si >= 0)
                write_surface_desc(ARG(3), g_surf[si].w, g_surf[si].h,
                                   g_surf[si].bits, g_surf[si].caps, g_surf[si].bpp);
            else
                ret = DDERR_UNSUPPORTED;
            break;
        case 32: /* Unlock(lpSurfaceData) */
            if (si >= 0 && g_surf[si].is_primary) present(si);
            break;
        case 27: /* Restore    */
        case 28: /* SetClipper */
        case 31: /* SetPalette */
            break;
        default:
            fprintf(stderr, "  DDRAW: %s slot %d (0x%02X) unimplemented -> DD_OK\n",
                    k_iface_name[iface], slot, slot * 4);
            break;
        }
        break;

    case IF_PALETTE:
        if (slot == 6) {  /* SetEntries(dwFlags, dwStartingEntry, dwCount, lpEntries) */
            u32 start = ARG(3), count = ARG(4), src = ARG(5);
            for (i = 0; (u32)i < count && start + (u32)i < 256; i++) {
                u32 e = src + (u32)i * 4;
                g_pal[start + i].peRed   = MEM8(e);
                g_pal[start + i].peGreen = MEM8(e + 1);
                g_pal[start + i].peBlue  = MEM8(e + 2);
            }
        }
        break;

    default:
        break;
    }

    eax = ret;
    esp += 4 + 4u * (u32)argc;
}

/* DirectDrawCreate(lpGUID, lplpDD, pUnkOuter) */
static void shim_directdrawcreate(void) {
    if (!g_dd_obj) g_dd_obj = make_object(IF_DD);
    MEM32(ARG(2)) = g_dd_obj;
    fprintf(stderr, "  DDRAW: DirectDrawCreate -> obj 0x%08X\n", g_dd_obj);
    eax = DD_OK;
    esp += 4 + 12;
}

/* DirectDrawCreateClipper(dwFlags, lplpDDClipper, pUnkOuter) */
static void shim_directdrawcreateclipper(void) {
    if (!g_clipper_obj) g_clipper_obj = make_object(IF_CLIPPER);
    MEM32(ARG(3)) = g_clipper_obj;
    eax = DD_OK;
    esp += 4 + 12;
}

static u32 g_create_bridge, g_createclipper_bridge;

void ddraw_shim_init(void) {
    int iface, slot, i;

    hires_init();       /* before MGL looks at its mode tables */

    for (iface = 0; iface < IF_COUNT; iface++) {
        u32 vt = recomp_scratch_alloc((u32)k_slots[iface] * 4);
        g_vtable[iface] = vt;
        for (slot = 0; slot < k_slots[iface]; slot++) {
            u32 cookie = recomp_alloc_bridge(k_iface_name[iface], shim_dispatch);
            u32 idx = cookie & 0xFFFFu;
            g_method[idx].iface = (unsigned char)iface;
            g_method[idx].slot  = (unsigned char)slot;
            MEM32(vt + (u32)slot * 4) = cookie;
        }
    }
    g_create_bridge = recomp_alloc_bridge("DirectDrawCreate", shim_directdrawcreate);
    g_createclipper_bridge =
        recomp_alloc_bridge("DirectDrawCreateClipper", shim_directdrawcreateclipper);

    /* A grey ramp, so a frame drawn before the game sets a palette is visible
     * rather than black-on-black. */
    for (i = 0; i < 256; i++)
        g_pal[i].peRed = g_pal[i].peGreen = g_pal[i].peBlue = (BYTE)i;

    fprintf(stderr, "DirectDraw shim ready (vtables 0x%08X 0x%08X 0x%08X 0x%08X)\n",
            g_vtable[0], g_vtable[1], g_vtable[2], g_vtable[3]);
}

/* Hand back our own entry points instead of the real ddraw.dll's. */
u32 ddraw_shim_getproc(const char *name) {
    if (!strcmp(name, "DirectDrawCreate"))        return g_create_bridge;
    if (!strcmp(name, "DirectDrawCreateClipper")) return g_createclipper_bridge;
    return 0;
}
