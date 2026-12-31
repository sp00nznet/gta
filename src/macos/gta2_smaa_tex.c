/*
 * gta2_smaa_tex.c - SMAA's area and search textures, made at run time.
 *
 * A C port of Scripts/AreaTex.py and Scripts/SearchTex.py from SMAA
 * (https://github.com/iryoku/smaa, commit 71c806a8), which the project ships
 * as generated headers (Textures/AreaTex.h, Textures/SearchTex.h). The same
 * arithmetic in double precision, in the same order, so the bytes are the
 * published ones: tests/gta2_smaa_tex_test.c compares them when given the
 * headers. Making them here keeps a 1 MB table out of the repository.
 *
 * Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
 * Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
 * Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
 * Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
 * Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 * of the Software, and to permit persons to whom the Software is furnished to
 * do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software. As clarification, there
 * is no requirement that the copyright notice and permission be included in
 * binary distributions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#include <math.h>
#include <string.h>
#include "gta2_smaa_tex.h"

/* Each operation rounded on its own, as Python does: a fused multiply-add
 * (clang contracts a * b + c on ARM64) decides differently the samples that
 * fall exactly on a 45-degree line, and the diagonal areas come out noisy. */
#pragma clang fp contract(off)

typedef struct { double x, y; } v2;
static v2 V(double x, double y) { v2 r = { x, y }; return r; }
static v2 add(v2 a, v2 b) { return V(a.x + b.x, a.y + b.y); }

/* ---- AreaTex.py ---------------------------------------------------------- */

static const double k_ortho_offsets[7] = { 0.0, -0.25, 0.25, -0.125, 0.125, -0.375, 0.375 };
static const double k_diag_offsets[5][2] = { { 0.00, 0.00 }, { 0.25, -0.25 }, { -0.25, 0.25 },
                                             { 0.125, -0.125 }, { -0.125, 0.125 } };
enum { SIZE_ORTHO = 16, SIZE_DIAG = 20, SAMPLES_DIAG = 30, SMOOTH_MAX_DISTANCE = 32 };
static const int k_edges_ortho[16][2] = { { 0, 0 }, { 3, 0 }, { 0, 3 }, { 3, 3 }, { 1, 0 }, { 4, 0 }, { 1, 3 }, { 4, 3 },
                                          { 0, 1 }, { 3, 1 }, { 0, 4 }, { 3, 4 }, { 1, 1 }, { 4, 1 }, { 1, 4 }, { 4, 4 } };
static const int k_edges_diag[16][2] = { { 0, 0 }, { 1, 0 }, { 0, 2 }, { 1, 2 }, { 2, 0 }, { 3, 0 }, { 2, 2 }, { 3, 2 },
                                         { 0, 1 }, { 1, 1 }, { 0, 3 }, { 1, 3 }, { 2, 1 }, { 3, 1 }, { 2, 3 }, { 3, 3 } };

static double saturate(double a) { return fmin(fmax(a, 0.0), 1.0); }

