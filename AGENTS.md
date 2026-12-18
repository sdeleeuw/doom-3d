# AGENTS.md

Guidance for AI coding agents, and for anyone else who works on this code. `README.md` covers building,
playing and all settings; this file covers what you need to know to change something.

## The project

id Software's DOOM (`linuxdoom-1.10`, 1997) in stereoscopic 3D with head tracking, on the user's **XREAL
XBX A01+** AR glasses. It is finished and works. It should stay as close to the original game as possible:
3D on the glasses is the addition, modern extras are not wanted.

The user tried the alternatives on the glasses and chose the following. Don't change it unasked:

- 90° field of view per eye (the optics show 42.2°), square pixels, the real eye distance, and 32 map
  units per metre.
- Looking is aiming: turning the head turns the player.
- Flat sprites, the weapon on the 2D panel, no crosshair, no gamepad.
- For comfort: 60 fps through interpolation, fades instead of the melt and softer flashes on the
  glasses, a dimmed 3D view behind the menu, and smoothly resampled sound effects.

## Repository layout

| Path | Contents |
|---|---|
| `linuxdoom-1.10/` | id's engine with small changes: game logic `p_*`, software renderer `r_*`, WAD access `w_wad.c`, memory `z_zone.c`. Its own `Makefile` and `i_video.c`, `i_sound.c`, `i_net.c`, `i_system.c` are not used |
| `src/platform/` | SDL3 window, input, sound and timing, in place of id's `i_*.c` |
| `src/xr/` | the glasses: finding the display, stereo projection, motion sensor |
| `src/gl/` | the GPU renderer (OpenGL ES 3) |
| `src/view3d.c` | one frame: the 3D view, and the 2D screen over it |
| `src/interp.c` | interpolation between the game's 35 tics per second |
| `src/music/` | the music player; `nuked-opl3/` is third-party code, keep it unmodified |
| `tests/` | demo regression test, see `tests/README.md` |
| `sndserv/`, `ipx/`, `sersrc/` | id's sound server and DOS network drivers: not built, never modify them |

## Building and testing

The user works on NixOS, so prefix `make` with `nix-shell --run`. Elsewhere, run it directly.

- `nix-shell --run make` builds `build/doom-3d`.
- `nix-shell --run 'make test'` plays the demos and compares the end state. Run it after every change to
  the code.
- `nix-shell --run 'make debug'` builds `build/debug/doom-3d` with AddressSanitizer and UBSan. Run that
  with `ASAN_OPTIONS=detect_leaks=0`, since the original frees nothing at exit.

**Don't disturb the user.** By default the game takes over the glasses when they are in 3D mode, and only
one program can use the motion sensor. So when you test:

- never use `-xr`, `-sbs` or `-mono` without `SDL_VIDEO_DRIVER=offscreen`; for a window, use
  `-flat -noimu`;
- always pass `-config /tmp/x.cfg`, so the user's `~/.doomrc` stays as it is;
- stop only processes you started yourself.

**Looking at the picture.** Set `DOOM3D_SCREENSHOT=out.png` to write one frame and quit. Choose it with
`DOOM3D_SCREENSHOT_FRAME=<n>`, or with `DOOM3D_SCREENSHOT_TIC=<n>` for the same game state at any speed.

```sh
# The GPU renderer as on the glasses, both eyes side by side, without a window:
SDL_VIDEO_DRIVER=offscreen DOOM3D_SCREENSHOT=out.png DOOM3D_SCREENSHOT_TIC=105 \
    ./build/doom-3d -config /tmp/x.cfg -sbs -display 0 -noimu -nosound -warp 1 1

# The original software renderer, 320x200:
DOOM3D_SCREENSHOT=out.png ./build/doom-3d -config /tmp/x.cfg -headless
```

Head tracking and how the 3D feels can only be judged on the glasses: ask the user. F12 saves what they
see to `screenshots/`.

Other switches for development:

| Switch | Effect |
|---|---|
| `-timedemo demo1` | play a demo as fast as possible; ends with "timed N gametics", as an error |
| `-headless` | no window; always the software renderer |
| `-tics35` | no interpolation |
| `-msaa <samples>` | anti-aliasing on the glasses, default 4 |
| `DOOM3D_STATS=1` | print frame rate, latency and head angles every 2 s |
| `DOOM3D_INTERP_FRAC=<0..1>` | draw every frame at this point between two tics |
| `DOOM3D_FAKE_HEAD_YAW=<deg/s>` | simulate a head that keeps turning |

## The glasses

Read the **`xbx-a01-plus` skill** (`.claude/skills/xbx-a01-plus/SKILL.md`) before you change anything in
`src/xr/` or how the 3D view is projected. The essentials:

- The user switches 3D mode on **by hand, on the glasses**. They then are a 3840×1080 display at 60 Hz,
  with 1920×1080 per eye.
- The motion sensor only sends data after a start-up sequence, and needs a heartbeat every 100 ms.

## Rules for the code

- **id's files**: change `linuxdoom-1.10/` as little as possible and keep its formatting. New code goes in
  `src/`; connect it with a small hook rather than rewriting a function.
- **The game stays deterministic**: game logic (`p_*`, `g_game.c`, `m_random.c`) runs at 35 tics per
  second and gives the same result every time. Head tracking, interpolation and stereo only affect
  drawing. The one way into the game is `ticcmd_t`, like any other input.
- **Head orientation** is read for every frame drawn, never per tic.
- **Comments** are compact and say why, not what.
- **Language**: everything in the repository is in English. Answer the user in their own language.
- **Reporting**: say what you tested, and what was not tried on the glasses.

## Game data

The user supplies `doom1.wad`; `README.md` names the tested version. **Never commit** WAD files or
anything taken from them: sprites, textures, sounds, music, or screenshots of the game. For pictures that
will be published, use [Freedoom](https://freedoom.github.io).

## Git

- All work happens on the branch `doom-3d`; `master` stays equal to id's original release. No feature
  branches, worktrees or pull requests.
- Start with a clean working tree. If it isn't clean, find out why first.
- Commit each coherent step that builds and passes the tests, and push it to `origin doom-3d`. The message
  says why.

Never run `nixos-rebuild switch`: the user applies system changes, from `~/Projects/nixos-config`.
