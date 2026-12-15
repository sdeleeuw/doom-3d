// Video and input (replaces linuxdoom-1.10/i_video.c). Window, GL context, display choice and
// head tracking live in src/xr; the 8-bit frame is handed to xr_present_indexed, which turns it
// into colour with a palette lookup in the shader, so palette flashes (I_SetPalette) cost nothing.
//
// Options (they override the xr_* settings in default.cfg, which hotkey changes are saved to):
//   -xr                 on the glasses in SBS if they are in 3D mode, otherwise a window (xr_mode
//                       "auto", the default)
//   -flat, -fullscreen, -1 .. -6 (window scale)   ordinary window ("flat")
//   -gpu, -software     3D view from the GPU renderer (epic 04, xr_renderer "gpu", the default) or
//                       the original software renderer ("software"); -headless is always software
//   -sbs, -mono         force stereo / same image for both eyes on the glasses
//   -noimu              no head tracking (xr_imu)
//   -headaim, -noheadaim  turning your head turns the player (xr_head_aim; task 02.3, variant A)
//   -ipd <mm>, -dist <m>, -fov <deg>   xr_ipd_mm, xr_screen_dist_cm, xr_fov_tenths
//   -scale <units per m>  xr_world_scale
//   -depth <factor>     xr_depth_tenths: eye separation as a multiple of the IPD (default 1)
//   -display <n>        display index for the glasses (default: found automatically)
//   -msaa <samples>     anti-aliasing in stereo modes (default 4 with the GPU renderer, else 0)
//   -crosshair, -nocrosshair   xr_crosshair: a dot where shots go (GPU renderer)
//   -depthsprites, -nodepthsprites   xr_depth_sprites (default off): sprites with depth from
//                       cache/depth_sprites (GPU renderer; Delete toggles); -depthdir <dir> to load
//                       them from elsewhere
//   -flash <percent>    xr_flash_percent: strength of the red and yellow flashes on the glasses
//   -headless           no window at all (tests)
// DOOM3D_SCREENSHOT=file.png writes frame DOOM3D_SCREENSHOT_FRAME (default 60) as PNG and quits,
// so output can be checked without looking at the screen. DOOM3D_SCREENSHOT_TIC=n takes the first
// frame of game tic n instead: the same game state whatever the frame rate. Alt+Enter toggles
// fullscreen (window mode). The xr hotkeys (Home, End, PgUp/PgDn, Insert) are described in src/xr/xr.h.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "d_main.h"
#include "doomdef.h"
#include "doomstat.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "r_main.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "platform/platform.h"
#include "gl/level.h"
#include "stereo_sw.h"

// After the DOOM headers: <stdbool.h> (via SDL) then redefines true/false as macros with the
// same values as DOOM's boolean enum, instead of breaking the enum definition.
#include <SDL3/SDL.h>

#include "stb_image_write.h"
#include "xr/xr.h"

// Vanilla DOOM was shown at 320x200 on a 4:3 screen: pixels 1.2 times taller than wide.
#define DISPLAY_HEIGHT 240
#define DISPLAY_ASPECT ((float)SCREENWIDTH / DISPLAY_HEIGHT)

static boolean headless;
static SDL_Window *window;
static XrMode xr_mode;

