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

typedef struct {
    float x, y;      // map units
    float u;         // texture column (texture pixels = map units)
    float v_offset;  // texture row at height(v_ref) (see the vertex shader)
    short z_ref;     // height selector of this vertex
    short v_ref;     // height selector of the texture's reference row
    short clamp;     // height selector to clamp z against, or NO_CLAMP
    short flags;
    short sector;    // light comes from this sector
    short texture;   // wall texture (04.3)
    short pad[2];
} wall_vertex_t;

#define SECTOR_TEX_W 1024 // sector table: one RGBA32F texel per sector (floor, ceiling, light, -)

static boolean dirty = true;

// CPU side, rebuilt per level.
static wall_vertex_t *walls;
static int num_walls, walls_alloc;
static boolean walls_uploaded;

// Captured per frame.
static float *sector_data; // 4 floats per sector
static int sector_alloc, num_captured_sectors;
static struct {
    float x, y, z;     // eye point in map units
    float angle;       // radians, the direction the head looked when captured
    float head_yaw;    // radians, the head's yaw then (tracking space)
    float units_per_m;
    boolean valid;
} cam;

// GL objects.
static GLuint program, vao, vbo, sector_tex;
static GLint u_mvp, u_sectors, u_brightness;
static int sector_tex_h;

static const char *vertex_src =
    "#version 300 es\n"
    "layout(location = 0) in vec4 a_pos;  // x, y, u, v_offset\n"
    "layout(location = 1) in ivec4 a_ref; // z_ref, v_ref, clamp, flags\n"
    "layout(location = 2) in ivec2 a_mat; // sector, texture\n"
    "uniform mat4 mvp;\n"
    "uniform highp sampler2D sectors;\n"
    "out float light;\n"
    "out vec2 uv;\n"
    "vec4 sector_row(int s) { return texelFetch(sectors, ivec2(s & 1023, s >> 10), 0); }\n"
    "float height(int sel) { vec4 d = sector_row(sel >> 1); return (sel & 1) == 1 ? d.g : d.r; }\n"
    "void main() {\n"
    "    float z = height(a_ref.x);\n"
    "    if (a_ref.z >= 0) {\n"
    "        float c = height(a_ref.z);\n"
    "        z = (a_ref.w & 4) != 0 ? min(z, c) : max(z, c);\n"
    "    }\n"
    "    uv = (a_ref.w & 8) != 0 ? vec2(a_pos.x, -a_pos.y) : vec2(a_pos.z, height(a_ref.y) + a_pos.w - z);\n"
    "    float l = sector_row(a_mat.x).b;\n"
    "    if ((a_ref.w & 1) != 0) l -= 16.0;\n"
    "    if ((a_ref.w & 2) != 0) l += 16.0;\n"
    "    light = clamp(l, 0.0, 255.0) / 255.0;\n"
    "    gl_Position = mvp * vec4(a_pos.x, z, -a_pos.y, 1.0);\n"
    "}\n";

