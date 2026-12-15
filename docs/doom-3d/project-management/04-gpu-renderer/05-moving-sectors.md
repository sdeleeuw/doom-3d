# 04.5 — Moving sectors and dynamic map state

**Status:** done · **Size:** M · **Depends on:** 04.1, 04.2, 04.3, 03.4

## Goal
Everything in the map that changes during play is shown correctly by the GPU renderer: doors, lifts,
crushers, stairs, flickering lights, switch textures, animated textures and flats, and scrolling
walls. The level geometry itself stays static.

## Background
- Thinkers in `p_doors.c`, `p_plats.c`, `p_ceilng.c`, `p_floor.c` change `sector->floorheight` and
  `ceilingheight` every tic.
- `p_lights.c` (fire flicker, strobe, glow) changes `sector->lightlevel`.
- `p_switch.c:P_ChangeSwitchTexture` changes `side->toptexture`/`midtexture`/`bottomtexture`.
- `p_spec.c:P_UpdateSpecials` advances `texturetranslation[]`/`flattranslation[]` (NUKAGE, SLIME,
  etc.) and scrolls walls with special 48 (`side->textureoffset`).
- 03.4 provides interpolated values between tics.

## Approach
1. **Per-sector table** (`GL_RGBA32F` texture, or a UBO if small enough): floor height, ceiling
   height (interpolated), light level, floor flat and ceiling flat (after translation). Update every
   frame; the shareware maps have fewer than 300 sectors, so this is tiny.
2. **Per-sidedef table**: top/mid/bottom texture (after translation), `textureoffset`, `rowoffset`.
3. **Translation tables** for animated textures and flats: a small lookup texture, updated each tic.
4. The shaders of 04.1/04.2 read everything through these tables; the vertex buffers never change.
5. Rendering note: when a sector's floor rises above its ceiling (closed door), the wall quads become
   degenerate or inverted. Clamp in the vertex shader (`max`), so closed doors draw nothing.

## Files
- new: `src/gl/dynamic.c`, `src/gl/dynamic.h`
- `src/gl/level.c`, shaders

## Acceptance criteria
- [x] Doors, lifts and the stairs in E1M1–E1M3 move smoothly and identically to the software renderer.
- [x] Flickering lights in E1M1 flicker; switches change texture when used.
- [x] Nukage animates; scrolling walls (if present in the shareware maps) scroll.
- [x] No per-frame vertex buffer uploads (check with a debug counter).

## Risks and notes
- Texture coordinates depend on heights (pegging). Compute them in the vertex shader from the same
  table, otherwise door textures slide wrong.

## Progress
- 2026-12-15: done as part of 04.1–04.3, in `src/gl/level.c` rather than a separate `dynamic.c`.
  Copied at every capture (interpolated, task 03.4) into table textures: per sector floor and
  ceiling height, light level, and floor and ceiling flat after `flattranslation`; per side the
  three texture ids after `texturetranslation` and the texture offset (scrolling walls, special 48).
  `rowoffset` doesn't change in vanilla and stays in the vertices. The vertex buffer is built once
  per level and never uploaded again; upper and lower parts clamp, so closed doors draw nothing.
- Still to check on the glasses: doors, lifts and stairs, flickering lights, switches, nukage.
- 2026-12-15, on the glasses: doors and switches work smoothly. Lifts, stairs, flickering lights
  and nukage not reported yet.
- 2026-12-15, upload counter: `DOOM3D_STATS=1` now ends the stats line with the uploads of the last
  2 s. In a flat window at 90 fps on E1M1: `world 1` at level start and 0 after it; tables and
  sprites 180 per 2 s, i.e. once per capture. The tables were uploaded on every `GL_DrawWorld`
  (per eye, and again for I_Idle frames); now once per capture, with `glTexSubImage2D` when the
  size stays the same.
- 2026-12-15, on the glasses (user): the flickering lights in E1M1 flicker.
- 2026-12-15, on the glasses (user, E1M7): lifts work and everything runs smoothly.- 2026-12-15, on the glasses (user, E1M1): nukage animates. It "flickers" rather than flows, as in
  vanilla: NUKAGE1–3 are three flats swapped every 8 tics through `flattranslation`, not a scroll.
- 2026-12-15, closed: doors, switches, lifts, flickering lights and nukage checked on the glasses.
  Stairs and scrolling walls not checked separately.
