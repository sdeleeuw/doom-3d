// GPU renderer (task 04.6): sprites as billboards; see sprites.h.
//
// As R_ProjectSprite: the frame and rotation of thing->sprite / thing->frame, the rotation picked
// from the angle between the viewer and the thing (one frame for both eyes, seen from the eye
// point between them), the patch's left and top offsets, flipped frames mirrored but not their
// offset. The quad turns about the vertical axis only, towards the eye point, so sprites stay
// upright whatever the head does.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "gl/level.h"
#include "gl/depth_sprites.h"
#include "gl/sprites.h"
#include "gl/textures.h"
#include "m_swap.h"
#include "p_local.h"
#include "r_local.h"
#include "w_wad.h"
#include "xr/gl_util.h"
#include "z_zone.h"

#define SF_FULLBRIGHT GL_THING_FULLBRIGHT
#define SF_SHADOW GL_THING_SHADOW

typedef struct {
    float x, y, z; // map units
    float u, v;    // texel within the sprite patch
    short id;      // texture id (GL_SPRITE_ID)
    short light;   // light level 0..15 before extralight
    short flags;
    short pad;
} sprite_vertex_t;

// Opaque sprites first, then the fuzzy ones (from num_opaque on), which darken what lies behind.
static sprite_vertex_t *verts, *fuzz_verts;
static int num_verts, verts_alloc, num_fuzz, fuzz_alloc, num_opaque;
static short *patch_height; // per sprite lump
static unsigned capture_serial, uploaded_serial;

static GLuint program, vao, vbo;
static GLint u_mvp, u_brightness, u_eye, u_light_dir, u_extralight, u_fixedmap, u_frame;

static const char *vertex_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec2 a_uv;\n"
    "layout(location = 2) in ivec3 a_info; // id, light, flags\n"
    "uniform mat4 mvp;\n"
    "uniform int extralight;\n"
    "out vec2 uv;\n"
    "out vec2 world;\n"
    "flat out int tex;\n"
    "flat out int lightnum;\n"
    "flat out int flags;\n"
    "void main() {\n"
    "    uv = a_uv;\n"
    "    world = a_pos.xy;\n"
    "    tex = a_info.x;\n"
    "    lightnum = clamp(a_info.y + extralight, 0, 15);\n"
    "    flags = a_info.z;\n"
    "    gl_Position = mvp * vec4(a_pos.x, a_pos.z, -a_pos.y, 1.0);\n"
    "}\n";

// Light as for walls (scalelight), or colormap 0 for full-bright frames; the fixed colormap of
// the light amplification visor or invulnerability wins, as in R_ProjectSprite. Fuzz (MF_SHADOW):
// vanilla redraws the background a row up or down through a darker colormap, a shimmering smear.
// Here the sprite's shape multiplies the background by a factor that changes per 2x2 pixel block
// and per frame (blended, drawn after everything opaque): the same dark shimmer, without reading
// the framebuffer back.
static const char *fragment_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "uniform float brightness;\n"
    "uniform vec2 eye;\n"
    "uniform vec2 light_dir;\n"
    "uniform int fixedmap;\n"
    "uniform int frame;\n"
    "uniform highp usampler2D atlas;\n"
    "uniform highp isampler2D rects;\n"
    "uniform highp usampler2D colormap;\n"
    "uniform highp sampler2D palette;\n"
    "in vec2 uv;\n"
    "in vec2 world;\n"
    "flat in int tex;\n"
    "flat in int lightnum;\n"
    "flat in int flags;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    ivec4 r = texelFetch(rects, ivec2(tex & 1023, tex >> 10), 0);\n"
    "    ivec2 t = clamp(ivec2(floor(uv)), ivec2(0), r.zw - 1);\n"
    "    uvec2 p = texelFetch(atlas, r.xy + t, 0).rg;\n"
    "    if (p.g == 0u)\n"
    "        discard;\n"
    "    if ((flags & 2) != 0) {\n"
    "        uvec2 b = uvec2(gl_FragCoord.xy) / 2u;\n"
    "        uint h = (b.x * 73856093u) ^ (b.y * 19349663u) ^ (uint(frame) * 83492791u);\n"
    "        h = (h ^ (h >> 13)) * 1274126177u;\n"
    "        float k = 0.45 + 0.4 * float(h >> 24) / 255.0;\n"
    "        color = vec4(vec3(k), 1.0);\n"
    "        return;\n"
    "    }\n"
    "    int level = fixedmap;\n"
    "    if (level < 0 && (flags & 1) != 0)\n"
    "        level = 0;\n"
    "    if (level < 0) {\n"
    "        float dist = max(light_dir == vec2(0.0) ? length(world - eye) : dot(world - eye, light_dir), 1.0);\n"
    "        int j = min(int(2560.0 / dist), 47);\n"
    "        level = clamp((15 - lightnum) * 4 - j / 2, 0, 31);\n"
    "    }\n"
    "    uint index = texelFetch(colormap, ivec2(int(p.r), level), 0).r;\n"
    "    color = vec4(texelFetch(palette, ivec2(int(index), 0), 0).rgb * brightness, 1.0);\n"
    "}\n";