// Settings in default.cfg (see defaults[] in m_misc.c).
char *xr_cfg_mode;
int xr_cfg_ipd_mm, xr_cfg_screen_dist_cm, xr_cfg_fov_tenths, xr_cfg_imu, xr_cfg_head_aim;
char *xr_cfg_renderer; // "gpu" or "software"
int xr_cfg_flash_percent; // task 04.9
int xr_cfg_crosshair;     // task 04.7
int xr_cfg_depth_sprites; // task 05.4
int xr_cfg_world_scale; // map units per metre (decision B5): sets the eye separation in the map
int xr_cfg_depth_tenths; // stereo strength: the eyes are rendered this many tenths of the IPD apart
char *xr_cfg_imu_axes;
static byte palette_rgba[256 * 4];
static boolean palette_dirty = true;
static boolean mouse_grabbed;
static boolean keys_down[256];
static int mouse_buttons;
static float mouse_dx, mouse_dy;
static const char *shot_path;
static int shot_frame = 60, frame_count;
static int shot_tic = -1; // DOOM3D_SCREENSHOT_TIC: at the first frame of this game tic instead
static boolean have_frame;
static boolean have_stereo;      // the last frame has a stereo 3D view (stereo_sw.c)
static d3_stereo_frame_t stereo; // ... and this is it
static boolean stereo_shot;      // headless -sbs: render in stereo; screenshots show both eyes
static float eye_aspect = 16.0f / 9.0f;
static boolean head_aim;
#define MIN_FRAME_NS (SDL_NS_PER_SECOND / 250)
// Fake head for tests: DOOM3D_FAKE_HEAD_YAW=<deg/s> turns steadily, DOOM3D_FAKE_HEAD_PITCH and
// DOOM3D_FAKE_HEAD_ROLL=<deg> hold an angle. Any of them implies head aim.
static boolean fake_head;
static float fake_head_rate, fake_head_pitch, fake_head_roll;

// Value of "-name <number>", or `def` when absent.
static float arg_float(const char *name, float def)
{
    int p = M_CheckParm((char *)name);
    return (p && p < myargc - 1) ? (float)atof(myargv[p + 1]) : def;
}

static XrMode parse_mode(const char *name)
{
    static const char *names[] = {"auto", "flat", "sbs", "mono"}; // same order as XrMode
    for (int i = 0; i < 4; i++)
        if (name && !strcasecmp(name, names[i]))
            return (XrMode)i;
    fprintf(stderr, "xr_mode \"%s\" unknown (auto, flat, sbs, mono): using flat\n", name ? name : "");
    return XR_FLAT;
}

static int world_scale = 32;
#define WORLD_SCALE_MIN 8
#define WORLD_SCALE_MAX 64
static int depth_tenths = 10;
#define DEPTH_MIN 10
#define DEPTH_MAX 80

// After an xr hotkey: store the new values for M_SaveDefaults and show them in the game.
static void xr_hotkey_used(SDL_Keycode key)
{
    static char msg[80];
    XrConfig c = xr_current_config();
    xr_cfg_ipd_mm = (int)lroundf(c.ipd_m * 1000.0f);
    xr_cfg_screen_dist_cm = (int)lroundf(c.screen_dist_m * 100.0f);
    if (key == SDLK_HOME)
        snprintf(msg, sizeof msg, "VIEW RECENTERED");
    else if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN)
        snprintf(msg, sizeof msg, "IPD %d MM", xr_cfg_ipd_mm);
    else
        return;
    players[consoleplayer].message = msg;
}