/* The area under the line p1->p2, for the pixel x..x+1. */
static v2 area_line(v2 p1, v2 p2, int xi) {
    double d0 = p2.x - p1.x, d1 = p2.y - p1.y;
    double x1 = (double)xi, x2 = xi + 1.0;
    double y1 = p1.y + d1 * (x1 - p1.x) / d0;
    double y2 = p1.y + d1 * (x2 - p1.x) / d0;
    int inside = (x1 >= p1.x && x1 < p2.x) || (x2 > p1.x && x2 <= p2.x);
    if (!inside) return V(0.0, 0.0);
    int trapezoid = copysign(1.0, y1) == copysign(1.0, y2) || fabs(y1) < 1e-4 || fabs(y2) < 1e-4;
    if (trapezoid) {
        double a = (y1 + y2) / 2.0;
        return a < 0.0 ? V(fabs(a), 0.0) : V(0.0, fabs(a));
    }
    double x = -p1.y * d0 / d1 + p1.x, ip;            /* two triangles */
    double a1 = x > p1.x ? y1 * modf(x, &ip) / 2.0 : 0.0;
    double a2 = x < p2.x ? y2 * (1.0 - modf(x, &ip)) / 2.0 : 0.0;
    double a = fabs(a1) > fabs(a2) ? a1 : -a2;
    return a < 0.0 ? V(fabs(a1), fabs(a2)) : V(fabs(a2), fabs(a1));
}
static void smootharea(double d, v2 *a1, v2 *a2) {
    v2 b1 = V(sqrt(2.0 * a1->x) * 0.5, sqrt(2.0 * a1->y) * 0.5);
    v2 b2 = V(sqrt(2.0 * a2->x) * 0.5, sqrt(2.0 * a2->y) * 0.5);
    double p = saturate(d / (double)SMOOTH_MAX_DISTANCE);
    *a1 = V(b1.x + (a1->x - b1.x) * p, b1.y + (a1->y - b1.y) * p);
    *a2 = V(b2.x + (a2->x - b2.x) * p, b2.y + (a2->y - b2.y) * p);
}
static v2 half_sum(v2 a1, v2 a2) { return V((a1.x + a2.x) / 2.0, (a1.y + a2.y) / 2.0); }

static v2 areaortho(int pattern, int left, int right, double offset) {
    int d = left + right + 1;
    double o1 = 0.5 + offset, o2 = 0.5 + offset - 1.0, h = d / 2.0;
    v2 a1, a2;
    switch (pattern) {
    case 1: return left <= right ? area_line(V(0.0, o2), V(h, 0.0), left) : V(0, 0);
    case 2: return left >= right ? area_line(V(h, 0.0), V(d, o2), left) : V(0, 0);
    case 3:
        a1 = area_line(V(0.0, o2), V(h, 0.0), left), a2 = area_line(V(h, 0.0), V(d, o2), left);
        smootharea(d, &a1, &a2);
        return V(a1.x + a2.x, a1.y + a2.y);
    case 4: return left <= right ? area_line(V(0.0, o1), V(h, 0.0), left) : V(0, 0);
    case 6:
        if (fabs(offset) > 0.0) {
            a1 = area_line(V(0.0, o1), V(d, o2), left);
            a2 = area_line(V(0.0, o1), V(h, 0.0), left);
            a2 = add(a2, area_line(V(h, 0.0), V(d, o2), left));
            return half_sum(a1, a2);
        }
        return area_line(V(0.0, o1), V(d, o2), left);
    case 7: return area_line(V(0.0, o1), V(d, o2), left);
    case 8: return left >= right ? area_line(V(h, 0.0), V(d, o1), left) : V(0, 0);
    case 9:
        if (fabs(offset) > 0.0) {
            a1 = area_line(V(0.0, o2), V(d, o1), left);
            a2 = area_line(V(0.0, o2), V(h, 0.0), left);
            a2 = add(a2, area_line(V(h, 0.0), V(d, o1), left));
            return half_sum(a1, a2);
        }
        return area_line(V(0.0, o2), V(d, o1), left);
    case 11: return area_line(V(0.0, o2), V(d, o1), left);
    case 12:
        a1 = area_line(V(0.0, o1), V(h, 0.0), left), a2 = area_line(V(h, 0.0), V(d, o1), left);
        smootharea(d, &a1, &a2);
        return V(a1.x + a2.x, a1.y + a2.y);
    case 13: return area_line(V(0.0, o2), V(d, o1), left);
    case 14: return area_line(V(0.0, o1), V(d, o2), left);
    default: return V(0.0, 0.0);                     /* 0, 5, 10, 15 */
    }
}

