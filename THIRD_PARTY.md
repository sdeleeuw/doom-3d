# Third-party code and credits

## In this repository

| Component | Version | Licence | Where | Used for |
|---|---|---|---|---|
| [DOOM source (`linuxdoom-1.10`)](https://github.com/id-Software/DOOM) | 1.10 | GPL 2 (`LICENSE.TXT`) | `linuxdoom-1.10/`, `sndserv/`, `ipx/`, `sersrc/` | the game; modified in `linuxdoom-1.10/` |
| [Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3) | 1.8, commit `267ec68` | LGPL 2.1 or later (`third_party/nuked-opl3/LICENSE`) | `third_party/nuked-opl3/`, unmodified | the FM chip that plays the music |
| [cgltf](https://github.com/jkuhlmann/cgltf) | 1.15 | MIT (`third_party/cgltf/LICENSE`) | `third_party/cgltf/`, unmodified | checking the generated GLB models (`make glb-check`) |

## Linked or compiled in from the system

| Component | Licence | Used for |
|---|---|---|
| [SDL3](https://libsdl.org) | zlib | window, input, audio output |
| [stb](https://github.com/nothings/stb) (`stb_image`, `stb_image_write`) | MIT or public domain, your choice | reading and writing PNG files |
| OpenGL ES 3, through [libglvnd](https://gitlab.freedesktop.org/glvnd/libglvnd) and the graphics driver | see there | drawing |

The offline tools in `tools/` use Python with [NumPy](https://numpy.org) and
[Pillow](https://python-pillow.org); neither is part of the game.

## Knowledge used, no code copied

- **id Software**, for DOOM and for releasing its source.
- **[Chocolate Doom](https://www.chocolate-doom.org)** (GPL 2): reference for how the DOS version
  behaves, mainly the music (`src/music/opl_music.c`) and a 64-bit detail in `r_main.c`.
- **[nrealAirLinuxDriver](https://gitlab.com/TheJackiMonster/nrealAirLinuxDriver)** by Tobias Frisch,
  in the [version maintained by Wayne Heaney](https://gitlab.com/wheaney/nrealAirLinuxDriver) (MIT):
  the protocol of the glasses' motion sensor. `src/xr/imu.c` is our own implementation of it.
- **taowen/ar-glass-lib**: discovered the start-up sequence the sensor needs. (The repository was no
  longer online on 2026-12-18.)

## Game data

Not included, and covered by none of the licences above. See `wads/README.md`.
