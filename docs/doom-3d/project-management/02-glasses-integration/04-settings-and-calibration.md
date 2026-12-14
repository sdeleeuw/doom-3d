# 02.4 — Settings and calibration

**Status:** open · **Size:** S · **Depends on:** 02.2, 02.3

## Goal
All glasses settings can be saved, adjusted during play and overridden from the
command line, with sensible defaults for these glasses.

## Background
- DOOM stores settings in `default.cfg` via the `defaults[]` table in `m_misc.c`. After 01.2
  it can also handle strings and multiple types.
- Values for the glasses (source: the glasses' calibration JSON, see the skill):
  - FOV per eye 42.2° × 24.6°;
  - IPD default 63 mm, never set larger than the player's real IPD;
  - screen distance 3 m (determines where 2D content is placed and the stereo convergence).
- The calibration JSON can be read via the MCU (`tools/` in the skill). It contains the exact FOV and
  the distance between the display centers for each device.

## Approach
1. New settings in `defaults[]`, with prefix `xr_`:
   - `xr_mode` (auto/flat/sbs/mono), `xr_ipd_mm` (63), `xr_screen_dist_cm` (300), `xr_fov_tenths`
     (422), `xr_imu` (1), `xr_imu_axes` ("-x,+z,+y"), `xr_head_aim` (1), `xr_msaa` (4),
     `xr_world_scale` (32 units per m, see B5).
   - DOOM settings are integers: store mm/cm/tenths and convert on load.
2. Command line: `-xr`, `-noimu`, `-ipd <mm>`, `-fov <degrees>`, and whatever else is needed.
3. During play: hotkeys for IPD, distance and recenter (02.1, step 5). A message via
   `players[consoleplayer].message` shows the new value. Later possibly an
   "XR" submenu in `m_menu.c`.
4. Optional: `tools/read-calibration.py` reads the glasses' calibration JSON and prints the
   recommended values. Don't read it automatically at startup; that takes time and occupies the MCU.

## Files
- `linuxdoom-1.10/m_misc.c` (`defaults[]`), `d_main.c` (options)
- `src/xr/xr.c` (pass config through)
- optional: `tools/read-calibration.py`

## Acceptance criteria
- [ ] Changes made via hotkeys are saved to `default.cfg` on exit and used the next
      time.
- [ ] The command line takes precedence over `default.cfg`.
- [ ] An original `default.cfg` (without `xr_` lines) still works and gets the default values.

## Risks and notes
- Explain in the README and in the game that too large an IPD causes the eyes to turn inward
  (uncomfortable). Clamp the configured value to 50–75 mm.
