/* Drawing 8-bit indexed images (plus a 256-colour palette) for all eyes:
 * - xr_present_indexed[_eyes]: one image, letterboxed (FLAT) or as a virtual screen in the plane of
 *   zero disparity (SBS/MONO);
 * - xr_present_layers: a full-view image per eye (already rendered in stereo for this eye's
 *   frustum) with an optional masked 2D panel on top. */
#include <math.h>
#include <string.h>

#include "gl_util.h"
#include "xr.h"


enum { TEX_EYE0, TEX_EYE1, TEX_PANEL, TEX_MASK, TEX_PALETTE, NUM_TEX };

static GLuint program, vao, tex[NUM_TEX];
static GLint u_mvp, u_use_mask, u_dim;
static float brightness = 1.0f; /* xr_set_brightness */
static int tex_w[NUM_TEX], tex_h[NUM_TEX];

static const char *vertex_src =
    "#version 300 es\n"
    "uniform mat4 mvp;\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));\n" /* triangle strip */
    "    uv = vec2(p.x, 1.0 - p.y);\n" /* row 0 of the frame at the top */
    "    gl_Position = mvp * vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

/* Palette lookup with "sharp bilinear" filtering: inside a texel the colour is flat, and only the
 * last screen pixel towards the next texel blends. Looks as crisp as nearest-neighbour at any scale,
 * without uneven texel widths or shimmering when the picture moves by a fraction of a pixel (head
 * motion, roll). The output is premultiplied: masked texels (use_mask) are transparent and blend. */
static const char *fragment_src =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform highp usampler2D screen;\n"
    "uniform highp usampler2D mask;\n"
    "uniform sampler2D palette;\n"
    "uniform bool use_mask;\n"
    "uniform float dim;\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "vec4 texel(ivec2 p, ivec2 size) {\n"
    "    p = clamp(p, ivec2(0), size - 1);\n"
    "    float a = use_mask ? float(texelFetch(mask, p, 0).r != 0u) : 1.0;\n"
    "    uint index = texelFetch(screen, p, 0).r;\n"
    "    return vec4(texelFetch(palette, ivec2(int(index), 0), 0).rgb * a, a);\n"
    "}\n"
    "void main() {\n"
    "    ivec2 size = textureSize(screen, 0);\n"
    "    vec2 t = uv * vec2(size) - 0.5;\n"
    "    vec2 pixels = 1.0 / max(fwidth(t), vec2(1e-4));\n" /* screen pixels per texel */
    "    vec2 base = floor(t);\n"
    "    vec2 f = clamp((t - base - 0.5) * pixels + 0.5, 0.0, 1.0);\n"
    "    ivec2 b = ivec2(base);\n"
    "    vec4 c = mix(mix(texel(b, size), texel(b + ivec2(1, 0), size), f.x),\n"
    "                 mix(texel(b + ivec2(0, 1), size), texel(b + ivec2(1, 1), size), f.x), f.y);\n"
    "    if (c.a <= 0.0) discard;\n"
    "    color = vec4(c.rgb * dim, c.a);\n"
    "}\n";

static void init(void)
{
    program = gl_program(vertex_src, fragment_src);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "screen"), 0);
    glUniform1i(glGetUniformLocation(program, "palette"), 1);
    glUniform1i(glGetUniformLocation(program, "mask"), 2);
    u_mvp = glGetUniformLocation(program, "mvp");
    u_use_mask = glGetUniformLocation(program, "use_mask");
    u_dim = glGetUniformLocation(program, "dim");
    glGenVertexArrays(1, &vao);

    glGenTextures(NUM_TEX, tex);
    for (int i = 0; i < NUM_TEX; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, tex[TEX_PALETTE]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
}

/* Uploads w*h bytes into an R8UI texture, bound on the active texture unit. */
static void upload(int t, const unsigned char *pixels, int w, int h)
{
    glBindTexture(GL_TEXTURE_2D, tex[t]);
    if (w != tex_w[t] || h != tex_h[t]) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, w, h, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, pixels);
        tex_w[t] = w;
        tex_h[t] = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RED_INTEGER, GL_UNSIGNED_BYTE, pixels);
    }
}

