// GPU renderer (task 04.3): texture atlas and COLORMAP; see textures.h.

#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "gl/textures.h"
#include "i_system.h"
#include "m_swap.h"
#include "r_data.h"
#include "r_local.h"
#include "w_wad.h"
#include "z_zone.h"

#define RECTS_W 1024 // rectangle table: one texel per id, rows of RECTS_W

static GLuint atlas_tex, rects_tex, colormap_tex;

typedef struct {
    int id, w, h;
} item_t;

// A patch (column format with posts) into index/coverage, w pixels per row.
static void compose_patch(const patch_t *patch, unsigned char *index, unsigned char *coverage)
{
    int w = SHORT(patch->width), h = SHORT(patch->height);
    memset(index, 0, (size_t)w * h);
    memset(coverage, 0, (size_t)w * h);
    for (int x = 0; x < w; x++) {
        const column_t *col = (const column_t *)((const byte *)patch + LONG(patch->columnofs[x]));
        while (col->topdelta != 0xff) {
            const byte *src = (const byte *)col + 3;
            for (int y = 0; y < col->length; y++) {
                int ty = col->topdelta + y;
                if (ty < h) {
                    index[ty * w + x] = src[y];
                    coverage[ty * w + x] = 255;
                }
            }
            col = (const column_t *)((const byte *)col + col->length + 4);
        }
    }
}

static int by_height(const void *a, const void *b)
{
    const item_t *x = a, *y = b;
    return y->h != x->h ? y->h - x->h : x->id - y->id;
}

static void build(void)
{
    int count = numtextures + numflats + numspritelumps;
    item_t *items = malloc((size_t)count * sizeof *items);
    short *rects = calloc((size_t)((count + RECTS_W - 1) / RECTS_W) * RECTS_W, 4 * sizeof *rects);
    if (!items || !rects)
        abort();
    for (int i = 0; i < numtextures; i++) {
        items[i].id = i;
        R_TextureSize(i, &items[i].w, &items[i].h);
    }
    for (int i = 0; i < numflats; i++)
        items[numtextures + i] = (item_t){GL_FLAT_ID(i), 64, 64};
    for (int i = 0; i < numspritelumps; i++) {
        const patch_t *patch = W_CacheLumpNum(firstspritelump + i, PU_CACHE);
        items[numtextures + numflats + i] = (item_t){GL_SPRITE_ID(i), SHORT(patch->width), SHORT(patch->height)};
    }
    qsort(items, (size_t)count, sizeof *items, by_height);

    // Shelf packing: rows as high as their first (highest) item.
    GLint max_size;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    int atlas_w = max_size < 4096 ? max_size : 4096;
    int x = 0, y = 0, shelf_h = 0;
    for (int i = 0; i < count; i++) {
        if (x + items[i].w > atlas_w) {
            x = 0;
            y += shelf_h;
            shelf_h = 0;
        }
        if (!shelf_h)
            shelf_h = items[i].h;
        short *r = &rects[items[i].id * 4];
        r[0] = (short)x;
        r[1] = (short)y;
        r[2] = (short)items[i].w;
        r[3] = (short)items[i].h;
        x += items[i].w;
    }
    int atlas_h = y + shelf_h;
    if (atlas_h > max_size)
        I_Error("GL_BindTextures: textures don't fit in a %dx%d atlas", atlas_w, max_size);

    unsigned char *pixels = calloc((size_t)atlas_w * atlas_h, 2);
    unsigned char *index = malloc(1 << 20), *coverage = malloc(1 << 20);
    if (!pixels || !index || !coverage)
        abort();
    for (int id = 0; id < count; id++) {
        const short *r = &rects[id * 4];
        int w = r[2], h = r[3];
        if (id < numtextures) {
            if (w * h > 1 << 20)
                continue;
            R_ComposeTexture(id, index, coverage);
        } else if (id < numtextures + numflats) {
            memcpy(index, W_CacheLumpNum(firstflat + id - numtextures, PU_CACHE), 64 * 64);
            memset(coverage, 255, 64 * 64);
        } else {
            if (w * h > 1 << 20)
                continue;
            compose_patch(W_CacheLumpNum(firstspritelump + id - numtextures - numflats, PU_CACHE), index, coverage);
        }
        for (int row = 0; row < h; row++)
            for (int col = 0; col < w; col++) {
                unsigned char *p = &pixels[((size_t)(r[1] + row) * atlas_w + r[0] + col) * 2];
                p[0] = index[row * w + col];
                p[1] = coverage[row * w + col];
            }
    }

    glGenTextures(1, &atlas_tex);
    glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8UI, atlas_w, atlas_h, 0, GL_RG_INTEGER, GL_UNSIGNED_BYTE, pixels);
    glGenTextures(1, &rects_tex);
    glBindTexture(GL_TEXTURE_2D, rects_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16I, RECTS_W, (count + RECTS_W - 1) / RECTS_W, 0, GL_RGBA_INTEGER, GL_SHORT,
                 rects);
    glGenTextures(1, &colormap_tex);
    glBindTexture(GL_TEXTURE_2D, colormap_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, 256, NUMCOLORMAPS + 2, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, colormaps);
    GLuint all[3] = {atlas_tex, rects_tex, colormap_tex};
    for (int i = 0; i < 3; i++) {
        glBindTexture(GL_TEXTURE_2D, all[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    free(pixels);
    free(index);
    free(coverage);
    free(items);
    free(rects);
}

void GL_BindTextures(void)
{
    if (!atlas_tex)
        build();
    glActiveTexture(GL_TEXTURE0 + GL_UNIT_ATLAS);
    glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glActiveTexture(GL_TEXTURE0 + GL_UNIT_RECTS);
    glBindTexture(GL_TEXTURE_2D, rects_tex);
    glActiveTexture(GL_TEXTURE0 + GL_UNIT_COLORMAP);
    glBindTexture(GL_TEXTURE_2D, colormap_tex);
    glActiveTexture(GL_TEXTURE0);
}
