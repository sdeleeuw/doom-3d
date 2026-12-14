# 03.1 — Per-eye rendering

**Status:** open · **Size:** M · **Depends on:** 02.2

## Goal
The original software renderer draws the 3D view twice per frame, once for each eye, from two
viewpoints `ipd` apart. Each eye gets its own framebuffer. This is the first real stereo 3D on the
glasses.

## Background
- `r_main.c:R_RenderPlayerView(player)` → `R_SetupFrame` sets `viewx`, `viewy`, `viewz` and
  `viewangle` from `player->mo` (`viewangle = mo->angle + viewangleoffset`, r_main.c:837). Then it runs
  the BSP traversal, planes and masked sprites into `screens[0]`, inside the view window
  (`viewwindowx`/`viewwindowy`, `scaledviewwidth`×`viewheight`).
- All renderer state is global and rebuilt each frame (`R_ClearClipSegs`, `R_ClearDrawSegs`,
  `R_ClearPlanes`, `R_ClearSprites`). Calling `R_RenderPlayerView` twice in a row is therefore safe.
- Horizontal projection: `centerx`/`centerxfrac` and the tables `viewangletox`/`xtoviewangle`
  from `R_InitTextureMapping` (r_main.c:549). These depend on `centerxfrac` and `FIELDOFVIEW`.
- Units: 1 map unit ≈ 1/32 m (decision B5), so an IPD of 63 mm is ≈ 2 units. `fixed_t` (16.16) is
  precise enough for that.

## Approach
1. **Eye offset**: in `R_SetupFrame`, add a render-only offset along the player's right vector.
   With view angle `a`, forward is `(cos a, sin a)` and right is `(sin a, −cos a)`:
   `viewx += eye_sign * ipd_units/2 * sin(a)`, `viewy -= eye_sign * ipd_units/2 * cos(a)`, where
   `eye_sign` is −1 for the left eye and +1 for the right eye. Pass it through a small global
   `r_eyeoffset` set by the caller; never touch `player->mo`.
2. **Convergence** (parallel cameras with horizontal image translation): the glasses' optics are
   parallel and the virtual screen is at `screen_dist`. Objects at that distance must have zero
   disparity. Shift each eye's projection centre by
   `shift_px = eye_sign * (ipd/2) * focal_px / screen_dist` (sign so that far objects get uncrossed
   disparity): `centerx = viewwidth/2 − shift_px`. This is an asymmetric frustum, identical to the
   off-axis projection in the reference code (`reference/stereo.c` in the glasses skill).
   `R_InitTextureMapping` must then be recomputed per eye. Better: build both table sets once and
   switch pointers per eye.
3. **Frame flow** in `D_Display` (via a hook to `src/`):
   for each eye: set offset and tables → `R_RenderPlayerView` → copy the view window from
   `screens[0]` to `eye_buffer[eye]`. Then give both buffers to `xr_submit_eye_indexed` (02.2).
4. 2D elements (status bar, menu) stay mono for now; they are handled properly in 03.5.
5. Debug options: `-eyesep <units>` to exaggerate the separation, and `-stereo-test` to render a
   fixed map position. Use these to check the sign of the offset (near objects must look near).

## Files
- `linuxdoom-1.10/r_main.c` (offset in `R_SetupFrame`, per-eye tables), `d_main.c` (hook in
  `D_Display`)
- new: `src/stereo_sw.c`, `src/stereo_sw.h`

## Acceptance criteria
- [ ] On the glasses, E1M1 shows clear depth: pillars and the imp in the start room stand in front of
      the walls.
- [ ] Swapping the eyes (`S`) makes the depth clearly wrong, which proves the sign is correct.
- [ ] A screenshot of an SBS frame shows a horizontal shift between the eyes, larger for near objects.
- [ ] `make test` still passes (game state unchanged).

## Risks and notes
- In 320×200 the disparity of distant objects is less than one pixel, so depth looks "cardboard"
  until 03.2 raises the resolution. Do not judge comfort before that.
- Sprites use `R_PointToAngle` relative to `viewx`/`viewy`. With an offset each eye may pick a
  different rotation frame for things right on a 45° boundary. Accept it for now; the GPU renderer
  uses one shared frame selection (04.6).
