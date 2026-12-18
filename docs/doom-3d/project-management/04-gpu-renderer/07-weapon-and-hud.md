# 04.7 — Weapon and HUD

**Status:** done · **Size:** M · **Depends on:** 04.6, 03.5

## Goal
The weapon is held "in your hands" at a comfortable stereo depth, the status bar and messages are
readable, and you can see where you are aiming.

## Background
- `r_things.c:R_DrawPSprite` draws player sprites (`ps_weapon`, `ps_flash`) as 2D patches at screen
  position `psp->sx`, `psp->sy` (with bob from `p_pspr.c`). Light from the player's sector, or full
  bright for `FF_FULLBRIGHT` and flashes.
- Partial invisibility draws the weapon with fuzz.
- The 2D layer from 03.5 (status bar, messages, menu, automap) is independent of the renderer.
- Aiming in vanilla is horizontal only; `P_AimLineAttack` auto-aims vertically.

## Approach
1. **Weapon as a quad in view space**: about 0.5 m in front of the eyes and below the centre, sized
   so it covers the same part of the view as in vanilla. Take position and bob from `psp->sx/sy`.
   Lock it to the **body direction** (player angle) horizontally and to the head vertically, or
   completely to the head. Try both on the glasses and record the choice here.
2. Depth: the weapon renders after the world with its own depth range, so it never clips into walls.
3. **Crosshair**: a small dot at the screen distance in the shooting direction (player angle, vertical
   from autoaim when a target is found). Essential with variant B of decision B4 (head not aiming).
   Toggle in the settings.
4. **Status bar and messages**: reuse the 2D layer and the placement of 03.5.
5. Muzzle flash light (`extralight`) also brightens the weapon.

## Files
- new: `src/gl/psprite.c`
- `src/xr/present.c` (2D layer), `src/gl/shaders/sprite.*`

## Acceptance criteria
- [x] The weapon is visible and comfortable to look at on the glasses (no double image).
- [x] Firing, switching weapons and bobbing work as in vanilla.
- [x] The status bar is readable during play.
- [x] With the crosshair on, shots land where it points (test against a wall: bullet puffs).

## Risks and notes
- A weapon very close to the eyes gives large disparity and eye strain. Prefer a larger distance with a
  bigger quad.

## Progress
- 2026-12-15, first version: with `-gl` the original `R_DrawPlayerSprites` draws the weapon into
  the 2D screen (after `R_SetupFrame`, in the vanilla view context), so it lies on the panel over
  the world, at the same place and size as on a monitor and as with the software renderer in stereo
  (03.5). Bob, firing, flashes, light and fuzz all come from the original code. A weapon as a quad
  in 3D (step 1) is still open.
- 2026-12-15, found on the glasses: with a reduced screen size (screenblocks < 10) the weapon sat at
  the bottom of the smaller view window, with a gap above the status bar (where a monitor shows the
  green border). With `-gl` the view size is now always full width (`R_ExecuteSetViewSize`; 11,
  no status bar, still works): the world fills the eye's view anyway, so a smaller window only
  shrank the weapon.
- 2026-12-15, crosshair (step 3): the GPU renderer draws a small orange dot with a dark rim at the
  screen distance (`-dist`), in the player's direction (body angle, not the head) at eye height,
  without depth test so walls never hide it. On by default; `-nocrosshair` / `-crosshair` or
  `xr_crosshair` in the config. Vertical autoaim is not shown: vanilla aims vertically by itself, so
  a dot on the horizontal line through the target is where shots land. To check on the glasses:
  bullet puffs on a wall where the dot is, also with the head turned away (`-headaim` off).
- 2026-12-15, on the glasses (user): shots land on the dot. With head-aim the dot stays about in
  the middle horizontally; looking up or down moves it on the screen, since it stays at eye height
  where the shots go (vanilla aims vertically by itself). Works as intended.
- 2026-12-15, closed with the weapon on the head-locked 2D panel (vanilla's own drawing): the
  user finds it good on the glasses, so the weapon as a quad in 3D (step 1) is not built. Revisit
  if the flat weapon looks out of place next to the 3D models of epic 05.
- 2026-12-18: the crosshair was removed at the user's request. The original has none.
- 2026-12-18: standing against a wall the user saw the weapon double (F12 picture). The panel hung at
  the screen distance (3 m) while the wall was at about 0.5 m, so the eyes converged in front of a
  weapon that is drawn over the wall. The panel now comes forward to 0.9 times the depth of the nearest
  wall, floor or solid thing behind the weapon (`GL_NearestDepth`, rays through the captured map; about
  0.1 ms per frame), easing in 0.1 s and keeping its apparent size. Confirmed on the glasses
  the same day.
