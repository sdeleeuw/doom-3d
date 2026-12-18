# DOOM 3D

id Software's DOOM (1993) in real stereoscopic 3D with head tracking, on the XREAL XBX A01+ AR
glasses. It also plays in an ordinary window, without glasses.

This is a fork of id's `linuxdoom-1.10` source release. The game logic is still the original; the
platform layer, the renderer and the music are new:

- a GPU renderer (OpenGL ES 3) that draws the level as real geometry, once per eye, with the
  original palette and light bands;
- head tracking: turning your head turns the player, and looking up and down works too;
- menus, status bar and weapon on a virtual screen in front of you;
- the original 35 Hz game, drawn at the display's rate with interpolation;
- sound effects, and music on an emulated OPL3 (the AdLib / Sound Blaster sound of the DOS version).

The original software renderer is still there (`-software`, without 3D), and id's own notes are in
`README.TXT`. See [What changed](#what-changed-from-ids-source) for the differences from id's source.

## Getting started

You need Linux with a Wayland or X11 desktop and OpenGL ES 3. With [Nix](https://nixos.org) the
build tools and libraries come from `shell.nix`:

```sh
nix-shell --run make
./build/doom-3d                  # you supply doom1.wad, see "Game data"
```

Without Nix you need a C compiler, GNU make, pkg-config, SDL3, the OpenGL ES 3 headers and library
(`glesv2`) and stb (with a `stb.pc` for pkg-config). That route has not been tested.

### Game data

The game data (a WAD file) is not part of this repository; you supply it yourself. This port is
tested with the shareware `DOOM1.WAD` version 1.9 (episode 1), for example from Debian's
[`doom-wad-shareware`](https://packages.debian.org/sid/doom-wad-shareware) package:

- size: 4,196,020 bytes
- SHA-1: `5b2e249b9c5133ec987b3ea77596381dc0d6bc1d`

Save it as `doom1.wad` in the root of the repository, where `make test` looks for it too. The WADs of
the full games and [Freedoom](https://freedoom.github.io) should work as well, but have not been played
through. The game looks for the standard file names (in lower case) in the directory you start it from,
or in `$DOOMWADDIR`; `-iwad <file>` picks any other one. Git ignores `*.wad`: never commit game data.

## Keys

As in the DOS version. They can be changed in `~/.doomrc`.

| Key | Action |
|---|---|
| Arrow keys | walk and turn |
| Ctrl | fire |
| Space | open doors, use switches |
| Shift | run |
| Alt + left / right, or `,` and `.` | strafe |
| 1 to 7 | choose a weapon |
| Tab | map |
| Esc | menu |
| F2 / F3 | save / load |
| F6 / F9 | quick save / quick load |
| Pause | pause |

The mouse works too: move to turn and walk, left button to fire.

Added for the glasses and for development:

| Key | Action |
|---|---|
| Home | recentre: where you look now becomes straight ahead |
| End | head tracking on / off |
| PgUp / PgDn | eye distance (IPD) +1 / −1 mm |
| F12 | screenshot into `screenshots/` |
| Alt + Enter | full screen (window only) |

## On the glasses

1. Connect the glasses and switch them to **3D mode by hand**, on the glasses. They then show up as a
   3840×1080 display. The software cannot switch the mode.
2. Give yourself access to the motion sensor, once. It needs this udev rule, in a file numbered below
   73, for example `/etc/udev/rules.d/70-xreal.rules`:

   ```
   SUBSYSTEM=="hidraw", ATTRS{idVendor}=="3318", TAG+="uaccess"
   ```

   On NixOS, use `services.udev.packages`. (`services.udev.extraRules` ends up in
   `99-local.rules`, which is too late for `uaccess` and silently does nothing.)

   ```nix
   services.udev.packages = [
     (pkgs.writeTextFile {
       name = "xreal-udev-rules";
       destination = "/etc/udev/rules.d/70-xreal.rules";
       text = ''SUBSYSTEM=="hidraw", ATTRS{idVendor}=="3318", TAG+="uaccess"'';
     })
   ];
   ```

   Then unplug the glasses and plug them in again.
3. Start the game as above. It uses the glasses when they are in 3D mode, and a window otherwise.
4. Sit comfortably, look straight ahead and press Home.

To check the sensor without the game: `python3 .claude/skills/xbx-a01-plus/scripts/imu_stream.py 3`.

If you feel unwell, stop and take a break.

## Settings

The settings are in `~/.doomrc`, written when the game exits. Options on the command line win.

| Setting | Option | Meaning | Default |
|---|---|---|---|
| `xr_mode` | `-xr`, `-flat`, `-sbs`, `-mono` | `auto`: the glasses in 3D mode, otherwise a window | `auto` |
| `xr_renderer` | `-gpu`, `-software` | GPU renderer, or the original one (no 3D) | `gpu` |
| `xr_ipd_mm` | `-ipd <mm>` | eye distance; never set it above your own | 63 |
| `xr_fov_tenths` | `-fov <deg>` | field of view per eye; 42.2° is true to life, 90° is classic DOOM | 900 (90°) |
| `xr_world_scale` | `-scale <n>` | map units per metre | 32 |
| `xr_screen_dist_cm` | `-dist <m>` | distance of the virtual screen | 300 (3 m) |
| `xr_imu` | `-noimu` | use the motion sensor | 1 |
| `xr_head_aim` | `-headaim`, `-noheadaim` | turning your head turns the player | 1 |
| `xr_flash_percent` | `-flash <percent>` | strength of the red and yellow flashes on the glasses | 50 |

Other useful options: `-warp 1 3` (start in E1M3), `-skill 1` to `5`, `-nomusic`, `-nosound`,
`-fullscreen`, `-1` to `-6` (window size).

## Troubleshooting

- **It opens a window instead of using the glasses**: they are not in 3D mode. The display must be
  3840×1080.
- **"udev rule active?" and no head tracking**: the rule from step 2 is missing or numbered too high,
  or the glasses were not plugged in again after adding it.
- **No head tracking while another program uses the glasses**: only one program can read the sensor
  at a time.
- **The view slowly drifts sideways**: normal for this sensor (it has no compass correction). Press
  Home.
- **Double vision or tired eyes**: lower the eye distance with PgDn.
- **My savegames are gone**: they are written to the directory you start the game from.

## What changed from id's source

The aim was to add 3D and leave the game alone. How monsters, weapons, damage and levels work is
unchanged: the demos on the WAD still play to the end, and `make test` checks that they keep ending in
the same state.

**Replaced.** The parts that talked to a 1997 Linux system are no longer built; `src/` takes their place.

| Original | Now |
|---|---|
| `i_video.c` (X11) | SDL3 window, keyboard and mouse; the glasses (`src/platform/`, `src/xr/`) |
| `i_sound.c` and `sndserv/` | sound effects through SDL3 |
| no music in the Linux release | the original songs on an emulated OPL3 (`src/music/`) |
| `i_system.c` | SDL3 timing (`src/platform/`) |
| `i_net.c` | nothing: single player only |

**Added.** The GPU renderer (`src/gl/`), head tracking (`src/xr/`), drawing between the game's 35 tics
per second (`src/interp.c`), and the tests.

**Changed in id's own files.** About 270 lines in `linuxdoom-1.10/`, spread over 19 files:

- *To run on a 64-bit system:* pointer sizes, structures read from the WAD, savegames, and a few bugs
  that did no visible harm in 1997, such as reading or writing just outside a buffer.
- *To connect the new parts:* drawing the 3D view, head turns as player input, remembering positions
  for interpolation, handing textures to the GPU renderer, and the `xr_*` settings.
- *For convenience:* `-iwad <file>`, and playing the version 1.9 demos of the released WADs.

**What you may notice:**

- savegames from other versions of DOOM don't load, nor do these load elsewhere;
- with the GPU renderer the view always has the full width, so the smaller screen sizes have no effect;
- on the glasses, screens fade through black instead of melting, the red and yellow flashes are
  softer, and the 3D view is dimmed behind the menu;
- sound effects are smoothed a little.

To see every change in id's files: `git diff master doom-3d -- linuxdoom-1.10`.

## More

- `AGENTS.md`: all commands for building, testing and debugging
- `CONTRIBUTING.md`: how to contribute, and what must never be committed
- `THIRD_PARTY.md`: third-party code and credits

## Licence

The code is GPL 2 (`LICENSE.TXT`). Files from 1997 still carry a header naming the older DOOM Source
Code License; id released the same source under the GPL later. Third-party parts have their own
licences, see `THIRD_PARTY.md`. The game data belongs to id Software and is not covered by any of
these. DOOM is a trademark of id Software; this is an unofficial hobby project.
