/*
 * Reference copy for the DOOM 3D project: tested on the XBX A01+; see ../SKILL.md.
 *
 * Shared base for full side-by-side stereo demos on Wayland (SDL3 + GLES 3).
 *
 * Handles: display selection (the XREAL in 3D mode), fullscreen window, an off-axis
 * frustum per eye, head tracking via the IMU, and the default keys. A demo only
 * supplies callbacks for initialization, its own keys, update, and per-eye drawing.
 *
 * Default keys:
 *   Esc / Q          quit
 *   Left / Right     IPD (eye separation) -/+ 1 mm
 *   PgUp / PgDn      screen distance (convergence plane) +/- 0.25 m
 *   Up / Down        same, unless the demo uses these keys itself
 *   S                swap eyes
 *   M                mono on/off
 *   Space            pause animation
 *   R                recenter: current view direction becomes "forward"
 *   T                head tracking on/off
 *   F                fullscreen on/off
 *
 * Default options:
 *   --display N  --windowed  --ipd MM  --dist M  --fov DEGREES  --no-imu  --imu-axes S
 *   --msaa N     anti-aliasing samples (default 4, 0 = off)
 */
#pragma once
#include <SDL3/SDL.h>
#include <GLES3/gl3.h>
#include <stdbool.h>

#include "mat4.h"

typedef struct {
    int index;          /* 0 = left, 1 = right */
    mat4 proj;          /* off-axis projection */
    mat4 view;          /* world -> eye */
    mat4 head_rot;      /* head rotation (head -> world) */
    float pos[3];       /* eye position in world coordinates */
    float frustum[4];   /* l, r, b, t on the near plane (eye space) */
    float znear, zfar;
    float screen_dist;  /* distance to the virtual screen (zero parallax), meters */
} StereoEye;

typedef struct {
    const char *title;
    void *user;
    const char *usage;  /* extra options for the usage line, or NULL */
    float clear[3];     /* background color */

    /* Custom option at argv[i]: return the number of arguments consumed, 0 = unknown. */
    int (*option)(void *user, int argc, char **argv, int i);
    /* After the GL context is created. false = abort. */
    bool (*init)(void *user);
    /* Custom key. true = handled. */
    bool (*key)(void *user, SDL_Keycode key);
    /* Once per frame; t stands still while paused. */
    void (*update)(void *user, double t, double dt);
    /* Per eye; viewport and clear are already set. */
    void (*draw)(void *user, const StereoEye *eye);
    void (*quit)(void *user);
} StereoApp;

int stereo_run(const StereoApp *app, int argc, char **argv);
