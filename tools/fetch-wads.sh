#!/usr/bin/env bash
# Fetch game data into wads/ and verify it. Never commit the result.
#
#   tools/fetch-wads.sh             shareware DOOM1.WAD v1.9 from Debian's doom-wad-shareware
#   tools/fetch-wads.sh --freedoom  also Freedoom 1/2 (BSD licence) from nixpkgs
#
# Running it again is safe: a WAD that is already present and verified is left alone, and files
# it doesn't know are never touched.
set -euo pipefail

DEB_URL="http://deb.debian.org/debian/pool/non-free/d/doom-wad-shareware/doom-wad-shareware_1.9.fixed-5_all.deb"
DEB_MEMBER="./usr/share/games/doom/doom1.wad"
# DOOM1.WAD v1.9, see https://doomwiki.org/wiki/DOOM1.WAD
WAD_SIZE=4196020
WAD_SHA1=5b2e249b9c5133ec987b3ea77596381dc0d6bc1d

root=$(cd "$(dirname "$0")/.." && pwd)
dest="$root/wads"
want_freedoom=false
for arg in "$@"; do
    case "$arg" in
        --freedoom) want_freedoom=true ;;
        -h|--help) sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

verified() {  # file size sha1
    [ -f "$1" ] && [ "$(stat -c %s "$1")" = "$2" ] &&
        [ "$(sha1sum "$1" | cut -d' ' -f1)" = "$3" ]
}

mkdir -p "$dest"

if verified "$dest/doom1.wad" "$WAD_SIZE" "$WAD_SHA1"; then
    echo "wads/doom1.wad: present and verified"
else
    # The download is untrusted until verified: unpack it in its own empty directory.
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    echo "Downloading $DEB_URL"
    curl -sSfL -o "$tmp/pkg.deb" "$DEB_URL"
    mkdir "$tmp/deb" "$tmp/data"
    (cd "$tmp/deb" && ar x ../pkg.deb)
    data=$(find "$tmp/deb" -maxdepth 1 -name 'data.tar.*' | head -n1)
    [ -n "$data" ] || { echo "no data.tar.* in the package" >&2; exit 1; }
    tar -xf "$data" -C "$tmp/data" "$DEB_MEMBER"
    wad="$tmp/data/$DEB_MEMBER"
    if ! verified "$wad" "$WAD_SIZE" "$WAD_SHA1"; then
        echo "checksum mismatch: the downloaded doom1.wad is not v1.9, refusing to install it" >&2
        exit 1
    fi
    install -m 0644 "$wad" "$dest/doom1.wad"
    echo "wads/doom1.wad: installed and verified (SHA-1 $WAD_SHA1)"
fi

if $want_freedoom; then
    out=$(nix build --no-link --print-out-paths nixpkgs#freedoom)
    for f in freedoom1.wad freedoom2.wad; do
        install -m 0644 "$out/share/games/doom/$f" "$dest/$f"
        echo "wads/$f: installed from $out"
    done
fi
