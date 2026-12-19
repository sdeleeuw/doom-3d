/* Library version of the reference stereo.c: same display choice, projection and hotkey
 * behaviour, but the caller owns the main loop. */
#include "xr.h"

#include <stdio.h>
#include <stdlib.h>

#include "gl_util.h"
#include "imu.h"

#include <stb_image_write.h>

#define IPD_MIN 0.050f
#define IPD_MAX 0.075f

static struct {
    XrConfig cfg;
    XrMode mode;
    SDL_Window *win;
    SDL_GLContext ctx;
    Imu *imu;
    bool tracking;
    int imu_tries; /* left to open the sensor again (reopen_imu) */
    Uint64 imu_next_try;
    float ipd, dist, hfov;
    bool stats;
    Uint64 stats_t0, prev_frame, worst;
    int stats_frames;
    /* Latency from reading the head orientation (xr_begin_frame) to the return of the swap. */
    Uint64 sample_t, latency_sum, latency_max;
    float yaw, pitch, roll; /* last frame, for the stats line */
    bool frame_tracking;
} xr;

static void head_angles(const mat4 *m, float *yaw, float *pitch, float *roll);

XrConfig xr_default_config(void)
{
    return (XrConfig){
        .mode = XR_FLAT,
        .ipd_m = 0.063f,
        .screen_dist_m = 3.0f,
        .fov_deg = 42.2f,
        .use_imu = true,
        .msaa = 4,
        .display = -1,
        .window_w = 960,
        .window_h = 720,
        .title = "xr",
    };
}

static void print_state(void)
{
    static const char *names[] = {"auto", "flat", "SBS", "mono"};
    printf("xr: %s | IPD %.0f mm | screen distance %.2f m | FOV %.1f° | tracking %s\n", names[xr.mode],
           xr.ipd * 1000.0f, xr.dist, xr.hfov * 180.0f / (float)M_PI, xr.tracking ? "on" : "off");
    fflush(stdout);
}

/* The glasses in 3D mode: a 3840x1080 mode, else a display named like them (2D mode). */
static SDL_DisplayID find_glasses(int wanted_index, bool *in_3d_mode, bool verbose)
{
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    SDL_DisplayID by_mode = 0, by_name = 0, chosen = 0;
    for (int i = 0; ids && i < count; i++) {
        const char *name = SDL_GetDisplayName(ids[i]);
        const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(ids[i]);
        if (verbose)
            printf("xr: display [%d] %-24s %dx%d @ %.0f Hz\n", i, name ? name : "?", m ? m->w : 0, m ? m->h : 0,
                   m ? m->refresh_rate : 0.0f);
        if (!by_mode && m && m->w == 3840 && m->h == 1080)
            by_mode = ids[i];
        if (!by_name && name &&
            (SDL_strcasestr(name, "xbx") || SDL_strcasestr(name, "xreal") || SDL_strcasestr(name, "nreal")))
            by_name = ids[i];
    }
    if (wanted_index >= 0 && wanted_index < count)
        chosen = ids[wanted_index];
    else if (by_mode)
        chosen = by_mode;
    else
        chosen = by_name;
    SDL_free(ids);

    const SDL_DisplayMode *m = chosen ? SDL_GetCurrentDisplayMode(chosen) : NULL;
    *in_3d_mode = m && m->w == 3840 && m->h == 1080;
    return chosen;
}

static SDL_Window *create_window(SDL_DisplayID disp, int w, int h, bool fullscreen, int msaa)
{
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, msaa > 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, msaa);

    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, xr.cfg.title);
    if (disp) {
        SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
        SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    }
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, fullscreen);
    SDL_Window *win = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    return win;
}

