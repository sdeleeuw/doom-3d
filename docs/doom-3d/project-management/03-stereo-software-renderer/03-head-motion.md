# 03.3 — Head motion in the software renderer

**Status:** done · **Size:** M · **Depends on:** 02.3, 03.2

> **Removed on 2026-12-18.** The GPU renderer (epic 04) replaced the stereo software renderer described
> here, and id's `r_*` files are close to the original again. Commit `98069d6` is the last one with it.

## Goal
Yaw, pitch and roll of the head move the image in the software renderer, so you can look around in
DOOM on the glasses. This completes milestone **M2**.

## Background
- **Yaw**: `viewangleoffset` (r_main.c:52) is added to the view angle in `R_SetupFrame`. It was meant
  for multi-monitor setups and is exactly what head yaw needs.
- **Pitch**: the renderer has no pitch. Walls are always vertical; `centery` (r_main.c:696) is the
  horizon line. Moving `centery` (y-shearing, as in Heretic/Hexen) is a good approximation for small
  angles. `yslope[]` depends on `centery` and must be rebuilt when it changes.
- **Roll**: the renderer can't roll. Rotating the finished image is exact for roll around the view
  axis.
- Head orientation per frame comes from `XrFrame` (02.3); variant A/B of decision B4 sets how yaw is
  split between the player and `viewangleoffset`.

## Approach
1. **Yaw**: per frame `viewangleoffset = head_yaw_bam − yaw_already_in_ticcmd` (variant A), or the full
   head yaw (variant B). Eye offsets (03.1) must use the final angle, including the offset.
2. **Pitch (y-shearing)**: `centery = r_height/2 + focal_px * tan(pitch)`, clamped to about ±35°.
   Rebuild `yslope` for the rows that are used (cheap: one division per row). Use the same value
   for both eyes.
3. **Roll**: give the eye quad in `present.c` a rotation of −roll around its centre. Render with some
   overscan (for example 10% on each side) so no black corners appear at moderate roll angles.
4. **Sky**: the sky texture is 128 pixels high and drawn with a fixed `skytexturemid`
   (r_sky.c:60). When looking up, the sky would end. Stretch the sky texture vertically or fill
   above it with the top row's colour, depending on how it looks.
5. Put head tracking on a key (`T`, as in the reference code), plus recenter (`R` alternative), so you can
   compare quickly.

## Files
- `linuxdoom-1.10/r_main.c` (`R_SetupFrame`, `yslope`), `r_plane.c` (sky)
- `src/stereo_sw.c`, `src/xr/present.c`

## Acceptance criteria
- [x] Looking left/right/up/down/tilting keeps the world still relative to the glasses: no visible
      swimming at normal head speeds.
- [x] At 30° pitch, walls are still recognizable (y-shearing distortion acceptable).
- [x] The sky doesn't show a gap when looking up.
- [x] Session test: 10 minutes of E1M1 on the glasses without discomfort, written up here
      (milestone M2).

## Risks and notes
- Y-shearing distorts more the further you look up or down. That is a limitation of this renderer,
  and one of the reasons for epic 04. Don't spend time perfecting it.
- Latency: sample the orientation right before rendering. The software renderer takes several ms per
  eye, so measure the time from sample to swap.

## Progress
- **Yaw** (step 1, variant A): `I_HeadTurn` now records, per built ticcmd, the head yaw the player's
  angle corresponds to once that ticcmd has run (sample minus the rounding rest still owed). Right
  before rendering, `I_HeadView` samples the head again and returns the difference with the entry of
  the last ticcmd the game ran (`gametic - 1`); the renderer adds it to the view angle as
  `r_headyaw`. That is a new global instead of `viewangleoffset`, because a non-zero
  `viewangleoffset` hides the weapon. Entries carry the recenter epoch, so a recenter never shows up
  as a jump. In demo playback the head doesn't turn the player and the extra angle is 0.
- **Pitch** (step 2): `centery = h/2 + focal · tan(pitch)` with the head's pitch clamped to ±35°,
  and `yslope` rebuilt for both eye contexts when it changes (one division per row). The weapon is
  drawn with the unshifted centre (`R_DrawPlayerSprites`), so it stays in front of the eyes.
- **Placement and roll** (step 3): the stereo frame carries the head yaw and pitch it was rendered
  for, and `xr_present_layers` places the view and the 2D panel straight ahead of a head with that
  pose (turned by the yaw, tilted by the pitch). The difference with the head at presentation time,
  and all of the roll, then show as motion of the picture: roll is exact, and the re-presents between
  tics (`I_Idle`) correct small yaw/pitch changes without rendering again.