/* Brute-force area under p1->p2 for the pixel at p (SAMPLES_DIAG^2 samples). */
static double area1(v2 p1, v2 p2, v2 p) {
    int same = p1.x == p2.x && p1.y == p2.y;
    double xm = (p1.x + p2.x) / 2.0, ym = (p1.y + p2.y) / 2.0;
    double a = p2.y - p1.y, b = p1.x - p2.x, n = 0.0;
    for (int x = 0; x < SAMPLES_DIAG; x++)
        for (int y = 0; y < SAMPLES_DIAG; y++) {
            double ox = x / (double)(SAMPLES_DIAG - 1), oy = y / (double)(SAMPLES_DIAG - 1);
            double px = p.x + ox, py = p.y + oy;
            n += same ? 1.0 : (a * (px - xm) + b * (py - ym) > 0);
        }
    return n / (SAMPLES_DIAG * SAMPLES_DIAG);
}
static v2 area_diag_line(int pattern, v2 p1, v2 p2, int left, const double offset[2]) {
    if (k_edges_diag[pattern][0] > 0) p1 = add(p1, V(offset[0], offset[1]));
    if (k_edges_diag[pattern][1] > 0) p2 = add(p2, V(offset[0], offset[1]));
    double a1 = area1(p1, p2, add(V(1.0, 0.0), V(left, left)));
    double a2 = area1(p1, p2, add(V(1.0, 1.0), V(left, left)));
    return V(1.0 - a1, a2);
}
static v2 areadiag(int pattern, int left, int right, const double offset[2]) {
    double d = left + right + 1;
    v2 dd = V(d, d);
#define A(ax, ay, bx, by) area_diag_line(pattern, V(ax, ay), add(V(bx, by), dd), left, offset)
    switch (pattern) {
    case 0: return half_sum(A(1.0, 1.0, 1.0, 1.0), A(1.0, 0.0, 1.0, 0.0));
    case 1: return half_sum(A(1.0, 0.0, 0.0, 0.0), A(1.0, 0.0, 1.0, 0.0));
    case 2: return half_sum(A(0.0, 0.0, 1.0, 0.0), A(1.0, 0.0, 1.0, 0.0));
    case 3: return A(1.0, 0.0, 1.0, 0.0);
    case 4: return half_sum(A(1.0, 1.0, 0.0, 0.0), A(1.0, 1.0, 1.0, 0.0));
    case 5: return half_sum(A(1.0, 1.0, 0.0, 0.0), A(1.0, 0.0, 1.0, 0.0));
    case 6: return A(1.0, 1.0, 1.0, 0.0);
    case 7: return half_sum(A(1.0, 1.0, 1.0, 0.0), A(1.0, 0.0, 1.0, 0.0));
    case 8: return half_sum(A(0.0, 0.0, 1.0, 1.0), A(1.0, 0.0, 1.0, 1.0));
    case 9: return A(1.0, 0.0, 1.0, 1.0);
    case 10: return half_sum(A(0.0, 0.0, 1.0, 1.0), A(1.0, 0.0, 1.0, 0.0));
    case 11: return half_sum(A(1.0, 0.0, 1.0, 1.0), A(1.0, 0.0, 1.0, 0.0));
    case 12: return A(1.0, 1.0, 1.0, 1.0);
    case 13: return half_sum(A(1.0, 1.0, 1.0, 1.0), A(1.0, 0.0, 1.0, 1.0));
    case 14: return half_sum(A(1.0, 1.0, 1.0, 1.0), A(1.0, 1.0, 1.0, 0.0));
    default: return half_sum(A(1.0, 1.0, 1.0, 1.0), A(1.0, 0.0, 1.0, 0.0));   /* 15 */
    }
#undef A
}
static uint8_t byte_of(double a) { return (uint8_t)(int)(255.0 * a); }   /* the script's int(255.0 * a) */

