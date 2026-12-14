# 04.8 — Stereo camera and scale

**Status:** open · **Size:** S · **Depends on:** 02.1, 02.3

## Goal
A camera that converts the player's position and the head orientation into correct per-eye view and
projection matrices, at a world scale that feels natural. Build this first in epic 04: walls and
floors need it to be visible at all.

## Background
- DOOM coordinates: `x` east, `y` north, `z` up, in map units; angles counter-clockwise from +x.
- OpenGL (and `src/xr`): X right, Y up, Z toward the viewer (looking down −Z).
- Decision B5: 1 m = 32 units; the player is 56 units tall and the eyes are at `viewheight`
  41 units (`VIEWHEIGHT` in `p_local.h`), so about 1.28 m — a seated eye height.
- `src/xr` (02.1) already produces per-eye view and projection matrices for a head in an arbitrary
  world (off-axis, `view = translate(−eye) · R_headᵀ`).

## Approach
1. Conversion DOOM → GL: `gl = (x, z, −y) / scale`, with `scale = xr_world_scale` (32). Apply it as a
   model matrix, so the vertex buffers keep map units.
2. Camera = player body + head: position `(mo->x, mo->y, viewz)` interpolated (03.4); body
   rotation = yaw of `mo->angle` (rotation about GL +Y by `angle − 90°`, so DOOM's east-facing 0°
   becomes −Z forward); head = IMU quaternion (02.3). Variant A of B4: the body yaw already contains
   the head yaw, so remove the head yaw from the quaternion to avoid counting it twice.
3. Per eye: `xr_begin_frame` gives eye offsets and projection; combine with the body transform.
4. Near and far planes: 0.05 m and 1000 m, 24-bit depth (GLES3 has no reversed Z without extensions).
   Check for z-fighting on distant walls.
5. Optional `r_aspect_correct` (03.2): scale world z by 1.2.
6. Tuning: test the scale on the glasses with a few values (28, 32, 36 units/m) and record the
   choice. View bob off by default for comfort (06.2).

## Files
- new: `src/gl/camera.c`, `src/gl/camera.h`

## Acceptance criteria
- [ ] A test scene (a few coloured map-aligned boxes) appears in the expected direction: north is
      in front at angle 90°.
- [ ] Turning the head moves the world in the opposite direction; with tracking off, the view equals
      vanilla's at a 42.2° FOV.
- [ ] Doors (128 units wide) and corridors feel plausible on the glasses; scale choice documented.

## Risks and notes
- DOOM's world is not to scale: a player is 32 units wide and doors are often huge. A single scale
  is a compromise; that's why it is a setting.
