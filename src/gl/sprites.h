#ifndef D3_GL_SPRITES_H
#define D3_GL_SPRITES_H

// GPU renderer (task 04.6): things (monsters, items, decorations, projectiles) as upright
// billboards. Captured with the rest of the view (level.h), drawn per eye after the walls.

#include "d_player.h"
#include "xr/mat4.h"

// In the interpolated state: the things around `viewer` (not its own), each with the rotation
// frame seen from the viewer's eye point, facing it; in a flat window (GL_FlatView) parallel to
// the view plane of `view_angle`, like R_ProjectSprite.
void GL_CaptureSprites(const player_t *viewer, angle_t view_angle);

// Draws the captured sprites with the world's transform; depth test on. Uniforms as for the walls
// (dir: the light direction of GL_SetDepthLight, or 0, 0).
void GL_DrawSprites(const mat4 *mvp, float brightness, float eye_x, float eye_y, float dir_x, float dir_y,
                    int extralight, int fixedmap);

// Where the ray eye + t * dir (map units) first meets a captured solid thing: t, or `max` if not
// before that. The whole billboard counts, transparent corners included.
float GL_SpriteDepth(const float eye[3], const float dir[3], float max);

#endif
