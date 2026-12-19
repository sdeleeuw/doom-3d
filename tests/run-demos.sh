#!/usr/bin/env bash
# Demo regression test: play the IWAD demos as fast as possible without a window, dump the final
# game state (-statdump) and compare it with tests/expected/. DOOM is deterministic, so any
# difference means game behaviour changed. See tests/README.md.
#
#   tests/run-demos.sh [binary]            compare (default binary: build/doom-3d)
#   tests/run-demos.sh --update [binary]   rewrite tests/expected/ from this binary
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
update=false
if [ "${1:-}" = "--update" ]; then update=true; shift; fi
bin=$(realpath "${1:-$root/build/doom-3d}")
iwad=$root/doom1.wad
expected=$root/tests/expected

if [ ! -f "$iwad" ]; then
    echo "SKIP: $iwad missing, see \"Game data\" in README.md" >&2
    exit 1
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$expected"

failed=0
for demo in demo1 demo2 demo3; do
    out=$tmp/$demo.txt
    # -timedemo ends through I_Error ("timed N gametics"), so the exit status is not meaningful.
    "$bin" -iwad "$iwad" -headless -config "$tmp/test.cfg" -timedemo "$demo" -statdump "$out" \
        > "$tmp/$demo.log" 2>&1 || true
    if [ ! -s "$out" ]; then
        echo "FAIL $demo: no state dump; last output:"
        tail -n 5 "$tmp/$demo.log"
        failed=1
        continue
    fi
    if $update; then
        cp "$out" "$expected/$demo.txt"
        echo "UPDATED $demo"
    elif diff -u "$expected/$demo.txt" "$out" > "$tmp/$demo.diff"; then
        echo "PASS $demo"
    else
        echo "FAIL $demo: game state differs from tests/expected/$demo.txt"
        cat "$tmp/$demo.diff"
        failed=1
    fi
done

# Interpolation between tics writes interpolated positions only while rendering and puts
# the real ones back: demo3 rendered at a fixed fraction of 0.5 has to end in the same state.
if ! $update; then
    DOOM3D_INTERP_FRAC=0.5 \
        "$bin" -iwad "$iwad" -headless -config "$tmp/test.cfg" -timedemo demo3 \
        -statdump "$tmp/interp.txt" > "$tmp/interp.log" 2>&1 || true
    if diff -u "$expected/demo3.txt" "$tmp/interp.txt" > "$tmp/interp.diff"; then
        echo "PASS demo3 (interpolated)"
    else
        echo "FAIL demo3 (interpolated): interpolation changed the game state"
        head -n 20 "$tmp/interp.diff"
        failed=1
    fi
fi

# What you actually play: the GPU renderer, per eye, with interpolation. SDL's offscreen driver gives
# it a GL context without a window, and without seeing the glasses. Needs a working EGL driver.
if ! $update; then
    SDL_VIDEO_DRIVER=offscreen DOOM3D_INTERP_FRAC=0.5 \
        "$bin" -iwad "$iwad" -gpu -sbs -display 0 -noimu -nosound -config "$tmp/test.cfg" \
        -timedemo demo3 -statdump "$tmp/gpu.txt" > "$tmp/gpu.log" 2>&1 || true
    if grep -q "Video initialisation failed" "$tmp/gpu.log"; then
        echo "SKIP demo3 (GPU renderer, stereo): no OpenGL ES 3 without a window here"
    elif diff -u "$expected/demo3.txt" "$tmp/gpu.txt" > "$tmp/gpu.diff" 2>&1; then
        echo "PASS demo3 (GPU renderer, stereo)"
    else
        echo "FAIL demo3 (GPU renderer, stereo): rendering changed the game state, or it crashed"
        head -n 20 "$tmp/gpu.diff"
        tail -n 3 "$tmp/gpu.log"
        failed=1
    fi
fi

