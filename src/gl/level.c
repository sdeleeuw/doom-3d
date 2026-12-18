// GPU renderer: level geometry and the camera; see level.h.
//
// Walls are built once per level from the segs. Heights are not stored in the vertices:
// doors and lifts move, so a vertex says *which* height it uses (a sector's floor or ceiling) and the
// vertex shader looks it up in a per-sector table that is copied at every capture. The texture's
// vertical reference (pegging) is stored the same way, so textures move with doors as in the
// original.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "gl/level.h"
#include "gl/sprites.h"
#include "gl/textures.h"
#include "platform/platform.h"
#include "r_local.h"
#include "r_sky.h"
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
#define VF_SKY 128      // sky surface: coloured by view direction, not by texture
#define VF_MASKED 256   // two-sided middle texture: z_ref = front sector, v_ref = back sector,
#define VF_PEGBOTTOM 512 //   lower unpegged,
#define VF_MASK_TOP 1024 //   the vertex is on the texture's top edge (otherwise its bottom)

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
// - sides, one RGBA16I texel each: texture ids of the upper, middle and lower part, and the
//   texture offset (it scrolls on lines with special 48).
// Texture ids are after texturetranslation / flattranslation, so animations and switches show.
#define TABLE_W 1024

static boolean dirty = true;

// CPU side, rebuilt per level.
static wall_vertex_t *walls;
static int num_walls, walls_alloc;
static boolean walls_uploaded;
static unsigned capture_serial, tables_serial; // the tables are uploaded once per capture
gl_upload_stats_t gl_uploads;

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
static GLint u_mvp, u_brightness, u_eye, u_light_dir, u_eye3, u_extralight, u_fixedmap, u_sky_tex, u_sky_fill;
static int sky_fill; // palette index above the sky texture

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
    "uniform highp isampler2D rects;\n"
    "out vec2 uv;\n"
    "out vec2 world;\n"
    "out vec3 world3;\n"
    "flat out int is_sky;\n"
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
    "    is_sky = flags & 128;\n"
    "    // Light as in R_StoreWallRange / R_DrawPlanes: 16 levels, fake contrast on walls.\n"
    "    int l = (int(sec.b) >> 4) + extralight;\n"
    "    if (is_flat != 0) {\n"
    "        uv = vec2(a_pos.x, -a_pos.y);\n"
    "        tex = int((flags & 64) != 0 ? sector_texel(a_mat.x, 1).r : sec.a);\n"
    "    } else {\n"
    "        uv = vec2(a_pos.z, height(a_ref.y) + a_pos.w - z);\n"
    "        ivec4 sd = texelFetch(sides, ivec2(a_mat.y & 1023, a_mat.y >> 10), 0);\n"
    "        uv.x += float(sd.a);\n"
    "        int part = (flags >> 4) & 3;\n"
    "        tex = part == 1 ? sd.r : part == 2 ? sd.g : sd.b;\n"
    "        if ((flags & 256) != 0) {\n"
    "            // Masked middle texture, as R_RenderMaskedSegRange: drawn once, not tiled, with its\n"
    "            // top at the lower ceiling (or its bottom at the higher floor when lower unpegged),\n"
    "            // moved up by the row offset and clipped to the opening.\n"
    "            vec4 fs = sector_texel(a_ref.x, 0), bs = sector_texel(a_ref.y, 0);\n"
    "            float th = float(texelFetch(rects, ivec2(tex & 1023, tex >> 10), 0).w);\n"
    "            float lo = max(fs.r, bs.r), hi = min(fs.g, bs.g);\n"
    "            float top = ((flags & 512) != 0 ? lo + th : hi) + a_pos.w;\n"
    "            z = clamp((flags & 1024) != 0 ? top : top - th, lo, hi);\n"
    "            uv = vec2(a_pos.z + float(sd.a), top - z);\n"
    "        }\n"
    "        if ((flags & 1) != 0) l -= 1;\n"
    "        if ((flags & 2) != 0) l += 1;\n"
    "    }\n"
    "    lightnum = clamp(l, 0, 15);\n"
    "    world = a_pos.xy;\n"
    "    world3 = vec3(a_pos.xy, z);\n"
    "    gl_Position = mvp * vec4(a_pos.x, z, -a_pos.y, 1.0);\n"
    "}\n";

