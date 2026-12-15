// Pixel comparison of two screenshots, for checking the GPU renderer against the software renderer
// (task 04.3). Both images must have the same size.
//
//   build/compare [-g COLSxROWS] a.png b.png [diff.png]
//
// -g compares one pixel per cell of a COLS x ROWS grid over the image: for a window that shows
// DOOM's 320x200 enlarged (-g 320x200), so a renderer drawing at window resolution is sampled
// where the software renderer sampled its pixels.
// Every pixel of a falls in one of four classes:
//   exact    b has the same colour at the same place
//   shifted  b has the same colour within one pixel (an edge that lands one pixel further)
//   close    b has a colour within the tolerance within one pixel (one light level apart)
//   differs  none of these
// diff.png shows a dimmed grey copy of a with "close" pixels in yellow and "differs" in red.
// The exit status is 0; the numbers are for people (and scripts) to judge.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#pragma GCC diagnostic pop

#include "stb_image_write.h"

// Sum of absolute channel differences that still counts as "close": neighbouring COLORMAP levels
// of the same palette colour are typically 10–30 apart in total.
#define CLOSE_TOLERANCE 48

static int dist(const unsigned char *p, const unsigned char *q)
{
    return abs(p[0] - q[0]) + abs(p[1] - q[1]) + abs(p[2] - q[2]);
}

// One pixel per cell of a gw x gh grid, in place (the cells only move forward): at the left edge
// and the vertical centre of the cell, where the software renderer samples (xtoviewangle is the
// left edge of a column, yslope the centre of a row).
static void sample_grid(unsigned char *img, int w, int h, int gw, int gh)
{
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            int sx = x * w / gw, sy = (2 * y + 1) * h / (2 * gh);
            memmove(img + ((size_t)y * gw + x) * 3, img + ((size_t)sy * w + sx) * 3, 3);
        }
}

int main(int argc, char **argv)
{
    int gw = 0, gh = 0;
    if (argc > 2 && strcmp(argv[1], "-g") == 0) {
        if (sscanf(argv[2], "%dx%d", &gw, &gh) != 2 || gw < 1 || gh < 1) {
            fprintf(stderr, "-g wants COLSxROWS, e.g. 320x200\n");
            return 2;
        }
        argv += 2;
        argc -= 2;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: %s [-g COLSxROWS] a.png b.png [diff.png]\n", argv[0]);
        return 2;
    }
    int w, h, wb, hb, n;
    unsigned char *a = stbi_load(argv[1], &w, &h, &n, 3);
    unsigned char *b = stbi_load(argv[2], &wb, &hb, &n, 3);
    if (!a || !b) {
        fprintf(stderr, "cannot read %s\n", a ? argv[2] : argv[1]);
        return 2;
    }
    if (w != wb || h != hb) {
        fprintf(stderr, "sizes differ: %dx%d and %dx%d\n", w, h, wb, hb);
        return 2;
    }
    int full_w = w, full_h = h;
    if (gw) {
        if (gw > w || gh > h) {
            fprintf(stderr, "grid %dx%d is finer than the image\n", gw, gh);
            return 2;
        }
        sample_grid(a, w, h, gw, gh);
        sample_grid(b, w, h, gw, gh);
        w = gw;
        h = gh;
    }

    unsigned char *out = malloc((size_t)w * h * 3);
    long exact = 0, shifted = 0, close = 0, differs = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const unsigned char *p = a + ((size_t)y * w + x) * 3;
            unsigned char *o = out + ((size_t)y * w + x) * 3;
            int best = 1 << 30;
            if (dist(p, b + ((size_t)y * w + x) * 3) == 0) {
                best = -1;
            } else {
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        int yy = y + dy, xx = x + dx;
                        if (yy < 0 || yy >= h || xx < 0 || xx >= w)
                            continue;
                        int d = dist(p, b + ((size_t)yy * w + xx) * 3);
                        if (d < best)
                            best = d;
                    }
                }
            }
            int grey = (p[0] + p[1] + p[2]) / 9;
            o[0] = o[1] = o[2] = (unsigned char)grey;
            if (best < 0) {
                exact++;
            } else if (best == 0) {
                shifted++;
            } else if (best <= CLOSE_TOLERANCE) {
                close++;
                o[0] = 255; o[1] = 220; o[2] = 0;
            } else {
                differs++;
                o[0] = 255; o[1] = 0; o[2] = 0;
            }
        }
    }

    double total = (double)w * h / 100.0;
    printf("exact %5.1f%%  shifted %5.1f%%  close %5.1f%%  differs %5.1f%%\n",
           exact / total, shifted / total, close / total, differs / total);
    if (gw) { // the diff at the size of the input again, for viewing side by side
        unsigned char *big = malloc((size_t)full_w * full_h * 3);
        for (int y = 0; y < full_h; y++)
            for (int x = 0; x < full_w; x++) {
                int sx = x * gw / full_w, sy = y * gh / full_h;
                memcpy(big + ((size_t)y * full_w + x) * 3, out + ((size_t)sy * w + sx) * 3, 3);
            }
        free(out);
        out = big;
        w = full_w;
        h = full_h;
    }
    if (argc > 3 && !stbi_write_png(argv[3], w, h, 3, out, w * 3)) {
        fprintf(stderr, "cannot write %s\n", argv[3]);
        return 2;
    }
    return 0;
}
