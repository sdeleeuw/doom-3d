# 03.4 — 60 Hz and interpolation

**Status:** open · **Size:** M · **Depends on:** 01.6, 03.1

## Goal
Rendering runs at the display rate (60 Hz) while the game keeps running at 35 tics/s. Moving things
are interpolated between tics so motion is smooth. Head motion always uses the newest orientation.

## Background
- `d_main.c:D_DoomLoop` (around line 372): `I_StartFrame` → build ticcmds → `TryRunTics` →
  `S_UpdateSounds` → `D_Display` → repeat.
- `d_net.c:TryRunTics` (line 636) **waits** until at least one new tic is due. That limits the display
  to at most 35 fps, which feels like judder on a head-mounted display.
- Positions that move per tic: `mobj_t` (`x`, `y`, `z`, `angle`), `player->viewz` (includes bob),
  `sector_t` (`floorheight`, `ceilingheight`), and psprite offsets (`sx`, `sy`).
- `I_GetTimeFrac()` (01.4) gives the fraction within the current tic.

## Approach
1. **Do not wait**: in single player, let `TryRunTics` return when no tic is due yet. `D_DoomLoop`
   then renders again with a new fraction. Vsync (02.2) sets the pace.
2. **Store previous values**: at the start of each tic (in `P_Ticker`, before the thinkers run), copy
   the current positions to `prev_*` fields (new fields in `mobj_t`/`sector_t`, or a side table in
   `src/` to keep vanilla structs untouched).
3. **Lerp at render time**: in `R_SetupFrame`, the sprite projection and the plane/wall heights, use
   `prev + (cur − prev) * frac`. Do this by temporarily writing interpolated values and restoring
   them after `D_Display`, or by reading through accessors. The game state must be identical before
   and after rendering.
4. **Disable interpolation on discontinuities**: teleports (`P_TeleportMove`), spawning, and level
   start. Set a flag that makes `prev = cur` for that tic.
5. **Angles**: player turning from the keyboard/mouse is also interpolated, but head yaw is never
   interpolated; it is always the newest sample.
6. Option `-tics35` (and a menu setting) to turn this off for comparison.

## Files
- `linuxdoom-1.10/d_main.c`, `d_net.c`, `p_tick.c`, `p_mobj.c`, `p_telept.c`, `r_main.c`,
  `r_things.c`, `r_plane.c`, `r_segs.c`
- new: `src/interp.c`, `src/interp.h`

## Acceptance criteria
- [ ] `STEREO_STATS` (or equivalent) shows 60 fps while the game runs at 35 tics/s.
- [ ] Moving lifts, doors and monsters look smooth (no judder) on the glasses.
- [ ] Teleporting doesn't show a "flying" interpolation.
- [ ] `make test` passes: interpolation never changes game state.

## Risks and notes
- The GPU renderer (epic 04) needs the same interpolated values. Put the interpolation in `src/` so
  both renderers use it.
- Demo playback with `-timedemo` must stay as fast as possible; skip interpolation there.