// Colour as the software renderer picks it: the texel's palette index through the COLORMAP of the
// light level, which falls off with distance (zlight for flats, scalelight for walls, computed for
// the original 320-pixel-wide view so it doesn't depend on our FOV or resolution). In stereo the
// distance is measured horizontally from the eye rather than along the view direction, so light
// doesn't change when you turn your head; in a flat window (GL_SetFlatView, light_dir set) it is
// the depth along the view direction, as in the software renderer.
static const char *fragment_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "uniform float brightness;\n"
    "uniform vec2 eye;\n"
    "uniform vec2 light_dir;\n"
    "uniform vec3 eye3;\n"
    "uniform int fixedmap;\n"
    "uniform int sky_tex;\n"
    "uniform int sky_fill;\n"
    "uniform highp usampler2D atlas;\n"
    "uniform highp isampler2D rects;\n"
    "uniform highp usampler2D colormap;\n"
    "uniform highp sampler2D palette;\n"
    "in vec2 uv;\n"
    "in vec2 world;\n"
    "in vec3 world3;\n"
    "flat in int tex;\n"
    "flat in int lightnum;\n"
    "flat in int is_flat;\n"
    "flat in int is_sky;\n"
    "out vec4 color;\n"
    "vec3 rgb(uint index, int level) {\n"
    "    uint i = texelFetch(colormap, ivec2(int(index), level), 0).r;\n"
    "    return texelFetch(palette, ivec2(int(i), 0), 0).rgb;\n"
    "}\n"
    "void main() {\n"
    "    if (is_sky != 0) {\n"
    "        // The sky by view direction from this eye, so it is infinitely far away: 1024 columns\n"
    "        // per turn (the 256-wide texture 4 times, as angle >> ANGLETOSKYSHIFT), and rows as on\n"
    "        // a 320-wide view (focal length 160, the horizon at row 100). Above the texture it\n"
    "        // fades into its most common top-row colour.\n"
    "        vec3 d = world3 - eye3;\n"
    "        float a = atan(d.y, d.x);\n"
    "        float u = (a < 0.0 ? a + 6.2831853 : a) * (1024.0 / 6.2831853);\n"
    "        float v = 100.0 - 160.0 * d.z / max(length(d.xy), 1e-3);\n"
    "        ivec4 r = texelFetch(rects, ivec2(sky_tex & 1023, sky_tex >> 10), 0);\n"
    "        int col = int(mod(floor(u), float(r.z)));\n"
    "        int row = clamp(int(floor(v)), 0, r.w - 1);\n"
    "        vec3 c = rgb(texelFetch(atlas, r.xy + ivec2(col, row), 0).r, 0);\n"
    "        if (v < 0.0)\n"
    "            c = mix(c, rgb(uint(sky_fill), 0), clamp(-v / 24.0, 0.0, 1.0));\n"
    "        color = vec4(c * brightness, 1.0);\n"
    "        return;\n"
    "    }\n"
    "    ivec4 r = texelFetch(rects, ivec2(tex & 1023, tex >> 10), 0);\n"
    "    ivec2 t = ivec2(mod(floor(uv), vec2(r.zw)));\n"
    "    uvec2 p = texelFetch(atlas, r.xy + t, 0).rg;\n"
    "    if (p.g == 0u)\n"
    "        discard;\n"
    "    int level = fixedmap;\n"
    "    if (level < 0) {\n"
    "        float dist = max(light_dir == vec2(0.0) ? length(world - eye) : dot(world - eye, light_dir), 1.0);\n"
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
    "    color = vec4(rgb(p.r, level) * brightness, 1.0);\n"
    "}\n";

