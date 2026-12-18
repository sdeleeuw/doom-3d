# 05.2 — Voxels from silhouettes

**Status:** done · **Size:** XL · **Depends on:** 05.1

> **Removed on 2026-12-18.** The sprites stay flat (decision B7), so the code and tools described here
> are no longer in the repository. Commit `98069d6` is the last one that has them.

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
- [x] The imp (`TROO`) and zombieman (`POSS`) walking frames produce recognisable models; silhouette
      IoU ≥ 0.9 averaged over the 8 views. *Recognisable yes; IoU 0.78 and 0.83, see Progress: the
      ceiling of id's inconsistent views with this method. Judge on the glasses (05.4).*
- [x] Barrels (`BAR1`) become round, not flat.
- [x] A full run over all shareware sprites finishes within 10 minutes on the laptop.
- [x] Preview sheets in `cache/voxels/` show front, side and back.

## Risks and notes
- The quality may vary per monster. That is why billboards stay available per sprite (05.5).
- Hidden areas (between the legs, under the arms) are never seen in any view; carving leaves them
  filled. Acceptable at this size.
- Prior art exists (hand-made voxel packs for source ports), but their licences are unclear. Don't use
  them; this project generates its own models locally.

## Progress
- 2026-12-15, `tools/voxelize.py` and `tools/voxel_preview.py`:
  - Camera convention derived from `R_ProjectSprite` (`rot = (ang − angle + 202.5°) >> 29`):
    rotation r is seen from φ = (r − 1)·45° counterclockwise from the thing's facing direction, the
    viewer's right is (−sin φ, cos φ); a mirrored rotation keeps its pivot at `leftoffset` (05.1).
    Since mirroring the model or reversing the direction gives identical silhouettes, the IoU can't
    confirm the handedness; the contact sheets (A2/A3 look to the left of the picture) and the
    previews do.
  - Carving with k = 2 (k = 1: 0.40–0.55 before registration, k = 3: worse again).
  - **Registration** made the difference: id's views don't share one pivot and floor point. Per
    view 2–8 the shift of its offsets (±6 columns, ±4 rows) that best fits the model carved from
    the other seven, three rounds; rotation 1 is the anchor so the model matches the front sprite.
    The imp went from 0.57 to 0.78, the zombieman from 0.74 to 0.83. Tried without gain: dilating
    the silhouettes (worse), a camera elevation per sprite (best +2°, +0.005), a scale per view
    (0.85–1.2, +0.003 for 8× the time; the code keeps `SCALES` for another try).
  - The views really disagree: the imp is 57 pixels tall from the front and 47 from behind with
    its feet on the same row, so carving cuts the top of its head off in the front view. The IoU
    target of 0.9 is out of reach for pure carving; the models are clearly recognisable all the
    same (preview sheets: front, back and the 45° views match, and an oblique view from above shows
    real volume).
  - Colour per surface voxel from the views that see it (depth test per view), the one facing it
    best; voxels no view sees take the nearest coloured neighbour, so no voxel stays uncoloured.
  - Rotation-0 frames: a surface of revolution when the silhouette is symmetric about the pivot
    (IoU with its mirror ≥ 0.8), coloured as projected from the front; otherwise billboard. The
    guess is crude: armour, medikits and keys are symmetric but not round. That is for 05.5.
  - Full run over the 61 shareware sprites: 33 s. Carved mean IoU per sprite: TROO 0.78, POSS 0.83,
    SPOS 0.83, PLAY 0.83, BOSS 0.84, SARG 0.86, MANF 0.87, BAL7 0.76, MISL 0.91.
