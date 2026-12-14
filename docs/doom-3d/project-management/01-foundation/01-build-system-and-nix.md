# 01.1 — Build system and Nix environment

**Status:** open · **Size:** S · **Depends on:** —

## Goal
A single reproducible build command (`nix-shell --run make`) that builds the engine and, later, all
new modules, with objects in `build/`.

## Background
- `linuxdoom-1.10/Makefile` (1997) builds `linux/linuxxdoom` with
  `-DNORMALUNIX -DLINUX`, links X11/Xext/`-lnsl` and has no header dependencies.
- `-lnsl` no longer exists in modern glibc; X11 goes away in [01.4](04-sdl3-platform-layer.md).
- GCC ≥ 10 uses `-fno-common` by default. Global variables defined in headers without `extern`
  then cause "multiple definition" link errors.
- In the trial build most files compiled with `-std=gnu89 -fcommon`. The real errors are covered
  in [01.2](02-64-bit-and-modern-compiler.md).

## Approach
1. Add `shell.nix` in the style of `~/Projects/3d`: `gcc gnumake pkg-config sdl3 libGL`.
   Python (`python3` with `numpy` and `pillow`) is added once the tools in epic 05 need it.
2. Write a **top-level `Makefile`**:
   - the sources from `linuxdoom-1.10/*.c`, except `i_video.c`, `i_sound.c` and `i_net.c`
     (replaced or disabled; see 01.4 and 01.5), plus `src/**/*.c` later on;
   - objects to `build/`, binary `build/doom3d`;
   - automatic header dependencies with `-MMD -MP`;
   - CFLAGS: `-O2 -g -std=gnu11 -Wall -Wextra -fwrapv -fno-strict-aliasing -DNORMALUNIX -DLINUX`.
     DOOM's fixed-point code relies on overflow wrapping around cleanly (`-fwrapv`) and uses
     type punning (`-fno-strict-aliasing`);
   - `make debug`: `-O0 -fsanitize=address,undefined`;
   - `make clean`, `make test` (filled in by 01.6).
3. Leave `linuxdoom-1.10/Makefile` untouched as a historical artifact, or add a pointer to the new
   build at the top.
4. Add `.gitignore`: `build/`, `wads/`, `cache/`, `*.wad`, `*.WAD`, `*.lmp`, `__pycache__/`.

## Files
- new: `shell.nix`, `Makefile`, `.gitignore`

## Acceptance criteria
- [ ] `nix-shell --run make` starts the build from a clean checkout; the only errors are the known
      porting errors from 01.2.
- [ ] `make debug` builds with sanitizers.
- [ ] After `touch linuxdoom-1.10/doomdef.h` the right objects are rebuilt.
- [ ] `git status` stays clean after a build and after fetching the WAD.

## Risks and notes
- `-fcommon` only as a temporary stopgap. The real fix is `extern` in the headers (01.2).