void GL_LevelChanged(void)
{
    dirty = true;
}

static boolean flat_view;

void GL_SetFlatView(boolean on)
{
    flat_view = on;
}

boolean GL_FlatView(void)
{
    return flat_view;
}

const char *GL_StatsText(void)
{
    static char text[160];
    snprintf(text, sizeof text, "uploads: world %d, tables %d, sprites %d", gl_uploads.world, gl_uploads.tables,
             gl_uploads.sprites);
    gl_uploads = (gl_upload_stats_t){0};
    return text;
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
    float u1 = to_f(seg->offset); // + the side's textureoffset, from the side table (scrolling)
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

// A two-sided middle texture (grates, fences): heights and clipping in the vertex shader.
static void add_masked(const seg_t *seg, int front, int back, float rowoffset, boolean pegbottom)
{
    const side_t *side = seg->sidedef;
    float x1 = to_f(seg->v1->x), y1 = to_f(seg->v1->y), x2 = to_f(seg->v2->x), y2 = to_f(seg->v2->y);
    float u1 = to_f(seg->offset); // + the side's textureoffset, from the side table (scrolling)
    float u2 = u1 + hypotf(x2 - x1, y2 - y1);
    short flags = (short)((seg->v1->y == seg->v2->y ? VF_DARKER : seg->v1->x == seg->v2->x ? VF_LIGHTER : 0) |
                          VF_MID | VF_MASKED | (pegbottom ? VF_PEGBOTTOM : 0));
    wall_vertex_t v = {.v_offset = rowoffset, .z_ref = (short)front, .v_ref = (short)back, .clamp = NO_CLAMP,
                       .flags = flags, .sector = (short)front, .side = (short)(side - sides)};
    wall_vertex_t b1 = v, b2 = v, t1 = v, t2 = v;
    t1.flags = t2.flags = (short)(flags | VF_MASK_TOP);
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
        if (side->midtexture)
            add_masked(seg, f, b, row, (line->flags & ML_DONTPEGBOTTOM) != 0);
        // Upper part, from the back ceiling up to the front ceiling. Between two sky ceilings (the
        // sky hack) it shows the sky instead of a texture.
        boolean both_sky = seg->frontsector->ceilingpic == skyflatnum && seg->backsector->ceilingpic == skyflatnum;
        if (both_sky)
            add_quad(seg, CEILING_OF(b), CEILING_OF(f), CEILING_OF(f), NO_CLAMP, CEILING_OF(f), 0, VF_SKY);
        else if (side->toptexture) {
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

// Floors and ceilings. A subsector is convex, but its segs only cover the parts of its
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
                       .flags = (short)(VF_FLAT | (ceiling ? VF_CEILING : 0) |
                                        (ceiling && sectors[sector].ceilingpic == skyflatnum ? VF_SKY : 0)),
                       .sector = (short)sector};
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
        d[3] = (short)(sides[i].textureoffset >> FRACBITS);
    }
    num_captured_sides = numsides;
    static int fill_for = -1;
    if (skytexture != fill_for) { // the most common colour in the sky's top row
        int count[256] = {0};
        for (int i = 0; i < 256; i++)
            count[R_GetColumn(skytexture, i)[0]]++;
        sky_fill = 0;
        for (int i = 1; i < 256; i++)
            if (count[i] > count[sky_fill])
                sky_fill = i;
        fill_for = skytexture;
    }
    extra_light = player->extralight;
    fixed_map = player->fixedcolormap ? player->fixedcolormap : -1;

    // The camera. The head looks along the player's angle plus the part of the head's
    // yaw that hasn't reached the player yet (I_HeadView); with the head's yaw then, that fixes
    // where the map lies in tracking space. Between captures only the head moves.
    float head_yaw = 0;
    unsigned turn = 0;
    if (!I_HeadView(&head_yaw, frac, &turn))
        head_yaw = 0;
    angle_t a = player->mo->angle + turn;
    cam.x = to_f(player->mo->x);
    cam.y = to_f(player->mo->y);
    cam.z = to_f(player->viewz);
    cam.angle = (float)(a * (2.0 * M_PI / 4294967296.0));
    cam.head_yaw = head_yaw;
    cam.units_per_m = I_WorldScale();
    cam.valid = true;
    capture_serial++;
    GL_CaptureSprites(player, a);
}