void I_InitGraphics(void)
{
    static boolean initialized;
    if (initialized)
        return;
    initialized = true;

    shot_path = getenv("DOOM3D_SCREENSHOT");
    const char *frame = getenv("DOOM3D_SCREENSHOT_FRAME");
    if (frame)
        shot_frame = atoi(frame);
    const char *tic = getenv("DOOM3D_SCREENSHOT_TIC");
    if (tic)
        shot_tic = atoi(tic);

    const char *fake_yaw = getenv("DOOM3D_FAKE_HEAD_YAW");
    const char *fake_pitch = getenv("DOOM3D_FAKE_HEAD_PITCH");
    const char *fake_roll = getenv("DOOM3D_FAKE_HEAD_ROLL");
    fake_head = fake_yaw || fake_pitch || fake_roll;
    const float d2r = (float)M_PI / 180.0f;
    fake_head_rate = fake_yaw ? (float)atof(fake_yaw) * d2r : 0.0f;
    fake_head_pitch = fake_pitch ? (float)atof(fake_pitch) * d2r : 0.0f;
    fake_head_roll = fake_roll ? (float)atof(fake_roll) * d2r : 0.0f;
    head_aim = (xr_cfg_head_aim || M_CheckParm("-headaim")) && !M_CheckParm("-noheadaim");
    if (fake_head)
        head_aim = true;

    headless = M_CheckParm("-headless") != 0;
    if (headless) {
        stereo_shot = M_CheckParm("-sbs") != 0;
        return;
    }

    int scale = 3;
    for (int s = 1; s <= 6; s++) {
        char opt[4] = {'-', (char)('0' + s), 0};
        if (M_CheckParm(opt))
            scale = s;
    }

    XrConfig cfg = xr_default_config();
    cfg.mode = parse_mode(xr_cfg_mode);
    if (M_CheckParm("-flat"))
        cfg.mode = XR_FLAT;
    else if (M_CheckParm("-mono"))
        cfg.mode = XR_MONO;
    else if (M_CheckParm("-sbs"))
        cfg.mode = XR_SBS;
    else if (M_CheckParm("-xr"))
        cfg.mode = XR_AUTO;
    cfg.use_imu = xr_cfg_imu && !M_CheckParm("-noimu");
    cfg.imu_axes = xr_cfg_imu_axes;
    cfg.ipd_m = arg_float("-ipd", (float)xr_cfg_ipd_mm) / 1000.0f;
    cfg.screen_dist_m = arg_float("-dist", xr_cfg_screen_dist_cm / 100.0f);
    cfg.fov_deg = arg_float("-fov", xr_cfg_fov_tenths / 10.0f);
    world_scale = (int)arg_float("-scale", (float)xr_cfg_world_scale);
    world_scale = world_scale < WORLD_SCALE_MIN ? WORLD_SCALE_MIN : world_scale > WORLD_SCALE_MAX ? WORLD_SCALE_MAX : world_scale;
    depth_tenths = (int)lroundf(arg_float("-depth", xr_cfg_depth_tenths / 10.0f) * 10.0f);
    depth_tenths = depth_tenths < DEPTH_MIN ? DEPTH_MIN : depth_tenths > DEPTH_MAX ? DEPTH_MAX : depth_tenths;
    cfg.display = (int)arg_float("-display", -1);
    // A flat textured quad gains nothing from MSAA; the GPU renderer's 3D edges do (task 04.10).
    cfg.msaa = (int)arg_float("-msaa", I_WorldGL() ? 4.0f : 0.0f);
    cfg.fullscreen = M_CheckParm("-fullscreen") != 0;
    cfg.window_w = SCREENWIDTH * scale;
    cfg.window_h = DISPLAY_HEIGHT * scale;
    cfg.title = "DOOM 3D";
    if (!xr_init(&cfg))
        I_Error("Video initialisation failed: %s", SDL_GetError());
    window = xr_window();
    if (I_WorldGL())
        xr_set_stats_hook(GL_StatsText);
}

void I_ShutdownGraphics(void)
{
    if (mouse_grabbed && window)
        SDL_SetWindowRelativeMouseMode(window, false);
    xr_shutdown();
    window = NULL;
}

// Task 04.9: on the glasses a sudden full-field colour change is unpleasant, so the red (damage,
// berserk) and yellow (pickup) palettes 1-12 are blended back towards the normal palette 0 by
// xr_flash_percent (-flash). The radiation suit's green (13) stays. A window keeps the original.
void I_SetPalette(byte *palette)
{
    // The cached lump ST_doPaletteStuff indexes into; asked for each time, as a purged cache
    // entry comes back at another address.
    static int lump = -1;
    if (lump < 0)
        lump = W_GetNumForName("PLAYPAL");
    const byte *playpal = W_CacheLumpNum(lump, PU_CACHE);
    ptrdiff_t index = (palette - playpal) / 768;
    int percent = (int)arg_float("-flash", (float)xr_cfg_flash_percent);
    boolean soften = !headless && xr_mode != XR_FLAT && index >= 1 && index <= 12 && percent < 100;
    percent = percent < 0 ? 0 : percent;
    for (int i = 0; i < 256 * 3; i++) {
        int c = palette[i];
        if (soften)
            c = playpal[i] + (c - playpal[i]) * percent / 100;
        palette_rgba[i / 3 * 4 + i % 3] = gammatable[usegamma][c];
    }
    for (int i = 0; i < 256; i++)
        palette_rgba[i * 4 + 3] = 255;
    palette_dirty = true;
}

