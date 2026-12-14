# 03.5 — 2D screens on a virtual screen

**Status:** open · **Size:** M · **Depends on:** 03.2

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
- [ ] Menu text, status bar numbers and intermission text are sharp and readable on the glasses
      without eye strain.
- [ ] The status bar is visible during play without having to look down far.
- [ ] Title → demo → menu → new game → intermission all work on the glasses.
- [ ] Flat mode looks like the original.

## Risks and notes
- The 2D layer is shared with the GPU renderer (04.7), so keep it independent of the software
  renderer.
- Head-locked panels can be uncomfortable when large. Keep them small and low; world-lock anything
  you read for longer.
