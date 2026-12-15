# 04.3 — Textures, palette and light

**Status:** done · **Size:** L · **Depends on:** 04.1, 04.2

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
   (`tools/compare.c`, `tools/compare-renderers.sh`). Expect small differences at edges, none in the colours.

## Files
- new: `src/gl/textures.c`, `src/gl/textures.h`, `src/gl/shaders/common.glsl`
- `src/gl/level.c`
- new: `tools/compare.c`, `tools/compare-renderers.sh` (`make compare`)

## Acceptance criteria
- [x] Screenshots of both renderers in flat mode at 90° at the start of E1M1 look the same, including
      light bands on the floor in the dark room.
- [x] Fake contrast is visible on walls (vertical and horizontal walls differ in brightness).
- [x] Transparent parts of patches (grates, sprite edges) are exactly transparent; no colour fringes.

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
- 2026-12-15, pixel comparison: `make compare` builds `build/compare` (stb_image, C rather than
  the planned Python: no PIL or numpy in the shell). `tools/compare-renderers.sh` takes the start of
  E1M1–E1M9 with both renderers in a flat window (`-nomonsters`, `screenblocks 10`, the shot at game
  tic 105 via the new `DOOM3D_SCREENSHOT_TIC`, so both runs show the same game state) and compares
  one pixel per 320×200 pixel (`-g 320x200`, at the left edge of a column like `xtoviewangle`, the
  centre of a row like `yslope`). Classes: exact, shifted (same colour one pixel away), close
  (within a sum of 48, about one light level) and differs. The comparison found and fixed:
  - the GPU world in a flat window used square pixels and the window's centre as horizon; it now
    gets vanilla's projection (only the view window of the letterboxed 320x200 screen, 90° across,
    rows 1.2× taller, horizon at the view window's centre; `vanilla_projection` in i_video_sdl.c);
  - light by distance from the eye differs from vanilla's depth; a flat window
    (`GL_SetFlatView`) now uses the depth along the view direction for walls, flats and sprites,
    and sprites parallel to the view plane like `R_ProjectSprite`. Stereo keeps distance and
    eye-facing billboards (unchanged when you turn your head);
  - `R_ComposeTexture` applied a patch's `originy` in columns covered by a single patch, where
    vanilla (`R_GenerateLookup`) takes the patch column as is. Affects SKY1 (8 rows), TEKWALL5,
    BROWN144, AASTINKY and the DIRT switches.

  Result (percent of the 320×200 pixels):

  | map | exact | shifted | close | differs |
  |---|---|---|---|---|
  | E1M1 | 74.9 | 19.5 | 5.2 | 0.5 |
  | E1M2 | 73.8 | 18.2 | 7.2 | 0.7 |
  | E1M3 | 78.0 | 19.7 | 1.0 | 1.3 |
  | E1M4 | 81.5 | 16.2 | 2.1 | 0.2 |
  | E1M5 | 79.7 | 17.3 | 3.0 | 0.0 |
  | E1M6 | 70.8 | 24.5 | 4.2 | 0.5 |
  | E1M7 | 61.6 | 30.1 | 7.9 | 0.4 |
  | E1M8 | 89.5 | 10.4 | 0.1 | 0.0 |
  | E1M9 | 77.6 | 17.9 | 4.3 | 0.1 |

  What remains is understood: "shifted" and "close" are texel edges (vanilla's fixed-point
  texture steps against exact interpolation; high-contrast or distant textures show it most),
  "differs" is almost entirely corpses lying partly below the floor, which the GPU renderer lifts
  onto it on purpose (04.6). Colours and light levels match.
- 2026-12-15, closed: transparency checked through the pixel comparison (sprite edges match).
