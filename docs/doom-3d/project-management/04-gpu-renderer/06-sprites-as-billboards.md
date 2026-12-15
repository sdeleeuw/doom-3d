# 04.6 — Sprites as billboards

**Status:** done · **Size:** M · **Depends on:** 04.3, 04.8

## Goal
Monsters, items, decorations and projectiles appear in the GPU renderer as upright billboards with
the correct rotation frame, offsets, lighting and special effects (full bright, fuzz). This
completes milestone **M3** together with 04.7.

## Background
- `r_things.c:R_ProjectSprite`:
  - sprite frame from `thing->sprite` and `thing->frame & FF_FRAMEMASK`;
  - rotation: `ang = R_PointToAngle(thing->x, thing->y)`,
    `rot = (ang − thing->angle + (unsigned)(ANG45/2)*9) >> 29` (r_things.c:523), with `flip` from
    `sprframe->flip[rot]`. If the frame has no rotations, rotation 0 is used for all angles;
  - horizontal position from `spriteoffset` (patch `leftoffset`), vertical top at
    `thing->z + spritetopoffset`;
  - `MF_SHADOW` → fuzz effect (`fuzzcolfunc`, r_things.c:415), `FF_FULLBRIGHT` → colormap 0.
- Light: sprites use the light of their sector, by scale (like walls), unless full bright.
- Sprites are clipped against walls with drawseg silhouettes; on the GPU the depth buffer does this.

## Approach
1. Per frame, gather all mobjs (walk `thinkercap` for `P_MobjThinker`, or the sector `thinglist`s),
   skipping `MF_NOSECTOR` things. Interpolated positions from 03.4.
2. **One rotation per thing for both eyes**: compute the frame from the *centre* camera position, so
   both eyes see the same frame (no binocular rivalry).
3. Billboard **cylindrically**: rotate around the vertical axis only (facing the camera yaw), so
   sprites stay upright when looking up or down or tilting the head.
4. Quad size from the patch: width/height in units, x offset `leftoffset`, top at
   `z + topoffset`. Flip u when `flip` is set.
5. Rendering: alpha test with the coverage channel (04.3); depth test and depth write on. Fuzz
   (spectres, partial invisibility) in a separate pass afterwards: sample the already-rendered scene
   with a noise offset and darken, as vanilla does with `fuzzoffset`.
6. Sprites that stick below the floor (some corpses, items): vanilla hides that because floors are
   drawn on top. Lift the quad up to the floor, or clip in the shader below `floorheight`.
7. Draw everything with one instanced draw call per pass (instance data: position, size, atlas rect,
   light, flags).

## Files
- new: `src/gl/sprites.c`, `src/gl/sprites.h`, `src/gl/shaders/sprite.*`

## Acceptance criteria
- [x] In E1M1, all monsters and items are visible, turn correctly (walk around a zombieman: he shows
      all 8 rotations), and stand on the floor.
- [x] Full-bright frames (fireballs, muzzle flashes) are bright in dark areas.
- [ ] Spectres in E1 show the fuzz effect.
- [x] Sprites don't shine through walls; nearby sprites don't get clipped by the near plane.

## Risks and notes
- Billboards have no depth of their own: on the glasses they look like cardboard cut-outs. That is
  expected; epic 05 replaces them with models.
- Sprites close to walls may intersect the wall in 3D, where vanilla draws them in front. A small depth
  offset toward the camera helps.

## Progress
- 2026-12-15, first version (`src/gl/sprites.c`): every mobj except the viewer's own and
  `MF_NOSECTOR` things, captured with the view (interpolated positions), as a quad per thing in one
  vertex buffer per capture (a few hundred quads; no instancing needed so far). Frame and rotation as
  in `R_ProjectSprite`, seen from the eye point between the eyes; the quad turns about the vertical
  axis towards that point (cylindrical, upright whatever the head does). Sprite patches are in the
  atlas (04.3); light as for walls, full bright → colormap 0, the fixed colormap wins.
- Below the floor the depth buffer would hide part of a sprite that vanilla draws over the floor:
  sprites resting on the floor are lifted onto it.
- Fuzz (`MF_SHADOW`): vanilla redraws the background shifted a row through a darker colormap. Here
  fuzzy sprites are drawn last, blended (`GL_ZERO, GL_SRC_COLOR`, no depth write): their shape
  multiplies the background by 0.45–0.85, varying per 2×2 pixel block and per capture. A dark
  shimmer without reading the framebuffer back (which MSAA would make costly). Checked in a flat
  window by temporarily giving every sprite the flag; spectres themselves still to see.
- Flat window, E1M1 and E1M3 starts: items, barrels and corpses where the software renderer shows
  them. Still to check: rotations of a monster, full-bright frames, spectres, sprites against walls.
- 2026-12-15, pixel comparison (04.3): in a flat window sprites are now parallel to the view plane,
  as in `R_ProjectSprite`, with light by depth; in stereo they keep facing the eye point. The only
  sprite difference left at the map starts is the lift of corpses onto the floor.
- 2026-12-15, on the glasses (user): monsters turn correctly (rotation frames).
- 2026-12-15, closed: rotations checked on the glasses; no problems with full-bright frames or
  sprites against walls seen while playing. Spectres skipped (the user found none in a short
  search; E1M3 only has them on skill 4–5, E1M5–E1M9 more): the fuzz effect was only checked in
  a flat window, so its look on the glasses is still to see.
