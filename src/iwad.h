#ifndef D3_IWAD_H
#define D3_IWAD_H

#include "doomdef.h"

// Determines the game mode of an IWAD from the maps it contains (MAP01, E4M1, E2M1, E1M1), so any
// IWAD can be passed with -iwad regardless of its file name. Calls I_Error if the file is missing
// or not an IWAD.
GameMode_t D3_IwadGameMode(const char *path);

// A number for a map and the pictures that a savegame refers to, from the sizes of their lumps in the
// loaded WADs; 0 if there is no such map. A savegame only fits the map it was made in.
unsigned D3_MapId(int episode, int map);

#endif
