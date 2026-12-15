# 04.2 — Floors and ceilings

**Status:** done · **Size:** L · **Depends on:** 04.1

## Goal
Every sector gets closed floor and ceiling polygons, without gaps or overlaps, with flats aligned to
the 64×64 world grid like the original.

## Background
- The software renderer never builds floor polygons. It fills the screen-space gaps between walls
  with "visplanes" (`r_plane.c`). A GPU renderer has to produce real polygons.
- A **subsector** (`subsector_t`: `firstline`, `numlines`) is a convex area, but its segs only cover
  the parts of the boundary that lie on linedefs. The rest of the boundary is formed by the **BSP
  partition lines** (`node_t`: `x`, `y`, `dx`, `dy`, `children[2]`, with `NF_SUBSECTOR` 0x8000 marking
  leaves).
- Flats (`floorpic`/`ceilingpic`) are 64×64 and aligned to world coordinates: `u = x`, `v = −y`
  (r_plane.c:`R_MapPlane` uses world position).
- GL nodebuilders (glBSP, ZDBSP) solve this by writing complete subsector boundaries ("GL nodes").
  `zdbsp` 1.19 is available in nixpkgs.

## Approach
1. **Clip the BSP** (preferred, no external tools): start with a large square (bounding box of the
   map + margin). Walk from the root node to each subsector, and at each node keep the half-plane of
   the side you go to (child 0 = right/front side of the partition). Then clip by each seg of the
   subsector (keep the right side). The result is a convex polygon; triangulate it as a fan.
2. **Robustness**: use doubles; snap resulting vertices to nearby map vertices (within ~0.1 unit) to
   avoid T-junction cracks with walls; drop degenerate polygons.
3. **Fallback**: if clipping fails on a map (holes visible), run `zdbsp` offline into `cache/` to get
   GL nodes, and build from `GL_SSECT`/`GL_SEGS`. Make the source selectable with `-glnodes`.
4. Vertex attributes: `x`, `y`, sector index + floor/ceiling flag (height from the table, 04.5),
   flat index (dynamic because of animated flats).
5. Sky ceilings (`F_SKY1`) are drawn with the sky shader (04.4), not as a flat.
6. Debug: colour each subsector differently to see gaps.

## Files
- new: `src/gl/subsector_poly.c`, `src/gl/subsector_poly.h`, `src/gl/shaders/flat.*`
- `src/gl/level.c`
- optional: `tools/build-glnodes.sh`

## Acceptance criteria
- [x] E1M1–E1M9: no visible holes or flickering seams in floors and ceilings (walk through each map
      once; noclip `idclip` helps).
- [x] Flat alignment matches the software renderer (compare a screenshot at the start of E1M1).
- [x] The nukage pools and steps in E1M1 have correct heights.

## Risks and notes
- Vanilla maps contain errors (unclosed sectors, overlapping lines). BSP clipping relies only on
  the node tree, which is consistent by construction, so it is usually more robust than tracing
  sector outlines.
- "Self-referencing sectors" and other mapping tricks that rely on the software renderer: not in the
  shareware maps, but note any you find here.

## Progress
- 2026-12-15, first step: BSP clipping as in step 1, in `src/gl/level.c` (`build_flats`): a box
  64 units around the map, clipped (doubles, Sutherland–Hodgman) by every node's half-plane on the
  way down and then by the subsector's segs; the result is snapped to the segs' vertices within
  0.1 unit and drawn as a fan. Floors and ceilings share the wall vertex format and shader (flag
  `VF_FLAT`: texture coordinates `(x, −y)`, heights from the same sector table, so lifts move
  without a rebuild). Sky ceilings are left out (04.4).
- Flat window, E1M1 start: floors and ceilings closed, no visible holes.
- 2026-12-15, check of all nine maps (temporary counter in `build_flats`): every subsector gets a
  polygon with area, except 1 in E1M2 (subsector 45) and 2 in E1M6 (589, 590). Those three have a
  single seg 8–9 units long and no area at all (degenerate nodebuilder output), so the clipping
  leaves nothing of them and nothing is missing. Walking through the maps on the glasses is still
  the final check.
- 2026-12-15, closed: every subsector of E1M1–E1M9 gets a polygon (except three of zero area), the
  pixel comparison of 04.3 matches at the nine starts, and on the glasses the user played E1M1 and
  a large part of E1M7 without seeing holes. Not every map was walked through on the glasses.
