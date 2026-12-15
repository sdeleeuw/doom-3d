#ifndef D3_INTERP_H
#define D3_INTERP_H

// Rendering at the display rate with interpolation between tics (task 03.4).
//
// The game keeps running at 35 tics per second. At the start of every tic the positions that move
// (things, player view height, weapon sprites, floor and ceiling heights) are copied to a side
// table, so vanilla structs and savegames stay as they are. While a frame is rendered those values
// are temporarily replaced by prev + (cur - prev) * frac and put back afterwards: the game state is
// exactly the same before and after rendering. Big jumps (teleports, a new thing in a reused
// memory block) are not interpolated, nor are things that didn't exist a tic ago.

#include "doomtype.h"
#include "m_fixed.h"

// P_SetupLevel: forget the previous level.
void D3_InterpLevelStart(void);

// P_Ticker, before anything moves: remember the current positions.
void D3_InterpSaveTic(void);

// Where between the previous and the current tic to render: FRACUNIT = the current state (no
// interpolation: -tics35, timedemo, netgame, or the game is behind).
fixed_t D3_InterpFrac(void);

// Around rendering the 3D view: write interpolated values, and put the real ones back.
void D3_InterpBegin(fixed_t frac);
void D3_InterpEnd(void);

// TryRunTics: return instead of waiting when no tic is due yet, so another (interpolated) frame
// gets drawn. Only where the display paces the loop (vsync), in single player.
boolean D3_InterpNoWait(void);

#endif
