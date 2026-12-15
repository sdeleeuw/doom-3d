// GPU renderer (task 05.4): depth sprites; see depth_sprites.h.
//
// Each relief is a grid mesh over the sprite's opaque pixels, two triangles per pixel, built once
// from the depth image; a corner's depth is the mean of the opaque pixels around it, so the surface
// is continuous and a step (an arm in front of the body) becomes a steep slope coloured by the edge
// pixel. All reliefs share one vertex and one index buffer. Vertices are in image space (column,
// row, depth): the vertex shader places them like the billboard and moves them toward the eye
// point, and the fragment shader is the billboards' one (sprites.c), so lighting, full bright,
// the fixed colormaps and fuzz are the same.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// DOOM's headers first: doomtype.h's enum {false, true} must come before <stdbool.h>.
#include "doomstat.h"
#include "gl/depth_sprites.h"
#include "gl/sprites.h"
#include "gl/textures.h"
#include "m_argv.h"
#include "m_swap.h"
#include "p_local.h"
#include "platform/platform.h"
#include "r_local.h"
#include "w_wad.h"
#include "xr/gl_util.h"
#include "z_zone.h"

#include <SDL3/SDL.h>

#include "stb_image.h"

#define DEPTH_SCALE 2.0f // grey levels per map unit (tools/depth_sprites.py)

typedef struct {
    float u, v, depth; // image column and row of a pixel corner; map units toward the viewer
} relief_vertex_t;

typedef struct {
    unsigned first, count; // in the index buffer
    float near;            // the largest |depth|
    float height;          // of the image
} relief_t;

typedef struct {
    float x, y, top, right_x, right_y;
    short relief, lump, flip, light, flags;
} relief_thing_t;

static boolean loaded;
static short *lump_relief; // per sprite lump
static relief_t *reliefs;
static int num_reliefs;
static relief_vertex_t *vertices; // until uploaded
static unsigned *indices;
static size_t num_vertices, vertices_alloc, num_indices, indices_alloc, reliefs_alloc;
static boolean uploaded;

static relief_thing_t *things;
static size_t num_things, things_alloc;
static int drawn, drawn_triangles, max_drawn, max_triangles, sight_checks, sight_hidden; // stats

static GLuint program, vao, vbo, ibo;
static GLint u_mvp, u_place, u_axes, u_span, u_info, u_brightness, u_eye, u_light_dir, u_extralight, u_fixedmap,
    u_frame;

// The outputs the billboards' fragment shader expects (sprites.c).
static const char *vertex_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(location = 0) in vec3 a_pos; // column, row, depth toward the viewer\n"
    "uniform mat4 mvp;\n"
    "uniform vec3 place;  // the thing's x, y; z of the image's top edge\n"
    "uniform vec4 axes;   // the image's right-hand direction, the direction toward the eye point\n"
    "uniform vec3 span;   // left offset, width, flipped (1) or not (0)\n"
    "uniform ivec3 info;  // texture id, light level 0..15, flags\n"
    "uniform int extralight;\n"
    "out vec2 uv;\n"
    "out vec2 world;\n"
    "flat out int tex;\n"
    "flat out int lightnum;\n"
    "flat out int flags;\n"
    "void main() {\n"
    "    // A flipped image keeps its offset: column u is drawn at width - u (R_ProjectSprite).\n"
    "    float s = span.z > 0.5 ? span.y - a_pos.x : a_pos.x;\n"
    "    vec2 xy = place.xy + axes.xy * (s - span.x) + axes.zw * a_pos.z;\n"
    "    float z = place.z - a_pos.y;\n"
    "    uv = a_pos.xy;\n"
    "    world = xy;\n"
    "    tex = info.x;\n"
    "    lightnum = clamp(info.y + extralight, 0, 15);\n"
    "    flags = info.z;\n"
    "    gl_Position = mvp * vec4(xy.x, z, -xy.y, 1.0);\n"
    "}\n";

static void *grow(void *p, size_t *alloc, size_t need, size_t size)
{
    if (need <= *alloc)
        return p;
    while (*alloc < need)
        *alloc = *alloc ? *alloc * 2 : 4096;
    p = realloc(p, *alloc * size);
    if (!p)
        abort();
    return p;
}

