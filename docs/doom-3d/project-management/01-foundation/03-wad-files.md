# 01.3 — Fetching WAD files

**Status:** done · **Size:** S · **Depends on:** 01.1

> **Changed on 2026-12-18.** `tools/fetch-wads.sh` and `wads/README.md` were removed: users supply the
> WAD themselves, in the root of the repository (there is no `wads/` directory any more, and the engine
> searches the current directory, as the original does). The tested version and its checksum are in the
> root `README.md`.

## Goal
A single script that puts the game data in `wads/` reproducibly and verified, without the data ever
ending up in git.

## Background
- DOOM needs an IWAD. The engine looks for it via `D_DoomMain` → `IdentifyVersion` in the current
  directory or in `$DOOMWADDIR`, and also supports `-iwad`/`-file`.
- **Shareware `DOOM1.WAD` v1.9**: 4,196,020 bytes, MD5 `f0cefca49926d00903cf57551d901abe`,
  SHA-1 `5b2e249b9c5133ec987b3ea77596381dc0d6bc1d` (source: [DoomWiki](https://doomwiki.org/wiki/DOOM1.WAD)).
  It contains episode 1 (E1M1–E1M9), DEMO1–3, and all sprites, textures, sounds and music of that episode.
- Source: Debian package `doom-wad-shareware` (non-free). Verified reachable at
  `http://deb.debian.org/debian/pool/non-free/d/doom-wad-shareware/doom-wad-shareware_1.9.fixed-5_all.deb`
  (1,366,368 bytes). The `.deb` contains the WAD under `usr/share/games/doom/`.
- **Freedoom** 0.13.0 is in nixpkgs (`freedoom`). It is a free, BSD-licensed IWAD with
  the same lump names and is suitable for anything published.

## Approach
1. `tools/fetch-wads.sh`:
   - download the `.deb` to a temporary, empty directory;
   - unpack it with `ar x` + `tar`, copy the WAD to `wads/doom1.wad`;
   - check size and SHA-1. On a mismatch, delete the file and stop with a
     clear error;
   - optional `--freedoom`: link or copy `freedoom1.wad`/`freedoom2.wad` from `nix build nixpkgs#freedoom`.
2. `wads/README.md` (in git) explains what belongs there and how to fetch it.
3. The user can put their own full `DOOM.WAD` in `wads/`. The script does not touch
   unknown files.
4. Engine: also search `wads/` by default (small change in `IdentifyVersion`, or via
   `DOOMWADDIR` in `make run`).

## Files
- new: `tools/fetch-wads.sh`, `wads/README.md`
- `linuxdoom-1.10/d_main.c` (search path, minimal)

## Acceptance criteria
- [x] `tools/fetch-wads.sh` produces `wads/doom1.wad` with the correct SHA-1, also when run a second
      time (idempotent).
- [x] `git status` shows no WAD.
- [x] With `--freedoom` the Freedoom IWADs are in `wads/`.

## Risks and notes
- Debian may bump the package version number. In that case, read the directory index and pick the newest
  `_all.deb`; the SHA-1 check remains the real safeguard.
- License: the shareware may only be distributed **unmodified**. Derived data (sprites, models)
  stays local; see [06.3](../06-finishing/03-documentation-and-licenses.md).

## Result
- `tools/fetch-wads.sh` (with `--freedoom`) and `wads/README.md` are in place. Verified: the
  download matches size, MD5 and SHA-1 of v1.9; a second run leaves the file alone; `git add`
  only picks up the script and the README.
- Deviation: vanilla has no `-iwad` and picks the game mode from fixed file names, which doesn't
  work for `freedoom1.wad`. Added `-iwad <file>` (`d_main.c:IdentifyVersion`) with the game mode
  taken from the maps in the WAD (`src/iwad.c`): doom1 → shareware, freedoom1 → retail,
  freedoom2 → commercial. Without `-iwad` the search directory is `$DOOMWADDIR`, else `wads/`
  if it exists, else `.`.
- Not yet run in the engine itself: that needs the platform layer (01.4).
