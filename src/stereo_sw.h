#ifndef D3_STEREO_SW_H
#define D3_STEREO_SW_H

// Stereo with the original software renderer (tasks 03.1 and 03.2): on the glasses the 3D view is
// rendered once per eye, at a higher resolution and with the glasses' field of view, from two
// viewpoints an IPD apart, with the projection centres shifted so that objects at the virtual screen
// distance have zero disparity. 2D (status bar, HUD, menu) is drawn as usual into screens[0] and
// shown on top as a separate layer.
//
// Head motion (task 03.3): the head's yaw turns the view (the part the player's angle doesn't
// contain yet, see I_HeadView), its pitch shears it (the horizon moves, as in Heretic), and the
// picture is placed where the head pointed when it was rendered. Roll, and head motion between
// rendering and showing, are then just motion of that picture; overscan keeps its edges out of
// view.

#include "d_player.h"
#include "doomtype.h"

// Replaces R_RenderPlayerView in D_Display. Vanilla unless I_StereoEyes says otherwise.
void D3_RenderPlayerView(player_t *player);

// For D_Display, in place of the melt once wipe_EndScreen has left the old screen in screens[2] and
// the new one in screens[3]: where I_FadeWipes says so, fade the old screen out to black and the new
// one in, each with its 3D view where it has one, and return true. False: melt as usual.
boolean D3_FadeWipe(void);

typedef struct {
    const byte *view[2];   // 3D view per eye (left, right), view_w x view_h palette indices
    int view_w, view_h;
    const byte *overlay;   // the 2D screen, SCREENWIDTH x SCREENHEIGHT
    const byte *mask;      // per overlay pixel: 1 = drawn by 2D code, 0 = let the 3D view through
    float tan_w, tan_h;    // half extent of the views as tangents (more than the eye's frustum
                           // when there is overscan)
    boolean posed;         // rendered for a head at pose_yaw / pose_pitch (radians), see XrLayers
    float pose_yaw, pose_pitch;
    boolean world;         // no views: the GPU renderer draws the world (GL_DrawWorld)
} d3_stereo_frame_t;

// For I_FinishUpdate: if the frame just drawn has a stereo 3D view, fill *f and return true. The
// buffers stay valid until the next call.
boolean D3_StereoFrame(d3_stereo_frame_t *f);

#endif
