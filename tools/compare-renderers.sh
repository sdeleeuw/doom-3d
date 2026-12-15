#!/usr/bin/env bash
# Screenshot the start of each shareware map with the software and the GPU renderer in a flat
# window and compare them pixel by pixel (task 04.3). Monsters are left out, so both runs see the
# same scene. Writes sw-MAP.png, gl-MAP.png and diff-MAP.png to the output directory.
#
#   tools/compare-renderers.sh [outdir] [maps...]     default: /tmp/doom3d-compare, E1M1..E1M9
#
# Opens a window for each shot (never the glasses: always -flat). Build first: make all compare.
# The window shows DOOM's 320x200 enlarged; the comparison takes one pixel per 320x200 pixel (-g).
# The shots are taken at game tic 105 (3 s), the same game state in both runs.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-/tmp/doom3d-compare}
shift || true
maps=("$@")
[ ${#maps[@]} -gt 0 ] || maps=(1 2 3 4 5 6 7 8 9)
bin=$root/build/doom3d
cmp=$root/build/compare
mkdir -p "$out"
cfg=$(mktemp)
trap 'rm -f "$cfg"' EXIT
# Full view width: the GPU renderer always uses it, so the software renderer must too.
echo 'screenblocks 10' > "$cfg"

shot() { # renderer map file
    DOOM3D_SCREENSHOT=$3 DOOM3D_SCREENSHOT_TIC=105 \
        "$bin" -iwad "$root/wads/doom1.wad" -config "$cfg" -flat -noimu -nocrosshair \
        -nomonsters -skill 3 -warp 1 "$2" "-$1" > "$out/log-$1-$2.txt" 2>&1 || true
    [ -s "$3" ] || { echo "no screenshot for $1 E1M$2, see $out/log-$1-$2.txt"; exit 1; }
}

for m in "${maps[@]}"; do
    shot software "$m" "$out/sw-e1m$m.png"
    shot gpu "$m" "$out/gl-e1m$m.png"
    printf 'E1M%s  ' "$m"
    "$cmp" -g 320x200 "$out/sw-e1m$m.png" "$out/gl-e1m$m.png" "$out/diff-e1m$m.png"
done
