/* xr_present_indexed: an 8-bit indexed frame plus palette, drawn letterboxed (FLAT) or as a
 * world-fixed virtual screen in the plane of zero disparity (SBS/MONO). */
#include <string.h>

#include "gl_util.h"
#include "xr.h"

/* Fraction of the per-eye view (height, or width if narrower) the virtual screen fills. */
#define SCREEN_FILL 0.9f

static GLuint program, vao, index_tex[2], palette_tex;
static GLint u_mvp;
static int tex_w[2], tex_h[2];

static const char *vertex_src =
    "#version 300 es\n"
    "uniform mat4 mvp;\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));\n" /* triangle strip */
    "    uv = vec2(p.x, 1.0 - p.y);\n" /* row 0 of the frame at the top */
    "    gl_Position = mvp * vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char *fragment_src =
    "#version 300 es\n"
    "precision mediump float;\n"
    "uniform highp usampler2D screen;\n"
    "uniform sampler2D palette;\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    ivec2 size = textureSize(screen, 0);\n"
    "    ivec2 texel = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);\n"
    "    uint index = texelFetch(screen, texel, 0).r;\n"
    "    color = texelFetch(palette, ivec2(int(index), 0), 0);\n"
    "}\n";

static void init(void)
{
    program = gl_program(vertex_src, fragment_src);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "screen"), 0);
    glUniform1i(glGetUniformLocation(program, "palette"), 1);
    u_mvp = glGetUniformLocation(program, "mvp");
    glGenVertexArrays(1, &vao);

    GLuint tex[3];
    glGenTextures(3, tex);
    index_tex[0] = tex[0];
    index_tex[1] = tex[1];
    palette_tex = tex[2];
    for (int i = 0; i < 3; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
}

static void upload(int t, const unsigned char *pixels, int w, int h)
{
    glBindTexture(GL_TEXTURE_2D, index_tex[t]);
    if (w != tex_w[t] || h != tex_h[t]) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, w, h, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, pixels);
        tex_w[t] = w;
        tex_h[t] = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RED_INTEGER, GL_UNSIGNED_BYTE, pixels);
    }
}

void xr_present_indexed(const XrFrame *f, const unsigned char *pixels, int w, int h,
                        const unsigned char *palette_rgba, bool palette_changed, float aspect,
                        bool follow_yaw)
{
    const unsigned char *both[2] = {pixels, pixels};
    xr_present_indexed_eyes(f, both, w, h, palette_rgba, palette_changed, aspect, follow_yaw);
}

void xr_present_indexed_eyes(const XrFrame *f, const unsigned char *const pixels[2], int w, int h,
                             const unsigned char *palette_rgba, bool palette_changed, float aspect,
                             bool follow_yaw)
{
    if (!program) {
        init();
        palette_changed = true;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    /* Texture 1 only when the eyes differ; otherwise both eyes use texture 0. */
    bool stereo = f->mode != XR_FLAT && pixels[1] != pixels[0];
    glActiveTexture(GL_TEXTURE0);
    upload(0, pixels[0], w, h);
    if (stereo)
        upload(1, pixels[1], w, h);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, palette_tex);
    if (palette_changed)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, palette_rgba);

    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, f->width, f->height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program);
    glBindVertexArray(vao);

    if (f->mode == XR_FLAT) {
        /* Letterbox to `aspect` so the picture keeps its proportions. */
        int vw = f->width, vh = (int)(f->width / aspect);
        if (vh > f->height) {
            vh = f->height;
            vw = (int)(f->height * aspect);
        }
        mat4 id = mat4_identity();
        glUniformMatrix4fv(u_mvp, 1, GL_FALSE, id.m);
        glViewport((f->width - vw) / 2, (f->height - vh) / 2, vw, vh);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        return;
    }

    /* A quad at the screen distance, straight ahead of the recentered head; both eyes see it at
     * zero disparity, so it looks like a flat screen hanging in space. */
    float half_h = SCREEN_FILL * SDL_min(f->screen_half_h, f->screen_half_w / aspect);
    float half_w = half_h * aspect;
    mat4 model = mat4_identity();
    model.m[0] = half_w;
    model.m[5] = half_h;
    model.m[14] = -f->screen_dist;
    if (follow_yaw)
        model = mat4_mul(mat4_rot_y(f->yaw), model);
    for (int i = 0; i < f->eyes; i++) {
        const XrEye *e = &f->eye[i];
        mat4 mvp = mat4_mul(e->proj, mat4_mul(e->view, model));
        glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, index_tex[stereo ? e->index : 0]);
        glViewport(e->viewport[0], e->viewport[1], e->viewport[2], e->viewport[3]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}
