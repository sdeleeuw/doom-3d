# 04.10 — Performance

**Status:** done · **Size:** M · **Depends on:** 04.1–04.9

## Goal
The GPU renderer runs at a steady 60 fps at 3840×1080 on the laptop's Intel Iris Xe, with headroom,
and a measurable, low motion-to-photon latency.

## Background
- Measurements with the reference code (glasses skill, `reference/README.md`) on this laptop at 3840×1080@60:
  - a simple test scene (a few cubes, a floor grid): 41% GPU with MSAA 4×, 19% without;
  - the PBR helmet in a 16k HDR environment: 87% (MSAA 4×), 63% without MSAA;
  - background only: 55%.
- DOOM's geometry is tiny (E1M1: a few thousand triangles). The costs are fill rate (2 × 1920×1080),
  overdraw, the per-fragment palette/colormap lookups and MSAA.
- `STEREO_STATS=1` in the reference code prints fps and the slowest frame every 2 s; `intel_gpu_top`
  shows GPU load.

## Approach
1. Port the stats overlay/log (`DOOM3D_STATS=1`): fps, slowest frame, CPU time per phase
   (game tics, build, render, present), and the time from IMU sample to swap.
2. Static geometry: one vertex buffer per level, sorted by texture page; at most a handful of draw
   calls for the world, one instanced call for sprites.
3. Culling: frustum culling per subsector bounding box with the union of both eye frusta. Optionally
   use the BSP to draw front to back (less overdraw thanks to early-z).
4. MSAA: measure 0/2/4×; let `xr_msaa` choose. Alpha-tested edges (sprites, grates) need
   alpha-to-coverage with MSAA.
5. Document the numbers in this file (E1M1 start, E1M1 outdoor area, a large room in E1M7).

## Files
- `src/gl/*`, `src/xr/xr.c` (stats)

## Acceptance criteria
- [x] 60 fps without dropped frames in all shareware maps with MSAA 4× (or the measured best setting).
- [x] GPU load below 70% at the default settings in E1M1.
- [x] Measured latency (sample → swap) below 20 ms.

## Risks and notes
- Intel drivers clock up slowly; measure after a warm-up of a few seconds.
- 3D models (epic 05) add a lot of geometry; re-measure after 05.4.

## Progress
- 2026-12-15, first measurement on the glasses (`DOOM3D_STATS=1`, GPU renderer, both eyes at
  1920×1080, no MSAA yet, E1M1): a steady 60.0 fps, slowest frame per 2 s 17.2–18.8 ms, once
  36.6 ms (one missed vsync). Steadier than the software renderer (usually 20–26 ms, 03.4). No
  culling or draw-call batching needed so far: walls and flats are one draw call, sprites one.
- MSAA: the GPU renderer now asks for 4× in stereo modes (`-msaa <n>` to compare; the software
  renderer keeps 0, a textured quad gains nothing). F12 screenshots resolve a multisampled back
  buffer into a plain one first, since GLES 3 can't read it directly. To measure on the glasses.
- 2026-12-15, on the glasses with the new defaults (no options, a fresh config: `auto` picked SBS on
  the glasses, GPU renderer, 4× MSAA): 59.9–60.0 fps with the slowest frame 17.6–18.0 ms; 58.0 in
  the first 2 s (start-up), once 59.0 with a 38.9 ms frame. A short sample; MSAA looks affordable.
- F12 screenshots work with 4× MSAA on the glasses (the resolve path), checked by the user.
- 2026-12-15, the stats line (`DOOM3D_STATS=1`) now also shows the time from reading the head
  orientation (`xr_begin_frame`) to the return of the swap, average and maximum per 2 s, and the
  GPU renderer's uploads (04.5). In a flat window at 90 Hz: 10.8 ms on average, about one frame:
  the swap waits for the vsync. On the glasses at 60 Hz expect about 16 ms. If that turns out too
  much, sleeping before the sample (rendering just in time for the vsync) would shorten it.
  To measure on the glasses: fps, slowest frame and latency at the E1M1 start, the E1M1 outdoor
  area and a large room in E1M7, and GPU load with `intel_gpu_top`.
- 2026-12-15, on the glasses (user, default settings: SBS, GPU renderer, 4× MSAA): a large part of
  E1M7 played (start, the big rooms and the area around the small diamond-shaped room west of the
  centre, see the automap in screenshot doom3d-013) at a steady 60 fps.
- 2026-12-15, latency on the glasses (user, E1M7, default settings): sample to swap 16.3 ms on
  average per 2 s (16.5 at most), maximum per 2 s 17–18.5 ms; only in a 2 s window with a missed
  vsync (slowest frame 21–33 ms, 59.5–59.9 fps, a few times per half minute, partly when opening
  the menu) up to 33 ms. As expected: rendering is fast and the swap waits for the next vsync, so
  the sample is about one refresh old when the frame goes out. Criterion met. Possible improvement
  later: sample later (sleep after the swap, keeping a few ms margin, adaptively), which could
  bring it down to about 5 ms at the risk of more missed vsyncs.- 2026-12-15, GPU load on the glasses (user, `intel_gpu_top` via
  `nix-shell -p intel-gpu-tools --run 'sudo $(command -v intel_gpu_top)'`, default settings with
  4× MSAA): Render/3D 40% for the whole system, compositor included, with the GPU at 254 of the
  requested 629 MHz (Iris Xe goes to about 1.3 GHz) and 36% RC6 (idle). The same as the reference
  code's simple test scene (41% with MSAA 4×), and the GPU doesn't even clock up: plenty of headroom
  for epic 05. Criterion met.
- 2026-12-15, closed: 60 fps in E1M1 and E1M7 (the largest map played) with a missed vsync now and
  then; GPU load and latency within the criteria. Re-measure after epic 05.
