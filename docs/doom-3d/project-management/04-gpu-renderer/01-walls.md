# 04.1 — Walls

**Status:** done · **Size:** L · **Depends on:** 02.2, 04.8

## Goal
All walls of a level are built as real 3D geometry in OpenGL ES 3, with the same texture alignment
(pegging, offsets) as the software renderer. Together with 04.8 this is the first step of a renderer
where you can freely look around.

## Background
- Map data after `P_SetupLevel` (p_setup.c): `vertexes`, `lines` (`line_t`: `v1`, `v2`, `flags`,
  `sidenum[2]`, `frontsector`, `backsector`), `sides` (`side_t`: `textureoffset`, `rowoffset`,
  `toptexture`, `bottomtexture`, `midtexture`, `sector`), `segs` (`seg_t`: part of a line inside one
  subsector, with `offset` along the line) and `sectors` (`floorheight`, `ceilingheight`, `floorpic`,
  `ceilingpic`, `lightlevel`).
- The wall rules are in `r_segs.c:R_StoreWallRange`:
  - **one-sided** line: middle texture from floor to ceiling. With `ML_DONTPEGBOTTOM` (16) the
    *bottom* of the texture is aligned to the floor; otherwise the *top* is aligned to the ceiling;
  - **two-sided** line: an **upper** part where the front ceiling is higher than the back ceiling, and
    a **lower** part where the back floor is higher than the front floor.
    - Upper: with `ML_DONTPEGTOP` (8) the top of the texture is at the front ceiling; otherwise the
      bottom of the texture is at the back ceiling (so door textures move with the door).
    - Lower: with `ML_DONTPEGBOTTOM` the texture is aligned as if it started at the front ceiling;
      otherwise its top is at the back floor;
  - `rowoffset` shifts vertically, `textureoffset + seg->offset` horizontally;
  - **sky hack**: if front and back ceiling are both sky (`skyflatnum`), the upper part is not drawn.
- Two-sided middle textures (grates, fences) are "masked": transparent pixels, and drawn only once
  vertically (not tiled), in `r_segs.c:R_RenderMaskedSegRange`.
- Texture pixels map 1:1 to map units.

## Approach
1. New module `src/gl/level.c`: after `P_SetupLevel` (hook), build one static vertex buffer for all
   walls. Per seg, up to three quads (upper, middle, lower).
2. **Heights in the shader**: because doors and lifts move (04.5), a vertex does not store a fixed
   z. It stores *which* height it uses (front/back sector + floor/ceiling) as an index into a
   per-sector height table. The vertex shader reads the height from that table. Do the same for the
   texture `v` reference: the pegging rule determines which height is `v = 0`.
3. Vertex attributes per wall vertex: map `x`, `y`; sector index + floor/ceiling flag for z; `u`
   (units along the line + offsets); pegging reference sector/height + `rowoffset`; sidedef index (for
   texture and dynamic offsets, 04.5); light (sector index); wall orientation for fake contrast (04.3).
4. Masked middle textures: separate draw pass with alpha test (index 0 alpha from the patch mask,
   04.3), clamped vertically to one texture height.
5. Sky walls: draw upper parts between sky sectors with the sky shader (04.4) or skip them, following
   the sky hack.
6. Debug view: wireframe and "sector colour" mode, toggled with a key.

## Files
- new: `src/gl/level.c`, `src/gl/level.h`, `src/gl/shaders/wall.vert`, `wall.frag`
- `linuxdoom-1.10/p_setup.c` (hook after loading)

## Acceptance criteria
- [x] E1M1–E1M9 load without errors; all walls are present (compare with the software renderer from
      the same position, in flat mode at 90°).
- [x] Texture alignment of door frames, lifts and window sills matches the software renderer.
- [x] The grates in E1M1 (two-sided middle texture) are transparent and not repeated.
- [x] Opening a door: the upper texture moves with the door, like the original.

## Risks and notes
- Non-power-of-two texture heights tile oddly in vanilla ("tutti-frutti"). Mimic it only if it is
  visible in the shareware maps.
- Wall seams (T-junctions) between segs: use the exact `vertex_t` coordinates, never recomputed ones.

## Progress
- 2026-12-15, first step (`-gl`): `src/gl/level.c` builds all wall quads from the segs at the first
  capture after `P_SetupLevel` (`GL_LevelChanged`). Per vertex: map x/y, texture column, a height
  selector (sector floor or ceiling) with an optional clamp selector, and the pegging reference as a
  selector plus offset. The vertex shader looks the heights up in a per-sector RGBA32F table
  (floor, ceiling, light) copied at every capture, so doors and lifts need no rebuild. Upper parts
  clamp their bottom to the lower of both ceilings, lower parts their top to the higher of both
  floors, so a part that doesn't exist (an open door's lintel) collapses to nothing. The sky hack
  skips upper parts between two sky ceilings. Back faces are culled.
- Shaders are C strings in the source (as in `src/xr/present.c`) rather than separate files.
- Until textures (04.3) the walls show sector light with fake contrast and a 64-unit checker in
  texture space, which already shows alignment.
- Masked two-sided middle textures (`VF_MASKED`): one quad per seg; the vertex shader puts its top at
  the lower ceiling (its bottom at the higher floor when lower unpegged) plus the row offset, one
  texture height tall, clamped to the opening, as `R_RenderMaskedSegRange`. Gaps are discarded.
- Not yet: debug views, the E1M1–E1M9 check.
- 2026-12-15, closed: the pixel comparison of 04.3 covers walls and alignment at all nine map
  starts; doors checked on the glasses by the user. Grates: no difference with the software
  renderer seen in the flat window, not checked separately on the glasses.
