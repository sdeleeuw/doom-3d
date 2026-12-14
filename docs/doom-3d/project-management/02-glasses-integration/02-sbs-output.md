# 02.2 — SBS output on the glasses

**Status:** open · **Size:** M · **Depends on:** 02.1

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
- [ ] With the glasses in 3D mode and `-xr` the image appears on the glasses, left and right separated.
- [ ] Without the glasses or in 2D mode DOOM falls back to a window and reports why.
- [ ] A screenshot of an SBS frame shows two images side by side.
- [ ] No tearing; a stable 60 Hz in the stats output.

## Risks and notes
- If the glasses switch mode or are unplugged during play, the display changes. Handle
  `SDL_EVENT_DISPLAY_*` and fall back to `flat` without crashing.
