#ifndef D3_STEREO_SW_H
#define D3_STEREO_SW_H

// Stereo with the original software renderer (task 03.1): the 3D view is rendered once per eye,
// from two viewpoints an IPD apart, with the projection centres shifted so that objects at the
// virtual screen distance have zero disparity. 2D (status bar, HUD, menu) is the same for both eyes.

#include "d_player.h"
#include "doomtype.h"

// Replaces R_RenderPlayerView in D_Display. Mono unless I_StereoEyes says otherwise.
void D3_RenderPlayerView(player_t *player);

// The wipe draws straight into screens[0]; its frames are shown mono.
void D3_StereoCancel(void);

// For I_FinishUpdate: if the frame just drawn is stereo, compose both eye frames (SCREENWIDTH x
// SCREENHEIGHT, palette indices) and return true. The buffers stay valid until the next call.
boolean D3_StereoFrame(const byte **left, const byte **right);

#endif
