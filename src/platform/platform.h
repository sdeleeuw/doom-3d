#ifndef D3_PLATFORM_H
#define D3_PLATFORM_H

#include "doomtype.h"
#include "m_fixed.h"

// Fraction of the current 35 Hz tic that has elapsed, 0..FRACUNIT-1. Lets the renderer
// interpolate between tics.
fixed_t I_GetTimeFrac(void);

// Head tracking as game input: the head's yaw change since the previous call, in
// ticcmd angleturn units. Called once per built ticcmd; 0 when head aim is off or not tracking.
int I_HeadTurn(void);

// Called while the game waits for the next tic. In stereo it shows the last frame again with a
// fresh head pose (the glasses run at 60 Hz, the game at 35); otherwise it sleeps briefly.
void I_Idle(void);

// The head's yaw for the 3D view, sampled when the view is captured. False: no head motion (head aim
// off, or no tracking). *yaw: radians, left positive. *turn: the head yaw since the last ticcmd the
// game has run, which the player's angle doesn't contain yet, in angle units (2^32 per turn) to add
// to the view angle; 0 when the head doesn't steer the player (demo playback).
// frac: where between the previous and the last tic the frame is interpolated; the
// player's angle is interpolated too, so the head's part of it is taken at the same point.
boolean I_HeadView(float *yaw, fixed_t frac, unsigned *turn);

// True when showing a frame waits for the display (vsync), so the game loop may draw frames
// between tics without spinning. False without a window (tests).
boolean I_DisplayPaced(void);

// True when screen changes (wipes) should fade through black rather than melt: with the GPU
// renderer, as the melt only has the 2D screen, and on the glasses, where it would look like a glitch.
boolean I_FadeWipes(void);

// The 3D view comes from the GPU renderer (-gpu; needs a window).
boolean I_WorldGL(void);

// Map units per metre (xr_world_scale, -scale).
float I_WorldScale(void);

// Brightness of the frames shown from now on, 0 (black) to 1 (normal); for those fades.
void I_SetBrightness(float b);

#endif
