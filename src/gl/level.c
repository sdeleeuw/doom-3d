// GPU renderer (epic 04): level geometry and the camera; see level.h.
//
// Walls (task 04.1) are built once per level from the segs. Heights are not stored in the vertices:
// doors and lifts move, so a vertex says *which* height it uses (a sector's floor or ceiling) and the
// vertex shader looks it up in a per-sector table that is copied at every capture. The texture's
// vertical reference (pegging) is stored the same way, so textures move with doors as in the
// original.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "gl/level.h"
#include "gl/sprites.h"
#include "gl/textures.h"
#include "platform/platform.h"
#include "r_local.h"
#include "xr/gl_util.h"
#include "xr/mat4.h"

// A height selector: sector * 2, + 1 for the ceiling (0 for the floor).
#define FLOOR_OF(s) ((short)((s) * 2))
#define CEILING_OF(s) ((short)((s) * 2 + 1))
#define NO_CLAMP ((short)-1)

// Vertex flags.
#define VF_DARKER 1  // fake contrast: wall along the x axis
#define VF_LIGHTER 2 // wall along the y axis
#define VF_CLAMP_MAX 4 // z = min(z, height(clamp)); otherwise max (when clamp is set)
#define VF_FLAT 8 // floor or ceiling: texture aligned to the map grid (u = x, v = -y)
#define VF_TOP 16    // wall part, for the texture from the side table: upper,
#define VF_MID 32    // middle,
#define VF_BOTTOM 48 // lower (bits 4-5)
#define VF_CEILING 64 // flat: the sector's ceiling texture (otherwise its floor's)

typedef struct {
    float x, y;      // map units
    float u;         // texture column (texture pixels = map units)
    float v_offset;  // texture row at height(v_ref) (see the vertex shader)
    short z_ref;     // height selector of this vertex
    short v_ref;     // height selector of the texture's reference row
    short clamp;     // height selector to clamp z against, or NO_CLAMP
    short flags;
    short sector;    // light (and a flat's texture) come from this sector
    short side;      // a wall's sidedef: its texture comes from the side table
    short pad[2];
} wall_vertex_t;

// Tables copied at every capture, as textures of TABLE_W texels per row:
// - sectors, two RGBA32F texels each: (floor, ceiling, light, floor texture), (ceiling texture, -, -, -);
// - sides, one RGBA16I texel each: texture ids of the upper, middle and lower part.
// Texture ids are after texturetranslation / flattranslation, so animations and switches show.
#define TABLE_W 1024

static boolean dirty = true;

// CPU side, rebuilt per level.
static wall_vertex_t *walls;
static int num_walls, walls_alloc;
static boolean walls_uploaded;

// Captured per frame.
static float *sector_data; // 8 floats per sector
static short *side_data;   // 4 shorts per side
static int sector_alloc, side_alloc, num_captured_sectors, num_captured_sides;
static int extra_light, fixed_map; // player->extralight; colormap for every pixel, or -1
static struct {
    float x, y, z;     // eye point in map units
    float angle;       // radians, the direction the head looked when captured
    float head_yaw;    // radians, the head's yaw then (tracking space)
    float units_per_m;
    boolean valid;
} cam;

// GL objects.
static GLuint program, vao, vbo, sector_tex, side_tex;
static GLint u_mvp, u_brightness, u_eye, u_extralight, u_fixedmap;