void I_UpdateNoBlit(void) {}

void I_ReadScreen(byte *scr)
{
    memcpy(scr, screens[0], SCREENWIDTH * SCREENHEIGHT);
}

// Writes the frame as PNG: the real window contents when there is a window, otherwise the 8-bit
// frame through the palette.
static void write_screenshot(void)
{
    boolean ok;
    if (headless) {
        // Stereo: the two 3D views side by side (without the 2D layer); otherwise the 2D screen.
        int eyes = have_stereo ? 2 : 1;
        int sw = have_stereo ? stereo.view_w : SCREENWIDTH, sh = have_stereo ? stereo.view_h : SCREENHEIGHT;
        int w = sw * eyes;
        byte *rgb = malloc((size_t)w * sh * 3);
        for (int e = 0; e < eyes; e++) {
            const byte *src = have_stereo ? stereo.view[e] : screens[0];
            for (int y = 0; y < sh; y++)
                for (int x = 0; x < sw; x++)
                    memcpy(rgb + ((size_t)y * w + e * sw + x) * 3, palette_rgba + src[y * sw + x] * 4, 3);
        }
        ok = stbi_write_png(shot_path, w, sh, 3, rgb, w * 3);
        free(rgb);
    } else {
        ok = xr_write_screenshot(shot_path);
    }
    printf("Screenshot %s: %s\n", shot_path, ok ? "saved" : "FAILED");
    I_Quit();
}

static void update_mouse_grab(void)
{
    boolean want = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) && gamestate == GS_LEVEL &&
                   !menuactive && !paused && !demoplayback;
    if (want != mouse_grabbed) {
        SDL_SetWindowRelativeMouseMode(window, want);
        mouse_grabbed = want;
        mouse_dx = mouse_dy = 0;
    }
}

// The GPU world in a flat window gets vanilla's projection, so it looks like DOOM on a monitor and
// like the software renderer (tools/compare-renderers.sh): only inside the view window of the
// letterboxed 320x200 screen, 90 degrees across its width, rows 1.2 times taller than columns and
// the horizon in the middle of the view window rather than of the whole window.
static void vanilla_projection(XrFrame *f)
{
    int lw = f->width, lh = (int)(f->width / DISPLAY_ASPECT);
    if (lh > f->height) {
        lh = f->height;
        lw = (int)(f->height * DISPLAY_ASPECT);
    }
    int lx = (f->width - lw) / 2, ly = (f->height - lh) / 2;
    XrEye *e = &f->eye[0];
    e->viewport[0] = lx + viewwindowx * lw / SCREENWIDTH;
    e->viewport[1] = ly + (SCREENHEIGHT - viewwindowy - viewheight) * lh / SCREENHEIGHT;
    e->viewport[2] = scaledviewwidth * lw / SCREENWIDTH;
    e->viewport[3] = viewheight * lh / SCREENHEIGHT;
    // Symmetric frustum with tangents ±1 horizontally and ±viewheight/scaledviewwidth vertically
    // (one row is as tall as one column in DOOM's projection); near and far stay as they are.
    e->proj.m[0] = 1.0f;
    e->proj.m[8] = 0.0f;
    e->proj.m[5] = (float)scaledviewwidth / (float)viewheight;
    e->proj.m[9] = 0.0f;
}