/* Common start of a frame: palette, clear, program. Leaves texture unit 0 active. */
static void begin(const XrFrame *f, const unsigned char *palette_rgba, bool palette_changed)
{
    if (!program) {
        init();
        palette_changed = true;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tex[TEX_PALETTE]);
    if (palette_changed)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, palette_rgba);
    glActiveTexture(GL_TEXTURE0);

    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, f->width, f->height);
    glClearColor(0, 0, 0, 1);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program);
    glBindVertexArray(vao);
    glUniform1i(u_use_mask, 0);
    glUniform1f(u_dim, brightness);
    glEnable(GL_BLEND); /* premultiplied alpha from the fragment shader */
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

/* A quad of half_w x half_h at the screen distance straight ahead of a head turned to `yaw` and
 * tilted to `pitch`. */
static mat4 place(const XrFrame *f, float half_w, float half_h, float yaw, float pitch)
{
    mat4 model = mat4_identity();
    model.m[0] = half_w;
    model.m[5] = half_h;
    model.m[14] = -f->screen_dist;
    return mat4_mul(mat4_rot_y(yaw), mat4_mul(mat4_rot_x(pitch), model));
}

/* Draws the quad `model` for every eye, textured with texture t, or t + eye index when per_eye. */
static void draw_all_eyes(const XrFrame *f, mat4 model, int t, bool per_eye)
{
    for (int i = 0; i < f->eyes; i++) {
        const XrEye *e = &f->eye[i];
        mat4 mvp = mat4_mul(e->proj, mat4_mul(e->view, model));
        glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
        glBindTexture(GL_TEXTURE_2D, tex[per_eye ? t + e->index : t]);
        glViewport(e->viewport[0], e->viewport[1], e->viewport[2], e->viewport[3]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}

/* The virtual screen: XR_PANEL_FILL of the view, at `aspect`. */
static void panel_size(const XrFrame *f, float aspect, float *half_w, float *half_h)
{
    *half_h = XR_PANEL_FILL * SDL_min(f->screen_half_h, f->screen_half_w / aspect);
    *half_w = *half_h * aspect;
}

/* Draws the bound texture letterboxed to `aspect` in the whole window. */
static void draw_letterboxed(const XrFrame *f, float aspect)
{
    int vw = f->width, vh = (int)(f->width / aspect);
    if (vh > f->height) {
        vh = f->height;
        vw = (int)(f->height * aspect);
    }
    mat4 id = mat4_identity();
    glUniformMatrix4fv(u_mvp, 1, GL_FALSE, id.m);
    glViewport((f->width - vw) / 2, (f->height - vh) / 2, vw, vh);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/* Where full-screen 2D (title, intermission, menus outside a level) hangs when it follows the head:
 * world-locked, so you can read it while your head moves, but when you look more than
 * FOLLOW_SLACK away it glides after you. It starts straight ahead of wherever you look. */
#define FOLLOW_SLACK (20.0f * (float)M_PI / 180.0f)
#define FOLLOW_RATE 4.0f /* per second, of the part beyond the slack */
static bool screen_placed;
static float screen_yaw;
static Uint64 screen_time;

static float follow_lazily(const XrFrame *f)
{
    Uint64 now = SDL_GetTicksNS();
    if (!screen_placed || now - screen_time > SDL_NS_PER_SECOND / 4) {
        screen_placed = true;
        screen_yaw = f->yaw;
    }
    float dt = (float)(now - screen_time) / 1e9f;
    screen_time = now;
    float d = remainderf(f->yaw - screen_yaw, 2.0f * (float)M_PI);
    float excess = fabsf(d) - FOLLOW_SLACK;
    if (excess > 0)
        screen_yaw += copysignf(excess * SDL_min(1.0f, FOLLOW_RATE * dt), d);
    return screen_yaw;
}

void xr_present_indexed(const XrFrame *f, const unsigned char *pixels, int w, int h,
                        const unsigned char *palette_rgba, bool palette_changed, float aspect,
                        bool follow_yaw)
{
    const unsigned char *both[2] = {pixels, pixels};
    xr_present_indexed_eyes(f, both, w, h, palette_rgba, palette_changed, aspect, follow_yaw);
}

void xr_set_brightness(float b)
{
    brightness = b < 0.0f ? 0.0f : b > 1.0f ? 1.0f : b;
}

void xr_present_indexed_eyes(const XrFrame *f, const unsigned char *const pixels[2], int w, int h,
                             const unsigned char *palette_rgba, bool palette_changed, float aspect,
                             bool follow_yaw)
{
    begin(f, palette_rgba, palette_changed);
    /* Texture EYE1 only when the eyes differ; otherwise both eyes use EYE0. */
    bool stereo = f->mode != XR_FLAT && pixels[1] != pixels[0];
    upload(TEX_EYE0, pixels[0], w, h);
    if (stereo)
        upload(TEX_EYE1, pixels[1], w, h);

    if (f->mode == XR_FLAT) {
        glBindTexture(GL_TEXTURE_2D, tex[TEX_EYE0]);
        draw_letterboxed(f, aspect);
        return;
    }
    float half_w, half_h;
    panel_size(f, aspect, &half_w, &half_h);
    draw_all_eyes(f, place(f, half_w, half_h, follow_yaw ? follow_lazily(f) : 0.0f, 0.0f), TEX_EYE0, stereo);
}

/* The caller's 3D world for every eye; afterwards the state begin() set up. */
static void draw_world(const XrFrame *f, const XrLayers *l)
{
    float b = (l->view_dim > 0 ? l->view_dim : 1.0f) * brightness;
    for (int i = 0; i < f->eyes; i++) {
        const XrEye *e = &f->eye[i];
        glViewport(e->viewport[0], e->viewport[1], e->viewport[2], e->viewport[3]);
        l->world(e, b);
    }
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(program);
    glBindVertexArray(vao);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

void xr_present_layers(const XrFrame *f, const XrLayers *l, const unsigned char *palette_rgba,
                       bool palette_changed, bool follow_yaw)
{
    begin(f, palette_rgba, palette_changed);
    if (l->world)
        draw_world(f, l);
    screen_placed = false; /* full-screen 2D starts ahead of you again next time */
    if (l->panel && !l->reuse) {
        if (l->panel_mask) {
            glActiveTexture(GL_TEXTURE2);
            upload(TEX_MASK, l->panel_mask, l->panel_w, l->panel_h);
            glActiveTexture(GL_TEXTURE0);
        }
        upload(TEX_PANEL, l->panel, l->panel_w, l->panel_h);
    }
    if (f->mode == XR_FLAT) { /* no stereo view here: just the panel, over the world if there is one */
        if (l->panel) {
            bool masked = l->world && l->panel_mask;
            glUniform1i(u_use_mask, masked);
            if (masked) {
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, tex[TEX_MASK]);
                glActiveTexture(GL_TEXTURE0);
            }
            glBindTexture(GL_TEXTURE_2D, tex[TEX_PANEL]);
            draw_letterboxed(f, l->panel_aspect);
        }
        return;
    }
    float yaw = l->posed ? l->pose_yaw : follow_yaw ? f->yaw : 0.0f;
    float pitch = l->posed ? l->pose_pitch : 0.0f;
    if (l->view[0]) {
        if (!l->reuse) {
            upload(TEX_EYE0, l->view[0], l->view_w, l->view_h);
            upload(TEX_EYE1, l->view[1], l->view_w, l->view_h);
        }
        /* The eye's frustum at the screen distance (or the overscan around it), so each pixel lies
         * along the ray it was rendered for. */
        float half_w = l->view_tan_w > 0 ? f->screen_dist * l->view_tan_w : f->screen_half_w;
        float half_h = l->view_tan_h > 0 ? f->screen_dist * l->view_tan_h : f->screen_half_h;
        glUniform1f(u_dim, (l->view_dim > 0 ? l->view_dim : 1.0f) * brightness);
        draw_all_eyes(f, place(f, half_w, half_h, yaw, pitch), TEX_EYE0, true);
        glUniform1f(u_dim, brightness);
    }
    if (l->panel) {
        float half_w, half_h;
        panel_size(f, l->panel_aspect, &half_w, &half_h);
        glUniform1i(u_use_mask, l->panel_mask != NULL);
        if (l->panel_mask) {
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, tex[TEX_MASK]);
            glActiveTexture(GL_TEXTURE0);
        }
        draw_all_eyes(f, place(f, half_w, half_h, yaw, pitch), TEX_PANEL, false);
    }
}
