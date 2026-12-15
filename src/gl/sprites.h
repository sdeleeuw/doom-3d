#ifndef D3_GL_SPRITES_H
#define D3_GL_SPRITES_H

// GPU renderer (task 04.6): things (monsters, items, decorations, projectiles) as upright
// billboards. Captured with the rest of the view (level.h), drawn per eye after the walls.

#include "d_player.h"
#include "xr/mat4.h"

// In the interpolated state: the things around `viewer` (not its own), each with the rotation
// frame seen from the viewer's eye point, facing it.
void GL_CaptureSprites(const player_t *viewer);

// Draws the captured sprites with the world's transform; depth test on. Uniforms as for the walls.
void GL_DrawSprites(const mat4 *mvp, float brightness, float eye_x, float eye_y, int extralight, int fixedmap);

#endif
