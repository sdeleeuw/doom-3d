/* Reference copy for the DOOM 3D project: tested on the XBX A01+; see ../SKILL.md. */
#include "stereo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imu.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#pragma GCC diagnostic pop

/* Debug: with STEREO_SCREENSHOT=path.png, frame 60 is saved and the program exits. */
static bool screenshot(const char *path, int w, int h) {
    unsigned char *px = malloc((size_t)w * h * 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    stbi_flip_vertically_on_write(1);
    bool ok = stbi_write_png(path, w, h, 4, px, w * 4);
    free(px);
    printf("Screenshot %s: %s\n", path, ok ? "saved" : "failed");
    return ok;
}

typedef struct {
    float ipd;   /* meters */
    float dist;  /* distance to virtual screen / convergence plane, meters */
    float hfov;  /* horizontal FOV per eye, radians */
    bool swap, mono, paused, tracking;
} Stereo;

static void print_state(const Stereo *s) {
    printf("IPD %.0f mm | screen distance %.2f m | FOV %.1f° | %s%s | tracking %s\n", s->ipd * 1000.0f, s->dist,
           s->hfov * 180.0f / (float)M_PI, s->mono ? "MONO" : "stereo", s->swap ? " (eyes swapped)" : "",
           s->tracking ? "on" : "off");
    fflush(stdout);
}

static SDL_DisplayID pick_display(int wanted_index) {
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    if (!ids || count == 0) {
        fprintf(stderr, "No displays found: %s\n", SDL_GetError());
        exit(1);
    }

    SDL_DisplayID by_mode = 0, by_name = 0;
    printf("Displays:\n");
    for (int i = 0; i < count; i++) {
        const char *name = SDL_GetDisplayName(ids[i]);
        const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(ids[i]);
        printf("  [%d] %-24s %dx%d @ %.0f Hz (scale %.2f)\n", i, name ? name : "?",
               m ? m->w : 0, m ? m->h : 0, m ? m->refresh_rate : 0.0f, m ? m->pixel_density : 0.0f);
        if (!by_mode && m && m->w == 2 * 1920 && m->h == 1080) by_mode = ids[i];
        if (!by_name && name && (SDL_strcasestr(name, "xbx") || SDL_strcasestr(name, "xreal") ||
                                 SDL_strcasestr(name, "nreal")))
            by_name = ids[i];
    }

    SDL_DisplayID chosen;
    if (wanted_index >= 0 && wanted_index < count) chosen = ids[wanted_index];
    else if (by_mode) chosen = by_mode;
    else if (by_name) chosen = by_name;
    else chosen = SDL_GetPrimaryDisplay();
    SDL_free(ids);

    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(chosen);
    printf("Chosen: %s\n", SDL_GetDisplayName(chosen));
    if (m && !(m->w == 3840 && m->h == 1080))
        printf("Note: this display runs at %dx%d, not 3840x1080. Are the glasses in 3D mode?\n", m->w, m->h);
    return chosen;
}

static SDL_Window *create_window(const char *title, SDL_DisplayID disp, bool fullscreen, int msaa) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, msaa > 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, msaa);

    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1920);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 540);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, fullscreen);
    SDL_Window *w = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    return w;
}

