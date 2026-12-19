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

You need Linux with a Wayland or X11 desktop and OpenGL ES 3. It has been built and tested on NixOS,
Debian 13 and Debian testing; it has been played on the glasses only on NixOS.

1. Get the source: `git clone https://github.com/sdeleeuw/doom-3d.git && cd doom-3d`
2. Put the game data in this directory, as `doom1.wad` (see [Game data](#game-data)).
3. Install the build tools, build and start the game, as shown below for your system.

### Debian

Debian 13 (trixie) or newer; older versions don't have SDL3.

```sh
sudo apt install build-essential pkg-config libsdl3-dev libgles-dev libstb-dev
make
./build/doom-3d
```

### Nix and NixOS

`shell.nix` provides everything:

```sh
nix-shell --run make
./build/doom-3d
```

### Other distributions

You need a C compiler, GNU make, pkg-config, SDL3, the OpenGL ES 3 headers and library, and the
[stb](https://github.com/nothings/stb) headers. `pkg-config --exists sdl3 glesv2 stb` must succeed.

### Game data

The game data (a WAD file) is not part of this repository; you supply it yourself. This port is
tested with the shareware `DOOM1.WAD` version 1.9 (episode 1), for example from Debian's
[`doom-wad-shareware`](https://packages.debian.org/sid/doom-wad-shareware) package:

- size: 4,196,020 bytes
- SHA-1: `5b2e249b9c5133ec987b3ea77596381dc0d6bc1d`

On Debian, enable the `non-free` component, install the package, and copy the file:
`cp /usr/share/games/doom/doom1.wad .`

The WADs of the full games and [Freedoom](https://freedoom.github.io) should work as well, but have not
been played through. The game looks for `doom1.wad`, `doom.wad`, `doomu.wad`, `doom2.wad`,
`plutonia.wad` and `tnt.wad` (in lower case) in the directory you start it from, or in `$DOOMWADDIR`.
For any other file, such as Freedoom, use `-iwad <file>`. Freedoom plays without music: its songs are
MIDI files, and the player only knows DOOM's own format.

Git ignores `*.wad`: never commit game data.

### Checking the build

`make test` plays the demos from `doom1.wad` without opening a window (with Nix:
`nix-shell --run 'make test'`).

## Keys

As in the DOS version:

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
| F1 | help |
| F10 | quit |
| F11 | brightness |
| Pause | pause |

The mouse works too: move to turn and walk, left button to fire, right button to strafe, middle button
to walk forward. Double-click the right or middle button to open doors.

You can change the keys for walking, turning, strafing, running, firing and opening doors with the
`key_*` lines in `~/.doomrc`. The values are key codes; for a letter, the ASCII code of the lower-case
letter, for example 119 for W.

Added for the glasses and for development:

| Key | Action |
|---|---|
| Home | recentre: where you look now becomes straight ahead |
| End | head tracking on / off |
| PgUp / PgDn | eye distance (IPD) +1 / −1 mm |
| F12 | screenshot, into `screenshots/` in the directory you start the game from |
| Alt + Enter | full screen (window only) |

## On the glasses

1. Connect the glasses and switch them to **3D mode by hand**, on the glasses. They then show up as a
   3840×1080 display. The software cannot switch the mode.
2. Give yourself access to the motion sensor, once. It needs a udev rule, in a file numbered below 73.
   On Debian and most other distributions:

   ```sh
   echo 'SUBSYSTEM=="hidraw", ATTRS{idVendor}=="3318", TAG+="uaccess"' |
     sudo tee /etc/udev/rules.d/70-xreal.rules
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

   Then rebuild the system (NixOS only), unplug the glasses and plug them in again.
3. Start the game as above. It uses the glasses when they are in 3D mode, and a window otherwise.
4. Sit comfortably, look straight ahead and press Home.

When the sensor works, the game prints "IMU: head tracking active" in the terminal.

If you feel unwell, stop and take a break.

## Settings

The settings are in `~/.doomrc`, written when the game exits. Options on the command line win.

| Setting | Option | Meaning | Default |
|---|---|---|---|
| `xr_mode` | `-xr`, `-flat`, `-sbs`, `-mono` | `auto` (`-xr`): the glasses in 3D mode, otherwise a window; `flat`: always a window; `sbs`: 3D on the glasses; `mono`: the glasses, with the same picture for both eyes | `auto` |
| `xr_renderer` | `-gpu`, `-software` | GPU renderer, or the original one (no 3D) | `gpu` |
| `xr_ipd_mm` | `-ipd <mm>` | eye distance, 50 to 75; never set it above your own | 63 |
| `xr_fov_tenths` | `-fov <deg>` | field of view per eye; 42.2° is true to life, 90° is classic DOOM | 900 (90°) |
| `xr_world_scale` | `-scale <n>` | map units per metre, 8 to 64; higher gives more depth, and the world looks smaller | 32 |
| `xr_screen_dist_cm` | `-dist <m>` | distance of the virtual screen | 300 (3 m) |
| `xr_imu` | `-noimu` | use the motion sensor | 1 |
| `xr_head_aim` | `-headaim`, `-noheadaim` | turning your head turns the player | 1 |
| `xr_flash_percent` | `-flash <percent>` | strength of the red and yellow flashes on the glasses | 50 |

Other useful options:

- `-warp 1 3` starts in E1M3 (for DOOM II: `-warp 3`), `-skill 1` to `5` sets the difficulty;
- `-file <wad>` adds levels, but not to the shareware game; press Enter in the terminal when it asks;
- `-nomusic`, `-nosound`;
- `-fullscreen`, and `-1` to `-6` for the window size.

## Troubleshooting

- **"W_InitFiles: no files found"**: the game found no WAD. Start it from the directory with
  `doom1.wad`, or use `-iwad <file>`.
- **It opens a window instead of using the glasses**: they are not in 3D mode. The display must be
  3840×1080.
- **Two pictures side by side on an ordinary monitor**: an ultrawide monitor of 3840×1080 is mistaken
  for the glasses. Start with `-flat`.
- **"udev rule active?" and no head tracking**: the rule from step 2 is missing or numbered too high,
  or the glasses were not plugged in again after adding it.
- **No head tracking while another program uses the glasses**: only one program can read the sensor
  at a time.
- **The view slowly drifts sideways**: normal for this sensor (it has no compass correction). Press
  Home.
- **Double vision or tired eyes**: lower the eye distance with PgDn.
- **My savegames are gone**: they are written to the directory you start the game from.
- **A savegame doesn't load**: it was made with another WAD. All WADs share the same six slots.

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

**Changed in id's own files.** About 300 lines in `linuxdoom-1.10/`, spread over 22 files:

- *To run on a 64-bit system:* pointer sizes, structures read from the WAD, savegames, and a few bugs
  that did no visible harm in 1997, such as reading or writing just outside a buffer.
- *Bugs fixed:* the later episodes of The Ultimate DOOM had the sky of episode 1. The game could crash
  when it asked whether you wanted to quit, when you loaded a savegame from another WAD or one with a
  revenant's missile in the air, and in the software renderer exactly on the corner of a wall.
- *To connect the new parts:* drawing the 3D view, head turns as player input, remembering positions
  for interpolation, handing textures to the GPU renderer, and the `xr_*` settings.
- *For convenience:* `-iwad <file>`, and playing the version 1.9 demos of the released WADs.

**What you may notice:**

- savegames from other versions of DOOM don't load, nor do these load elsewhere;
- with the GPU renderer the view always has the full width, so the smaller screen sizes have no effect;
- with the GPU renderer, screens fade through black instead of melting, and the 3D view is dimmed behind
  the menu;
- on the glasses, the red and yellow flashes are softer;
- sound effects are smoothed a little.

To see every change in id's files: `git diff origin/master origin/doom-3d -- linuxdoom-1.10`.

## More

- `AGENTS.md`: how the code is organised, how to test and debug it, and the rules for changing it
- `CONTRIBUTING.md`: how to contribute, and what must never be committed
- `THIRD_PARTY.md`: third-party code and credits

## Licence

The code is GPL 2 (`LICENSE.TXT`). Files from 1997 still carry a header naming the older DOOM Source
Code License; id released the same source under the GPL later. Third-party parts have their own
licences, see `THIRD_PARTY.md`. The game data belongs to id Software and is not covered by any of
these. DOOM is a trademark of id Software; this is an unofficial hobby project.