static const char *vertex_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(location = 0) in vec4 a_pos;  // x, y, u, v_offset\n"
    "layout(location = 1) in ivec4 a_ref; // z_ref, v_ref, clamp, flags\n"
    "layout(location = 2) in ivec2 a_mat; // sector, side\n"
    "uniform mat4 mvp;\n"
    "uniform int extralight;\n"
    "uniform highp sampler2D sectors;\n"
    "uniform highp isampler2D sides;\n"
    "out vec2 uv;\n"
    "out vec2 world;\n"
    "flat out int tex;\n"
    "flat out int lightnum;\n"
    "flat out int is_flat;\n"
    "vec4 sector_texel(int s, int k) { int i = s * 2 + k; return texelFetch(sectors, ivec2(i & 1023, i >> 10), 0); }\n"
    "float height(int sel) { vec4 d = sector_texel(sel >> 1, 0); return (sel & 1) == 1 ? d.g : d.r; }\n"
    "void main() {\n"
    "    int flags = a_ref.w;\n"
    "    float z = height(a_ref.x);\n"
    "    if (a_ref.z >= 0) {\n"
    "        float c = height(a_ref.z);\n"
    "        z = (flags & 4) != 0 ? min(z, c) : max(z, c);\n"
    "    }\n"
    "    vec4 sec = sector_texel(a_mat.x, 0);\n"
    "    is_flat = flags & 8;\n"
    "    // Light as in R_StoreWallRange / R_DrawPlanes: 16 levels, fake contrast on walls.\n"
    "    int l = (int(sec.b) >> 4) + extralight;\n"
    "    if (is_flat != 0) {\n"
    "        uv = vec2(a_pos.x, -a_pos.y);\n"
    "        tex = int((flags & 64) != 0 ? sector_texel(a_mat.x, 1).r : sec.a);\n"
    "    } else {\n"
    "        uv = vec2(a_pos.z, height(a_ref.y) + a_pos.w - z);\n"
    "        ivec4 sd = texelFetch(sides, ivec2(a_mat.y & 1023, a_mat.y >> 10), 0);\n"
    "        int part = (flags >> 4) & 3;\n"
    "        tex = part == 1 ? sd.r : part == 2 ? sd.g : sd.b;\n"
    "        if ((flags & 1) != 0) l -= 1;\n"
    "        if ((flags & 2) != 0) l += 1;\n"
    "    }\n"
    "    lightnum = clamp(l, 0, 15);\n"
    "    world = a_pos.xy;\n"
    "    gl_Position = mvp * vec4(a_pos.x, z, -a_pos.y, 1.0);\n"
    "}\n";

// Colour as the software renderer picks it: the texel's palette index through the COLORMAP of the
// light level, which falls off with distance (zlight for flats, scalelight for walls, computed for
// the original 320-pixel-wide view so it doesn't depend on our FOV or resolution). The distance is
// measured horizontally from the eye rather than along the view direction, so light doesn't change
// when you turn your head.
static const char *fragment_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "uniform float brightness;\n"
    "uniform vec2 eye;\n"
    "uniform int fixedmap;\n"
    "uniform highp usampler2D atlas;\n"
    "uniform highp isampler2D rects;\n"
    "uniform highp usampler2D colormap;\n"
    "uniform highp sampler2D palette;\n"
    "in vec2 uv;\n"
    "in vec2 world;\n"
    "flat in int tex;\n"
    "flat in int lightnum;\n"
    "flat in int is_flat;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    ivec4 r = texelFetch(rects, ivec2(tex & 1023, tex >> 10), 0);\n"
    "    ivec2 t = ivec2(mod(floor(uv), vec2(r.zw)));\n"
    "    uvec2 p = texelFetch(atlas, r.xy + t, 0).rg;\n"
    "    if (p.g == 0u)\n"
    "        discard;\n"
    "    int level = fixedmap;\n"
    "    if (level < 0) {\n"
    "        float dist = max(length(world - eye), 1.0);\n"
    "        int startmap = (15 - lightnum) * 4;\n"
    "        if (is_flat != 0) {\n"
    "            int j = min(int(dist) >> 4, 127);\n"
    "            level = startmap - (655360 / (j + 1) >> 12) / 2;\n"
    "        } else {\n"
    "            int j = min(int(2560.0 / dist), 47);\n"
    "            level = startmap - j / 2;\n"
    "        }\n"
    "        level = clamp(level, 0, 31);\n"
    "    }\n"
    "    uint index = texelFetch(colormap, ivec2(int(p.r), level), 0).r;\n"
    "    color = vec4(texelFetch(palette, ivec2(int(index), 0), 0).rgb * brightness, 1.0);\n"
    "}\n";

void GL_LevelChanged(void)
{
    dirty = true;
}