int stereo_run(const StereoApp *app, int argc, char **argv) {
    int display_index = -1;
    bool fullscreen = true;
    Stereo st = {.ipd = 0.063f, .dist = 3.0f, .hfov = 42.2f * (float)M_PI / 180.0f, .tracking = true};
    bool use_imu = true;
    const char *imu_axes = NULL;
    int msaa = 4;

    for (int i = 1; i < argc; i++) {
        int used;
        if (!strcmp(argv[i], "--display") && i + 1 < argc) display_index = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--windowed")) fullscreen = false;
        else if (!strcmp(argv[i], "--ipd") && i + 1 < argc) st.ipd = (float)atof(argv[++i]) / 1000.0f;
        else if (!strcmp(argv[i], "--dist") && i + 1 < argc) st.dist = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--fov") && i + 1 < argc) st.hfov = (float)atof(argv[++i]) * (float)M_PI / 180.0f;
        else if (!strcmp(argv[i], "--no-imu")) use_imu = false;
        else if (!strcmp(argv[i], "--imu-axes") && i + 1 < argc) imu_axes = argv[++i];
        else if (!strcmp(argv[i], "--msaa") && i + 1 < argc) msaa = atoi(argv[++i]);
        else if (app->option && (used = app->option(app->user, argc, argv, i)) > 0) i += used - 1;
        else {
            fprintf(stderr, "Usage: %s [--display N] [--windowed] [--ipd MM] [--dist M] [--fov DEGREES] "
                            "[--no-imu] [--imu-axes S] [--msaa N]%s%s\n", argv[0], app->usage ? " " : "", app->usage ? app->usage : "");
            return 1;
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    printf("Video driver: %s\n", SDL_GetCurrentVideoDriver());

    SDL_DisplayID disp = pick_display(display_index);
    SDL_Window *win = create_window(app->title, disp, fullscreen, msaa);
    if (!win && msaa) win = create_window(app->title, disp, fullscreen, 0); /* retry without MSAA */
    if (!win) {
        fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) {
        fprintf(stderr, "GL context failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    SDL_HideCursor();
    printf("GL: %s / %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);

    if (app->init && !app->init(app->user)) {
        SDL_GL_DestroyContext(ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    Imu *imu = use_imu ? imu_open(imu_axes) : NULL;
    st.tracking = imu != NULL;
    print_state(&st);

    const char *shot_path = getenv("STEREO_SCREENSHOT");
    int frame = 0;

    /* Debug: with STEREO_STATS=1, print frames per second and the slowest frame time every 2 s. */
    bool stats = getenv("STEREO_STATS") != NULL;
    Uint64 stats_t0 = SDL_GetTicksNS(), prev_frame = stats_t0, worst = 0;
    int stats_frames = 0;

    double t = 0.0;
    Uint64 last = SDL_GetTicksNS();
    bool running = true;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            else if (e.type == SDL_EVENT_KEY_DOWN) {
                if (app->key && app->key(app->user, e.key.key)) continue;
                switch (e.key.key) {
                case SDLK_ESCAPE: case SDLK_Q: running = false; break;
                case SDLK_LEFT:  st.ipd = SDL_max(0.0f, st.ipd - 0.001f); print_state(&st); break;
                case SDLK_RIGHT: st.ipd += 0.001f; print_state(&st); break;
                case SDLK_UP: case SDLK_PAGEUP: st.dist += 0.25f; print_state(&st); break;
                case SDLK_DOWN: case SDLK_PAGEDOWN: st.dist = SDL_max(0.5f, st.dist - 0.25f); print_state(&st); break;
                case SDLK_S:     st.swap = !st.swap; print_state(&st); break;
                case SDLK_M:     st.mono = !st.mono; print_state(&st); break;
                case SDLK_SPACE: st.paused = !st.paused; break;
                case SDLK_R:     if (imu) imu_recenter(imu); break;
                case SDLK_T:     st.tracking = imu && !st.tracking; print_state(&st); break;
                case SDLK_F:
                    fullscreen = !fullscreen;
                    SDL_SetWindowFullscreen(win, fullscreen);
                    break;
                default: break;
                }
            }
        }

        Uint64 now = SDL_GetTicksNS();
        double dt = (double)(now - last) / 1e9;
        if (st.paused) dt = 0.0;
        t += dt;
        last = now;
        if (app->update) app->update(app->user, t, dt);

        int pw, ph;
        SDL_GetWindowSizeInPixels(win, &pw, &ph);
        int eye_w = pw / 2;
        float aspect = (float)eye_w / (float)ph;

        /* Dimensions of the virtual screen at distance st.dist. */
        float half_w = st.dist * tanf(st.hfov * 0.5f);
        float half_h = half_w / aspect;
        const float znear = 0.05f, zfar = 200.0f;

        /* Head orientation: the world rotates opposite to your head. */
        float head_q[4] = {1, 0, 0, 0};
        if (imu && st.tracking && imu_ready(imu)) imu_get_orientation(imu, head_q);
        mat4 head = mat4_from_quat(head_q, false);
        mat4 head_inv = mat4_from_quat(head_q, true);

        for (int i = 0; i < 2; i++) {
            float ex = st.mono ? 0.0f : (i == 0 ? -0.5f : 0.5f) * st.ipd;
            int slot = st.swap ? 1 - i : i;

            glViewport(slot * eye_w, 0, eye_w, ph);
            glScissor(slot * eye_w, 0, eye_w, ph);
            glClearColor(app->clear[0], app->clear[1], app->clear[2], 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            /* Off-axis frustum: the screen plane is at the same place for both eyes. */
            float k = znear / st.dist;
            StereoEye eye = {.index = i, .head_rot = head, .znear = znear, .zfar = zfar, .screen_dist = st.dist};
            eye.frustum[0] = (-half_w - ex) * k;
            eye.frustum[1] = (half_w - ex) * k;
            eye.frustum[2] = -half_h * k;
            eye.frustum[3] = half_h * k;
            eye.proj = mat4_frustum(eye.frustum[0], eye.frustum[1], eye.frustum[2], eye.frustum[3], znear, zfar);
            /* Eyes live in the head coordinate system: first world -> head, then eye offset. */
            eye.view = mat4_mul(mat4_translate(-ex, 0.0f, 0.0f), head_inv);
            for (int c = 0; c < 3; c++) eye.pos[c] = head.m[c] * ex;

            app->draw(app->user, &eye);
        }

        if (shot_path && ++frame == 60) {
            glDisable(GL_SCISSOR_TEST);
            screenshot(shot_path, pw, ph);
            running = false;
        }
        SDL_GL_SwapWindow(win);

        if (stats) {
            Uint64 tnow = SDL_GetTicksNS();
            if (tnow - prev_frame > worst) worst = tnow - prev_frame;
            prev_frame = tnow;
            stats_frames++;
            if (tnow - stats_t0 >= 2000000000ull) {
                double secs = (double)(tnow - stats_t0) / 1e9;
                printf("stats: %.1f fps | slowest frame %.1f ms | %dx%d\n", stats_frames / secs, worst / 1e6, pw, ph);
                fflush(stdout);
                stats_t0 = tnow;
                stats_frames = 0;
                worst = 0;
            }
        }
    }

    if (app->quit) app->quit(app->user);
    imu_close(imu);
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