void gta2_smaa_area_tex(uint8_t out[GTA2_SMAA_AREA_W * GTA2_SMAA_AREA_H * 2], int all_offsets) {
    memset(out, 0, (size_t)GTA2_SMAA_AREA_W * GTA2_SMAA_AREA_H * 2);
    int n_ortho = all_offsets ? 7 : 1, n_diag = all_offsets ? 5 : 1;
    for (int yi = 0; yi < n_ortho; yi++)                 /* distances compressed quadratically */
        for (int pattern = 0; pattern < 16; pattern++)
            for (int left = 0; left < SIZE_ORTHO; left++)
                for (int right = 0; right < SIZE_ORTHO; right++) {
                    v2 a = areaortho(pattern, left * left, right * right, k_ortho_offsets[yi]);
                    int x = left + SIZE_ORTHO * k_edges_ortho[pattern][0];
                    int y = 5 * SIZE_ORTHO * yi + right + SIZE_ORTHO * k_edges_ortho[pattern][1];
                    out[2 * (y * GTA2_SMAA_AREA_W + x)] = byte_of(a.x);
                    out[2 * (y * GTA2_SMAA_AREA_W + x) + 1] = byte_of(a.y);
                }
    for (int yi = 0; yi < n_diag; yi++)
        for (int pattern = 0; pattern < 16; pattern++)
            for (int left = 0; left < SIZE_DIAG; left++)
                for (int right = 0; right < SIZE_DIAG; right++) {
                    v2 a = areadiag(pattern, left, right, k_diag_offsets[yi]);
                    int x = 5 * SIZE_ORTHO + left + SIZE_DIAG * k_edges_diag[pattern][0];
                    int y = 4 * SIZE_DIAG * yi + right + SIZE_DIAG * k_edges_diag[pattern][1];
                    out[2 * (y * GTA2_SMAA_AREA_W + x)] = byte_of(a.x);
                    out[2 * (y * GTA2_SMAA_AREA_W + x) + 1] = byte_of(a.y);
                }
}

/* ---- SearchTex.py -------------------------------------------------------- */

static double lerp(double v0, double v1, double p) { return v0 + (v1 - v0) * p; }
static double bilinear(const int e[4]) {
    double a = lerp(e[0], e[1], 1.0 - 0.25), b = lerp(e[2], e[3], 1.0 - 0.25);
    return lerp(a, b, 1.0 - 0.125);
}
/* The edges whose bilinear fetch is v (the script's dict), or 0. */
static int edges_of(double v, int e[4]) {
    for (int m = 0; m < 16; m++) {
        int t[4] = { (m >> 3) & 1, (m >> 2) & 1, (m >> 1) & 1, m & 1 };
        if (bilinear(t) == v) { memcpy(e, t, sizeof t); return 1; }
    }
    return 0;
}
static int delta_left(const int left[4], const int top[4]) {
    int d = 0;
    if (top[3] == 1) d += 1;
    if (d == 1 && top[2] == 1 && left[1] != 1 && left[3] != 1) d += 1;
    return d;
}
static int delta_right(const int left[4], const int top[4]) {
    int d = 0;
    if (top[3] == 1 && left[1] != 1 && left[3] != 1) d += 1;
    if (d == 1 && top[2] == 1 && left[0] != 1 && left[2] != 1) d += 1;
    return d;
}
void gta2_smaa_search_tex(uint8_t out[GTA2_SMAA_SEARCH_W * GTA2_SMAA_SEARCH_H]) {
    static uint8_t img[33][66];
    memset(img, 0, sizeof img);
    for (int x = 0; x < 33; x++)
        for (int y = 0; y < 33; y++) {
            int l[4], t[4];
            if (!edges_of(0.03125 * x, l) || !edges_of(0.03125 * y, t)) continue;
            img[y][x] = (uint8_t)(127 * delta_left(l, t));
            img[y][33 + x] = (uint8_t)(127 * delta_right(l, t));
        }
    /* Cropped to (0, 17)..(64, 33), then flipped top to bottom. */
    for (int r = 0; r < GTA2_SMAA_SEARCH_H; r++)
        for (int x = 0; x < GTA2_SMAA_SEARCH_W; x++) out[r * GTA2_SMAA_SEARCH_W + x] = img[32 - r][x];
}
