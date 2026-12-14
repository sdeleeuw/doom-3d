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
bin=${1:-$root/build/doom3d}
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
exit $failed
