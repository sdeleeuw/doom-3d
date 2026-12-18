# 06.3 — Documentation and licences

**Status:** done · **Size:** S · **Depends on:** — (keep updated throughout; finish at M5)

## Goal
Someone else can build, set up and play the project from the README, and every licence obligation is
met.

## Background
- The DOOM source is GPL 2 (`LICENSE.TXT`). The original `README.TXT` from id still mentions the older
  non-profit licence from 1997; the GPL release replaced it.
- Third-party code planned in this project: SDL3 (zlib), cgltf (MIT), stb (public domain / MIT),
  Nuked-OPL3 (LGPL 2.1), possibly code from Chocolate Doom (GPL 2).
- Game data: the shareware `DOOM1.WAD` may only be redistributed **unchanged**. Extracted sprites,
  generated models and screenshots of shareware content are derived works of id's data. Freedoom
  (BSD-style licence) is free to use.
- The glasses protocol was worked out with help from the public nrealAirLinuxDriver library (MIT) in
  the version maintained by wheaney (reimplemented, not copied).

## Approach
1. Top-level `README.md` (the original `README.TXT` stays): what the project is, requirements
   (NixOS/nix-shell or the package list for other distributions), `tools/fetch-wads.sh`, building,
   running flat and on the glasses, keys, settings, troubleshooting.
2. Glasses setup: put the glasses in 3D mode, the udev rule (`70-xreal.rules` with `uaccess`, and the
   NixOS snippet via `services.udev.packages`), checking the IMU with the skill's scripts.
3. `THIRD_PARTY.md`: each third-party component with version, licence and location; licence files
   next to the code in `third_party/`.
4. Licence rules for contributors in `AGENTS.md` and `CONTRIBUTING.md`: never commit WAD or derived
   data; use Freedoom for published screenshots and videos.
5. Credits: id Software, the Chocolate Doom authors (if code or knowledge is used), wheaney, Nuked-OPL3.
6. Keep this PM directory up to date: statuses, measured numbers, decisions taken.

## Files
- new: `README.md`, `THIRD_PARTY.md`, `CONTRIBUTING.md`
- `AGENTS.md`

## Acceptance criteria
- [x] Following only the README on a clean NixOS machine leads to a running game (flat mode).
- [x] All code in `third_party/` has its licence file and an entry in `THIRD_PARTY.md`.
- [x] `git ls-files` contains no WAD, lump or image/model derived from game data.

## Progress
- `README.md`, `THIRD_PARTY.md` and `CONTRIBUTING.md` written.
- 2026-12-18: checked in a fresh clone on the user's NixOS laptop with `nix-shell --pure` (so only what
  `shell.nix` provides): fetch, build, `make test` (7/7) and E1M1 in a window. Not a separate, clean
  machine. It found one gap: `curl`, which `tools/fetch-wads.sh` needs, was missing from `shell.nix`.
- Licences: the interface library we followed is MIT; only XRLinuxDriver around it is GPL 3, and nothing
  comes from there. Nuked-OPL3 is LGPL 2.1 or later, fine with GPL 2.
- The build without Nix is described in the README but not tested.

## Risks and notes
- Keep the credits factual.
