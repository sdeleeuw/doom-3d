#ifndef D3_GL_DEPTH_SPRITES_H
#define D3_GL_DEPTH_SPRITES_H

// GPU renderer (task 05.4): depth sprites. A sprite image with a depth per pixel
// (tools/depth_sprites.py, cache/depth_sprites/<LUMP>.png, made from the voxel models) is drawn as
// a relief: the original pixels, each moved toward the viewer by its depth. From the front it looks
// exactly like the sprite; on the glasses it has real depth. Sprites without one stay flat
// billboards (sprites.c), which pick the rotation and place both the same way.

#include "d_player.h"
#include "xr/mat4.h"

// Thing flags, shared with the billboards.
#define GL_THING_FULLBRIGHT 1 // FF_FULLBRIGHT: colormap 0
#define GL_THING_SHADOW 2     // MF_SHADOW: the fuzz effect (spectres, partial invisibility)

// The relief of a sprite lump (0 .. numspritelumps-1), or -1: none, or depth sprites are off
// (I_DepthSprites). Loads them all on the first call.
int GL_DepthSpriteFor(int lump);

// Capture (in the interpolated state): forget the previous frame's, then add one, placed as the
// billboard would be: at (x, y) with the image's top edge at z = top, its columns along the
// horizontal unit vector (right_x, right_y), flipped or not. Left out if nothing of it can be
// seen from the viewer's eye point (P_CheckSightPoint).
void GL_ClearDepthSprites(void);
void GL_AddDepthSprite(int relief, int lump, boolean flip, float x, float y, float top, float right_x,
                       float right_y, int light, int flags, const player_t *viewer);

// Draws the captured reliefs with the world's transform, as GL_DrawSprites: the opaque ones, or
// (fuzz) the MF_SHADOW ones, which darken what lies behind.
void GL_DrawDepthSprites(const mat4 *mvp, float brightness, float eye_x, float eye_y, float dir_x, float dir_y,
                         int extralight, int fixedmap, unsigned frame, boolean fuzz);

// The most reliefs and triangles drawn for one eye since the last call, and the share of the far
// ones left out as out of sight (for the stats line).
void GL_DepthSpriteStats(int *drawn, int *triangles, int *hidden_percent);

#endif
