# 03.1 — Per-eye rendering

**Status:** done · **Size:** M · **Depends on:** 02.2

> **Removed on 2026-12-18.** The GPU renderer (epic 04) replaced the stereo software renderer described
> here, and id's `r_*` files are close to the original again. Commit `98069d6` is the last one with it.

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
- [x] On the glasses, E1M1 shows clear depth: pillars and the imp in the start room stand in front of
      the walls.
- [x] Swapping the eyes (`S`) makes the depth clearly wrong, which proves the sign is correct.
      (Insert, see 02.1.)
- [x] A screenshot of an SBS frame shows a horizontal shift between the eyes, larger for near objects.
- [x] `make test` still passes (game state unchanged).

## Risks and notes
- In 320×200 the disparity of distant objects is less than one pixel, so depth looks "cardboard"
  until 03.2 raises the resolution. Do not judge comfort before that.
- Sprites use `R_PointToAngle` relative to `viewx`/`viewy`. With an offset each eye may pick a
  different rotation frame for things right on a 45° boundary. Accept it for now; the GPU renderer
  uses one shared frame selection (04.6).

## Progress
- Implemented in `src/stereo_sw.c`, with small hooks in vanilla code:
  - `r_main.c`: `r_eyeoffset` (render-only offset along the right vector in `R_SetupFrame`);
    `R_InitTextureMapping` takes the focal length from `projection` instead of `centerxfrac` (same
    value in mono), and with a shifted centre `clipangle` uses the wider side;
  - `d_main.c`: `D_Display` calls `D3_RenderPlayerView` and `D3_StereoCancel` (wipe frames are mono; since 03.5 `D3_StereoWipe`).
- **Sign correction.** The formula in step 2 has the sign the wrong way round. With the left eye at
  `-e`, an object straight ahead at distance `d` lands `focal·e/d` pixels *right* of that eye's
  centre, so the left eye's centre must move *left*: `centerx = viewwidth/2 + eye_sign·shift`, with
  `eye_sign` −1 for the left eye. Then far objects get uncrossed disparity, as required.
- The tables that depend on the projection centre (`viewangletox`, `xtoviewangle`, `distscale`,
  `clipangle`, `centerx[frac]`) are built once per eye and copied in per eye (~20 KB): building them
  takes about a million steps. They are rebuilt when the view size, detail level, IPD or distance
  changes.
- Frame flow: right eye, copy of its view window; left eye, copy; then the normal 2D drawing on top
  of the left eye in `screens[0]`. `I_FinishUpdate` asks `D3_StereoFrame` for the two eye frames: the
  left one is `screens[0]`, the right one is `screens[0]` with every view pixel that 2D drawing did
  not change replaced by the right eye's render. HUD messages and the menu are therefore mono.
- `xr_present_indexed_eyes` uploads a texture per eye. Stereo only in SBS mode; MONO and FLAT are
  unchanged.
- Units: B5 (32 units per metre), so the default IPD is 2 units and the screen distance 96 units.
  `-eyesep <units>` overrides the eye separation for debugging.
- Testing without the glasses: `-headless -sbs` renders stereo and makes `DOOM3D_SCREENSHOT` write
  both eyes side by side (640×200). With `-eyesep 16` at the E1M1 start, measured disparity is +21 px
  for the far room, +14/+15 px for the pillars (closer, so smaller) and 0 for the status bar.
- `make test` also plays demo1 rendered in stereo (`-headless -sbs -eyesep 16`) and requires the
  same end state; it passes, also under ASan/UBSan. Full screen, low detail and small view sizes
  render without sanitizer reports. Mono output is byte-identical to before.
- The weapon (psprite) is drawn with the eye's shifted centre, so it sits at the screen distance,
  like a mono picture. It gets proper depth in 03.5/04.7.
- 2026-12-14, on the glasses: depth works and Insert (swap eyes) makes it wrong. The screen-distance
  keys show no visible change. Measured headless with `-eyesep 16`: far-room disparity +44 px at
  1.5 m, +21 px at 3 m, +2 px at 12 m, so the setting works; with the real IPD a 3 m → 6 m change
  moves far objects by only ~1.7 px of 320. It becomes visible with 03.2 (resolution and 42° FOV
  multiply the disparity by about 15).
- Before the glasses check: criteria 1 and 2 were open. At 320×200 the depth is small (far objects about
  3 px disparity), as the risks section predicts; 03.2 raises the resolution.