// Where the depth images are: -depthdir <dir>, else cache/depth_sprites in the working directory
// or next to the build directory. NULL if none has an index.json.
static const char *depth_dir(void)
{
    static char dir[1100];
    int p = M_CheckParm("-depthdir");
    if (p && p < myargc - 1)
        return myargv[p + 1];
    const char *base = SDL_GetBasePath();
    char candidates[2][512];
    snprintf(candidates[0], sizeof candidates[0], "cache/depth_sprites");
    snprintf(candidates[1], sizeof candidates[1], "%s../cache/depth_sprites", base ? base : "");
    for (int i = 0; i < (base ? 2 : 1); i++) {
        char path[1100];
        snprintf(path, sizeof path, "%s/index.json", candidates[i]);
        FILE *f = fopen(path, "rb");
        if (f) {
            fclose(f);
            snprintf(dir, sizeof dir, "%s", candidates[i]);
            return dir;
        }
    }
    return NULL;
}

// Builds the relief of sprite lump `lump` from its depth image; its index, or -1.
static int load_relief(const char *path, int lump)
{
    int w, h, n;
    unsigned char *img = stbi_load(path, &w, &h, &n, 2); // grey (depth), alpha (mask)
    if (!img)
        return -1;
    const patch_t *patch = W_CacheLumpNum(firstspritelump + lump, PU_CACHE);
    if (w != SHORT(patch->width) || h != SHORT(patch->height)) {
        fprintf(stderr, "depth sprites: %s is %dx%d, the sprite %dx%d\n", path, w, h, SHORT(patch->width),
                SHORT(patch->height));
        stbi_image_free(img);
        return -1;
    }
    // Corner (c, r), 0 <= c <= w, 0 <= r <= h: its vertex, made when an opaque pixel uses it.
    int *corner = malloc((size_t)(w + 1) * (size_t)(h + 1) * sizeof *corner);
    if (!corner)
        abort();
    for (int i = 0; i < (w + 1) * (h + 1); i++)
        corner[i] = -1;
    size_t first = num_indices;
    float near = 0;
#define OPAQUE(c, r) ((c) >= 0 && (c) < w && (r) >= 0 && (r) < h && img[((r) * w + (c)) * 2 + 1] >= 128)
#define DEPTH(c, r) (((float)img[((r) * w + (c)) * 2] - 128.0f) / DEPTH_SCALE)
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++) {
            if (!OPAQUE(c, r))
                continue;
            near = fmaxf(near, fabsf(DEPTH(c, r)));
            int k[4];
            static const int dc[4] = {0, 1, 1, 0}, dr[4] = {0, 0, 1, 1};
            for (int j = 0; j < 4; j++) {
                int cc = c + dc[j], rr = r + dr[j];
                int *slot = &corner[rr * (w + 1) + cc];
                if (*slot < 0) {
                    float sum = 0;
                    int count = 0;
                    for (int y = rr - 1; y <= rr; y++)
                        for (int x = cc - 1; x <= cc; x++)
                            if (OPAQUE(x, y)) {
                                sum += DEPTH(x, y);
                                count++;
                            }
                    vertices = grow(vertices, &vertices_alloc, num_vertices + 1, sizeof *vertices);
                    vertices[num_vertices] = (relief_vertex_t){(float)cc, (float)rr, sum / (float)count};
                    *slot = (int)num_vertices++;
                }
                k[j] = *slot;
            }
            indices = grow(indices, &indices_alloc, num_indices + 6, sizeof *indices);
            unsigned *q = &indices[num_indices];
            q[0] = (unsigned)k[0], q[1] = (unsigned)k[1], q[2] = (unsigned)k[2];
            q[3] = (unsigned)k[0], q[4] = (unsigned)k[2], q[5] = (unsigned)k[3];
            num_indices += 6;
        }
#undef OPAQUE
#undef DEPTH
    free(corner);
    stbi_image_free(img);
    reliefs = grow(reliefs, &reliefs_alloc, (size_t)num_reliefs + 1, sizeof *reliefs);
    reliefs[num_reliefs] = (relief_t){(unsigned)first, (unsigned)(num_indices - first), near, (float)h};
    return num_reliefs++;
}