static const char *fragment_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform float brightness;\n"
    "in float light;\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    // Until textures (04.3): a checker of 64 map units shows alignment and motion.\n"
    "    vec2 c = floor(uv / 64.0);\n"
    "    float k = mod(c.x + c.y, 2.0) == 0.0 ? 1.0 : 0.8;\n"
    "    color = vec4(vec3(light * k * brightness), 1.0);\n"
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
                     short v_ref, float v_offset, short texture)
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
                       .flags = (short)(flags | VF_CLAMP_MAX), .sector = sector, .texture = texture};
    wall_vertex_t t = {.v_ref = v_ref, .v_offset = v_offset, .z_ref = top, .clamp = top_clamp,
                       .flags = flags, .sector = sector, .texture = texture};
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
                         texture_height(side->midtexture) + row, side->midtexture);
            else
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, CEILING_OF(f), NO_CLAMP, CEILING_OF(f), row,
                         side->midtexture);
            continue;
        }
        int b = (int)(seg->backsector - sectors);
        // Upper part, from the back ceiling up to the front ceiling. Not between two sky ceilings
        // (the sky hack): the sky shows there.
        boolean both_sky = seg->frontsector->ceilingpic == skyflatnum && seg->backsector->ceilingpic == skyflatnum;
        if (side->toptexture && !both_sky) {
            if (line->flags & ML_DONTPEGTOP) // top of the texture at the front ceiling
                add_quad(seg, CEILING_OF(b), CEILING_OF(f), CEILING_OF(f), NO_CLAMP, CEILING_OF(f), row,
                         side->toptexture);
            else // bottom of the texture at the back ceiling: it moves with a door
                add_quad(seg, CEILING_OF(b), CEILING_OF(f), CEILING_OF(f), NO_CLAMP, CEILING_OF(b),
                         texture_height(side->toptexture) + row, side->toptexture);
        }
        // Lower part, from the front floor up to the back floor.
        if (side->bottomtexture) {
            if (line->flags & ML_DONTPEGBOTTOM) // aligned as if it started at the front ceiling
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, FLOOR_OF(b), FLOOR_OF(f), CEILING_OF(f), row,
                         side->bottomtexture);
            else // top of the texture at the back floor
                add_quad(seg, FLOOR_OF(f), NO_CLAMP, FLOOR_OF(b), FLOOR_OF(f), FLOOR_OF(b), row,
                         side->bottomtexture);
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
                       .flags = VF_FLAT, .sector = (short)sector,
                       .texture = ceiling ? sectors[sector].ceilingpic : sectors[sector].floorpic};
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
        sector_data = realloc(sector_data, (size_t)sector_alloc * 4 * sizeof *sector_data);
        if (!sector_data)
            abort();
    }
    for (int i = 0; i < numsectors; i++) {
        sector_data[i * 4 + 0] = to_f(sectors[i].floorheight);
        sector_data[i * 4 + 1] = to_f(sectors[i].ceilingheight);
        sector_data[i * 4 + 2] = (float)sectors[i].lightlevel;
        sector_data[i * 4 + 3] = 0;
    }
    num_captured_sectors = numsectors;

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
    u_sectors = glGetUniformLocation(program, "sectors");
    u_brightness = glGetUniformLocation(program, "brightness");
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
    glGenTextures(1, &sector_tex);
    glBindTexture(GL_TEXTURE_2D, sector_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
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

    // Sector table, padded to whole rows.
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, sector_tex);
    int rows = (num_captured_sectors + SECTOR_TEX_W - 1) / SECTOR_TEX_W;
    static float *padded;
    static int padded_rows;
    if (rows > padded_rows) {
        padded = realloc(padded, (size_t)rows * SECTOR_TEX_W * 4 * sizeof *padded);
        if (!padded)
            abort();
        padded_rows = rows;
    }
    memcpy(padded, sector_data, (size_t)num_captured_sectors * 4 * sizeof *padded);
    if (rows != sector_tex_h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, SECTOR_TEX_W, rows, 0, GL_RGBA, GL_FLOAT, padded);
        sector_tex_h = rows;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SECTOR_TEX_W, rows, GL_RGBA, GL_FLOAT, padded);
    }
    glActiveTexture(GL_TEXTURE0);

    // Map units -> metres, the eye point to the origin, and the map turned so that the direction
    // the head looked at capture lies at the head's yaw then (GL yaw = map angle - 90°).
    float s = 1.0f / cam.units_per_m;
    mat4 model = mat4_mul(mat4_rot_y((float)(M_PI / 2) - cam.angle + cam.head_yaw),
                          mat4_mul(mat4_translate(-cam.x * s, -cam.z * s, cam.y * s), mat4_scale(s)));
    mat4 mvp = mat4_mul(eye->proj, mat4_mul(eye->view, model));

    glUseProgram(program);
    glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
    glUniform1i(u_sectors, 3);
    glUniform1f(u_brightness, brightness);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDrawArrays(GL_TRIANGLES, 0, num_walls);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(0);
}
