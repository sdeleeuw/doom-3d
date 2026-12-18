# 03.4 — 60 Hz and interpolation

**Status:** done · **Size:** M · **Depends on:** 01.6, 03.1

> **Changed on 2026-12-18.** The stereo software renderer was removed; `src/stereo_sw.c` became
> `src/view3d.c`. The rest of this task is still in use, now with the GPU renderer.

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
- [x] `STEREO_STATS` (or equivalent) shows 60 fps while the game runs at 35 tics/s.
- [x] Moving lifts, doors and monsters look smooth (no judder) on the glasses.
- [x] Teleporting doesn't show a "flying" interpolation.
- [x] `make test` passes: interpolation never changes game state.

## Risks and notes
- The GPU renderer (epic 04) needs the same interpolated values. Put the interpolation in `src/` so
  both renderers use it.
- Demo playback with `-timedemo` must stay as fast as possible; skip interpolation there.

## Progress
- **Not waiting** (step 1): `TryRunTics` returns when no tic is available yet (`D3_InterpNoWait`:
  single player, not `-timedemo`, a window whose swap waits for vsync), so `D_DoomLoop` draws another
  frame. The swap paces the loop; `I_FinishUpdate` keeps at least 4 ms between frames in case it
  doesn't (hidden window). Without a window (tests) and in netgames timing is vanilla. `I_Idle`
  (re-presenting the last frame) is only used with `-tics35` now.
- **Previous values** (step 2) live in a side table in `src/interp.c`, so `mobj_t`, `sector_t` and
  the savegame format stay vanilla: `D3_InterpSaveTic` at the top of `P_Ticker` (before the pause
  checks, so a paused game has prev = cur) stores every thing's position and angle (hash table on
  the pointer, with the type as check), all floor and ceiling heights, each player's `viewz` and
  weapon sprite offsets. `P_SetupLevel` clears it.
- **Lerp at render time** (step 3): `D3_RenderPlayerView` wraps the 3D view in
  `D3_InterpBegin`/`D3_InterpEnd`, which write `prev + (cur − prev) · frac` and put the real values
  back. Only players' angles are interpolated; monsters keep turning in 45° steps as in vanilla. The
  fraction is the part of the current 35 Hz tic that has passed (`I_GetTimeFrac`) when the game is
  up to date (`gametic == maketic`), else 1. This shows motion one tic (28 ms) late, but smooth.
- **Discontinuities** (step 4): things that didn't exist a tic ago aren't interpolated; moves over
  128 units horizontally or 512 vertically in one tic (teleports, a new thing in a reused memory
  block) aren't either. Level start clears the table.
- **Angles** (step 5): head yaw is never interpolated. The stereo renderer adds the head yaw not yet
  in the player's angle (`I_HeadView`, 03.3); because the player's angle is now interpolated, the
  head yaw it corresponds to is interpolated at the same fraction, so the newest head sample is
  shown exactly.
- `-tics35` (step 6) turns it all off: 35 frames per tic, re-presented at 60 Hz with a new head pose.
- Checks: `make test` passes, with a new case rendering demo3 in stereo at a fixed fraction 0.5
  (`DOOM3D_INTERP_FRAC`); all three demos at 0.5 under ASan/UBSan end in the expected state. A frame
  rendered at 0.5 differs equally from the ones at 0 and 1 (mean pixel difference 4.19 / 4.19, vs
  5.58 between 0 and 1). Flat window on the laptop, demo1 in real time: 90 fps (the panel's rate)
  instead of 35 with `-tics35`.
- Not done: a menu setting for `-tics35` (step 6); 06 has a settings menu.
- 2026-12-15, on the glasses (`-xr`, 90° FOV, 960 per eye): `DOOM3D_STATS` shows a steady 60.0 fps
  after the first seconds (46–56 fps while starting up and calibrating). The slowest frame per 2 s is
  usually 20–26 ms with the frame rate still at 60.0, so no frame is lost: the swap returns with some
  jitter (compositor). Now and then 34–37 ms, one missed vsync.
- 2026-12-15: the user confirmed doors, lifts and monsters look right ("everything works fine").
  Teleports were checked separately (the first teleporter of the shareware episode is in E1M5; none
  of the demos uses one).
- 2026-12-15, found on the glasses: the first frames of a level showed the previous level in the
  lower half. P_SetupLevel marks the view as not set up with `viewz = 1`, and the first tic's
  snapshot took that as the previous height, so those frames had their eyes near z = 1, below the
  floor; the floor wasn't drawn and the old picture stayed in the gaps (frozen during the wipe, so
  clearly visible). Players are now not interpolated until their second tic in a level, and viewz
  only where the player's thing moved without a jump (so not on teleports either). Headless check at
  E1M2: first frame viewz 32 before, 65 (floor 24 + 41) now.
- 2026-12-15, on the glasses: the E1M5 teleporter looks fine, no flying; the jump threshold keeps
  teleported things from being interpolated.
