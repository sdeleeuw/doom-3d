# 04.5 — Moving sectors and dynamic map state

**Status:** open · **Size:** M · **Depends on:** 04.1, 04.2, 04.3, 03.4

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
- [ ] Doors, lifts and the stairs in E1M1–E1M3 move smoothly and identically to the software renderer.
- [ ] Flickering lights in E1M1 flicker; switches change texture when used.
- [ ] Nukage animates; scrolling walls (if present in the shareware maps) scroll.
- [ ] No per-frame vertex buffer uploads (check with a debug counter).

## Risks and notes
- Texture coordinates depend on heights (pegging). Compute them in the vertex shader from the same
  table, otherwise door textures slide wrong.