// Whether a ray at height z meets what is drawn between two sectors, seen from `from`: the wall
// above the opening (a closed door) or below it, or a grate or fence in it.
static boolean blocked(const line_t *li, const sector_t *from, const sector_t *to, float z)
{
    const float *f = &sector_data[(from - sectors) * 8], *b = &sector_data[(to - sectors) * 8];
    if (z <= b[0] || z >= b[1])
        return true;
    const side_t *side = &sides[li->sidenum[from == li->frontsector ? 0 : 1]];
    if (!side->midtexture)
        return false;
    float lo = fmaxf(f[0], b[0]), hi = fminf(f[1], b[1]), h = texture_height(texturetranslation[side->midtexture]);
    float top = (li->flags & ML_DONTPEGBOTTOM ? lo + h : hi) + to_f(side->rowoffset); // as in the vertex shader
    return z <= top && z >= top - h;
}

// One ray from the camera through the map, sector by sector: the t where it meets something, or max.
static float trace_ray(const float dir[3], float max)
{
    const sector_t *sec = R_PointInSubsector((fixed_t)(cam.x * FRACUNIT), (fixed_t)(cam.y * FRACUNIT))->sector;
    float t = 0.0f;
    for (int steps = 0; steps < 32; steps++) {
        // Where the ray leaves this sector.
        const line_t *exit = NULL;
        float t_exit = max;
        for (int i = 0; i < numlines; i++) {
            const line_t *li = &lines[i];
            if (li->frontsector != sec && li->backsector != sec)
                continue;
            float lx = to_f(li->dx), ly = to_f(li->dy), wx = to_f(li->v1->x) - cam.x, wy = to_f(li->v1->y) - cam.y;
            float det = dir[0] * ly - dir[1] * lx;
            if (fabsf(det) < 1e-6f)
                continue;
            float hit = (wx * ly - wy * lx) / det, along = (wx * dir[1] - wy * dir[0]) / det;
            // Only lines that lead out of the sector: the front is on the right.
            if (along < 0.0f || along > 1.0f || hit < t || hit >= t_exit ||
                (det > 0.0f ? li->backsector : li->frontsector) != sec)
                continue;
            if (li->frontsector == li->backsector && hit <= t) // just crossed, still in the same sector
                continue;
            t_exit = hit;
            exit = li;
        }
        const float *height = &sector_data[(sec - sectors) * 8];
        float edge = dir[2] < 0.0f ? height[0] : height[1];
        float t_edge = dir[2] != 0.0f ? (edge - cam.z) / dir[2] : max;
        if (t_edge < t_exit)
            return dir[2] > 0.0f && sec->ceilingpic == skyflatnum ? max : t_edge < t ? t : t_edge;
        if (!exit)
            return max;
        const sector_t *from = sec;
        sec = exit->frontsector == sec ? exit->backsector : exit->frontsector;
        t = t_exit;
        if (!sec)
            return t;
        float z = cam.z + dir[2] * t;
        if (blocked(exit, from, sec, z)) {
            boolean sky = from->ceilingpic == skyflatnum && sec->ceilingpic == skyflatnum;
            return sky && z >= sector_data[(sec - sectors) * 8 + 1] ? max : t;
        }
    }
    return max;
}

