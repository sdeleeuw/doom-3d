#ifndef D3_IWAD_H
#define D3_IWAD_H

#include "doomdef.h"

// Determines the game mode of an IWAD from the maps it contains (MAP01, E4M1, E2M1, E1M1), so any
// IWAD can be passed with -iwad regardless of its file name. Calls I_Error if the file is missing
// or not an IWAD.
GameMode_t D3_IwadGameMode(const char *path);

#endif
