# 03.2 — Higher resolution and correct FOV

**Status:** done · **Size:** L · **Depends on:** 03.1

> **Removed on 2026-12-18.** The GPU renderer (epic 04) replaced the stereo software renderer described
> here, and id's `r_*` files are close to the original again. Commit `98069d6` is the last one with it.

## Goal
Each eye is rendered at a resolution and field of view that fit the glasses: 16:9, 42.2° horizontal,
square pixels. Lighting and proportions stay the same as in the original.

## Background
- `SCREENWIDTH` 320 and `SCREENHEIGHT` 200 are compile-time constants (`doomdef.h:110`), used in
  `r_*.c`, `v_video.c`, `am_map.c`, `st_stuff.c`, `wi_stuff.c`, `f_finale.c`, `m_menu.c`, `hu_lib.c`
  and `d_main.c`. Many arrays are sized with them (`viewangletox`, `ylookup`, `columnofs`, the clip
  arrays, `floorclip`/`ceilingclip`, `spanstart`, etc.).
- `FIELDOFVIEW` 2048 (r_main.c:48) in fine angles (8192 = 360°) is **90°**. `focallength =
  centerxfrac / tan(45°)` (r_main.c:557).
- `projection = centerxfrac` (r_main.c:700) sets the vertical scale. With 320×200 on a 4:3 monitor,
  pixels are 1.2× taller than wide; the original art is drawn for that.
- `yslope[]` (r_main.c:734) and the light tables `scalelight`/`zlight` (r_main.c:624, 745) assume
  `SCREENWIDTH` and a 90° FOV.
- The glasses: 42.2° × 24.6° per eye, 1920×1080 per eye; tan(12.3°)/tan(21.1°) ≈ 0.565, so 16:9.

## Approach
1. **Split 3D resolution from 2D resolution.** 2D code (menu, status bar, intermission) keeps
   drawing in 320×200 (`SCREENWIDTH/SCREENHEIGHT` stays as-is for `v_video.c` and friends; 03.5 puts
   that on a virtual screen). The 3D view gets its own runtime size `r_width × r_height`:
   - replace all `SCREENWIDTH`/`SCREENHEIGHT` in `r_*.c` with `r_width`/`r_height` or a `MAXWIDTH`
     for static arrays (for example 2048×1152);
   - the 3D view renders into its own buffer instead of `screens[0]`
     (`ylookup`/`columnofs` point at it).
2. **FOV**: make the field of view a variable, `r_fov_fine = 42.2/360*8192 ≈ 960`, and:
   - `focallength = centerxfrac / tan(fov/2)`;
   - `projection = focallength` (square pixels, so horizontal and vertical scale are equal);
   - `yslope[i] = FixedDiv(focallength, |dy|)` instead of `viewwidth/2`.
3. **Keep lighting distance-based**: the original light tables convert "scale" to a light level. Make
   that independent of FOV and resolution by normalizing scale to the reference
   (`scale * 160 / focal_px`), so a wall at 512 units has exactly the same colormap as in vanilla.
4. **Vertical stretch**: square pixels make the world look about 17% lower than players are used to.
   Add an option `r_aspect_correct` (default on) that scales world heights by 1.2 in the projection.
   Evaluate on the glasses together with the scale decision B5 and record the result.
5. **Performance**: start at 960×540 per eye (upscaled by `present.c` with nearest or linear
   filtering), measure, and raise it if the frame budget allows. `detailshift`
   (low-detail mode) remains a quick fallback.
6. Keep `-flat` mode (laptop window, 90°) working; it uses the same code with other values.

## Files
- `linuxdoom-1.10/r_main.c`, `r_draw.c`, `r_plane.c`, `r_segs.c`, `r_things.c`, `r_bsp.c`,
  `r_state.h`, `r_main.h`, `doomdef.h`
- `src/stereo_sw.c`

## Acceptance criteria
- [x] At 1920×1080 per eye a doorway in E1M1 looks undistorted; a square floor tile looks square from
      above.
- [x] Head-tracked rotation feels "fixed in the world": turning 30° moves the scene 30°, without the
      scene sliding.
- [x] Light falloff with distance matches vanilla (compare screenshots in flat mode at 90° with the
      original 320×200).
- [x] Two eyes at 960×540 sustain 60 fps on the Iris Xe (measure and record the numbers here).

## Risks and notes
- Static array sizes: rendering wider than `MAXWIDTH` must be refused, not overflow.
- Fixed-point overflow at high resolution: `R_ScaleFromGlobalAngle` clamps the scale to 64×; at
  1920 px wide that clamp may hit sooner. Check for wall "spikes" close to walls.
- Visplane overflow (`MAXVISPLANES` 128, `MAXOPENINGS`): raise the limits; higher resolutions need
  more openings.

## Progress
- **Approach as implemented.** Only the stereo path (SBS, and `-headless -sbs`) renders at high
  resolution; flat and mono keep the vanilla 320×200 path, byte-identical to before (checked with
  screenshots at three view sizes, normal and low detail). The 3D view of each eye renders into its
  own buffer (`eye_buf` in `src/stereo_sw.c`).
