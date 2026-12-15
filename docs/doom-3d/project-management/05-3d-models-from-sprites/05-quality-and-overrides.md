# 05.5 — Quality and overrides

**Status:** dropped (2026-12-15: sprites stay flat, see 05.4 Outcome) · **Size:** M · **Depends on:** 05.4

## Goal
Make the model quality measurable and controllable per sprite and frame, so bad models can be fixed
or switched back to billboards without touching code.

## Background
- 05.2 stores a silhouette IoU per model.
- Generated assets come from the WAD and must never be committed (decision B2). **Parameters** that
  steer the generator (numbers, flags) are our own work and may be committed.

## Approach
1. `tools/model_report.py`: an HTML/PNG overview in `cache/report/`: per sprite and frame the original
   rotations next to the rendered model, the IoU, the voxel and triangle count, and a warning below a
   threshold.
2. Parameter file `assets/model_params.json` (in git): per sprite or frame, for example
   `{"TROO": {"carve_k": 2, "dilate": 1}, "BAR1": {"mode": "lathe"}, "TROO:I-M": {"mode": "billboard"}}`.
   Modes: `carve`, `lathe`, `slab`, `billboard`.
3. `make models` runs the whole pipeline (extract → voxelize → mesh → report) with these parameters
   and only rebuilds what changed.
4. Hand-edited voxel files (if anyone makes them) go in `overrides/` locally, which is gitignored for
   the same licence reason. The engine prefers them over generated ones.
5. Record findings per monster in this file: which parameters worked and what didn't.

## Files
- new: `tools/model_report.py`, `assets/model_params.json`, Makefile target `models`

## Acceptance criteria
- [ ] The report shows all shareware sprites with IoU and preview.
- [ ] Changing a parameter and running `make models` changes only the affected models.
- [ ] Switching a sprite to `billboard` in the parameters makes the engine draw it as a billboard.

## Risks and notes
- Keep the parameter file free of image data; it must not become a way to put derived art into git.