// reuse: same frame as last time (I_Idle), only the head pose is new.
static void present(boolean reuse)
{
    XrFrame f;
    xr_begin_frame(&f);
    xr_mode = f.mode;
    eye_aspect = (float)(f.width / f.eyes) / (float)SDL_max(f.height, 1);
    boolean follow_yaw = head_aim && f.tracking;
    if (have_stereo) {
        XrLayers l = {
            .view = {stereo.view[0], stereo.view[1]},
            .view_w = stereo.view_w,
            .view_h = stereo.view_h,
            .panel = stereo.overlay,
            .panel_mask = stereo.mask,
            .panel_w = SCREENWIDTH,
            .panel_h = SCREENHEIGHT,
            .panel_aspect = DISPLAY_ASPECT,
            .posed = stereo.posed,
            .pose_yaw = stereo.pose_yaw,
            .pose_pitch = stereo.pose_pitch,
            .view_tan_w = stereo.tan_w,
            .view_tan_h = stereo.tan_h,
            .view_dim = menuactive ? 0.5f : 1.0f, // the menu over a dimmed 3D view (task 03.5)
            .reuse = reuse,
        };
        if (stereo.world) { // GPU renderer: the world for the head as it is now, the panel head-locked
            l.world = GL_DrawWorld;
            l.posed = true;
            l.pose_yaw = f.yaw;
            l.pose_pitch = f.pitch;
            if (f.mode == XR_FLAT)
                vanilla_projection(&f);
            GL_SetFlatView(f.mode == XR_FLAT);
        }
        xr_present_layers(&f, &l, palette_rgba, palette_dirty, follow_yaw);
    } else {
        xr_present_indexed(&f, screens[0], SCREENWIDTH, SCREENHEIGHT, palette_rgba, palette_dirty, DISPLAY_ASPECT,
                           follow_yaw);
    }
    palette_dirty = false;
}

// F12: save what the window shows right now (both eyes on the glasses) as screenshots/doom3d-NNN.png,
// written from the back buffer just before the swap. F12 is only DOOM's spy key in multiplayer.
static boolean shot_requested;

static boolean shot_key(const SDL_Event *e)
{
    if ((e->type != SDL_EVENT_KEY_DOWN && e->type != SDL_EVENT_KEY_UP) || e->key.key != SDLK_F12)
        return false;
    if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat)
        shot_requested = true;
    return true;
}

static void take_requested_shot(void)
{
    static char msg[80];
    if (!shot_requested)
        return;
    shot_requested = false;
    mkdir("screenshots", 0755);
    char path[64];
    for (int n = 0; n < 1000; n++) {
        snprintf(path, sizeof path, "screenshots/doom3d-%03d.png", n);
        if (access(path, F_OK) != 0)
            break;
    }
    boolean ok = xr_write_screenshot(path);
    XrConfig c = xr_current_config();
    printf("%s %s | IPD %.0f mm | depth %d.%dx | screen %.2f m | FOV %.1f | world scale %d\n",
           ok ? "Saved" : "FAILED to save", path, c.ipd_m * 1000.0f, depth_tenths / 10, depth_tenths % 10,
           c.screen_dist_m, c.fov_deg, world_scale);
    fflush(stdout);
    snprintf(msg, sizeof msg, ok ? "SAVED %s" : "SCREENSHOT FAILED", path);
    players[consoleplayer].message = msg;
}

static boolean shot_due(void)
{
    if (!shot_path)
        return false;
    return shot_tic >= 0 ? gametic >= shot_tic : frame_count == shot_frame;
}

void I_FinishUpdate(void)
{
    frame_count++;
    have_stereo = D3_StereoFrame(&stereo);
    if (headless) {
        if (shot_due())
            write_screenshot();
        return;
    }

    update_mouse_grab();

    present(false);
    have_frame = true;
    if (shot_due())
        write_screenshot();
    take_requested_shot();
    xr_end_frame();

    // Frames are drawn as fast as the swap allows (task 03.4). Where the swap doesn't wait for
    // vsync (a hidden window, some drivers) keep at least MIN_FRAME_NS between frames.
    static Uint64 last;
    Uint64 now = SDL_GetTicksNS();
    if (last && now - last < MIN_FRAME_NS)
        SDL_DelayNS(MIN_FRAME_NS - (now - last));
    last = SDL_GetTicksNS();
}

