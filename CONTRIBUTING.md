# Contributing

Build and run instructions are in `README.md`; all development commands are in `AGENTS.md`, which
applies to people as much as to coding agents.

## Never commit game data

The code is GPL, the game data is not. Do not commit, or attach to issues:

- WAD files or lumps taken from them;
- anything derived from them: extracted sprites, textures, sounds and music, generated depth images
  or models, and **screenshots and videos of the game**.

Generated files belong in the ignored directories `wads/`, `cache/`, `build/` and `screenshots/`. For
pictures meant to be published, play with [Freedoom](https://freedoom.github.io)
(`tools/fetch-wads.sh --freedoom`).

## Before you commit

- `nix-shell --run 'make test'` must pass. It plays the built-in demos and compares the end state: the
  game itself has to stay exactly as it was. Head tracking, interpolation and stereo only affect
  drawing, or go through `ticcmd_t` like any other input.
- Change the files in `linuxdoom-1.10/` as little as possible and keep their style. New code goes in
  `src/`.
- Write code, comments, commit messages and documentation in English. Say why in the commit message.
- New third-party code goes in `third_party/` with its licence file, pinned to a version, and gets a
  line in `THIRD_PARTY.md`. The licence must be compatible with GPL 2.
- Say what you tested, and whether it was on real glasses.
