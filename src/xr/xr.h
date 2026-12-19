/* The glasses as a library: window and GL context, display selection, head tracking and per-eye
 * projection for the XREAL XBX A01+ (see .claude/skills/xbx-a01-plus/SKILL.md). Knows nothing about
 * DOOM; the caller owns the main loop and the SDL event loop.
 *
 * Coordinate system (OpenGL): X right, Y up, Z toward the viewer; you look down -Z. Metres.
 *
 * Hotkeys handled by xr_handle_event (chosen because DOOM doesn't use them):
 *   Home            recenter: the current head direction becomes "straight ahead"
 *   End             head tracking on/off
 *   PgUp / PgDn     IPD +/- 1 mm (50..75 mm)
 */
#pragma once

/* Fraction of the per-eye view (height, or width if narrower) a 2D panel / virtual screen fills. */
#define XR_PANEL_FILL 0.9f
#include <SDL3/SDL.h>
#include <stdbool.h>

#include "mat4.h"

typedef enum {
    XR_AUTO,  /* SBS on the glasses if they are in 3D mode, otherwise FLAT */
    XR_FLAT,  /* ordinary window, one image */
    XR_SBS,   /* full side-by-side on the glasses: left half left eye, right half right eye */
    XR_MONO,  /* on the glasses, both eyes from the same position (testing, 2D content) */
} XrMode;

typedef struct {
    XrMode mode;
    float ipd_m;          /* eye distance, never more than the user's real IPD */
    float screen_dist_m;  /* virtual screen = plane of zero disparity */
    float fov_deg;        /* horizontal FOV per eye; must match the optics (42.2) with tracking */
    bool use_imu;
    const char *imu_axes; /* NULL = default "-x,+z,+y" */
    int msaa;             /* samples in stereo modes, 0 = off */
    int display;          /* display index, -1 = automatic */
    bool fullscreen;      /* flat mode only; stereo modes are always fullscreen */
    int window_w, window_h;
    const char *title;
} XrConfig;

typedef struct {
    int viewport[4];     /* x, y, w, h in pixels */
    mat4 proj, view;     /* off-axis projection; world -> eye */
    float pos[3];        /* eye position in world space */
} XrEye;

typedef struct {
    XrMode mode;         /* resolved: FLAT, SBS or MONO */
    int eyes;            /* 1 in FLAT, otherwise 2 */
    XrEye eye[2];
    int width, height;   /* drawable size in pixels */
    float screen_dist;   /* metres */
    float screen_half_w, screen_half_h; /* per-eye view at screen_dist, metres */
    bool tracking;       /* head orientation below is live */
    float head_q[4];     /* head -> world, {w, x, y, z}, relative to the last recenter */
    float yaw, pitch, roll; /* radians: left, up and counter-clockwise (as seen by the user) positive */
} XrFrame;

XrConfig xr_default_config(void);
bool xr_init(const XrConfig *cfg);  /* false with a message on stderr */
void xr_shutdown(void);
SDL_Window *xr_window(void);
/* The config as it is now: ipd_m and screen_dist_m include hotkey changes. */
XrConfig xr_current_config(void);

/* Call for every SDL event; true = it was an xr hotkey and the caller should ignore it. Display
 * events are used (and passed on) to follow the glasses being unplugged or switching mode. */
bool xr_handle_event(const SDL_Event *e);
void xr_recenter(void);

/* Head yaw (radians, left positive) read now, for code that runs at its own rate (game logic).
 * False when there is no live tracking. *epoch changes on every recenter: rebase instead of treating
 * the jump as motion. */
bool xr_head_yaw(float *yaw, unsigned *epoch);

/* Samples the head orientation as late as possible: call right before rendering. */
void xr_begin_frame(XrFrame *f);
/* Swaps buffers and prints stats (DOOM3D_STATS=1). */
void xr_end_frame(void);
/* Extra text for the stats line, asked for each time it is printed. */
void xr_set_stats_hook(const char *(*hook)(void));
/* Writes the current back buffer as PNG. */
bool xr_write_screenshot(const char *path);

/* Draws an 8-bit indexed image (w*h bytes, palette as 256 RGBA) for all eyes: letterboxed to
 * `aspect` in FLAT, as a world-fixed virtual screen at the screen distance otherwise. With
 * follow_yaw the screen starts straight ahead of where you look and stays world-locked, but glides
 * after your head when you look more than 20° away; pitch and roll stay world-fixed. */
void xr_present_indexed(const XrFrame *f, const unsigned char *pixels, int w, int h,
                        const unsigned char *palette_rgba, bool palette_changed, float aspect,
                        bool follow_yaw);
/* Layers for xr_present_layers. */
typedef struct {
    /* 3D content of the caller, drawn per eye with the depth buffer cleared. May change any GL
     * state; brightness is world_dim, fades included. */
    void (*world)(const XrEye *eye, float brightness);
    float world_dim; /* brightness of the world, 1 = normal (e.g. 0.5 behind a menu) */
    const unsigned char *panel;      /* 8-bit indexed image over it: straight ahead of the head,
                                      * letterboxed over the window in FLAT */
    const unsigned char *panel_mask; /* per panel pixel, 0 = transparent, 1 = opaque, n = darkens the world by n/255 */
    int panel_w, panel_h;
    float panel_aspect;
    float panel_dist; /* metres; the panel looks the same size at any distance */
    bool reuse; /* the panel is the one of the previous call: skip uploading it */
} XrLayers;

/* Draws a 3D world per eye with a 2D panel on top that turns with the head (yaw and pitch). */
void xr_present_layers(const XrFrame *f, const XrLayers *l, const unsigned char *palette_rgba,
                       bool palette_changed);

/* Brightness of everything drawn from now on, 0 (black) to 1 (normal, the default); for fades. */
void xr_set_brightness(float b);
