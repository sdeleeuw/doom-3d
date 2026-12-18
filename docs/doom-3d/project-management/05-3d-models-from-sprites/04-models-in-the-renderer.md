# 05.4 — Depth sprites in the renderer

**Status:** done, not adopted (see Outcome) · **Size:** L · **Depends on:** 05.3, 04.6

> **Removed on 2026-12-18.** The sprites stay flat (decision B7), so the code and tools described here
> are no longer in the repository. Commit `98069d6` is the last one that has them.

## Goal
The GPU renderer gives things real depth on the glasses, with the right animation frame, rotation
and lighting. This is milestone **M4**.

## Change of plan (2026-12-15)
The first version drew the voxel models of 05.2/05.3 as 3D models (GLB, turned by the thing's angle,
smooth turning, COLORMAP light with a little fake-contrast shading). It worked and stayed near
90 fps in a window, but the user found it ugly (decision B7): carving from 8 silhouettes of about
40×60 pixels gives one bulky shape without separate limbs, and colouring each voxel from one view
scrambles the pixel art into camouflage noise. That is the limit of silhouette carving itself.

Instead: **depth sprites**. The engine keeps drawing the original sprite images, chosen and placed
exactly as the billboards (04.6), but each pixel is moved toward the viewer by a depth taken from the
voxel model. From the front it looks exactly like the sprite; on the glasses the body has volume
(the belly in front, the arms beside it). Rotations still change in 45° steps, as in vanilla.

## Approach
1. `tools/depth_sprites.py` (offline): for every sprite lump of a frame with a voxel model (carved or
   lathe), the front surface of the model seen from the rotation that lump is drawn as (with the
   registration found in 05.2), filled in where the model misses the silhouette and smoothed. Output
   `cache/depth_sprites/<LUMP>.png` (grey = 128 + 2 × depth in map units, alpha = mask), `index.json`
   and preview sheets (depth next to the relief seen from 40° aside).
2. `src/gl/depth_sprites.c`: on first use, a grid mesh per lump: two triangles per opaque pixel, a
   corner's depth the mean of the opaque pixels around it (continuous surface; steps become steep
   slopes coloured by the edge pixel). One shared vertex and index buffer.
3. Per thing, in `sprites.c`: the rotation, flip, offsets and floor lift as for a billboard; if the lump
   has a relief it is drawn with one call (uniforms: position, the image's right-hand direction and
   the direction toward the eye point, offsets, flip), else as a billboard.
4. Same fragment shader as the billboards: COLORMAP light by distance, full bright, the fixed colormaps
   and fuzz (with a depth pre-pass, so a fuzzy relief darkens the background once).
5. Things nothing of which can be seen are skipped: frustum test per eye and a line of sight from the
   eye to the thing's middle and sides (`P_CheckSightPoint`, the monsters' own check from a point).
6. Delete toggles depth sprites at runtime (`xr_depth_sprites`, `-depthsprites` / `-nodepthsprites`,
   `-depthdir <dir>`). The stats line shows reliefs and triangles drawn per eye and the share out of
   sight.

## Files
- new: `tools/depth_sprites.py`, `src/gl/depth_sprites.c`, `src/gl/depth_sprites.h`
- `src/gl/sprites.c` (shares the placement and the fragment shader), `src/gl/level.c` (stats),
  `linuxdoom-1.10/p_sight.c` (`P_CheckSightPoint`), `src/platform/i_video_sdl.c` (option, Delete key),
  `src/third_party_impl.c` (stb_image for the PNGs)

## Acceptance criteria
- [ ] Monsters in E1M1 have depth on the glasses and look like the original sprites.
- [x] Animations (walking, attacking, dying) play in sync with the original timing: the frame and
      rotation come from the thing each frame, as for billboards.
- [x] Things without a depth image stay visible as billboards (items, decorations, death frames).
- [x] 60 fps is kept in E1M1 with depth sprites on (re-check 04.10).

## Progress
- 315 depth images (all rotations of the 30 sprites with a voxel model) in 1.7 s; depth from −29 to +38
  map units. The engine loads them in about 17 ms: 691k triangles in total, about 3k per imp image.
- In a flat window (demo1, E1M5) the picture is the same as with billboards, apart from occlusion
  where a relief reaches into a wall. Up to 9 reliefs and 18k triangles per eye are drawn; the line
  of sight leaves out 93–98% of the far ones. 90 fps as without.
- For comparison, the voxel models drew up to 132 models and 1M triangles per eye in the same demo
  (no sight test then).
- On the glasses (2026-12-15): the user sees the difference when toggling with Delete and keeps
  60 fps, but finds it "not a very good improvement" over flat sprites.
- `make test`: 7/7 PASS (the line-of-sight test changes only `validcount` and the sight globals, as
  the game's own checks do).

## Outcome (2026-12-15)
The user chose to keep sprites flat, as in the original, and to move on to epic 06. Depth sprites
stay in the code but are **off by default** (`xr_depth_sprites 0`); `-depthsprites` or Delete turns
them on for anyone who wants to compare. Milestone M4 ("monsters in 3D") is dropped. What was
learned:
- Silhouette carving from 8 small rotations gives bulky, noisy models (05.2: IoU about 0.8).
- Depth taken from those models keeps the pixel art, costs little and runs at 60 fps, but the depth
  of a monster at a few metres is too small to change the experience much.
- Untried: a stronger depth (a multiplier), a depth from the silhouette alone, or a learned depth
  estimate per image.

## Risks and notes
- A relief only has a front: seen far from the side it is a sheet. On the glasses the eyes see it
  almost head-on (it faces the point between the eyes), so that doesn't show.
- Single-rotation frames with no symmetry (most death frames) stay flat for now; 05.5 can give them an
  inflated depth (pillow from the silhouette) or a hand-set one.
- The voxel models (05.2, 05.3) remain the source of the depth; their GLB export is no longer drawn.