void I_Idle(void)
{
    // Swapping waits for the next vblank, so this paces itself to the display.
    if (!headless && have_frame && xr_mode != XR_FLAT) {
        present(true);
        take_requested_shot();
        xr_end_frame();
        return;
    }
    SDL_DelayNS(SDL_NS_PER_MS);
}

boolean I_StereoEyes(float *ipd_m, float *dist_m, float *fov_deg, float *aspect, float *units_per_m)
{
    if (headless) {
        if (!stereo_shot)
            return false;
        *units_per_m = arg_float("-scale", (float)xr_cfg_world_scale);
        *ipd_m = arg_float("-ipd", (float)xr_cfg_ipd_mm) / 1000.0f * arg_float("-depth", xr_cfg_depth_tenths / 10.0f);
        *dist_m = arg_float("-dist", xr_cfg_screen_dist_cm / 100.0f);
        *fov_deg = arg_float("-fov", xr_cfg_fov_tenths / 10.0f);
        *aspect = 16.0f / 9.0f;
        return true;
    }
    if (xr_mode != XR_SBS)
        return false;
    XrConfig c = xr_current_config();
    *ipd_m = c.ipd_m * depth_tenths / 10.0f;
    *dist_m = c.screen_dist_m;
    *fov_deg = c.fov_deg;
    *aspect = eye_aspect;
    *units_per_m = (float)world_scale;
    return true;
}

static boolean head_pose(float *yaw, float *pitch, float *roll, unsigned *epoch)
{
    if (fake_head) {
        *yaw = remainderf(fake_head_rate * (float)(SDL_GetTicksNS() / 1e9), 2.0f * (float)M_PI);
        *pitch = fake_head_pitch;
        *roll = fake_head_roll;
        *epoch = 0;
        return true;
    }
    return !headless && xr_head_angles(yaw, pitch, roll, epoch);
}

// Per built ticcmd: the head yaw the player's angle corresponds to once that ticcmd has run
// (the sample minus what is still owed), so I_HeadView can add the rest at render time.
#define APPLIED_TICS 64
static struct {
    int tic; // maketic of the ticcmd; -1 = none
    unsigned epoch;
    float yaw;
} applied[APPLIED_TICS];

static void set_applied(float yaw, unsigned epoch, boolean valid)
{
    int i = maketic & (APPLIED_TICS - 1);
    applied[i].tic = valid ? maketic : -1;
    applied[i].epoch = epoch;
    applied[i].yaw = yaw;
}

// Variant A of decision B4: the yaw change since the previous ticcmd goes into angleturn, so head
// turning is ordinary game input (recorded in demos, deterministic). The rounding rest carries over
// to the next tic, so the player never drifts away from the head. A recenter (hotkey, or the
// automatic one at every level start) only moves the head's zero direction: we rebase instead of
// turning the player.
int I_HeadTurn(void)
{
    static boolean have;
    static float prev;
    static unsigned prev_epoch;
    static double owed; // angleturn units not yet sent
    static int last_level = -1, last_leveltime;

    float yaw, pitch, roll;
    unsigned epoch;
    if (!head_aim || !head_pose(&yaw, &pitch, &roll, &epoch)) {
        have = false;
        set_applied(0, 0, false);
        return 0;
    }
    if (gamestate == GS_LEVEL) {
        int level = gameepisode * 100 + gamemap;
        if (level != last_level || leveltime < last_leveltime) {
            if (!fake_head)
                xr_recenter();
            have = false;
        }
        last_level = level;
        last_leveltime = leveltime;
    }
    if (!have || epoch != prev_epoch) {
        have = true;
        prev = yaw;
        prev_epoch = epoch;
        owed = 0;
        set_applied(yaw, epoch, true);
        return 0;
    }
    float d = remainderf(yaw - prev, 2.0f * (float)M_PI);
    prev = yaw;
    int turn = 0;
    if (gamestate == GS_LEVEL && !demoplayback) {
        owed += d * (32768.0 / M_PI); // 65536 angleturn units per full turn
        // Demos store angleturn in steps of 256; round to those ourselves so the rest isn't lost.
        int step = demorecording ? 256 : 1;
        turn = (int)lround(owed / step) * step;
        owed -= turn;
    }
    set_applied(yaw - (float)(owed * (M_PI / 32768.0)), epoch, true);
    return turn;
}

