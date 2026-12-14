# 02.3 — Head tracking

**Status:** open · **Size:** M · **Depends on:** 02.1

## Goal
The head orientation is available per rendered frame in a form that both renderers and the
game logic can use, with recenter, low latency and predictable behavior when the IMU is missing.

## Background
- `imu_get_orientation` returns a quaternion (head → world) in the OpenGL coordinate system: X right,
  Y up, Z backwards. The axis mapping `-x,+z,+y` has been verified by the user.
- The tracker is usable after ~0.3 s and then recenters automatically (yaw and pitch).
- DOOM uses BAM angles (`angle_t`, 32-bit, `ANG90` = 0x40000000), yaw counterclockwise
  from +x, and has no pitch or roll.
- Decision **B4 (open)**: look = aim via `ticcmd.angleturn`, or head decoupled from the player.

## Approach
1. In `xr_begin_frame`: read the quaternion once per frame, and derive from it:
   - `yaw` (about +Y, left is positive), `pitch` (about +X, up is positive), `roll`;
   - for the software renderer also as BAM: `yaw_bam = (angle_t)(yaw / (2π) * 2^32)`.
2. Define how the angle is **split**. This is the heart of B4:
   - **Variant A, look = aim** (recommended): each tic, the yaw change since the previous tic
     goes into `cmd->angleturn` (in `G_BuildTiccmd`; `angleturn` is BAM>>16). The player turns with your
     head. The remainder not yet in a tic is added as `viewangleoffset` at render time,
     so the image follows immediately at 60 Hz.
   - **Variant B, look only**: the game logic sees nothing. The yaw goes entirely to the camera
     (`viewangleoffset` or the GPU camera). You shoot where your body is pointing.
   - Make this a setting (`xr_head_aim 1/0`) and choose the default after playtesting in epic 03.
3. Pitch and roll are **display only**: they never enter the game logic (see 06.2 for
   autoaim and vertical aiming).
4. Recenter: hotkey plus automatic after loading a level. A recenter must not make the player
   turn; only the head's zero direction shifts.
5. Without IMU (`-noimu`, no glasses, or 2D mode): all angles 0, and everything works as in M1.
6. Latency: read the orientation as late as possible (just before rendering) and measure the time from
   reading to swap. A simple prediction (gyro × expected latency) is an optional improvement.

## Files
- `src/xr/xr.c`, `src/xr/xr.h` (angles in `XrFrame`)
- `linuxdoom-1.10/g_game.c` (`G_BuildTiccmd`, small hook into `src/xr`)

## Acceptance criteria
- [ ] A log line or overlay (debug key) shows yaw/pitch/roll; they match head movements.
- [ ] Variant A: turning the head 90° to the left turns the player 90° to the left, with no drift
      within 1 minute of standing still.
- [ ] A demo recorded with head tracking (`-record`) plays back identically without the glasses. That
      proves tracking only enters through the ticcmd.
- [ ] `make test` keeps passing.

## Risks and notes
- `angleturn` is 16-bit (BAM>>16): rounding per tic causes slow drift between head and player.
  Keep track of the rounding remainder and add it to the next tic.
- In variant A the player follows the head, including small tremors. A dead zone of a
  few tenths of a degree prevents "swimming".
