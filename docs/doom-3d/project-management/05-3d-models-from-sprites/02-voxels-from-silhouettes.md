# 05.2 — Voxels from silhouettes

**Status:** open · **Size:** XL · **Depends on:** 05.1

## Goal
Automatically generate a coloured voxel model for each sprite frame from its 8 rotations
(decision B7), good enough that monsters on the glasses have real depth. Sprites with only rotation 0
get a sensible fallback.

## Background
- Each walking or attack frame of a monster exists in 8 views, 45° apart. The views are close to
  orthographic: id photographed clay and latex models and digitized them.
- `leftoffset` puts the pivot (the thing's centre) at a known column; `topoffset` gives the height
  above the floor. So all 8 views can be aligned in a common 3D frame.
- The views are not perfectly consistent (hand-retouched, models moved between photos). Pure
  intersection carving would remove too much.
- Items, decorations and many death frames only have rotation 0 (one image for all angles).

## Approach
1. **Grid**: one voxel per sprite pixel (≈ 1 map unit). Size: max width × max width × max height
   over the 8 views, centred on the pivot.
2. **Space carving** (visual hull): for each view angle θ = (rotation − 1) × 45°, project voxels
   orthographically onto the image plane (respecting the mirror flag and the offsets). A voxel is
   removed when it is transparent in **at least k views** (start with k = 2), not just one. That
   tolerates inconsistent silhouettes. Optionally dilate silhouettes by 1 pixel.
3. **Colour**: for each surface voxel, find the views where it is visible (ray-march the occupancy
   grid toward the camera of that view) and take the palette index from the view whose direction is
   closest to the voxel's normal. Keep **palette indices**, so the shader can still use COLORMAP
   lighting (B6).
4. **Rotation-0 sprites**:
   - round objects (barrels, columns, lamps): a surface of revolution around the vertical axis, from
     the silhouette;
   - flat or irregular objects (most items, corpses): an extruded slab a few voxels thick, or keep the
     billboard;
   - the choice per sprite is a parameter (05.5) with an automatic guess (symmetry of the silhouette).
5. Write the result as `cache/voxels/<NAME>/<F>.npz` (indices + occupancy) plus metadata (pivot,
   scale).
6. Self-check: render the voxel model orthographically from the 8 angles and compute the silhouette
   IoU against the original sprites. Store it in the metadata (used in 05.5).

## Files
- new: `tools/voxelize.py`, `tools/voxel_preview.py`

## Acceptance criteria
- [ ] The imp (`TROO`) and zombieman (`POSS`) walking frames produce recognisable models; silhouette
      IoU ≥ 0.9 averaged over the 8 views.
- [ ] Barrels (`BAR1`) become round, not flat.
- [ ] A full run over all shareware sprites finishes within 10 minutes on the laptop.
- [ ] Preview sheets in `cache/voxels/` show front, side and back.

## Risks and notes
- The quality may vary per monster. That is why billboards stay available per sprite (05.5).
- Hidden areas (between the legs, under the arms) are never seen in any view; carving leaves them
  filled. Acceptable at this size.
- Prior art exists (hand-made voxel packs for source ports), but their licences are unclear. Don't use
  them; this project generates its own models locally.
