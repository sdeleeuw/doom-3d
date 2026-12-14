# 01.2 — 64-bit and modern compiler

**Status:** open · **Size:** M · **Depends on:** 01.1

## Goal
The engine compiles without errors and without suspicious warnings on x86-64 Linux with a recent
GCC, and runs without crashes under AddressSanitizer and UBSan.

## Background
The code assumes `sizeof(int) == sizeof(void*) == 4`. Found in a trial build and with
grep:

| Location | Problem |
|---|---|
| `i_video.c:49` | `#include <errnos.h>` does not exist; `i_video.c:669` `extern int errno;` |
| `m_misc.c:257-265` | the `defaults[]` table stores **strings as `int`** (`(int) "sndserver"`, `(int*)&mousedev`), and `M_LoadDefaults`/`M_SaveDefaults` read them back that way |
| `r_data.c:642` | `colormaps = (byte *)(((int)colormaps + 255) & ~0xff)`: pointer alignment via `int` |
| `r_draw.c:464` | same for `translationtables` |
| `p_saveg.c:40` | `PADSAVEP()` computes alignment via `(int) save_p` |
| `p_saveg.c:247` ff. | savegames write `mobj_t` and thinkers as raw structs, with pointer fields replaced by indices; the layout changes on 64-bit |
| `d_net.c:92,110` | hand-rolled `offsetof` via `(int)&((doomdata_t*)0)->...` |
| `w_wad.c` | `filelump_t`/`wadinfo_t` with `int` fields are read straight from the file. That works (int is 32-bit) but should be made explicit: use `int32_t` |
| `z_zone.c` | `memblock_t` (`size` is `int`, `user` is `void**`): works, but the zone size (`I_ZoneBase`, `mb_used`) is on the tight side for 64-bit structs |
| `info.h`/`d_think.h` | `actionf_t` is a union of function pointers; calling with the wrong prototypes is UB but works in practice. Leave it, but disable UBSan's `-fsanitize=function` if it produces noise |

**Findings from the first build with the top-level Makefile (01.1, GCC 16.2, `-std=gnu11`).**

Hard errors:

| Location | Problem |
|---|---|
| `am_map.c:786, 859-861, 992` | implicit `int` (`static nexttic = 0;`), an error since GCC 14 |
| `m_misc.c:257-297` | "initializer element is not constant": the `defaults[]` pointer→int casts above |

Additional pointer↔int casts (`-Wpointer-to-int-cast`/`-Wint-to-pointer-cast`), on top of the
ones in the table:

| Location | Problem |
|---|---|
| `d_main.c:1122` | `statcopy = (void*)atoi(...)` (`-statcopy` passes a pointer as a decimal number; remove the option) |
| `m_misc.c:395` | `M_LoadDefaults` stores a `strdup`'d string in an `int` |
| `p_saveg.c:104, 302, 306, 501-573` | pointers stored as indices in the saved structs, and the reverse on load |
| `z_zone.c:440` | `(unsigned)block->user < 0x100` (`Z_ChangeTag` sanity check on a pointer) |

Other warnings worth a look: `-Wsequence-point` (3), `-Wmaybe-uninitialized` (7),
`-Wformat-overflow` (4), `-Wsizeof-pointer-memaccess` (2), `-Wdangling-pointer` (2) and
`-Wenum-compare` (2). Full log: `nix-shell --run 'make -k' 2>&1 | grep warning`.

## Approach
1. Let the compiler do the work: build with `-Wall -Wextra -Wpointer-to-int-cast -Wint-to-pointer-cast`
   and fix every diagnostic.
2. `defaults[]` in `m_misc.c`: make the value type an `intptr_t` and give strings a separate field
   (`char **strloc; const char *strdefault`). Remove the `mousedev`/`mousetype`/`sndserver` entries;
   they are obsolete with SDL3. The `default.cfg` format stays the same.
3. Alignments: replace `(int)ptr` with `(uintptr_t)ptr` (`r_data.c`, `r_draw.c`, `p_saveg.c`).
4. `d_net.c`: use `offsetof`.
5. `w_wad.c`: switch the on-disk structs to `int32_t`/`int16_t`, and read and validate with `LONG()`/`SHORT()`
   as now.
6. **Savegames**: rewrite `p_saveg.c` to an explicit field-by-field format, or deliberately accept
   that the old 32-bit format is incompatible but the new 64-bit one works consistently.
   Minimum requirement: saving and loading works on 64-bit. Record the choice in this file.
7. `i_video.c`/`i_sound.c` are replaced in 01.4/01.5. Don't fix them; exclude them from the build.
8. Zone memory: make the zone size configurable (`-mb`) and set a generous default (for example 64 MB).
9. Run `make debug` and play E1M1 and the demos (01.6). Fix every ASan/UBSan report. Signed
   overflow in fixed-point is intentional; `-fwrapv` takes care of it.

## Files
- `linuxdoom-1.10/m_misc.c`, `r_data.c`, `r_draw.c`, `p_saveg.c`, `d_net.c`, `w_wad.c`, `w_wad.h`,
  `i_system.c`, possibly headers with globals lacking `extern`

## Acceptance criteria
- [ ] Builds without errors and without pointer↔int warnings, without `-fcommon`.
- [ ] `default.cfg` is read and written correctly, including string settings.
- [ ] Saving and loading a savegame works (E1M1, after killing a few monsters and opening doors).
- [ ] The three demos from `DOOM1.WAD` play back without ASan/UBSan reports (apart from `-fwrapv`).

## Risks and notes
- A demo desync after this task indicates a behavior change. Compare with Chocolate Doom
  (`chocolate-doom` 3.1.1 is in nixpkgs) as a reference for the same demo.
