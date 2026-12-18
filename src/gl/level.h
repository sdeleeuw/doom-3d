#ifndef D3_GL_LEVEL_H
#define D3_GL_LEVEL_H

// GPU renderer (epic 04): the level as real 3D geometry in OpenGL ES 3, drawn per eye with the
// head pose of the moment the frame is shown.
//
// Split in two because game state and GL live at different moments:
// - GL_CaptureView runs where the software renderer would render (D_Display, in the interpolated
//   state of task 03.4) and copies what the frame needs: camera, sector heights and light. It
//   doesn't touch GL.
// - GL_DrawWorld runs in the presenter for each eye, possibly several times per capture (I_Idle
//   shows the same capture with a newer head pose), and only uses the copy.
//
// Coordinates: map units throughout. A map point (x, y, z) is (x, z, -y) in GL space (X right,
// Y up, -Z ahead), so north is ahead at angle 90°; the camera matrix scales by the world scale
// (map units per metre) and puts the player's eyes at the head's origin (task 04.8).

#include "d_player.h"
#include "doomtype.h"
#include "m_fixed.h"
#include "xr/xr.h"

// P_SetupLevel: geometry is rebuilt at the next capture.
void GL_LevelChanged(void);

// A flat window (no head to turn): draw as the software renderer does, with light falling off by
// depth along the view direction and sprites parallel to the view plane. In stereo light falls
// off with the distance from the eye and sprites face the eye point, so neither changes when you
// turn your head. Takes effect from the next capture.
void GL_SetFlatView(boolean on);
boolean GL_FlatView(void);

// Buffer and texture uploads since the last GL_StatsText (task 04.5: the level geometry is
// uploaded once per level, the tables and sprites once per capture).
typedef struct {
    int world, tables, sprites;
} gl_upload_stats_t;
extern gl_upload_stats_t gl_uploads;

// The upload counts as text for the stats line (DOOM3D_STATS=1); resets them.
const char *GL_StatsText(void);

// Copies the view of `player` (interpolated by `frac`, see interp.h) for the next GL_DrawWorld.
void GL_CaptureView(player_t *player, fixed_t frac);

// Draws the captured world for one eye into the bound framebuffer (viewport set by the caller,
// depth buffer cleared), at `brightness` (1 = normal; menu dimming and fades). Changes GL state
// (program, VAO, depth test, blend, culling).
void GL_DrawWorld(const XrEye *eye, float brightness);

// For the 2D panel, which hangs in front of you: the depth in metres, along a head direction of
// `yaw` and `pitch` (radians, tracking space), of the nearest wall, floor, ceiling or solid thing in
// the captured view that the rays meet, at most max_m. Rays are tangents (right, up).
float GL_NearestDepth(float yaw, float pitch, const float (*rays)[2], int num_rays, float max_m);

#endif