- **Overscan**: the view is rendered larger than the eye's frustum, enough for the roll at render time
  plus 3° (in 2° steps, up to 30°) and 6% on each axis for head motion between rendering and showing.
  The focal length stays the same, so the extra rows and columns only widen the view; light, weapon
  and sky scale are unchanged. `MAXWIDTH`/`MAXHEIGHT` went to 2560×1600 for this. Without head
  tracking nothing changes (no overscan, no shearing). Cost, timedemo demo1 at 960: no head 755 fps,
  head level 687, pitch 20° roll 10° 555, roll 25° 458.
- **Sky** (step 4): above the top of the sky texture the column would wrap around and repeat the
  texture. First those rows got the top pixel of each sky column, which showed as vertical stripes
  on the glasses. Now they get one colour (the most common one in the texture's top row), dithered
  into each column's top pixel over 24 texels so there is no edge (`r_plane.c`). Vanilla views never
  reach above the texture, so this is a no-op there.
- **Keys** (step 5): End (tracking on/off) already switches all head motion off for comparison, and
  Home recenters (task 02.4); no separate keys added.
- **Two old out-of-bounds reads** surfaced in the sanitizer stress runs at 1920 wide (also without
  head motion): a wall seen exactly edge-on gave `finesine[-4096]` in `R_ScaleFromGlobalAngle`
  (`anglea`/`angleb` are now `angle_t`, as in Chocolate Doom) and `finetangent[4096]` for the texture
  column in `r_segs.c` (index now clamped).
- Checks: mono rendering byte-identical to before (screenshots at three view sizes); `make test`
  passes, including the new `demo2 (stereo, head pitch and roll)` case, also under ASan/UBSan;
  sanitizer runs of all demos at 1920 and 2560 wide with pitch ±35°/−60° and roll ±30° are clean.
- 2026-12-14, on the glasses: looking around keeps the world still, walls are fine at 30°, a
  session of E1M1 without discomfort. The sky stripes were fixed afterwards (above). The user now
  prefers 42.2° ("much more immersive") but felt small, close to the floor, with little room
  between floor and ceiling.
- **Pixel aspect** (the `r_aspect_correct` step deferred in 03.2): the original shows 320×200 on a
  4:3 monitor, so its pixels are 1.2 times as high as wide and everything looks 1.2 times taller
  than with square pixels. The eye views now render with rows 1.2 columns tall (fewer rows, same
  renderer maths as vanilla) and the presentation stretches them, exactly like the original;
  pitch shearing works in rows of that height.
- **Keys**: measured disparity at the E1M1 start (42.2°, 960 wide, left minus right): world scale
  32/24/16 gives −23/−24/−25 px at the horizon and −27 for the nearest visible floor; screen
  distance 1.5/3/6 m gives −49/−23/−10 px. With a 42° view (±12° vertically) the nearest floor in
  view is about 6 m away, so the world scale hardly matters until you look down or something comes
  close, and a 0.25 m distance step was about 2 px. Shift+PgUp/PgDn and [ ] now step by a factor
  1.25.
- FOV default (B3) back to 42.2°.
- F12 saves what the glasses show (`screenshots/doom3d-NNN.png`). The user's series showed the keys
  did work, but screen distance 20 → 5 m moved the picture by 12 px of 1920 and world scale 64 → 11
  by 10 px, both evenly over the whole picture: a vergence change, which is hardly seen as depth.
  At the real IPD DOOM's large rooms have almost no relative disparity.
- **Depth setting**: the eyes are now rendered `depth` × the IPD apart (`xr_depth_tenths`, `-depth`,
  [ and ] in steps of ×1.25 from 1× to 8×); the screen distance stays the plane without disparity.
  On the glasses the user compared `-eyesep 4`, 8 and 16 (2×, 4× and 8× the real separation at
  32 units/m): 16 made them squint, 4 was the calmest. With the [ ] keys afterwards, 1× (the real
  IPD) felt best, so that is the default, together with a 90° FOV again (B3).
- **Hotkeys removed**: [ ] (depth) and Shift+PgUp/PgDn (screen distance). Depth 1× is simply best,
  and the screen distance only moves the whole scene as one block, which the user couldn't see
  between 2.5 and 20 m. Both stay settable in the config (`xr_depth_tenths`, `xr_screen_dist_cm`)
  and with `-depth` / `-dist`.
- **Pixel aspect reverted to square** (2026-12-15): on reflection the user preferred the
  proportions without the 1.2 stretch. It stays available as `-tallpixels`. `-depth 2 -ipd 62.5`
  renders exactly like `-eyesep 4`. The world scale has no key any more (it did nearly the same).
- 2026-12-15: the user confirmed the sky looks good. All acceptance criteria are met; milestone M2
  reached.
