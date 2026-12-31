/* gta2_cube.c - a .cube 3D LUT read from text, for the presenters of both
 * games (gta2_present_hle.m, gta1_present.m). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_cube.h"

int gta2_cube_read(const char *path, float **rgb_out, int *n_out, const char **why_out) {
    *rgb_out = NULL, *n_out = 0, *why_out = NULL;
    FILE *f = fopen(path, "r");
    if (!f) { *why_out = "cannot open"; return -1; }
    char line[512];
    int n = 0, count = 0;
    float *rgb = NULL, lo[3] = { 0, 0, 0 }, hi[3] = { 1, 1, 1 };
    const char *why = NULL;
    while (!why && fgets(line, sizeof line, f)) {
        char *t = line;
        while (*t == ' ' || *t == '\t') t++;
        if (*t == '#' || *t == '\n' || *t == '\r' || !*t) continue;
        if (!strncmp(t, "TITLE", 5)) continue;
        if (!strncmp(t, "LUT_1D_SIZE", 11)) { why = "a 1D LUT (3D expected)"; break; }
        if (!strncmp(t, "LUT_3D_SIZE", 11)) {
            n = atoi(t + 11);
            if (n < 2 || n > 64 || rgb) { why = "LUT_3D_SIZE must be 2..64, once"; break; }
            rgb = malloc(sizeof *rgb * 3 * (size_t)n * n * n);
            if (!rgb) why = "no memory";
            continue;
        }
        if (!strncmp(t, "DOMAIN_MIN", 10)) { if (sscanf(t + 10, "%f %f %f", &lo[0], &lo[1], &lo[2]) != 3) why = "DOMAIN_MIN"; continue; }
        if (!strncmp(t, "DOMAIN_MAX", 10)) { if (sscanf(t + 10, "%f %f %f", &hi[0], &hi[1], &hi[2]) != 3) why = "DOMAIN_MAX"; continue; }
        float r, g, b;
        if (sscanf(t, "%f %f %f", &r, &g, &b) != 3) { why = "a line that is neither a keyword nor r g b"; break; }
        if (!rgb) { why = "data before LUT_3D_SIZE"; break; }
        if (count >= n * n * n) { why = "more data lines than LUT_3D_SIZE^3"; break; }
        rgb[3 * count] = r, rgb[3 * count + 1] = g, rgb[3 * count + 2] = b, count++;
    }
    fclose(f);
    for (int i = 0; !why && i < 3; i++) if (lo[i] != 0 || hi[i] != 1) why = "a domain other than 0..1";
    if (!why && (!rgb || count != n * n * n)) why = "fewer data lines than LUT_3D_SIZE^3";
    if (why) { free(rgb); *why_out = why; return -1; }
    *rgb_out = rgb, *n_out = n;
    return 0;
}
