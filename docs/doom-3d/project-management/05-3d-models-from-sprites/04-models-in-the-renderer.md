# 05.4 — Models in the renderer

**Status:** open · **Size:** L · **Depends on:** 05.3, 04.6

## Goal
The GPU renderer draws a 3D model instead of a billboard for each thing that has one, with the right
animation frame, orientation and lighting. This is milestone **M4**.

## Background
- Animation in DOOM is a state machine: each tic, `mobj->state` (from `info.c`) points to a sprite
  and frame. There are no in-between poses; models swap per frame just like sprites.
- With a model, the rotation frame (`rot`, 04.6) is no longer needed: the model itself rotates by
  `thing->angle`.
- `FF_FULLBRIGHT` frames and `MF_SHADOW` still apply.

## Approach
1. At level start, load all models for the sprites that appear in that level (`cache/models/`), using
   cgltf. Missing models fall back to billboards automatically.
2. One shared vertex buffer for all loaded models, a table (sprite, frame) → (first index, count,
   bounds).
3. Per thing per frame: model matrix = translation to the interpolated position (03.4) × rotation by
   the interpolated `angle` × scale (map units, plus `r_aspect_correct`).
4. Shader: the same palette/COLORMAP path as walls (04.3), with `_PALINDEX` per vertex and the sector
   light by distance. Optionally a small normal-based shading term so shapes read better (default low;
   vanilla has no directional light).
5. Full bright and fuzz as with billboards (04.6).
6. Key to toggle models/billboards at runtime, for comparison and screenshots.

## Files
- new: `src/gl/models.c`, `src/gl/models.h`, `src/gl/shaders/model.*`
- `third_party/cgltf/` (cgltf v1.15 from upstream, with its LICENSE)

## Acceptance criteria
- [ ] Monsters in E1M1 are 3D on the glasses: walking around an imp shows a consistent body.
- [ ] Animations (walking, attacking, dying) play in sync with the original timing.
- [ ] Things without a model stay visible as billboards.
- [ ] 60 fps is kept in E1M1 with all models on (re-check 04.10).

## Risks and notes
- Death frames often have a single rotation and become slabs or billboards. A mix of 3D living and
  flat dead monsters may look odd; decide per sprite in 05.5.
