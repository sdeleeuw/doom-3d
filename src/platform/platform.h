#ifndef D3_PLATFORM_H
#define D3_PLATFORM_H

#include "doomtype.h"
#include "m_fixed.h"

// Fraction of the current 35 Hz tic that has elapsed, 0..FRACUNIT-1. Lets the renderer
// interpolate between tics (task 03.4).
fixed_t I_GetTimeFrac(void);

// Head tracking as game input (task 02.3): the head's yaw change since the previous call, in
// ticcmd angleturn units. Called once per built ticcmd; 0 when head aim is off or not tracking.
int I_HeadTurn(void);

// Called while the game waits for the next tic. In stereo it shows the last frame again with a
// fresh head pose (the glasses run at 60 Hz, the game at 35); otherwise it sleeps briefly.
void I_Idle(void);

// Whether the 3D view should be rendered per eye (stereo_sw.c), and with which eye separation (the
// IPD times the depth setting, metres) and virtual
// screen distance (metres), horizontal field of view per eye (degrees), eye aspect ratio
// (width / height) and world scale (map units per metre, decision B5). True on the glasses in SBS
// mode, and with -headless -sbs for tests.
boolean I_StereoEyes(float *ipd_m, float *dist_m, float *fov_deg, float *aspect, float *units_per_m);

// Head pose for the stereo renderer (task 03.3), sampled right before the 3D view is rendered.
// False: render without head motion (head aim off, or no tracking). *yaw, *pitch, *roll: the head's
// angles in radians (left, up and counterclockwise positive). *turn: the head yaw since the last
// ticcmd the game has run, which the player's angle doesn't contain yet, in angle units (2^32 per
// turn) to add to the view angle; 0 when the head doesn't steer the player (demo playback).
// frac: where between the previous and the last tic the frame is interpolated (task 03.4); the
// player's angle is interpolated too, so the head's part of it is taken at the same point.
boolean I_HeadView(float *yaw, float *pitch, float *roll, fixed_t frac, unsigned *turn);

// Where the 2D panel (the 320x200 screen) lies over the stereo 3D view: its width and height as
// fractions of the eye's view, centred (task 03.5: the weapon is placed as in the original).
void I_PanelFraction(float *frac_w, float *frac_h);

// True when showing a frame waits for the display (vsync), so the game loop may draw frames
// between tics without spinning (task 03.4). False without a window (tests).
boolean I_DisplayPaced(void);

// True when screen changes (wipes) should fade through black rather than melt: on the glasses,
// where a melting 2D screen in front of the 3D view looks like a glitch (task 03.5).
boolean I_FadeWipes(void);

// The 3D view comes from the GPU renderer (epic 04, -gl; needs a window).
boolean I_WorldGL(void);

// Show a crosshair (task 04.7: xr_crosshair, -crosshair / -nocrosshair).
boolean I_Crosshair(void);

// Draw sprites with depth where there is a depth image (task 05.4: xr_depth_sprites,
// -depthsprites / -nodepthsprites, toggled with Delete).
boolean I_DepthSprites(void);

// Map units per metre (decision B5: xr_world_scale, -scale).
float I_WorldScale(void);

// Brightness of the frames shown from now on, 0 (black) to 1 (normal); for those fades.
void I_SetBrightness(float b);

#endif