boolean I_HeadView(float *yaw, float *pitch, float *roll, fixed_t frac, unsigned *turn)
{
    unsigned epoch;
    *turn = 0;
    if (!head_aim || !head_pose(yaw, pitch, roll, &epoch))
        return false;
    // The player's angle contains the ticcmds up to gametic - 1; interpolated, it lies between the
    // states after gametic - 2 and gametic - 1, and so does the head yaw it corresponds to.
    int t = gametic - 1;
    int i = t & (APPLIED_TICS - 1), j = (t - 1) & (APPLIED_TICS - 1);
    if (gamestate == GS_LEVEL && !demoplayback && t >= 0 && applied[i].tic == t && applied[i].epoch == epoch) {
        double base = applied[i].yaw;
        if (frac < FRACUNIT && applied[j].tic == t - 1 && applied[j].epoch == epoch)
            base = applied[j].yaw +
                   remainderf(applied[i].yaw - applied[j].yaw, 2.0f * (float)M_PI) * (frac / (double)FRACUNIT);
        double rest = remainder(*yaw - base, 2.0 * M_PI);
        *turn = (unsigned)lround(rest * (2147483648.0 / M_PI));
    }
    return true;
}

void I_PanelFraction(float *frac_w, float *frac_h)
{
    float a = headless ? 16.0f / 9.0f : eye_aspect; // eye width / height
    *frac_h = XR_PANEL_FILL * SDL_min(1.0f, a / DISPLAY_ASPECT);
    *frac_w = *frac_h * DISPLAY_ASPECT / a;
}

boolean I_DisplayPaced(void)
{
    return !headless;
}

boolean I_WorldGL(void)
{
    static int gl = -1;
    if (gl < 0) {
        if (M_CheckParm("-software"))
            gl = 0;
        else if (M_CheckParm("-gpu") || M_CheckParm("-gl"))
            gl = 1;
        else
            gl = !xr_cfg_renderer || strcasecmp(xr_cfg_renderer, "software") != 0;
        gl = gl && !M_CheckParm("-headless"); // may be asked before I_InitGraphics
    }
    return gl;
}

boolean I_Crosshair(void)
{
    return (xr_cfg_crosshair || M_CheckParm("-crosshair")) && !M_CheckParm("-nocrosshair");
}

static int depth_sprites_on = -1;

boolean I_DepthSprites(void)
{
    if (depth_sprites_on < 0)
        depth_sprites_on =
            (xr_cfg_depth_sprites || M_CheckParm("-depthsprites")) && !M_CheckParm("-nodepthsprites");
    return depth_sprites_on;
}

// Delete: depth sprites on or off (task 05.4), for comparison; stored as xr_depth_sprites.
static boolean depth_sprites_key(const SDL_Event *e)
{
    if (e->type != SDL_EVENT_KEY_DOWN || e->key.key != SDLK_DELETE || !I_WorldGL())
        return false;
    if (!e->key.repeat) {
        depth_sprites_on = !I_DepthSprites();
        xr_cfg_depth_sprites = depth_sprites_on;
        players[consoleplayer].message = depth_sprites_on ? "DEPTH SPRITES ON" : "DEPTH SPRITES OFF";
    }
    return true;
}

float I_WorldScale(void)
{
    return (float)world_scale;
}

boolean I_FadeWipes(void)
{
    return headless ? stereo_shot : xr_mode != XR_FLAT;
}

void I_SetBrightness(float b)
{
    xr_set_brightness(b);
}

void I_StartFrame(void) {}

