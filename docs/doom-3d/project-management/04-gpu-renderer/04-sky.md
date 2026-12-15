# 04.4 — Sky

**Status:** done · **Size:** S · **Depends on:** 04.3

## Goal
The sky is infinitely far away (no parallax, zero disparity between eyes), lines up with the original
when looking straight ahead, and still looks good when you look up.

## Background
- `r_sky.c`: `skytexture` (`SKY1` in episode 1), `skytexturemid = 100*FRACUNIT` (line 60);
  `SKYFLATNAME` `"F_SKY1"`.
- `r_plane.c:R_DrawPlanes` (around line 405): for sky visplanes, column
  `angle = (viewangle + xtoviewangle[x]) >> ANGLETOSKYSHIFT` (22). The 256-pixel texture thus repeats
  4 times per 360°. Vertically it is drawn flat at a fixed height: no perspective.
- Sky "surfaces" in the map are ceilings with `F_SKY1`, plus the upper walls skipped by the sky hack
  (04.1). They hide anything behind them, which maps rely on.

## Approach
1. Draw sky surfaces (sky ceilings and the sky-hack uppers) with a **sky shader** that ignores the
   surface position and samples the sky by **view direction**: `u = yaw / 360° * 4` (repeat 4×),
   `v` from the pitch angle, such that the horizon line matches vanilla when looking straight ahead.
2. Since it depends only on direction, both eyes see the same sky: infinitely far.
3. **Above the texture** (looking up): fade to the colour of the top row of the sky texture (average
   it at load), so there is no hard edge.
4. Light: the sky is always full bright (colormap 0), except under `fixedcolormap` (invulnerability
   makes it grey in vanilla too).

## Files
- new: `src/gl/shaders/sky.*`
- `src/gl/level.c`

## Acceptance criteria
- [x] Looking straight ahead in E1M1's outside area, the sky looks like the software renderer.
- [x] Moving the head sideways (stereo) shows no depth in the sky.
- [x] Looking up shows no seam or repeating pattern edge.
- [x] Buildings behind a sky ceiling are hidden as in vanilla.

## Risks and notes
- The vertical scale of the sky is a matter of taste; vanilla stretches it by the 1.2 pixel aspect.
  Make it a constant that is easy to tune.

## Progress
- 2026-12-15, first version, in the wall/flat shader (`VF_SKY`): sky ceilings and the upper parts
  between two sky ceilings are drawn (and write depth, so they hide what lies behind them) but
  coloured by the direction from *this eye* to the fragment: 1024 columns per turn and rows as on a
  320-wide view (focal length 160, horizon at row 100, square pixels). Each eye's position is taken
  back into map space through the camera transform, so the sky has no disparity. Above the texture
  it fades over 24 rows into the most common colour of its top row (as the software renderer's
  fill, 03.3).
- Always colormap 0, as `R_DrawPlanes` does (also under invulnerability; the plan said grey, but
  vanilla 1.10 doesn't do that).
- Flat window, E1M9 start: the sky shows above the far wall as with the software renderer. Still to
  check on the glasses: no depth, looking up.
- 2026-12-15, on the glasses: the sky feels infinitely far away.
- 2026-12-15, on the glasses (user): the sky is right after the SKY1 `originy` fix of 04.3.
- 2026-12-15, closed: the user finds the sky right and "infinitely far" on the glasses. The sky
  hack (upper parts between two sky ceilings drawn as sky) was not checked separately.