static void add_vertex(wall_vertex_t v)
{
    if (num_walls == walls_alloc) {
        walls_alloc = walls_alloc ? walls_alloc * 2 : 4096;
        walls = realloc(walls, (size_t)walls_alloc * sizeof *walls);
        if (!walls)
            abort();
    }
    walls[num_walls++] = v;
}

static float to_f(fixed_t f)
{
    return (float)f / FRACUNIT;
}

// One wall quad along a seg, from z = bottom to z = top (selectors, each with an optional clamp),
// facing the seg's front side: v1 left, v2 right as seen from there.
static void add_quad(const seg_t *seg, short bottom, short bottom_clamp, short top, short top_clamp,
                     short v_ref, float v_offset, short part)
{
    const side_t *side = seg->sidedef;
    float x1 = to_f(seg->v1->x), y1 = to_f(seg->v1->y), x2 = to_f(seg->v2->x), y2 = to_f(seg->v2->y);
    float u1 = to_f(side->textureoffset + seg->offset);
    float u2 = u1 + hypotf(x2 - x1, y2 - y1);
    short flags = seg->v1->y == seg->v2->y ? VF_DARKER : seg->v1->x == seg->v2->x ? VF_LIGHTER : 0;
    short sector = (short)(seg->frontsector - sectors);
    // The bottom edge never rises above the clamp (upper parts: the lower of both ceilings), the
    // top edge never drops below it (lower parts: the higher of both floors).
    wall_vertex_t b = {.v_ref = v_ref, .v_offset = v_offset, .z_ref = bottom, .clamp = bottom_clamp,
                       .flags = (short)(flags | part | VF_CLAMP_MAX), .sector = sector,
                       .side = (short)(side - sides)};
    wall_vertex_t t = {.v_ref = v_ref, .v_offset = v_offset, .z_ref = top, .clamp = top_clamp,
                       .flags = (short)(flags | part), .sector = sector, .side = (short)(side - sides)};
    wall_vertex_t b1 = b, b2 = b, t1 = t, t2 = t;
    b1.x = t1.x = x1;
    b1.y = t1.y = y1;
    b1.u = t1.u = u1;
    b2.x = t2.x = x2;
    b2.y = t2.y = y2;
    b2.u = t2.u = u2;
    add_vertex(b1);
    add_vertex(b2);
    add_vertex(t2);
    add_vertex(b1);
    add_vertex(t2);
    add_vertex(t1);
}

static float texture_height(int texture)
{
    return to_f(textureheight[texture]);
}

static void build_walls(void)
{
    num_walls = 0;
    for (int i = 0; i < numsegs; i++) {
        const seg_t *seg = &segs[i];
        const line_t *line = seg->linedef;
        const side_t *side = seg->sidedef;
        int f = (int)(seg->frontsector - sectors);
        float row = to_f(side->rowoffset);
        if (!seg->backsector || !(line->flags & ML_TWOSIDED)) {
            // One-sided: the middle texture from floor to ceiling; its top at the ceiling, or with
            // "lower unpegged" its bottom at the floor.
            if (line->flags & ML_DONTPEGBOTTOM)
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, CEILING_OF(f), NO_CLAMP, FLOOR_OF(f),
                         texture_height(side->midtexture) + row, VF_MID);
            else
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, CEILING_OF(f), NO_CLAMP, CEILING_OF(f), row, VF_MID);
            continue;
        }
        int b = (int)(seg->backsector - sectors);
        // Upper part, from the back ceiling up to the front ceiling. Not between two sky ceilings
        // (the sky hack): the sky shows there.
        boolean both_sky = seg->frontsector->ceilingpic == skyflatnum && seg->backsector->ceilingpic == skyflatnum;
        if (side->toptexture && !both_sky) {
            if (line->flags & ML_DONTPEGTOP) // top of the texture at the front ceiling
                add_quad(seg, CEILING_OF(b), CEILING_OF(f), CEILING_OF(f), NO_CLAMP, CEILING_OF(f), row, VF_TOP);
            else // bottom of the texture at the back ceiling: it moves with a door
                add_quad(seg, CEILING_OF(b), CEILING_OF(f), CEILING_OF(f), NO_CLAMP, CEILING_OF(b),
                         texture_height(side->toptexture) + row, VF_TOP);
        }
        // Lower part, from the front floor up to the back floor.
        if (side->bottomtexture) {
            if (line->flags & ML_DONTPEGBOTTOM) // aligned as if it started at the front ceiling
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, FLOOR_OF(b), FLOOR_OF(f), CEILING_OF(f), row, VF_BOTTOM);
            else // top of the texture at the back floor
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, FLOOR_OF(b), FLOOR_OF(f), FLOOR_OF(b), row, VF_BOTTOM);
        }
    }
    walls_uploaded = false;
}

