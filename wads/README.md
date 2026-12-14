# Game data

DOOM needs an IWAD (the game data file). None is included in this repository and none may be
committed: `.gitignore` excludes everything here except this README.

Fetch it with:

```sh
tools/fetch-wads.sh              # shareware doom1.wad v1.9 (episode 1)
tools/fetch-wads.sh --freedoom   # also freedoom1.wad and freedoom2.wad
```

| File | Source | Licence |
|---|---|---|
| `doom1.wad` | Debian package `doom-wad-shareware` (non-free) | id Software shareware: free to redistribute **unchanged** only |
| `freedoom1.wad`, `freedoom2.wad` | nixpkgs `freedoom` 0.13.0 | BSD-style, free to use and redistribute |

The script checks `doom1.wad` against the known v1.9 release (4,196,020 bytes, SHA-1
`5b2e249b9c5133ec987b3ea77596381dc0d6bc1d`, see https://doomwiki.org/wiki/DOOM1.WAD).

If you own the full game, you can put your own `doom.wad` or `doom2.wad` here; the script leaves
unknown files alone.

Run the game with `./build/doom3d -iwad wads/doom1.wad`. Without `-iwad`, the engine searches
`$DOOMWADDIR`, or `wads/` if that variable is not set, for the standard file names.
