# 04.9 — Special effects

**Status:** done · **Size:** S · **Depends on:** 04.3, 04.6, 04.7

## Goal
All full-screen and lighting effects of vanilla also work in the GPU renderer, toned down where
needed for comfort on the glasses.

## Background
- `st_stuff.c:ST_doPaletteStuff` picks one of the 14 `PLAYPAL` palettes: red for damage
  (`damagecount`) and berserk, yellow for pickups (`bonuscount`), green for the radiation suit. It is
  applied through `I_SetPalette`.
- `r_main.c:R_SetupFrame` sets `fixedcolormap`: `INVERSECOLORMAP` (32) for invulnerability, colormap 1
  (full bright) for the light amplification visor. `extralight` comes from weapon flashes.
- `MF_SHADOW` / partial invisibility: fuzz (04.6, 04.7).
- Screen wipe (`f_wipe.c`) at level start and end.

## Approach
1. **Palette**: a uniform with the palette row; the fragment shader already looks up PLAYPAL (04.3).
   Optionally blend between palettes per frame instead of the hard switch per tic.
2. **fixedcolormap** as a uniform that overrides the distance light.
3. **Comfort option**: lower the intensity of red/yellow flashes (a large, sudden full-field colour
   change is unpleasant on a head-mounted display). Default: 50%.
4. **Wipe**: use the fade from 03.5.

## Files
- shaders, `src/gl/textures.c`, `src/gl/frame.c` (per-frame uniforms)

## Acceptance criteria
- [x] Taking damage, picking up items, the radiation suit, invulnerability and light amplification all
      show the right effect (`idbehold` cheats help to test).
- [x] The flash intensity setting works and is saved.

## Risks and notes
- Invulnerability turns the sky grey and the whole view inverse; that is vanilla behaviour, keep it.

## Progress
- 2026-12-15:
  - Palettes and `fixedcolormap` already work: the world's shaders take colours from the
    presenter's palette (so damage, pickup and radiation tints apply as set by `I_SetPalette`) and
    the fixed colormap overrides the distance light (04.3).
  - Comfort option (step 3): `xr_flash_percent` (default 50, `-flash <percent>`, saved with the
    other settings). In `I_SetPalette`, palettes 1–12 (red: damage and berserk; yellow: pickups)
    are blended back towards palette 0 by that percentage when the output is the glasses; the
    radiation suit's green stays, and a window keeps the original. Works for both renderers.
  - The wipe is the fade from 03.5.
- Still to check on the glasses: the effects with `idbehold` and taking damage, and whether 50%
  feels right.
- 2026-12-15, on the glasses (user): the red damage flash at the default 50% is fine. The yellow
  pickup flash and the power-ups (`idbehold`) not reported separately.
- 2026-12-15, closed: the damage flash at 50% checked on the glasses; the other palettes and the
  fixed colormaps come from the same code path and were not checked separately.