- **View contexts instead of replacing every constant.** All renderer globals that depend on the
  view (sizes, centres, `projection`, column/span functions, `ylookup`/`columnofs`, `viewangletox`,
  `xtoviewangle`, `distscale`, `yslope`, `scalelight`, psprite scale, ...) are saved and loaded as one
  set. Each eye has a context built once, like `R_ExecuteSetViewSize` but with its own buffer, square
  pixels and the glasses' FOV; the vanilla context is restored after rendering, so the 2D code
  (`d_main.c`, `hu_lib.c`, the border) keeps seeing 320×200 values.
- Vanilla changes (all identical in vanilla mode): `MAXWIDTH`/`MAXHEIGHT` 1920×1080 in `doomdef.h`
  for the static arrays; `r_pitch`/`r_rows` instead of `SCREENWIDTH` in the column drawers and fuzz
  table; `visplane_t.top/bottom` as `unsigned short` (rows above 255) with sentinel 0xffff;
  `r_fieldofview`, `r_lightscale` and `r_maxscale` instead of `FIELDOFVIEW`, the raw scale as light
  index and the 64× clamp; `basexscale`/`baseyscale` from `projection`; the `xtoviewangle` scan runs
  right to left so it is linear (same result).
- **Light** is normalised to a vanilla full-width view: `index = scale · 160 / focal`, and the clamp
  scales with the focal length. Rendering at 90° in high resolution and comparing the mean brightness
  of the same view angles with vanilla: E1M1 34.5 vs 34.8, E1M3 49.7 vs 49.6.
- **Resolution**: `-eyewidth <px>` (default 960) at the eye's aspect ratio (16:9 on the glasses).
  Timedemo demo1, both eyes, one core: 960×540 818 fps, 1280×720 325 fps, 1920×1080 175 fps (mono
  vanilla 3449 fps). Rendering happens once per tic, so even 1920 is cheap. Note: DOOM's fine angles
  (0.044°) are about one pixel at 960 and two at 1920 at 42°, so wall edges do not get sharper above
  960; sprites and textures do a little. Compared side by side, 960 and 1920 look almost the same.
- **Presentation**: `xr_present_layers` draws each eye's view on a quad that exactly covers the eye's
  frustum at the screen distance (so every pixel lies along the ray it was rendered for), then the
  2D screen as the usual 90% panel with a mask. The mask (an early part of 03.5) marks what 2D code
  drew: the view window is filled with palette index 247 before 2D drawing, and pixels that still
  hold it (or, in the border around a reduced view, still equal the back screen) are transparent.
  Re-presents between tics (`I_Idle`) skip the texture upload.
- **Not done here: `r_aspect_correct`** (step 4; done later in 03.3 as a 1.2 pixel aspect). Square pixels make the world about 17% lower than on a
  4:3 monitor. Stretching only heights needs a separate vertical scale in walls, planes and sprites;
  first judge on the glasses whether it is needed (together with B5).
- `make test` (including demo1 rendered in stereo) passes, also under ASan/UBSan.
- 2026-12-14, first impression on the glasses: "very cool", but everything looks very close, rooms
  look much smaller than in the original, and walking feels slow. Two likely causes: the 42.2° FOV
  (the original shows 90° on a monitor, so everything is magnified about 2.4× and the peripheral
  flow that signals speed is gone) and the world scale B5 (32 units per metre puts the eyes 2 units
  apart; perceived size follows perceived distance from disparity). The world scale is now a
  setting to experiment with: `xr_world_scale` (32), `-scale <units per m>`, and [ / ] while playing
  (−/+ 2; [ makes the world look bigger). First on Ctrl+PgUp/PgDn, but Ctrl is DOOM's fire key. The message also shows the eye height
  that scale implies (VIEWHEIGHT 41 units).
- The user saw no difference when changing the world scale. Measured at the E1M1 start (960 px,
  IPD 63 mm, screen at 3 m; maximum disparity focal·ipd/dist ≈ 26 px): pillars +21/+22/+23/+24 px
  and the back wall +21/+23/+24/+25 px at 32/24/16/8 units per metre. Everything in that view is
  about 15 m (490 units) or further away, where disparity is already close to its maximum, so the
  scale only matters close up. The "close and slow" impression therefore comes mainly from the FOV
  (42.2° vs the familiar 90° on a monitor). Next: the user compares `-fov 60` and `-fov 90` (wider
  FOV = minified picture, which no longer turns 1:1 with the head; see B3).
- 2026-12-14, decision: the user tried `-fov 60` (better) and `-fov 90` (best). The default
  `xr_fov_tenths` is now 900, and B3 in the plan README is updated. The rendered 90° is shown in the
  42.2° optics, so the picture is minified and turns about half as far as the head; criterion 2
  ("turning 30° moves the scene 30°") no longer applies as written. Disparities are minified by the
  same factor (maximum about 10 px at 960 wide instead of 26), which also makes rooms look larger.
- Closed 2026-12-15 with what later tasks settled on the glasses:
  - proportions: square pixels as in the original, the user's choice after trying the 1.2 stretch
    (03.3, B3; `-tallpixels` keeps it available);
  - world-fixed rotation: with head motion (03.3) the picture is placed at the head pose it was
    rendered for, and the user confirmed it stays still while looking around (at 90° FOV the scene
    is minified, so it turns about half as far as the head, see above);
  - 60 fps: `DOOM3D_STATS` shows a steady 60.0 fps with two eyes at 960 (03.4).
  Comparing 960 with a higher `-eyewidth` was not done; it remains an option to try.
