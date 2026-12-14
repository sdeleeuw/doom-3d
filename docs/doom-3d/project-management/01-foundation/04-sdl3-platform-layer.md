# 01.4 — SDL3 platform layer: video, input, time

**Status:** done · **Size:** M · **Depends on:** 01.2

## Goal
DOOM runs in an SDL3 window on Wayland: the 320×200 image scaled up with the correct palette,
controllable with keyboard and mouse, and a clean shutdown. This is milestone **M1** (together with 01.5).

## Background
The platform layer is the `i_*` interface. The rest of the engine only talks to it:
- `i_video.h`: `I_InitGraphics`, `I_ShutdownGraphics`, `I_SetPalette(byte* palette)` (768 bytes,
  called for pain and bonus flashes), `I_UpdateNoBlit`, `I_FinishUpdate` (shows `screens[0]`,
  320×200 8-bit), `I_ReadScreen` (for the wipe transition), `I_StartFrame`, `I_StartTic`
  (collect events).
- Events go through `D_PostEvent(event_t*)` with `ev_keydown`/`ev_keyup`/`ev_mouse`. Key codes are in
  `doomdef.h` (`KEY_RIGHTARROW` = 0xae, and so on; letters as lowercase ASCII).
- `i_system.c`: `I_GetTime` (35 Hz tics via `gettimeofday`), `I_Init`, `I_Quit`, `I_Error`,
  `I_ZoneBase`, `I_BaseTiccmd`, `I_WaitVBL`.
- `i_net.c`: UDP network play. Out of scope; replace with a single-player stub (`netgame = false`).

## Approach
1. `src/platform/i_video_sdl.c`:
   - SDL3 window with a GLES 3 context (same approach as `reference/stereo.c` in the glasses skill,
     so epic 02 can build on it);
   - upload `screens[0]` each frame as a `GL_R8` texture, the palette as a 256×1 `GL_RGBA8` texture;
     a fragment shader converts the index to a color. That makes `I_SetPalette` free;
   - scale to the window with the original's **pixel aspect ratio of 1.2** (320×200 on a 4:3 screen),
     with letterboxing;
   - `-window` and `-fullscreen`; by default a window on the laptop screen.
2. Input in `I_StartTic`: SDL key events → DOOM key codes (table), relative mouse motion →
   `ev_mouse` (data2 = dx, data3 = −dy, buttons as a bitmask), focus loss → release all keys.
3. `src/platform/i_system_sdl.c`: `I_GetTime` via `SDL_GetTicksNS` (35 Hz, with a monotonic base).
   Add **`I_GetTimeFrac()`** (fraction within the current tic), needed for 03.4.
4. `I_Quit`/`I_Error`: save config, shut down SDL cleanly, also print the error to stderr.
5. Stub for `i_net.c` (no networking).
6. Helper: `DOOM3D_SCREENSHOT=path.png` saves frame N as PNG and exits (like
   `STEREO_SCREENSHOT` in the reference code), so agents can check the image without the glasses.

## Files
- new: `src/platform/i_video_sdl.c`, `src/platform/i_system_sdl.c`, `src/platform/i_net_stub.c`
- removed from the build: `linuxdoom-1.10/i_video.c`, `i_system.c`, `i_net.c` (keep them in git)

## Acceptance criteria
- [x] `./build/doom3d -iwad wads/doom1.wad` shows the title screen and plays the attract demos.
- [x] Menu, new game and E1M1 are controllable with keyboard and mouse.
- [x] Pain flashes (red) and bonus flashes (yellow) are visible.
- [x] Escape → Quit exits without crashing; `default.cfg` is saved.
- [x] A screenshot via `DOOM3D_SCREENSHOT` shows the title screen with correct colors.

## Risks and notes
- Using GLES from the start instead of `SDL_Renderer` is a bit more work, but epics 02 and 03
  need it anyway.
- Mouse sensitivity: DOOM expects mouse deltas at ~35 Hz. Accumulate the deltas between two tics.

## Progress
- `src/platform/`: `i_video_sdl.c` (SDL3 window, GLES 3, palette shader, 4:3 letterbox, keyboard and
  mouse, Alt+Enter fullscreen, mouse grabbed only while playing), `i_system_sdl.c` (35 Hz time from
  `SDL_GetTicksNS`, `I_GetTimeFrac`, 64 MiB zone with `-mb`, error handling), `i_net_stub.c`
  (single player), `i_sound_sdl.c` (silent stubs until 01.5).
- Added `-headless` (no window) and `DOOM3D_SCREENSHOT`/`DOOM3D_SCREENSHOT_FRAME`. Screenshots are the
  real GL framebuffer with a window, the 8-bit frame through the palette in headless mode.
- Verified by an agent: title screen and demo frames as PNG (headless and windowed), the attract demos
  play, `-config` file round-trip including string settings.
- Bugs from the original code that showed up once it ran (fixed):
  - `d_main.c:IdentifyVersion`: the IWAD path buffers were one byte too short (`doomu.wad` and
    others). Harmless with `.` as directory, a heap overflow with `wads`.
  - `info.c`: `sprnames[]` had no NULL terminator, but `R_InitSpriteDefs` counts up to one.
  - `g_game.c`: demos from the IWAD are v1.9 (109) and were refused by this v1.10 build. Both versions
    are now accepted; whether they stay in sync is checked in 01.6.
- Still open: a person needs to try keyboard, mouse, menus and palette flashes interactively.
- 2026-12-14: the user played the game on the laptop and confirmed it works (input, sound effects).