float GL_NearestDepth(float yaw, float pitch, const float (*rays)[2], int num_rays, float max_m)
{
    if (!cam.valid || dirty) // the captured level is gone
        return max_m;
    float max = max_m * cam.units_per_m, eye[3] = {cam.x, cam.y, cam.z};
    float a = cam.angle + yaw - cam.head_yaw;
    for (int i = 0; i < num_rays; i++) {
        // Scaled so that t is the depth along the head's direction, not the distance.
        float right = rays[i][0], ahead = cosf(pitch) - rays[i][1] * sinf(pitch);
        float dir[3] = {cosf(a) * ahead + sinf(a) * right, sinf(a) * ahead - cosf(a) * right,
                        rays[i][1] * cosf(pitch) + sinf(pitch)};
        max = trace_ray(dir, max);
        max = GL_SpriteDepth(eye, dir, max);
    }
    return max / cam.units_per_m;
}

static void init(void)
{
    program = gl_program(vertex_src, fragment_src);
    u_mvp = glGetUniformLocation(program, "mvp");
    u_brightness = glGetUniformLocation(program, "brightness");
    u_eye = glGetUniformLocation(program, "eye");
    u_light_dir = glGetUniformLocation(program, "light_dir");
    u_eye3 = glGetUniformLocation(program, "eye3");
    u_sky_tex = glGetUniformLocation(program, "sky_tex");
    u_sky_fill = glGetUniformLocation(program, "sky_fill");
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

// Uploads `count` texels of `texel_size` bytes as a table texture (TABLE_W per row, padded);
// *rows_now is the texture's current height, so an unchanged size only replaces the contents.
static void upload_table(GLuint tex, int *rows_now, int unit, GLenum internal, GLenum format, GLenum type,
                         const void *data, int count, int texel_size)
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
    if (rows == *rows_now) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, TABLE_W, rows, format, type, padded);
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, internal, TABLE_W, rows, 0, format, type, padded);
        *rows_now = rows;
    }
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
        gl_uploads.world++;
    }

    // The same capture is drawn for both eyes (and again by I_Idle): upload the tables once.
    if (tables_serial != capture_serial) {
        static int sector_rows, side_rows;
        upload_table(sector_tex, &sector_rows, GL_UNIT_SECTORS, GL_RGBA32F, GL_RGBA, GL_FLOAT, sector_data,
                     num_captured_sectors * 2, 4 * sizeof(float));
        upload_table(side_tex, &side_rows, GL_UNIT_SIDES, GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT, side_data,
                     num_captured_sides, 4 * sizeof(short));
        tables_serial = capture_serial;
        gl_uploads.tables++;
    }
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
    float dir_x = flat_view ? cosf(cam.angle) : 0.0f, dir_y = flat_view ? sinf(cam.angle) : 0.0f;
    glUniform2f(u_light_dir, dir_x, dir_y);
    // This eye in map units, for the sky: the eye's position in tracking space taken back through
    // the model transform.
    {
        float a = (float)(M_PI / 2) - cam.angle + cam.head_yaw;
        float px = eye->pos[0], py = eye->pos[1], pz = eye->pos[2];
        float qx = cosf(a) * px - sinf(a) * pz, qz = sinf(a) * px + cosf(a) * pz; // Ry(-a)
        glUniform3f(u_eye3, cam.x + qx * cam.units_per_m, cam.y - qz * cam.units_per_m,
                    cam.z + py * cam.units_per_m);
    }
    glUniform1i(u_sky_tex, skytexture);
    glUniform1i(u_sky_fill, sky_fill);
    glUniform1i(u_extralight, extra_light);
    glUniform1i(u_fixedmap, fixed_map);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDrawArrays(GL_TRIANGLES, 0, num_walls);
    GL_DrawSprites(&mvp, brightness, cam.x, cam.y, dir_x, dir_y, extra_light, fixed_map);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(0);
}
