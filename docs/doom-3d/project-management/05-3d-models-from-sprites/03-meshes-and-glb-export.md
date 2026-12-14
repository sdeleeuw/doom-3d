# 05.3 — Meshes and GLB export

**Status:** open · **Size:** M · **Depends on:** 05.2

## Goal
Convert voxel models into compact triangle meshes and store them as GLB files the engine can load
quickly and standard viewers can open.

## Background
- A naive voxel mesh (two triangles per visible face) is large. **Greedy meshing** merges coplanar
  faces with the same colour into larger rectangles.
- GLB = binary glTF 2.0: a JSON header and one binary buffer. cgltf v1.15 (MIT, single header,
  https://github.com/jkuhlmann/cgltf) loads GLB and worked well in the earlier prototype.
- The engine needs per-vertex **palette indices**, not RGB, to keep COLORMAP lighting.

## Approach
1. `tools/mesh_voxels.py`: greedy meshing per axis direction and palette index; output positions,
   normals and the palette index per vertex.
2. Write GLB directly with numpy and `struct` (no extra dependency):
   - `POSITION`, `NORMAL`, `COLOR_0` (RGB from PLAYPAL, for standard viewers) and a custom attribute
     `_PALINDEX` (unsigned byte);
   - one mesh per frame: `cache/models/<NAME>/<F>.glb`;
   - extras in the JSON: pivot, map-unit scale, source sprite name, IoU.
3. Coordinates in map units with the pivot at the origin, z up converted to glTF's Y up, so the engine
   only needs the same DOOM → GL transform as the level (04.8).
4. Validation: load each file once with a small C test using cgltf (`tools/glb_check.c`), and
   preview with any glTF viewer.

## Files
- new: `tools/mesh_voxels.py`, `tools/glb_check.c`

## Acceptance criteria
- [ ] All voxel models are exported; the imp's walking frame stays under ~20k triangles.
- [ ] The GLB files open in a standard glTF viewer with correct colours.
- [ ] `tools/glb_check` reads all files without errors and finds `_PALINDEX`.

## Risks and notes
- Greedy meshing creates T-junctions, which can show tiny cracks. Usually invisible at this size; if
  not, mesh without merging across colour boundaries in the visible direction.
