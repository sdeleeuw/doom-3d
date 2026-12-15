#ifndef D3_GL_TEXTURES_H
#define D3_GL_TEXTURES_H

// GPU renderer (task 04.3): DOOM's wall textures and flats as palette indices in one atlas, with
// COLORMAP for the light bands. Texture ids: wall textures 0..numtextures-1, then the flats
// (GL_FLAT_ID), then the sprite patches (GL_SPRITE_ID, task 04.6). Animation and switches go through the side and sector tables (level.c), which hold
// ids after texturetranslation / flattranslation.

#include "xr/gl_util.h"

extern int numtextures, numflats; // r_data.c, not in a header

#define GL_FLAT_ID(flatnum) (numtextures + (flatnum))
#define GL_SPRITE_ID(spritelump) (numtextures + numflats + (spritelump))

// Texture units used by the world shaders. Unit 1 is the presenter's palette (see XrLayers.world).
enum { GL_UNIT_PALETTE = 1, GL_UNIT_SECTORS = 3, GL_UNIT_COLORMAP = 4, GL_UNIT_ATLAS = 5, GL_UNIT_RECTS = 6,
       GL_UNIT_SIDES = 7 };

// Builds the atlas on the first call (the WAD's textures don't change), then binds the atlas
// (RG8UI: index, coverage), the rectangle per id (RGBA16I: x, y, w, h) and COLORMAP (R8UI,
// 256 x 34) on their units. Leaves unit 0 active.
void GL_BindTextures(void);

#endif
