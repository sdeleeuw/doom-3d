# 03.5 — 2D screens on a virtual screen

**Status:** done · **Size:** M · **Depends on:** 03.2

> **Changed on 2026-12-18.** The stereo software renderer was removed; `src/stereo_sw.c` became
> `src/view3d.c`. The rest of this task is still in use, now with the GPU renderer.

## Goal
Everything that is 2D in DOOM (menus, status bar, messages, automap, intermission, finale, title
screens, the melt wipe) is shown sharp and comfortably on the glasses as a flat panel at the screen
distance, instead of glued to each eye's image.

## Background
- 2D code draws into `screens[0]` (320×200) via `v_video.c` (`V_DrawPatch`, `V_DrawPatchFlipped`,
  `V_DrawBlock`, `V_CopyRect`) and some direct writes: `am_map.c` (automap lines), `f_wipe.c`,
  `r_draw.c:R_FillBackScreen`/`R_DrawViewBorder`.
- `d_main.c:D_Display` decides per `gamestate` what to draw: `GS_LEVEL` (3D view + status bar
  `ST_Drawer` + `HU_Drawer` + automap), `GS_INTERMISSION` (`WI_Drawer`), `GS_FINALE` (`F_Drawer`),
  `GS_DEMOSCREEN` (`D_PageDrawer`), and then `M_Drawer` (menu) on top. Wipes run via `wipe_*`.
- The status bar redraws only changed parts (`ST_Drawer(fullscreen, refresh)`), with its background
  in `screens[4]`.
- On the glasses, something drawn identically in both eyes appears at the screen distance (zero
  disparity), which is the most comfortable depth for text.

## Approach
1. **Separate 2D layer**: once the 3D view has its own buffers (03.2), `screens[0]` is purely a
   320×200 2D canvas. Each frame in `GS_LEVEL`: clear it to transparent and force a full redraw of
   the status bar (`refresh = true`).
2. **Transparency**: DOOM uses all 256 palette indices, so there is no free colour key. Keep a
   320×200 coverage mask written by the `V_*` functions and the direct writers listed above. Upload
   index plus mask as `GL_RG8`.
3. **Placement** (in `present.c`, the same quad for both eyes):
   - full-screen states (title, intermission, finale, menu without a game) as a large panel at
     `screen_dist`, world-locked in front of you (recenter moves it);
   - in the level: the status bar as a smaller panel low in the view, head-locked; messages at the top;
     the menu as a panel over the dimmed 3D view;
   - automap: full panel; optionally render it in 3D later.
4. **Wipe**: the melt effect works on the 2D layer. In a level, replace it with a short fade of the 3D
   view (render-side, so no effect on the game).
5. Option for flat mode: keep the classic composition (status bar under the view).

## Files
- `linuxdoom-1.10/d_main.c` (`D_Display`), `v_video.c`, `am_map.c`, `r_draw.c`, `st_stuff.c`
- `src/stereo_sw.c`, `src/xr/present.c`

## Acceptance criteria
- [x] Menu text, status bar numbers and intermission text are sharp and readable on the glasses
      without eye strain.
- [x] The status bar is visible during play without having to look down far.
- [x] Title → demo → menu → new game → intermission all work on the glasses.
- [x] Flat mode looks like the original.

## Risks and notes
- The 2D layer is shared with the GPU renderer (04.7), so keep it independent of the software
  renderer.
- Head-locked panels can be uncomfortable when large. Keep them small and low; world-lock anything
  you read for longer.

## Progress
- **Separate 2D layer and transparency** (steps 1–2) were done early, in 03.2: in stereo the 3D view
  renders into its own buffers, and `screens[0]` stays the 320×200 2D canvas shown as a masked
  panel. Instead of a coverage mask written by every `V_*` function and direct writer, the view
  window is filled with palette index 247 before 2D drawing; pixels still holding it are transparent
  (plus, around a reduced view, border pixels still equal to the back screen). A scan of every 2D
  patch in the shareware IWAD (320 patches) found no pixel with index 247, which is a duplicate of
  black (0, 0, 0) in PLAYPAL, so nothing drawn by 2D code turns transparent. This also works for
  the melt wipe, which moves columns of `screens[0]` without any `V_*` call.
- **Placement** (step 3):
  - in a level, the status bar, messages and menu are one panel (90% of the view, 4:3) over the 3D
    view, placed with it (head-locked as of rendering, roll world-fixed; 03.3). The status bar is
    at the bottom of the view, so you see it without looking down. While the menu is open the 3D
    view is shown at half brightness.
  - full-screen states (title, demo pages, intermission, finale, menu outside a level) start
    straight ahead of where you look and are world-locked from then on, so they hold still while
    you read; look more than 20° away and the screen glides after you. With head aim off
    everything stays world-fixed (recenter with Home).
  - automap: a full panel like the other 2D screens (a 3D automap is for later).
- **Filtering**: all layers use "sharp bilinear" filtering in the shader (palette lookup per texel,
  blending only in the last screen pixel towards the next texel), so text and pixel edges stay crisp
  at non-integer scales and don't shimmer when the picture moves by a fraction of a pixel (head
  motion, roll). The shader outputs premultiplied alpha, so masked panel edges blend too.
- **Wipe** (step 4): first the melt was kept, with the 3D view just rendered behind every wipe
  frame. On the glasses that looked like a glitch at every level change: a 2D panel melting in front
  of the new level, its text torn into columns. Now wipes there fade through black instead
  (`D3_FadeWipe`, used where `I_FadeWipes` says so): the old screen fades out in 8 tics, the new one
  in in 12, each with its 3D view where it has one (leaving a level, the last views are still in the
  eye buffers). Level to level (warp, load) starts black, as the old views are gone by then. The
  fade is a brightness for everything drawn (`xr_set_brightness`), so it costs nothing extra. Flat
  mode keeps the melt.
- **Flat mode** (step 5) keeps the classic composition; only the filtering is new (crisp, checked
  with a screenshot of the status bar).
- **Weapon** (found on the glasses, 2026-12-15): the weapon was drawn for the whole eye's view (16:9,
  centred, larger than in the original) and so ended up behind the status bar; at every level start
  it rose through the strip below the status bar, which looked like a glitch. It is now placed over
  the panel as the original places it in a full-width view window: one 2D pixel per weapon pixel,
  the same bottom edge, clipped at the top of the status bar (or the panel's bottom without one).
  `r_weaponscale`/`r_weaponcentery`/`r_weaponbottom` in `r_things.c` (0 = vanilla; mono rendering
  is byte-identical) and `I_PanelFraction` for the panel's place.
- 2026-12-15, on the glasses: the user played from E1M1 through the intermission into E1M2 and to
  the E1M5 teleporter; weapon, status bar (screenshots), the fade between screens and the level
  start all look right ("works perfectly now"). Flat mode: mono rendering is byte-identical to before
  and the status bar stays crisp (screenshot).
- 2026-12-15, on the glasses: menu, status bar and intermission text are sharp and easy to read;
  the dimmed 3D view behind the menu works and the user likes it. Task done.
