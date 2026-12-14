# 03.3 — Head motion in the software renderer

**Status:** open · **Size:** M · **Depends on:** 02.3, 03.2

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
- [ ] Looking left/right/up/down/tilting keeps the world still relative to the glasses: no visible
      swimming at normal head speeds.
- [ ] At 30° pitch, walls are still recognizable (y-shearing distortion acceptable).
- [ ] The sky doesn't show a gap when looking up.
- [ ] Session test: 10 minutes of E1M1 on the glasses without discomfort, written up here
      (milestone M2).

## Risks and notes
- Y-shearing distorts more the further you look up or down. That is a limitation of this renderer,
  and one of the reasons for epic 04. Don't spend time perfecting it.
- Latency: sample the orientation right before rendering. The software renderer takes several ms per
  eye, so measure the time from sample to swap.
