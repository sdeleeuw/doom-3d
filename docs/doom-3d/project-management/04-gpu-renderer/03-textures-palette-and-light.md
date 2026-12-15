# 04.3 — Textures, palette and light

**Status:** in progress · **Size:** L · **Depends on:** 04.1, 04.2

## Goal
The GPU renderer looks like DOOM: 8-bit palette colours, light in 32 bands that fall off with
distance (decision B6), fake contrast on walls, and the same textures as the software renderer.

## Background
- **Textures** are composed from patches (`TEXTURE1`/`TEXTURE2` + `PNAMES`, built in
  `r_data.c:R_GenerateComposite`). Flats are raw 64×64 lumps between `F_START`/`F_END`. Patches use the
  column format with posts (transparent gaps).
- **PLAYPAL**: 14 palettes of 256 RGB colours (0 = normal, 1–8 = red damage, 9–12 = yellow bonus,
  13 = green radiation suit).
- **COLORMAP**: 34 tables of 256 indices: 0–31 light levels (0 = brightest), 32 = invulnerability
  (inverse grey), 33 = all black.
- **Light**: `lightnum = (sector->lightlevel >> LIGHTSEGSHIFT) + extralight` (r_segs.c:122), with
  **fake contrast**: walls along the x axis (`v1.y == v2.y`) get `lightnum−−`, along the y axis
  `lightnum++` (r_segs.c:125-127). Then the distance picks a colormap from `scalelight` (walls/sprites,
  by scale) or `zlight` (floors, by depth). See `R_InitLightTables` (r_main.c:624) and
  `R_ExecuteSetViewSize` (r_main.c:745): `startmap = ((15 − lightnum) * 2) * 32 / 16`,
  `level = startmap − scale / DISTMAP`, clamped to 0..31.

## Approach
1. **Upload as indices**: composite all wall textures, flats and sprite patches at level load into an
   atlas of `GL_RG8` (R = palette index, G = coverage/alpha). Nearest filtering, no mipmaps at first.
   Wrap within the sub-rectangle in the shader (`fract`). Keep a per-texture table (atlas rect,
   size) as a uniform buffer or texture.
2. **Colour lookup in the fragment shader**: `index → COLORMAP[level][index] → PLAYPAL[pal][…]`.
   COLORMAP as a 256×34 R8 texture, PLAYPAL as 256×14 RGBA8.
3. **Light level per fragment**: compute `level` from the sector light and view-space depth with the
   formulas above, using the vanilla 90° / 320-pixel reference so the result doesn't depend on our FOV
   or resolution (same idea as 03.2). Walls use the scale formula, floors the z formula. Fake contrast
   via a vertex attribute.
4. **Option "smooth light"** (B6): interpolate between colormap levels, or compute light directly
   in RGB. Default off.
5. **Extra light** (`extralight` from muzzle flashes) and `fixedcolormap` (light amp, invulnerability)
   as uniforms; see 04.9.
6. Validation: render the same view with both renderers in flat mode and compute the pixel difference
   (`tools/compare.py`). Expect small differences at edges, none in the colours.

## Files
- new: `src/gl/textures.c`, `src/gl/textures.h`, `src/gl/shaders/common.glsl`
- `src/gl/level.c`
- new: `tools/compare.py`

## Acceptance criteria
- [ ] Screenshots of both renderers in flat mode at 90° at the start of E1M1 look the same, including
      light bands on the floor in the dark room.
- [ ] Fake contrast is visible on walls (vertical and horizontal walls differ in brightness).
- [ ] Transparent parts of patches (grates, sprite edges) are exactly transparent; no colour fringes.

## Risks and notes
- Atlas size: the shareware texture set fits easily in 4096×4096. With mipmaps (later, against
  shimmering at 1920 px per eye) the atlas needs padding; consider a texture array instead.
- Nearest filtering plus the high per-eye resolution shows shimmer at a distance. Evaluate on the
  glasses; the 8-bit look is a goal, not a constraint.

## Progress
- 2026-12-15, first version (`src/gl/textures.c`, shaders in `src/gl/level.c`):
  - one `GL_RG8UI` atlas (index, coverage) with all wall textures and flats, shelf-packed, 4096
    wide; textures composed by `R_ComposeTexture` (r_data.c), which keeps the gaps between posts as
    coverage 0 (discarded in the shader). A rectangle table per texture id (`RGBA16I`) gives the
    place; the shader wraps with `mod` within it and uses `texelFetch`, so no filtering;
  - COLORMAP as `R8UI` 256×34, the palette from the presenter (texture unit 1, so damage and pickup
    tints and gamma come along for free);
  - light per fragment with the vanilla tables' formulas for a 320-wide view: walls
    `startmap − min(2560/dist, 47)/2`, flats `startmap − (160/(dist/16 + 1))/2`, with fake contrast,
    `extralight` and `fixedcolormap`. The distance is horizontal from the eye instead of along the
    view direction, so light doesn't change when the head turns (vanilla's view-plane distance
    would make walls brighten at the edges of a turned head);
  - texture ids per side and per sector are copied at every capture after `texturetranslation` /
    `flattranslation`, so animated textures, flats and switches change without a rebuild.
- Flat window at the E1M1 start: looks like the software renderer (textures, nukage, light bands).
  A pixel comparison (`tools/compare.py`) is still to do.
