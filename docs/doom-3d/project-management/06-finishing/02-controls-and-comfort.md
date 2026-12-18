# 06.2 — Controls and comfort

**Status:** done (nothing to build, see Outcome) · **Size:** M · **Depends on:** 02.3, 04.8

## Goal
DOOM is comfortable to play with the glasses for longer sessions: keyboard and mouse as in the DOS
version, aiming that fits head tracking, and options against motion sickness.

**No gamepad** (2026-12-18): for the user DOOM is an MS-DOS memory, and they don't want to play it on a
gamepad. Gamepad support is dropped.

## Background
- `g_game.c:G_BuildTiccmd` turns input into `ticcmd_t` (`forwardmove`, `sidemove`, `angleturn`,
  `buttons`). Everything that affects the game must go through it to stay deterministic.
- Vertical aiming in vanilla is autoaim only (`p_map.c:P_AimLineAttack`). Free vertical aiming would
  need an extra ticcmd field, which changes the demo format.
- `p_user.c:P_CalcHeight` adds view bob (`MAXBOB`, up to 16 units) to `player->viewz`.
- `s_sound.c:S_AdjustSoundParams` pans sounds relative to the player's angle.

## Approach
1. ~~Gamepad~~: dropped, see Goal.
2. **Head aiming**: per decision B4 (02.3). Add an in-game toggle to compare variants.
3. **Turning**: smooth turn with adjustable speed, and **snap turn** (30°/45° steps) as a comfort
   option; snap turns go through `angleturn` as well.
4. **View bob off** by default on the glasses: render-side, use `mo->z + viewheight` instead of the
   bobbed `viewz`. Game logic is unchanged.
5. **Vertical aim** (optional, off by default): new ticcmd field behind a new demo version number,
   so old demos keep working. Only do this if autoaim turns out to be inadequate with head tracking.
6. **Sound follows the head**: add the head yaw to the listener angle in `S_AdjustSoundParams`. Sound
   is not part of the game state, so this is safe.
7. Other comfort settings: flash intensity (04.9), eye height offset, world scale (04.8), an optional
   vignette while turning.

## Files
- `linuxdoom-1.10/g_game.c`, `p_user.c` (render-side bob), `s_sound.c`, `m_menu.c` (options)

## Acceptance criteria
- [ ] A full playthrough of E1M1–E1M3 with the keyboard and the glasses is possible.
- ~~Snap turn and smooth turn both work; the choice is saved.~~ (dropped)
- [ ] Sounds come from the right direction when turning the head.
- [x] `make test` passes with all defaults (no change to demo behaviour).

## Outcome (2026-12-18)
The user wants DOOM as they remember it from MS-DOS and plays it comfortably on the glasses, so the
planned extras are dropped and the defaults stay as they are:
- gamepad: not wanted;
- snap turn: not needed, they turn with the keyboard and their head (smooth turning);
- view bob stays on: "nee, geen last van" (it doesn't bother them);
- vertical aim: not needed, vanilla's autoaim stays;
- sound direction: follows from head aim. The head turns the player through `angleturn`, and
  `S_AdjustSoundParams` uses the player's angle. Reasoned from the code, not tested separately. With
  `-noheadaim` sounds don't follow the head.

The snap-turn criterion is void. `make test` passes: 7/7, no game code changed for this task.

## Risks and notes
- Comfort is personal; offer options rather than one fixed choice, and record what works for the
  user here.