// Floors and ceilings (task 04.2). A subsector is convex, but its segs only cover the parts of its
// boundary that lie on lines; the rest lies on BSP partition lines. So its polygon is a box around
// the map clipped by the half-plane of every node on the way from the root, and then by its segs.

#define MAX_POLY 128

typedef struct {
    double x, y;
} pt_t;

// Keeps the part of the polygon where (p - o) x d <= 0 (the right side of the directed line o + t d,
// DOOM's "front"), or >= 0 for the left side (sign = -1).
static int clip(pt_t *poly, int n, double ox, double oy, double dx, double dy, int sign)
{
    pt_t out[MAX_POLY];
    int m = 0;
    for (int i = 0; i < n; i++) {
        pt_t a = poly[i], b = poly[(i + 1) % n];
        double fa = sign * (dx * (a.y - oy) - dy * (a.x - ox));
        double fb = sign * (dx * (b.y - oy) - dy * (b.x - ox));
        if (fa <= 0 && m < MAX_POLY)
            out[m++] = a;
        if (((fa < 0 && fb > 0) || (fa > 0 && fb < 0)) && m < MAX_POLY) {
            double t = fa / (fa - fb);
            out[m++] = (pt_t){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        }
    }
    memcpy(poly, out, (size_t)m * sizeof *out);
    return m;
}

static void add_flat(const pt_t *poly, int n, int sector, boolean ceiling)
{
    wall_vertex_t v = {.z_ref = ceiling ? CEILING_OF(sector) : FLOOR_OF(sector), .clamp = NO_CLAMP,
                       .flags = (short)(VF_FLAT | (ceiling ? VF_CEILING : 0)), .sector = (short)sector};
    // Fan; counter-clockwise seen from above for floors, the other way round for ceilings.
    for (int i = 1; i + 1 < n; i++) {
        int k[3] = {0, ceiling ? i + 1 : i, ceiling ? i : i + 1};
        for (int j = 0; j < 3; j++) {
            v.x = (float)poly[k[j]].x;
            v.y = (float)poly[k[j]].y;
            add_vertex(v);
        }
    }
}

static void build_subsector(int num, pt_t *poly, int n)
{
    const subsector_t *sub = &subsectors[num];
    for (int i = 0; i < sub->numlines && n >= 3; i++) {
        const seg_t *seg = &segs[sub->firstline + i];
        double x1 = to_f(seg->v1->x), y1 = to_f(seg->v1->y);
        n = clip(poly, n, x1, y1, to_f(seg->v2->x) - x1, to_f(seg->v2->y) - y1, 1);
    }
    // Snap to the segs' vertices, so floors meet walls without cracks.
    for (int j = 0; j < n; j++)
        for (int i = 0; i < sub->numlines; i++) {
            const seg_t *seg = &segs[sub->firstline + i];
            const vertex_t *vs[2] = {seg->v1, seg->v2};
            for (int k = 0; k < 2; k++)
                if (fabs(poly[j].x - to_f(vs[k]->x)) < 0.1 && fabs(poly[j].y - to_f(vs[k]->y)) < 0.1)
                    poly[j] = (pt_t){to_f(vs[k]->x), to_f(vs[k]->y)};
        }
    if (n < 3)
        return;
    int sector = (int)(sub->sector - sectors);
    add_flat(poly, n, sector, false);
    if (sub->sector->ceilingpic != skyflatnum) // sky: task 04.4
        add_flat(poly, n, sector, true);
}

static void build_node(int num, const pt_t *poly, int n)
{
    if (num & NF_SUBSECTOR) {
        pt_t p[MAX_POLY];
        memcpy(p, poly, (size_t)n * sizeof *p);
        build_subsector(numnodes ? num & ~NF_SUBSECTOR : 0, p, n);
        return;
    }
    const node_t *node = &nodes[num];
    double ox = to_f(node->x), oy = to_f(node->y), dx = to_f(node->dx), dy = to_f(node->dy);
    for (int side = 0; side < 2; side++) {
        pt_t p[MAX_POLY];
        memcpy(p, poly, (size_t)n * sizeof *p);
        int m = clip(p, n, ox, oy, dx, dy, side ? -1 : 1);
        if (m >= 3)
            build_node(node->children[side], p, m);
    }
}

static void build_flats(void)
{
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (int i = 0; i < numvertexes; i++) {
        double x = to_f(vertexes[i].x), y = to_f(vertexes[i].y);
        x0 = fmin(x0, x);
        y0 = fmin(y0, y);
        x1 = fmax(x1, x);
        y1 = fmax(y1, y);
    }
    pt_t box[4] = {{x0 - 64, y0 - 64}, {x1 + 64, y0 - 64}, {x1 + 64, y1 + 64}, {x0 - 64, y1 + 64}};
    build_node(numnodes ? numnodes - 1 : NF_SUBSECTOR, box, 4);
}

void GL_CaptureView(player_t *player, fixed_t frac)
{
    if (dirty) {
        build_walls();
        build_flats();
        dirty = false;
    }
    if (sector_alloc < numsectors) {
        sector_alloc = numsectors;
        sector_data = realloc(sector_data, (size_t)sector_alloc * 8 * sizeof *sector_data);
        if (!sector_data)
            abort();
    }
    for (int i = 0; i < numsectors; i++) {
        float *d = &sector_data[i * 8];
        d[0] = to_f(sectors[i].floorheight);
        d[1] = to_f(sectors[i].ceilingheight);
        d[2] = (float)sectors[i].lightlevel;
        d[3] = (float)GL_FLAT_ID(flattranslation[sectors[i].floorpic]);
        d[4] = (float)GL_FLAT_ID(flattranslation[sectors[i].ceilingpic]);
        d[5] = d[6] = d[7] = 0;
    }
    num_captured_sectors = numsectors;
    if (side_alloc < numsides) {
        side_alloc = numsides;
        side_data = realloc(side_data, (size_t)side_alloc * 4 * sizeof *side_data);
        if (!side_data)
            abort();
    }
    for (int i = 0; i < numsides; i++) {
        short *d = &side_data[i * 4];
        d[0] = (short)texturetranslation[sides[i].toptexture];
        d[1] = (short)texturetranslation[sides[i].midtexture];
        d[2] = (short)texturetranslation[sides[i].bottomtexture];
        d[3] = 0;
    }
    num_captured_sides = numsides;
    extra_light = player->extralight;
    GL_CaptureSprites(player);
    fixed_map = player->fixedcolormap ? player->fixedcolormap : -1;

    // The camera (task 04.8). The head looks along the player's angle plus the part of the head's
    // yaw that hasn't reached the player yet (I_HeadView); with the head's yaw then, that fixes
    // where the map lies in tracking space. Between captures only the head moves.
    float head_yaw = 0, head_pitch, head_roll;
    unsigned turn = 0;
    if (!I_HeadView(&head_yaw, &head_pitch, &head_roll, frac, &turn))
        head_yaw = 0;
    angle_t a = player->mo->angle + turn;
    cam.x = to_f(player->mo->x);
    cam.y = to_f(player->mo->y);
    cam.z = to_f(player->viewz);
    cam.angle = (float)(a * (2.0 * M_PI / 4294967296.0));
    cam.head_yaw = head_yaw;
    cam.units_per_m = I_WorldScale();
    cam.valid = true;
}

static void init(void)
{
    program = gl_program(vertex_src, fragment_src);
    u_mvp = glGetUniformLocation(program, "mvp");
    u_brightness = glGetUniformLocation(program, "brightness");
    u_eye = glGetUniformLocation(program, "eye");
    u_extralight = glGetUniformLocation(program, "extralight");
    u_fixedmap = glGetUniformLocation(program, "fixedmap");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "sectors"), GL_UNIT_SECTORS);
    glUniform1i(glGetUniformLocation(program, "sides"), GL_UNIT_SIDES);
    glUniform1i(glGetUniformLocation(program, "atlas"), GL_UNIT_ATLAS);
    glUniform1i(glGetUniformLocation(program, "rects"), GL_UNIT_RECTS);
    glUniform1i(glGetUniformLocation(program, "colormap"), GL_UNIT_COLORMAP);
    glUniform1i(glGetUniformLocation(program, "palette"), GL_UNIT_PALETTE);
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    GLsizei stride = sizeof(wall_vertex_t);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(wall_vertex_t, x));
    glEnableVertexAttribArray(1);
    glVertexAttribIPointer(1, 4, GL_SHORT, stride, (void *)offsetof(wall_vertex_t, z_ref));
    glEnableVertexAttribArray(2);
    glVertexAttribIPointer(2, 2, GL_SHORT, stride, (void *)offsetof(wall_vertex_t, sector));
    glBindVertexArray(0);
    GLuint *tables[2] = {&sector_tex, &side_tex};
    for (int i = 0; i < 2; i++) {
        glGenTextures(1, tables[i]);
        glBindTexture(GL_TEXTURE_2D, *tables[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
}

// Uploads `count` texels of `texel_size` bytes as a table texture (TABLE_W per row, padded).
static void upload_table(GLuint tex, int unit, GLenum internal, GLenum format, GLenum type, const void *data,
                         int count, int texel_size)
{
    static unsigned char *padded;
    static size_t padded_size;
    int rows = (count + TABLE_W - 1) / TABLE_W;
    rows = rows ? rows : 1;
    size_t size = (size_t)rows * TABLE_W * (size_t)texel_size;
    if (size > padded_size) {
        padded = realloc(padded, size);
        if (!padded)
            abort();
        padded_size = size;
    }
    memcpy(padded, data, (size_t)count * (size_t)texel_size);
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, TABLE_W, rows, 0, format, type, padded);
    glActiveTexture(GL_TEXTURE0);
}

void GL_DrawWorld(const XrEye *eye, float brightness)
{
    if (!cam.valid)
        return;
    if (!program)
        init();

    glBindVertexArray(vao);
    if (!walls_uploaded) {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)num_walls * (GLsizeiptr)sizeof *walls, walls, GL_STATIC_DRAW);
        walls_uploaded = true;
    }

    upload_table(sector_tex, GL_UNIT_SECTORS, GL_RGBA32F, GL_RGBA, GL_FLOAT, sector_data, num_captured_sectors * 2,
                 4 * sizeof(float));
    upload_table(side_tex, GL_UNIT_SIDES, GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT, side_data, num_captured_sides,
                 4 * sizeof(short));
    GL_BindTextures();

    // Map units -> metres, the eye point to the origin, and the map turned so that the direction
    // the head looked at capture lies at the head's yaw then (GL yaw = map angle - 90°).
    float s = 1.0f / cam.units_per_m;
    mat4 model = mat4_mul(mat4_rot_y((float)(M_PI / 2) - cam.angle + cam.head_yaw),
                          mat4_mul(mat4_translate(-cam.x * s, -cam.z * s, cam.y * s), mat4_scale(s)));
    mat4 mvp = mat4_mul(eye->proj, mat4_mul(eye->view, model));

    glUseProgram(program);
    glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
    glUniform1f(u_brightness, brightness);
    glUniform2f(u_eye, cam.x, cam.y);
    glUniform1i(u_extralight, extra_light);
    glUniform1i(u_fixedmap, fixed_map);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDrawArrays(GL_TRIANGLES, 0, num_walls);
    GL_DrawSprites(&mvp, brightness, cam.x, cam.y, extra_light, fixed_map);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(0);
}