static void load_all(void)
{
    loaded = true;
    lump_relief = malloc((size_t)numspritelumps * sizeof *lump_relief);
    if (!lump_relief)
        abort();
    for (int i = 0; i < numspritelumps; i++)
        lump_relief[i] = -1;
    const char *dir = depth_dir();
    if (!dir) {
        fprintf(stderr, "depth sprites: no cache/depth_sprites (see AGENTS.md, tools/depth_sprites.py): flat only\n");
        return;
    }
    Uint64 start = SDL_GetTicks();
    for (int i = 0; i < numspritelumps; i++) {
        char name[9] = {0}, path[1200];
        memcpy(name, lumpinfo[firstspritelump + i].name, 8);
        snprintf(path, sizeof path, "%s/%s.png", dir, name);
        FILE *f = fopen(path, "rb");
        if (!f)
            continue;
        fclose(f);
        lump_relief[i] = (short)load_relief(path, i);
        if (lump_relief[i] < 0)
            fprintf(stderr, "depth sprites: can't use %s\n", path);
    }
    fprintf(stderr, "depth sprites: %d from %s, %zu triangles, %u ms\n", num_reliefs, dir, num_indices / 3,
            (unsigned)(SDL_GetTicks() - start));
}

int GL_DepthSpriteFor(int lump)
{
    if (!I_DepthSprites())
        return -1;
    if (!loaded)
        load_all();
    return lump >= 0 && lump < numspritelumps ? lump_relief[lump] : -1;
}

void GL_DepthSpriteStats(int *drawn_out, int *triangles, int *hidden_percent)
{
    *drawn_out = max_drawn;
    *triangles = max_triangles;
    *hidden_percent = sight_checks ? sight_hidden * 100 / sight_checks : 0;
    max_drawn = max_triangles = sight_checks = sight_hidden = 0;
}

void GL_ClearDepthSprites(void)
{
    num_things = 0;
}

static float to_f(fixed_t f)
{
    return (float)f / FRACUNIT;
}

// Whether anything of a relief at (x, y), from z bottom to top and half_width to either side,
// could be seen from the viewer's eye point: a line of sight (as monsters check theirs) to its
// middle or to either side, across the line of view. Near ones always count: the eye may be a
// little off the player's position.
static boolean visible(const player_t *viewer, float x, float y, float bottom, float top, float half_width)
{
    fixed_t vx = viewer->mo->x, vy = viewer->mo->y, vz = viewer->viewz;
    float dx = x - to_f(vx), dy = y - to_f(vy);
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < half_width + 64.0f)
        return true;
    fixed_t tx = (fixed_t)(x * FRACUNIT), ty = (fixed_t)(y * FRACUNIT);
    fixed_t b = (fixed_t)(bottom * FRACUNIT), t = (fixed_t)(top * FRACUNIT);
    fixed_t sx = (fixed_t)(-dy / dist * half_width * 0.8f * FRACUNIT);
    fixed_t sy = (fixed_t)(dx / dist * half_width * 0.8f * FRACUNIT);
    sight_checks++;
    if (P_CheckSightPoint(vx, vy, vz, tx, ty, b, t) || P_CheckSightPoint(vx, vy, vz, tx + sx, ty + sy, b, t) ||
        P_CheckSightPoint(vx, vy, vz, tx - sx, ty - sy, b, t))
        return true;
    sight_hidden++;
    return false;
}

void GL_AddDepthSprite(int relief, int lump, boolean flip, float x, float y, float top, float right_x,
                       float right_y, int light, int flags, const player_t *viewer)
{
    float width = to_f(spritewidth[lump]);
    if (!visible(viewer, x, y, top - reliefs[relief].height, top, fmaxf(width, reliefs[relief].near)))
        return;
    things = grow(things, &things_alloc, num_things + 1, sizeof *things);
    things[num_things++] = (relief_thing_t){x, y, top, right_x, right_y, (short)relief, (short)lump, (short)flip,
                                            (short)light, (short)flags};
}

static void init(void)
{
    program = gl_program(vertex_src, GL_SpriteFragmentShader());
    u_mvp = glGetUniformLocation(program, "mvp");
    u_place = glGetUniformLocation(program, "place");
    u_axes = glGetUniformLocation(program, "axes");
    u_span = glGetUniformLocation(program, "span");
    u_info = glGetUniformLocation(program, "info");
    u_brightness = glGetUniformLocation(program, "brightness");
    u_eye = glGetUniformLocation(program, "eye");
    u_light_dir = glGetUniformLocation(program, "light_dir");
    u_extralight = glGetUniformLocation(program, "extralight");
    u_fixedmap = glGetUniformLocation(program, "fixedmap");
    u_frame = glGetUniformLocation(program, "frame");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "atlas"), GL_UNIT_ATLAS);
    glUniform1i(glGetUniformLocation(program, "rects"), GL_UNIT_RECTS);
    glUniform1i(glGetUniformLocation(program, "colormap"), GL_UNIT_COLORMAP);
    glUniform1i(glGetUniformLocation(program, "palette"), GL_UNIT_PALETTE);
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ibo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(relief_vertex_t), (void *)0);
    glBindVertexArray(0);
}

