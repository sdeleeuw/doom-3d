# 02.2 — SBS output on the glasses

**Status:** done · **Size:** M · **Depends on:** 02.1

## Goal
DOOM picks the right output mode by itself: full SBS on the glasses in 3D mode, and a normal window on the
laptop. Each renderer delivers an image per eye; this layer puts it in the right place.

## Background
- In 3D mode the glasses show up as display `Nreal 105"` at 3840×1080@60. The left half goes to
  the left eye, the right half to the right eye (full SBS: each eye 1920×1080, no
  squeezed image).
- In 2D mode it is 1920×1080 @60/120 Hz; both eyes see the same image.
- `reference/stereo.c` in the glasses skill finds the display by name and resolution, and goes fullscreen on that
  display.
- The software renderer (epic 03) delivers an 8-bit framebuffer per eye. The GPU renderer (epic 04)
  renders directly into a viewport.

## Approach
1. Modes in `XrConfig.mode`:
   - `flat`: window on the laptop, one image (like M1);
   - `sbs`: fullscreen on the 3840×1080 display, left and right half;
   - `mono`: on the glasses, but the same image for both eyes (useful for testing and for 2D screens);
   - `auto` (default with `-xr`): `sbs` if the 3D display is found, otherwise `flat` with a
     message.
2. Two ways to deliver images:
   - `xr_submit_eye_indexed(eye, pixels, w, h, palette)`: upload as `GL_R8` and draw with the
     palette shader from 01.4 into that eye's viewport (for epic 03);
   - `xr_eye_viewport(eye)`: the GPU renderer draws into that viewport itself (epic 04).
3. In flat mode, compare with M1: same image, same pixel aspect ratio.
4. Debug: `S` (swap eyes) and `M` (mono) from the reference code, plus the screenshot option that writes
   the whole 3840×1080 frame as PNG.
5. VSync on (`SDL_GL_SetSwapInterval(1)`), because the glasses run at 60 Hz.

## Files
- `src/xr/xr.c`, `src/xr/present.c` (new: shaders and quads)

## Acceptance criteria
- [x] With the glasses in 3D mode and `-xr` the image appears on the glasses, left and right separated.
- [x] Without the glasses or in 2D mode DOOM falls back to a window and reports why.
- [x] A screenshot of an SBS frame shows two images side by side.
- [x] No tearing; a stable 60 Hz in the stats output.

## Risks and notes
- If the glasses switch mode or are unplugged during play, the display changes. Handle
  `SDL_EVENT_DISPLAY_*` and fall back to `flat` without crashing.

## Progress
- Modes, display choice, fallback message, VSync and the SBS screenshot came with 02.1
  (`src/xr/xr.c`, `src/xr/present.c`). Debug keys are Insert (swap eyes) and Shift+Insert (mono)
  instead of S and M, which DOOM needs.
- DOOM's single 320×200 frame is shown as a world-fixed virtual screen at the screen distance, the
  same image for both eyes. It therefore looks flat (a cinema screen in space); depth inside the
  picture comes from the stereo renderers in epics 03 and 04.
- Per-eye delivery (`xr_submit_eye_indexed`, `xr_eye_viewport`) is left to 03.x/04.x, where the exact
  needs are known; `XrFrame.eye[i].viewport/proj/view` already give the GPU renderer what it needs.
- Hot-plug: with `-xr` the output follows the glasses on every `SDL_EVENT_DISPLAY_*` event: SBS
  while a 3840×1080 display exists, a normal window otherwise; the IMU is closed and reopened with
  it. Forced modes (`-sbs`, `-mono`) stay put. The IMU reader thread now stops on POLLHUP instead
  of spinning at 100% CPU after an unplug.
- 60 Hz: DOOM only draws when a tic has run, so the first stats run on the glasses showed 35 fps,
  and the world-fixed screen judders when you move your head. `TryRunTics` (`d_net.c`) now calls
  `I_Idle()` while it waits for the next tic; in stereo that shows the last frame again with a fresh
  head pose (vsync paces it), in a window it sleeps 1 ms instead of spinning. Moving content inside
  the picture still updates at 35 Hz; interpolation is 03.4.
- 2026-12-14, on the glasses: unplugging and replugging during play switches to a window and back
  as intended, and the stats show 60 fps.
