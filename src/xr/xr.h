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
 *   Insert          swap eyes (debug)        Shift+Insert  mono on/off (debug)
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
    int index;           /* 0 left, 1 right */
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

/* Head angles (radians; yaw left, pitch up and roll counterclockwise positive) read now, for code
 * that runs at its own rate (game logic, the software renderer). False when there is no live
 * tracking. *epoch changes on every recenter: rebase instead of treating the jump as motion. */
bool xr_head_angles(float *yaw, float *pitch, float *roll, unsigned *epoch);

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
    const unsigned char *view[2]; /* per eye (left, right), rendered for exactly that eye's frustum
                                   * (horizontal FOV fov_deg, the eye's aspect ratio, convergence at the
                                   * screen distance); NULL = none */
    int view_w, view_h;
    const unsigned char *panel;      /* 2D virtual screen on top, as in xr_present_indexed; NULL = none */
    const unsigned char *panel_mask; /* per panel pixel, 0 = transparent; NULL = opaque */
    int panel_w, panel_h;
    float panel_aspect;
    /* Pose: the views were rendered for a head with this yaw and pitch (radians), straight ahead
     * of it, so both layers are placed there (head-locked as of rendering); the difference with the
     * head now, and all of its roll, then show as motion of the picture. Without a pose they are
     * placed as in xr_present_indexed. */
    bool posed;
    float pose_yaw, pose_pitch;
    /* Half extent of the views as tangents (overscan: more than the eye's frustum); 0 = exactly the
     * eye's frustum. */
    float view_tan_w, view_tan_h;
    float view_dim; /* brightness of the views, 0 or 1 = normal (e.g. 0.5 behind a menu) */
    bool reuse; /* the images are the ones of the previous call: skip uploading them */
    /* Drawn per eye before the views and the panel, with the depth buffer cleared: 3D content of
     * the caller (the GPU renderer). May change any GL state; brightness as view_dim, fades
     * included. NULL = none. */
    void (*world)(const XrEye *eye, float brightness);
} XrLayers;

/* Draws a full-view stereo image per eye with a 2D panel on top. With follow_yaw both turn with the
 * head's yaw. In FLAT only the panel is drawn. */
void xr_present_layers(const XrFrame *f, const XrLayers *l, const unsigned char *palette_rgba,
                       bool palette_changed, bool follow_yaw);

/* Brightness of everything drawn from now on, 0 (black) to 1 (normal, the default); for fades. */
void xr_set_brightness(float b);

/* Same with a separate image per eye (pixels[0] left, pixels[1] right); FLAT shows the left one. */
void xr_present_indexed_eyes(const XrFrame *f, const unsigned char *const pixels[2], int w, int h,
                             const unsigned char *palette_rgba, bool palette_changed, float aspect,
                             bool follow_yaw);