static void upload(void)
{
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(num_vertices * sizeof *vertices), vertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo); // part of the VAO, bound by the caller
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(num_indices * sizeof *indices), indices, GL_STATIC_DRAW);
    free(vertices);
    free(indices);
    vertices = NULL;
    indices = NULL;
    uploaded = true;
}

// The view frustum's side and near planes from the mvp (Gribb & Hartmann), normalized so that
// plane . (x, y, z, 1) is a distance in the mvp's input units (map units).
static void frustum(const mat4 *mvp, float planes[5][4])
{
    const float *m = mvp->m;
    for (int i = 0; i < 5; i++) {
        int row = i / 2;
        float sign = (i & 1) ? -1.0f : 1.0f;
        float len = 0;
        for (int c = 0; c < 4; c++) {
            planes[i][c] = m[c * 4 + 3] + sign * m[c * 4 + row];
            if (c < 3)
                len += planes[i][c] * planes[i][c];
        }
        len = sqrtf(len);
        for (int c = 0; c < 4; c++)
            planes[i][c] /= len > 0 ? len : 1;
    }
}

void GL_DrawDepthSprites(const mat4 *mvp, float brightness, float eye_x, float eye_y, float dir_x, float dir_y,
                         int extralight, int fixedmap, unsigned frame, boolean fuzz)
{
    if (!fuzz)
        drawn = drawn_triangles = 0; // the opaque ones come first for each eye
    size_t count = 0;
    for (size_t i = 0; i < num_things; i++)
        count += ((things[i].flags & GL_THING_SHADOW) != 0) == fuzz;
    if (!count)
        return;
    if (!program)
        init();
    glBindVertexArray(vao);
    if (!uploaded)
        upload();
    glUseProgram(program);
    glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp->m);
    glUniform1f(u_brightness, brightness);
    glUniform2f(u_eye, eye_x, eye_y);
    glUniform2f(u_light_dir, dir_x, dir_y);
    glUniform1i(u_extralight, extralight);
    glUniform1i(u_fixedmap, fixedmap);
    glUniform1i(u_frame, (int)(frame & 0x7fffffff));
    float planes[5][4];
    frustum(mvp, planes);
    glDisable(GL_CULL_FACE); // flipped images turn the triangles over

    // Fuzz: first the depth alone, so only the nearest surface darkens the background (once), then
    // the colour where the depth matches.
    for (int pass = fuzz ? 0 : 1; pass < 2; pass++) {
        if (fuzz && pass == 0) {
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        } else if (fuzz) {
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthMask(GL_FALSE);
            glDepthFunc(GL_LEQUAL);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ZERO, GL_SRC_COLOR);
        }
        for (size_t i = 0; i < num_things; i++) {
            const relief_thing_t *t = &things[i];
            if (((t->flags & GL_THING_SHADOW) != 0) != fuzz)
                continue;
            const relief_t *r = &reliefs[t->relief];
            float width = to_f(spritewidth[t->lump]), left = to_f(spriteoffset[t->lump]);
            // Bounding sphere about the thing, in GL axes (x, z, -y).
            float radius = hypotf(fmaxf(left, width - left), r->height / 2) + r->near;
            float p[3] = {t->x, t->top - r->height / 2, -t->y};
            boolean in = true;
            for (int k = 0; k < 5 && in; k++)
                in = planes[k][0] * p[0] + planes[k][1] * p[1] + planes[k][2] * p[2] + planes[k][3] >= -radius;
            if (!in)
                continue;
            float toward_x = t->right_y, toward_y = -t->right_x; // right turned a quarter clockwise (from above)
            glUniform3f(u_place, t->x, t->y, t->top);
            glUniform4f(u_axes, t->right_x, t->right_y, toward_x, toward_y);
            glUniform3f(u_span, left, width, t->flip ? 1.0f : 0.0f);
            glUniform3i(u_info, GL_SPRITE_ID(t->lump), t->light, t->flags);
            glDrawElements(GL_TRIANGLES, (GLsizei)r->count, GL_UNSIGNED_INT, (void *)((size_t)r->first * sizeof(unsigned)));
            if (pass == 1) {
                drawn++;
                drawn_triangles += (int)r->count / 3;
            }
        }
    }
    if (fuzz) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
    }
    glEnable(GL_CULL_FACE);
    if (drawn_triangles > max_triangles) {
        max_triangles = drawn_triangles;
        max_drawn = drawn;
    }
    glBindVertexArray(0);
}