static int translate_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_RIGHT: return KEY_RIGHTARROW;
    case SDLK_LEFT: return KEY_LEFTARROW;
    case SDLK_UP: return KEY_UPARROW;
    case SDLK_DOWN: return KEY_DOWNARROW;
    case SDLK_ESCAPE: return KEY_ESCAPE;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return KEY_ENTER;
    case SDLK_TAB: return KEY_TAB;
    case SDLK_F1: return KEY_F1;
    case SDLK_F2: return KEY_F2;
    case SDLK_F3: return KEY_F3;
    case SDLK_F4: return KEY_F4;
    case SDLK_F5: return KEY_F5;
    case SDLK_F6: return KEY_F6;
    case SDLK_F7: return KEY_F7;
    case SDLK_F8: return KEY_F8;
    case SDLK_F9: return KEY_F9;
    case SDLK_F10: return KEY_F10;
    case SDLK_F11: return KEY_F11;
    case SDLK_F12: return KEY_F12;
    case SDLK_BACKSPACE:
    case SDLK_DELETE: return KEY_BACKSPACE;
    case SDLK_PAUSE: return KEY_PAUSE;
    case SDLK_EQUALS:
    case SDLK_KP_PLUS: return KEY_EQUALS;
    case SDLK_MINUS:
    case SDLK_KP_MINUS: return KEY_MINUS;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT: return KEY_RSHIFT;
    case SDLK_LCTRL:
    case SDLK_RCTRL: return KEY_RCTRL;
    case SDLK_LALT:
    case SDLK_RALT:
    case SDLK_LGUI:
    case SDLK_RGUI: return KEY_RALT;
    default:
        // SDL keycodes for printable keys are the unshifted ASCII characters, as DOOM expects.
        return (key >= ' ' && key <= '~') ? (int)key : 0;
    }
}

static void post_key(evtype_t type, int key)
{
    event_t ev = {.type = type, .data1 = key};
    keys_down[key & 0xff] = type == ev_keydown;
    D_PostEvent(&ev);
}

static void post_mouse(int dx, int dy)
{
    event_t ev = {.type = ev_mouse, .data1 = mouse_buttons, .data2 = dx, .data3 = dy};
    D_PostEvent(&ev);
}

static void release_all_keys(void)
{
    for (int k = 0; k < 256; k++)
        if (keys_down[k])
            post_key(ev_keyup, k);
    if (mouse_buttons) {
        mouse_buttons = 0;
        post_mouse(0, 0);
    }
}

void I_StartTic(void)
{
    if (headless)
        return;

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (shot_key(&e) || depth_sprites_key(&e))
            continue;
        if (xr_handle_event(&e)) {
            xr_hotkey_used(e.key.key);
            continue;
        }
        switch (e.type) {
        case SDL_EVENT_QUIT:
            I_Quit();
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT) &&
                xr_mode == XR_FLAT) {
                boolean fs = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
                SDL_SetWindowFullscreen(window, !fs);
                break;
            }
            int key = translate_key(e.key.key);
            if (key)
                post_key(e.type == SDL_EVENT_KEY_DOWN ? ev_keydown : ev_keyup, key);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            // Same bit layout as the X11 version: left 1, middle 2, right 4.
            int bit = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2
                    : e.button.button == SDL_BUTTON_RIGHT ? 4 : 0;
            if (!bit)
                break;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                mouse_buttons |= bit;
            else
                mouse_buttons &= ~bit;
            post_mouse(0, 0);
            break;
        }
        case SDL_EVENT_MOUSE_MOTION:
            if (mouse_grabbed) {
                mouse_dx += e.motion.xrel;
                mouse_dy += e.motion.yrel;
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            release_all_keys();
            break;
        default:
            break;
        }
    }

    // One motion event per tic, scaled by 4 like the X11 version; keep the fractional rest.
    int dx = (int)(mouse_dx * 4), dy = (int)(mouse_dy * 4);
    if (dx || dy) {
        mouse_dx -= dx / 4.0f;
        mouse_dy -= dy / 4.0f;
        post_mouse(dx, -dy);
    }
}
