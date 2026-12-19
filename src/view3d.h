#ifndef D3_VIEW3D_H
#define D3_VIEW3D_H

// The 3D view of a frame and the 2D screen over it. The GPU renderer (gl/level.h) draws the world
// when the frame is shown, once per eye on the glasses. Everything 2D (status bar, HUD, menu, and
// the weapon) is drawn as usual into screens[0] and shown over the world as a separate layer.

#include "d_player.h"
#include "doomtype.h"

// Replaces R_RenderPlayerView in D_Display: captures the view for the GPU renderer, or with
// -software draws it as vanilla does.
void D3_RenderPlayerView(player_t *player);

// For D_Display, in place of the melt once wipe_EndScreen has left the old screen in screens[2] and
// the new one in screens[3]: where I_FadeWipes says so, fade the old screen out to black and the new
// one in, each with its 3D world where it has one, and return true. False: melt as usual.
boolean D3_FadeWipe(void);

typedef struct {
    const byte *overlay;   // the 2D screen, SCREENWIDTH x SCREENHEIGHT
    const byte *mask;      // per overlay pixel: 1 = drawn by 2D code, 0 = let the world through,
                           // more = darken the world by that many 255ths
} d3_world_frame_t;

// For I_FinishUpdate: if the GPU renderer draws the world of the frame just drawn, fill *f and
// return true. The buffers stay valid until the next call.
boolean D3_WorldFrame(d3_world_frame_t *f);

#endif