static void push(sprite_vertex_t **list, int *count, int *alloc, sprite_vertex_t v)
{
    if (*count == *alloc) {
        *alloc = *alloc ? *alloc * 2 : 1024;
        *list = realloc(*list, (size_t)*alloc * sizeof **list);
        if (!*list)
            abort();
    }
    (*list)[(*count)++] = v;
}

static void add(sprite_vertex_t v)
{
    if (v.flags & SF_SHADOW)
        push(&fuzz_verts, &num_fuzz, &fuzz_alloc, v);
    else
        push(&verts, &num_verts, &verts_alloc, v);
}

static float to_f(fixed_t f)
{
    return (float)f / FRACUNIT;
}

// right_x, right_y: the view plane's right-hand direction, or 0, 0 to face the eye point.
static void add_thing(const mobj_t *thing, const player_t *viewer, float right_x, float right_y)
{
    fixed_t view_x = viewer->mo->x, view_y = viewer->mo->y;
    const spritedef_t *sprdef = &sprites[thing->sprite];
    if ((thing->frame & FF_FRAMEMASK) >= sprdef->numframes)
        return;
    short light = (short)(thing->subsector->sector->lightlevel >> LIGHTSEGSHIFT);
    short flags = (short)(((thing->frame & FF_FULLBRIGHT) ? SF_FULLBRIGHT : 0) |
                          ((thing->flags & MF_SHADOW) ? SF_SHADOW : 0));
    const spriteframe_t *sprframe = &sprdef->spriteframes[thing->frame & FF_FRAMEMASK];
    int lump;
    boolean flip;
    if (sprframe->rotate) {
        angle_t ang = R_PointToAngle2(view_x, view_y, thing->x, thing->y);
        unsigned rot = (ang - thing->angle + (unsigned)(ANG45 / 2) * 9) >> 29;
        lump = sprframe->lump[rot];
        flip = sprframe->flip[rot];
    } else {
        lump = sprframe->lump[0];
        flip = sprframe->flip[0];
    }

    // Facing the eye point: the quad's right-hand direction as seen from there.
    float x = to_f(thing->x), y = to_f(thing->y);
    float dx = x - to_f(view_x), dy = y - to_f(view_y);
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0f)
        return;
    float rx = dy / len, ry = -dx / len;
    if (right_x != 0.0f || right_y != 0.0f) {
        rx = right_x;
        ry = right_y;
    }

    float width = to_f(spritewidth[lump]), left = to_f(spriteoffset[lump]);
    float top = to_f(thing->z + spritetopoffset[lump]);
    float height = patch_height[lump];
    // Below the floor the floor would hide it, where the original draws it over the floor:
    // lift it onto the floor instead.
    float floor = to_f(thing->subsector->sector->floorheight);
    if (top - height < floor && thing->z <= thing->subsector->sector->floorheight)
        top = floor + height;

    int relief = GL_DepthSpriteFor(lump); // task 05.4
    if (relief >= 0) {
        GL_AddDepthSprite(relief, lump, flip, x, y, top, rx, ry, light, flags, viewer);
        return;
    }

    sprite_vertex_t v = {.id = (short)GL_SPRITE_ID(lump), .light = light, .flags = flags};
    sprite_vertex_t bl = v, br = v, tr = v, tl = v;
    bl.x = tl.x = x - rx * left;
    bl.y = tl.y = y - ry * left;
    br.x = tr.x = x + rx * (width - left);
    br.y = tr.y = y + ry * (width - left);
    bl.z = br.z = top - height;
    tl.z = tr.z = top;
    bl.u = tl.u = flip ? width : 0;
    br.u = tr.u = flip ? 0 : width;
    bl.v = br.v = height;
    tl.v = tr.v = 0;
    add(bl);
    add(br);
    add(tr);
    add(bl);
    add(tr);
    add(tl);
}

