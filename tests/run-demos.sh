#!/usr/bin/env bash
# Demo regression test: play the IWAD demos as fast as possible without a window, dump the final
# game state (-statdump) and compare it with tests/expected/. DOOM is deterministic, so any
# difference means game behaviour changed. See tests/README.md.
#
#   tests/run-demos.sh [binary]            compare (default binary: build/doom3d)
#   tests/run-demos.sh --update [binary]   rewrite tests/expected/ from this binary
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
update=false
if [ "${1:-}" = "--update" ]; then update=true; shift; fi
bin=$(realpath "${1:-$root/build/doom3d}")
iwad=$root/wads/doom1.wad
expected=$root/tests/expected

if [ ! -f "$iwad" ]; then
    echo "SKIP: $iwad missing, run tools/fetch-wads.sh" >&2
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

# Rendering per eye (task 03.1) must not change the game: demo1 rendered in stereo has to end in the
# same state. -timedemo renders every tic, so both eyes are drawn thousands of times.
if ! $update; then
    "$bin" -iwad "$iwad" -headless -sbs -eyesep 16 -config "$tmp/test.cfg" -timedemo demo1 \
        -statdump "$tmp/stereo.txt" > "$tmp/stereo.log" 2>&1 || true
    if diff -u "$expected/demo1.txt" "$tmp/stereo.txt" > "$tmp/stereo.diff"; then
        echo "PASS demo1 (stereo)"
    else
        echo "FAIL demo1 (stereo): rendering per eye changed the game state"
        head -n 20 "$tmp/stereo.diff"
        failed=1
    fi
fi

# Head motion in the stereo renderer (task 03.3) is render-only as well: demo2 with a simulated head
# looking 30 degrees up and rolled 12 degrees (y-shearing, the sky above its texture, overscan).
if ! $update; then
    DOOM3D_FAKE_HEAD_PITCH=30 DOOM3D_FAKE_HEAD_ROLL=12 \
        "$bin" -iwad "$iwad" -headless -sbs -config "$tmp/test.cfg" -timedemo demo2 \
        -statdump "$tmp/head-stereo.txt" > "$tmp/head-stereo.log" 2>&1 || true
    if diff -u "$expected/demo2.txt" "$tmp/head-stereo.txt" > "$tmp/head-stereo.diff"; then
        echo "PASS demo2 (stereo, head pitch and roll)"
    else
        echo "FAIL demo2 (stereo, head pitch and roll): head motion changed the game state"
        head -n 20 "$tmp/head-stereo.diff"
        failed=1
    fi
fi

# Interpolation between tics (task 03.4) writes interpolated positions only while rendering and puts
# the real ones back: demo3 rendered at a fixed fraction of 0.5 (in stereo) has to end in the same state.
if ! $update; then
    DOOM3D_INTERP_FRAC=0.5 \
        "$bin" -iwad "$iwad" -headless -sbs -config "$tmp/test.cfg" -timedemo demo3 \
        -statdump "$tmp/interp.txt" > "$tmp/interp.log" 2>&1 || true
    if diff -u "$expected/demo3.txt" "$tmp/interp.txt" > "$tmp/interp.diff"; then
        echo "PASS demo3 (interpolated)"
    else
        echo "FAIL demo3 (interpolated): interpolation changed the game state"
        head -n 20 "$tmp/interp.diff"
        failed=1
    fi
fi

# Head tracking must reach the game only through the ticcmd (task 02.3): record a short demo while a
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
exit $failed
