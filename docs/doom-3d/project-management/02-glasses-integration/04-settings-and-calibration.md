# 02.4 — Settings and calibration

**Status:** in progress · **Size:** S · **Depends on:** 02.2, 02.3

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
- [x] The command line takes precedence over `default.cfg`.
- [x] An original `default.cfg` (without `xr_` lines) still works and gets the default values.

## Risks and notes
- Explain in the README and in the game that too large an IPD causes the eyes to turn inward
  (uncomfortable). Clamp the configured value to 50–75 mm.

## Progress
- Settings in `defaults[]` (`m_misc.c`), variables in `src/platform/i_video_sdl.c`:
  `xr_mode` ("flat"), `xr_ipd_mm` (63), `xr_screen_dist_cm` (300), `xr_fov_tenths` (900 since 03.2, was 422; see B3), `xr_imu` (1),
  `xr_imu_axes` ("-x,+z,+y"), `xr_head_aim` (1).
- `xr_mode` defaults to "flat" on purpose: DOOM only takes over the glasses with `-xr`, or when the
  user puts "auto" in the config. That also keeps test runs by agents off the glasses.
- `xr_head_aim` defaults to 1: the user tried head aim on the glasses (2026-12-14) and liked looking
  left and right. It has no effect without tracking.
- Not added yet: `xr_msaa` (DOOM's flat picture gains nothing from it; add with the GPU renderer) and
  `xr_world_scale` (add with the stereo renderer, epic 03, when it is used).
- Command line overrides the config: `-flat`, `-xr`, `-sbs`, `-mono`, `-noimu`, `-headaim`,
  `-noheadaim`, `-ipd <mm>`, `-dist <m>`, `-fov <deg>`. A command-line value is not saved, unless a
  hotkey is used in that session (then the current IPD and distance are stored).
- Hotkeys (Home, PgUp/PgDn, Shift+PgUp/PgDn, ...) show the new value as a DOOM message
  ("IPD 64 MM, SCREEN AT 3.00 M" or "VIEW RECENTERED") and update the values `M_SaveDefaults` writes.
- An unknown `xr_mode` prints a warning and falls back to flat. The IPD is clamped to 50–75 mm in
  `src/xr`.
- Verified: an old config with only vanilla lines keeps its values and gains the `xr_` lines with
  defaults on exit; config values are used; `-ipd` overrides the config without being saved.
- 2026-12-14, on the glasses: Home, PgUp/PgDn (IPD) and End work. The screen-distance keys show
  their message but change nothing visible, and Insert (swap eyes) shows no difference. Both are
  expected while both eyes get the same flat picture: the virtual screen scales with its distance (it
  always fills 90% of the view) and sits in the zero-disparity plane. Distance and eye swap only
  become visible with per-eye rendering (epic 03); `xr_test` already shows them.
- Still to do: try the hotkey save on the glasses; the comfort note about IPD belongs in the README
  (06.3). `tools/read-calibration.py` (optional) is not done.