void GL_CaptureSprites(const player_t *viewer, angle_t view_angle)
{
    if (!patch_height) {
        patch_height = malloc((size_t)numspritelumps * sizeof *patch_height);
        if (!patch_height)
            abort();
        for (int i = 0; i < numspritelumps; i++) {
            const patch_t *patch = W_CacheLumpNum(firstspritelump + i, PU_CACHE);
            patch_height[i] = SHORT(patch->height);
        }
    }
    num_verts = num_fuzz = 0;
    capture_serial++;
    GL_ClearDepthSprites();
    float right_x = 0.0f, right_y = 0.0f;
    if (GL_FlatView()) {
        double a = view_angle * (2.0 * M_PI / 4294967296.0);
        right_x = (float)sin(a);
        right_y = (float)-cos(a);
    }
    for (thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next) {
        if (th->function.acp1 != (actionf_p1)P_MobjThinker)
            continue;
        const mobj_t *mo = (const mobj_t *)th;
        if (mo == viewer->mo || (mo->flags & MF_NOSECTOR))
            continue;
        add_thing(mo, viewer, right_x, right_y);
    }
    num_opaque = num_verts;
    for (int i = 0; i < num_fuzz; i++)
        push(&verts, &num_verts, &verts_alloc, fuzz_verts[i]);
}

const char *GL_SpriteFragmentShader(void)
{
    return fragment_src;
}

static void init(void)
{
    program = gl_program(vertex_src, fragment_src);
    u_mvp = glGetUniformLocation(program, "mvp");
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
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    GLsizei stride = sizeof(sprite_vertex_t);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(sprite_vertex_t, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(sprite_vertex_t, u));
    glEnableVertexAttribArray(2);
    glVertexAttribIPointer(2, 3, GL_SHORT, stride, (void *)offsetof(sprite_vertex_t, id));
    glBindVertexArray(0);
}

static void draw_billboards(const mat4 *mvp, float brightness, float eye_x, float eye_y, float dir_x, float dir_y,
                            int extralight, int fixedmap);

void GL_DrawSprites(const mat4 *mvp, float brightness, float eye_x, float eye_y, float dir_x, float dir_y,
                    int extralight, int fixedmap)
{
    unsigned frame = capture_serial;
    GL_DrawDepthSprites(mvp, brightness, eye_x, eye_y, dir_x, dir_y, extralight, fixedmap, frame, false);
    if (num_verts)
        draw_billboards(mvp, brightness, eye_x, eye_y, dir_x, dir_y, extralight, fixedmap);
    GL_DrawDepthSprites(mvp, brightness, eye_x, eye_y, dir_x, dir_y, extralight, fixedmap, frame, true);
}

// The opaque billboards, then the fuzzy ones.
static void draw_billboards(const mat4 *mvp, float brightness, float eye_x, float eye_y, float dir_x, float dir_y,
                            int extralight, int fixedmap)
{
    if (!program)
        init();
    glBindVertexArray(vao);
    // The same capture is drawn for both eyes (and again by I_Idle): upload once.
    if (uploaded_serial != capture_serial) {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)num_verts * (GLsizeiptr)sizeof *verts, verts, GL_STREAM_DRAW);
        uploaded_serial = capture_serial;
        gl_uploads.sprites++;
    }
    glUseProgram(program);
    glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp->m);
    glUniform1f(u_brightness, brightness);
    glUniform2f(u_eye, eye_x, eye_y);
    glUniform2f(u_light_dir, dir_x, dir_y);
    glUniform1i(u_extralight, extralight);
    glUniform1i(u_fixedmap, fixedmap);
    glUniform1i(u_frame, (int)(capture_serial & 0x7fffffff));
    glDrawArrays(GL_TRIANGLES, 0, num_opaque);
    if (num_verts > num_opaque) { // fuzz: darken what is already there
        glEnable(GL_BLEND);
        glBlendFunc(GL_ZERO, GL_SRC_COLOR);
        glDepthMask(GL_FALSE);
        glDrawArrays(GL_TRIANGLES, num_opaque, num_verts - num_opaque);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
}