# Head tracking must reach the game only through the ticcmd: record a short demo while a
# simulated head turns steadily, then play it back without one. Both runs must end in the same state.
# Runs in real time (about 4 s); no expected file, since the recording depends on wall-clock timing.
(
    cd "$tmp"
    DOOM3D_FAKE_HEAD_YAW=40 DOOM3D_SCREENSHOT="$tmp/head.png" DOOM3D_SCREENSHOT_FRAME=150 \
        "$bin" -iwad "$iwad" -headless -nosound -config "$tmp/test.cfg" -warp 1 1 -record head \
        -statdump head-rec.txt > head-rec.log 2>&1 || true
    "$bin" -iwad "$iwad" -headless -config "$tmp/test.cfg" -timedemo head -statdump head-play.txt \
        > head-play.log 2>&1 || true
)
if [ ! -s "$tmp/head-rec.txt" ] || [ ! -s "$tmp/head-play.txt" ]; then
    echo "FAIL headtrack: no state dump"
    tail -n 3 "$tmp/head-rec.log" "$tmp/head-play.log"
    failed=1
elif grep -qx 'player0.angle 1073741824' "$tmp/head-rec.txt"; then
    echo "FAIL headtrack: the simulated head did not turn the player"
    failed=1
elif diff -u "$tmp/head-rec.txt" "$tmp/head-play.txt"; then
    echo "PASS headtrack"
else
    echo "FAIL headtrack: playback differs from the recording"
    failed=1
fi

# Saving and loading. A demo can save too, so a made-up one walks a little in E1M1, stands still and
# saves in slot 5. Loading that has to bring back the same player, and a save that doesn't belong to
# the map must be refused without a crash.
(
    cd "$tmp"
    {
        printf '\156\2\1\1\0\0\0\1\0\1\0\0\0' # version, skill, E1M1, no monsters, one player
        for _ in $(seq 20); do printf '\31\0\0\0'; done   # forward
        for _ in $(seq 10); do printf '\0\0\1\0'; done    # turning
        for _ in $(seq 60); do printf '\0\0\0\0'; done
        printf '\0\0\0\226'                              # save in slot 5
        for _ in $(seq 5); do printf '\0\0\0\0'; done
        printf '\200'
    } > save.lmp
    "$bin" -iwad "$iwad" -headless -config "$tmp/test.cfg" -timedemo save -statdump save.txt > save.log 2>&1 || true
    DOOM3D_SCREENSHOT=load.png DOOM3D_SCREENSHOT_TIC=3 \
        "$bin" -iwad "$iwad" -headless -nosound -config "$tmp/test.cfg" -nomonsters -loadgame 5 -statdump load.txt > load.log 2>&1 || true
    printf 'x' | dd of=doomsav5.dsg bs=1 seek=29 conv=notrunc 2> /dev/null # in the map's number
    if DOOM3D_SCREENSHOT=refused.png DOOM3D_SCREENSHOT_TIC=3 \
        "$bin" -iwad "$iwad" -headless -nosound -config "$tmp/test.cfg" -loadgame 5 > refused.log 2>&1; then
        touch refused.ok
    fi
)
state() { grep -E '^(episode|map|skill|total|player|mobjs)' "$1"; }
if [ ! -s "$tmp/save.txt" ] || [ ! -s "$tmp/load.txt" ]; then
    echo "FAIL savegame: no state dump"
    tail -n 3 "$tmp/save.log" "$tmp/load.log"
    failed=1
elif ! diff -u <(state "$tmp/save.txt") <(state "$tmp/load.txt"); then
    echo "FAIL savegame: loading gives another state than was saved"
    failed=1
elif [ ! -e "$tmp/refused.ok" ] || [ ! -s "$tmp/refused.png" ]; then
    echo "FAIL savegame: a save from another map crashed the game"
    tail -n 3 "$tmp/refused.log"
    failed=1
else
    echo "PASS savegame"
fi
exit $failed