bool xr_init(const XrConfig *cfg)
{
    xr.cfg = *cfg;
    xr.ipd = SDL_clamp(cfg->ipd_m, IPD_MIN, IPD_MAX);
    xr.dist = cfg->screen_dist_m;
    xr.hfov = cfg->fov_deg * (float)M_PI / 180.0f;
    xr.stats = getenv("DOOM3D_STATS") != NULL;

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        fprintf(stderr, "xr: SDL video: %s\n", SDL_GetError());
        return false;
    }

    SDL_DisplayID disp = 0;
    xr.mode = cfg->mode;
    if (xr.mode != XR_FLAT) {
        bool in_3d = false;
        disp = find_glasses(cfg->display, &in_3d, true);
        if (xr.mode == XR_AUTO) {
            xr.mode = in_3d ? XR_SBS : XR_FLAT;
            if (!in_3d)
                printf("xr: no display at 3840x1080 (glasses absent or in 2D mode): using a normal window\n");
        } else if (!disp) {
            printf("xr: glasses not found: using a normal window\n");
            xr.mode = XR_FLAT;
        } else if (!in_3d) {
            printf("xr: the glasses are not at 3840x1080; switch them to 3D mode\n");
        }
    }

    bool stereo = xr.mode != XR_FLAT;
    /* Can't be changed later, so also for a window when the glasses are there but still in 2D mode. */
    int msaa = disp ? cfg->msaa : 0;
    for (;; msaa = 0) {
        xr.win = stereo ? create_window(disp, 1920, 540, true, msaa)
                        : create_window(0, cfg->window_w, cfg->window_h, cfg->fullscreen, msaa);
        if (xr.win || !msaa)
            break;
    }
    if (!xr.win) {
        fprintf(stderr, "xr: window creation failed: %s\n", SDL_GetError());
        return false;
    }
    xr.ctx = SDL_GL_CreateContext(xr.win);
    if (!xr.ctx) {
        fprintf(stderr, "xr: GL context failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_MakeCurrent(xr.win, xr.ctx);
    SDL_GL_SetSwapInterval(1);
    if (stereo)
        SDL_HideCursor();

    if (stereo && cfg->use_imu)
        xr.imu = imu_open(cfg->imu_axes);
    xr.tracking = xr.imu != NULL;
    xr.stats_t0 = xr.prev_frame = SDL_GetTicksNS();
    print_state();
    return true;
}

void xr_shutdown(void)
{
    imu_close(xr.imu);
    xr.imu = NULL;
    if (xr.ctx)
        SDL_GL_DestroyContext(xr.ctx);
    if (xr.win)
        SDL_DestroyWindow(xr.win);
    xr.ctx = NULL;
    xr.win = NULL;
}

SDL_Window *xr_window(void)
{
    return xr.win;
}

XrConfig xr_current_config(void)
{
    XrConfig c = xr.cfg;
    c.ipd_m = xr.ipd;
    c.screen_dist_m = xr.dist;
    return c;
}

void xr_recenter(void)
{
    if (xr.imu)
        imu_recenter(xr.imu);
}

#define IMU_TRIES 5
#define IMU_RETRY_NS (2 * SDL_NS_PER_SECOND)

/* When the sensor drops out, or isn't there yet when the display is, open it again once it is back. */
static void reopen_imu(void)
{
    if (xr.imu && !imu_alive(xr.imu)) {
        imu_close(xr.imu);
        xr.imu = NULL;
        xr.imu_tries = IMU_TRIES;
        xr.imu_next_try = SDL_GetTicksNS() + IMU_RETRY_NS;
    }
    if (xr.imu || !xr.imu_tries || SDL_GetTicksNS() < xr.imu_next_try)
        return;
    if (imu_present()) {
        xr.imu_tries--;
        xr.imu = imu_open(xr.cfg.imu_axes);
    }
    xr.imu_next_try = SDL_GetTicksNS() + IMU_RETRY_NS;
    if (xr.imu) {
        xr.imu_tries = 0;
        xr.tracking = true;
    }
}

static void enter_stereo(SDL_DisplayID disp)
{
    /* Moving the window first makes SDL pick that display for fullscreen (also on Wayland). */
    SDL_SetWindowFullscreen(xr.win, false);
    SDL_SetWindowPosition(xr.win, SDL_WINDOWPOS_CENTERED_DISPLAY(disp), SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    SDL_SetWindowFullscreenMode(xr.win, NULL);
    SDL_SetWindowFullscreen(xr.win, true);
    SDL_HideCursor();
    if (!xr.imu && xr.cfg.use_imu) {
        xr.imu = imu_open(xr.cfg.imu_axes);
        xr.tracking = xr.imu != NULL;
        xr.imu_tries = xr.imu ? 0 : IMU_TRIES;
        xr.imu_next_try = SDL_GetTicksNS() + IMU_RETRY_NS;
    }
}

static void leave_stereo(void)
{
    SDL_SetWindowFullscreen(xr.win, xr.cfg.fullscreen);
    if (!xr.cfg.fullscreen)
        SDL_SetWindowSize(xr.win, xr.cfg.window_w, xr.cfg.window_h);
    SDL_ShowCursor();
    /* Closed so that plugging the glasses back in opens the new device. */
    imu_close(xr.imu);
    xr.imu = NULL;
    xr.imu_tries = 0;
    xr.tracking = false;
}

/* With XR_AUTO (-xr) the output follows the glasses during play: SBS while a 3840x1080 display
 * exists, a normal window when they are unplugged or switched to 2D mode. Forced modes stay put. */
static void follow_glasses(void)
{
    if (xr.cfg.mode != XR_AUTO)
        return;
    bool in_3d = false;
    SDL_DisplayID disp = find_glasses(xr.cfg.display, &in_3d, false);
    XrMode want = in_3d ? XR_SBS : XR_FLAT;
    if (want == xr.mode)
        return;
    xr.mode = want;
    if (want == XR_SBS) {
        printf("xr: glasses in 3D mode found: switching to SBS\n");
        enter_stereo(disp);
    } else {
        printf("xr: glasses gone or in 2D mode: switching to a normal window\n");
        leave_stereo();
    }
    print_state();
}

bool xr_head_yaw(float *yaw, unsigned *epoch)
{
    if (xr.mode == XR_FLAT || !xr.imu || !xr.tracking || !imu_ready(xr.imu))
        return false;
    float q[4];
    imu_get_pose(xr.imu, q, epoch);
    mat4 head = mat4_from_quat(q, false);
    float pitch, roll;
    head_angles(&head, yaw, &pitch, &roll);
    return true;
}

bool xr_handle_event(const SDL_Event *e)
{
    if (e->type >= SDL_EVENT_DISPLAY_FIRST && e->type <= SDL_EVENT_DISPLAY_LAST) {
        follow_glasses();
        return false;
    }
    if (e->type != SDL_EVENT_KEY_DOWN)
        return false;
    switch (e->key.key) {
    case SDLK_HOME:
        xr_recenter();
        return true;
    case SDLK_END:
        xr.tracking = xr.imu && !xr.tracking;
        break;
    case SDLK_PAGEUP:
        xr.ipd = SDL_min(IPD_MAX, xr.ipd + 0.001f);
        break;
    case SDLK_PAGEDOWN:
        xr.ipd = SDL_max(IPD_MIN, xr.ipd - 0.001f);
        break;
    default:
        return false;
    }
    print_state();
    return true;
}

/* Euler angles for R = Ry(yaw) * Rx(pitch) * Rz(roll); m is column-major. */
static void head_angles(const mat4 *m, float *yaw, float *pitch, float *roll)
{
#define R(row, col) m->m[(col) * 4 + (row)]
    *pitch = asinf(SDL_clamp(-R(1, 2), -1.0f, 1.0f));
    *yaw = atan2f(R(0, 2), R(2, 2));
    *roll = atan2f(R(1, 0), R(1, 1));
#undef R
}

void xr_begin_frame(XrFrame *f)
{
    reopen_imu();
    int pw, ph;
    SDL_GetWindowSizeInPixels(xr.win, &pw, &ph);
    *f = (XrFrame){.mode = xr.mode, .width = pw, .height = ph, .screen_dist = xr.dist};
    f->head_q[0] = 1.0f;
    f->tracking = xr.imu && xr.tracking && imu_ready(xr.imu);
    if (f->tracking)
        imu_get_orientation(xr.imu, f->head_q);
    xr.sample_t = SDL_GetTicksNS();
    mat4 head = mat4_from_quat(f->head_q, false);
    mat4 head_inv = mat4_from_quat(f->head_q, true);
    head_angles(&head, &f->yaw, &f->pitch, &f->roll);
    xr.yaw = f->yaw;
    xr.pitch = f->pitch;
    xr.roll = f->roll;
    xr.frame_tracking = f->tracking;

    const float znear = 0.05f, zfar = 1000.0f;
    float k = znear / xr.dist;
    f->eyes = xr.mode == XR_FLAT ? 1 : 2;
    int eye_w = pw / f->eyes;
    float aspect = (float)eye_w / (float)SDL_max(ph, 1);
    f->screen_half_w = xr.dist * tanf(xr.hfov * 0.5f);
    f->screen_half_h = f->screen_half_w / aspect;

    if (xr.mode == XR_FLAT) {
        f->eye[0] = (XrEye){
            .viewport = {0, 0, pw, ph},
            .proj = mat4_frustum(-f->screen_half_w * k, f->screen_half_w * k, -f->screen_half_h * k,
                                 f->screen_half_h * k, znear, zfar),
            .view = head_inv,
        };
        return;
    }

    for (int i = 0; i < 2; i++) {
        float ex = xr.mode == XR_MONO ? 0.0f : (i == 0 ? -0.5f : 0.5f) * xr.ipd;
        XrEye *e = &f->eye[i];
        e->viewport[0] = i * eye_w;
        e->viewport[1] = 0;
        e->viewport[2] = eye_w;
        e->viewport[3] = ph;
        /* Off-axis frustum: the screen plane is at the same place for both eyes. */
        e->proj = mat4_frustum((-f->screen_half_w - ex) * k, (f->screen_half_w - ex) * k, -f->screen_half_h * k,
                               f->screen_half_h * k, znear, zfar);
        /* Eyes live in head space: first world -> head, then the eye offset. */
        e->view = mat4_mul(mat4_translate(-ex, 0.0f, 0.0f), head_inv);
        for (int c = 0; c < 3; c++)
            e->pos[c] = head.m[c] * ex;
    }
}

static const char *(*stats_hook)(void);

void xr_set_stats_hook(const char *(*hook)(void))
{
    stats_hook = hook;
}

void xr_end_frame(void)
{
    SDL_GL_SwapWindow(xr.win);
    if (!xr.stats)
        return;
    Uint64 now = SDL_GetTicksNS();
    Uint64 latency = now - xr.sample_t;
    xr.latency_sum += latency;
    if (latency > xr.latency_max)
        xr.latency_max = latency;
    if (now - xr.prev_frame > xr.worst)
        xr.worst = now - xr.prev_frame;
    xr.prev_frame = now;
    xr.stats_frames++;
    if (now - xr.stats_t0 >= 2 * SDL_NS_PER_SECOND) {
        double secs = (double)(now - xr.stats_t0) / 1e9;
        const float r2d = 180.0f / (float)M_PI;
        printf("stats: %.1f fps | slowest frame %.1f ms | sample to swap %.1f ms (max %.1f)", xr.stats_frames / secs,
               xr.worst / 1e6, xr.latency_sum / 1e6 / SDL_max(xr.stats_frames, 1), xr.latency_max / 1e6);
        if (xr.frame_tracking)
            printf(" | head yaw %+6.1f° pitch %+6.1f° roll %+6.1f°", xr.yaw * r2d, xr.pitch * r2d, xr.roll * r2d);
        if (stats_hook)
            printf(" | %s", stats_hook());
        printf("\n");
        fflush(stdout);
        xr.stats_t0 = now;
        xr.stats_frames = 0;
        xr.worst = 0;
        xr.latency_sum = xr.latency_max = 0;
    }
}

bool xr_write_screenshot(const char *path)
{
    int w, h;
    SDL_GetWindowSizeInPixels(xr.win, &w, &h);
    unsigned char *px = malloc((size_t)w * h * 4);
    if (!px)
        return false;
    /* A multisampled back buffer can't be read directly (GLES 3): resolve it into a plain one. */
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLE_BUFFERS, &samples);
    GLuint fbo = 0, rb = 0;
    if (samples > 0) {
        glGenRenderbuffers(1, &rb);
        glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    }
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    if (fbo) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteRenderbuffers(1, &rb);
    }
    stbi_flip_vertically_on_write(1);
    bool ok = stbi_write_png(path, w, h, 4, px, w * 4);
    free(px);
    return ok;
}
