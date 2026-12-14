# 03.2 — Higher resolution and correct FOV

**Status:** open · **Size:** L · **Depends on:** 03.1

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
- [ ] At 1920×1080 per eye a doorway in E1M1 looks undistorted; a square floor tile looks square from
      above.
- [ ] Head-tracked rotation feels "fixed in the world": turning 30° moves the scene 30°, without the
      scene sliding.
- [ ] Light falloff with distance matches vanilla (compare screenshots in flat mode at 90° with the
      original 320×200).
- [ ] Two eyes at 960×540 sustain 60 fps on the Iris Xe (measure and record the numbers here).

## Risks and notes
- Static array sizes: rendering wider than `MAXWIDTH` must be refused, not overflow.
- Fixed-point overflow at high resolution: `R_ScaleFromGlobalAngle` clamps the scale to 64×; at
  1920 px wide that clamp may hit sooner. Check for wall "spikes" close to walls.
- Visplane overflow (`MAXVISPLANES` 128, `MAXOPENINGS`): raise the limits; higher resolutions need
  more openings.
