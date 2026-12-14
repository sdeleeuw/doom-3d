/* Tests src/xr without DOOM: coloured squares at 1, 3 and 8 m plus a ring of pillars around you.
 * With the glasses in 3D mode the near square should float in front of the screen plane and the
 * far one behind it; with tracking, everything stays put when you turn your head.
 *
 *   make xr-test && ./build/xr_test [-flat | -sbs] [-noimu] [-display n]
 * Esc quits; the xr hotkeys (Home, End, PgUp/PgDn, Insert) work as in DOOM.
 * DOOM3D_SCREENSHOT=file.png saves frame 30 and quits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xr/gl_util.h"
#include "xr/xr.h"

static const char *vs =
    "#version 300 es\n"
    "uniform mat4 mvp;\n"
    "void main() {\n"
    "    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;\n"
    "    gl_Position = mvp * vec4(p, 0.0, 1.0);\n"
    "}\n";

static const char *fs =
    "#version 300 es\n"
    "precision mediump float;\n"
    "uniform vec3 color;\n"
    "out vec4 out_color;\n"
    "void main() { out_color = vec4(color, 1.0); }\n";

typedef struct {
    float x, y, z, half, yaw;
    float rgb[3];
} Quad;

int main(int argc, char **argv)
{
    XrConfig cfg = xr_default_config();
    cfg.mode = XR_AUTO;
    cfg.title = "xr test";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-flat"))
            cfg.mode = XR_FLAT;
        else if (!strcmp(argv[i], "-sbs"))
            cfg.mode = XR_SBS;
        else if (!strcmp(argv[i], "-noimu"))
            cfg.use_imu = false;
        else if (!strcmp(argv[i], "-display") && i + 1 < argc)
            cfg.display = atoi(argv[++i]);
    }
    if (!SDL_Init(SDL_INIT_VIDEO) || !xr_init(&cfg))
        return 1;

    Quad quads[16] = {
        {0.0f, -0.2f, -1.0f, 0.10f, 0, {1.0f, 0.3f, 0.3f}}, /* near: in front of the screen */
        {0.6f, 0.0f, -3.0f, 0.30f, 0, {0.3f, 1.0f, 0.3f}},  /* in the screen plane */
        {-1.5f, 0.5f, -8.0f, 0.80f, 0, {0.3f, 0.5f, 1.0f}}, /* far: behind it */
    };
    int n = 3;
    for (int i = 0; i < 12; i++, n++) { /* pillars every 30 degrees, 4 m away */
        float a = (float)i * (float)M_PI / 6.0f;
        quads[n] = (Quad){-4.0f * sinf(a), 0.0f, -4.0f * cosf(a), 0.25f, a, {0.8f, 0.8f, 0.2f}};
        if (i == 0)
            quads[n].rgb[1] = 0.4f; /* the one straight ahead is orange */
    }

    GLuint prog = gl_program(vs, fs);
    GLint u_mvp = glGetUniformLocation(prog, "mvp"), u_color = glGetUniformLocation(prog, "color");
    GLuint vao;
    glGenVertexArrays(1, &vao);

    const char *shot = getenv("DOOM3D_SCREENSHOT");
    for (int frame = 1, running = 1; running; frame++) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (xr_handle_event(&e))
                continue;
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE))
                running = false;
        }

        XrFrame f;
        xr_begin_frame(&f);
        glViewport(0, 0, f.width, f.height);
        glClearColor(0.05f, 0.05f, 0.08f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glUseProgram(prog);
        glBindVertexArray(vao);
        for (int i = 0; i < f.eyes; i++) {
            const XrEye *eye = &f.eye[i];
            glViewport(eye->viewport[0], eye->viewport[1], eye->viewport[2], eye->viewport[3]);
            mat4 vp = mat4_mul(eye->proj, eye->view);
            for (int q = 0; q < n; q++) {
                mat4 model = mat4_mul(mat4_translate(quads[q].x, quads[q].y, quads[q].z),
                                      mat4_mul(mat4_rot_y(quads[q].yaw), mat4_scale(quads[q].half)));
                mat4 mvp = mat4_mul(vp, model);
                glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
                glUniform3fv(u_color, 1, quads[q].rgb);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            }
        }
        if (shot && frame == 30) {
            printf("Screenshot %s: %s\n", shot, xr_write_screenshot(shot) ? "saved" : "FAILED");
            running = false;
        }
        xr_end_frame();
    }
    xr_shutdown();
    SDL_Quit();
    return 0;
}
