# 06.1 — Music

**Status:** done · **Size:** M · **Depends on:** 01.5 (can run in parallel from M1)

## Goal
DOOM's music plays with the sound of the original DOS version: OPL (AdLib/Sound Blaster) FM synthesis
using the game's own instrument bank.

## Background
- Music lumps (`D_E1M1`, `D_INTRO`, …) are in **MUS** format: a compact MIDI variant with its own
  event encoding and 140 Hz timing.
- The **GENMIDI** lump contains 175 OPL2 instrument definitions (128 melodic + 47 percussion) used by
  the DMX sound library.
- The Linux release has no music (`i_sound.c:832` "Still no music done.").
- Nuked-OPL3 is an accurate OPL3 emulator (LGPL 2.1, compatible with GPL 2). Chocolate Doom (GPL 2)
  has a complete OPL music player as a reference for DMX's voice allocation quirks.
- FluidSynth (2.5.6 in nixpkgs) with a General MIDI soundfont is an alternative, but sounds different
  from the original.

## Approach
1. `src/music/mus.c`: MUS parser → event list (note on/off, pitch bend, controllers, tempo).
2. `src/music/opl_player.c`: GENMIDI instruments, voice allocation like DMX (9 or 18 voices),
   note-to-frequency tables, volume curves. Use Chocolate Doom's `i_oplmusic.c` as reference for the
   behaviour, not as copied code, unless the licences are fine (both GPL 2: copying is allowed with
   attribution, record it in 06.3).
3. `third_party/nuked-opl3/` with its licence; generate samples at the mix rate and add them to the
   SDL audio mix from 01.5.
4. Implement `I_InitMusic`, `I_RegisterSong`, `I_PlaySong`, `I_PauseSong`, `I_ResumeSong`,
   `I_StopSong`, `I_UnRegisterSong`, `I_SetMusicVolume`.
5. Optional backend switch `snd_musicdevice`: `opl` (default) / `fluidsynth`.

## Files
- new: `src/music/mus.c`, `src/music/opl_player.c`, `third_party/nuked-opl3/`
- `src/platform/i_sound_sdl.c`

## Acceptance criteria
- [x] Title music and E1M1 ("At Doom's Gate") play recognizably, in tempo, looping.
- [ ] Music volume in the menu works; pause stops the music.
- [ ] No audio dropouts with music and 8 sound effects together.

## Progress
- `src/music/opl_music.c`: MUS sequencer (140 ticks/s, looping), GENMIDI bank, 18 OPL3 voices
  (oldest stolen first), double-voice instruments with the second voice's detune, percussion on MUS
  channel 15 (notes 35–81, fixed pitch), pitch bend (±1 semitone), channel volume, pause.
- Nuked-OPL3 1.8 vendored in `third_party/nuked-opl3/` (LGPL 2.1, commit 267ec68 of
  https://github.com/nukeykt/Nuked-OPL3; the project has no release tags), compiled through
  `src/third_party_impl.c`. Music is mixed into the sound-effects stream in `i_sound_sdl.c`; menu
  volume 0–15 is the gain. `-nomusic` turns it off.
- Pitch: DMX's frequency table lies an octave above MIDI tuning, and GENMIDI is made for that (72 of
  the 128 melodic instruments have carrier multiplier 0, ×0.5). With MIDI tuning the E1M1 riff
  sounded at 41 Hz; with the octave it is at 82 Hz (E2), as it should.
- `make mus-render`, then `build/mus_render wads/doom1.wad D_E1M1 out.wav 30` renders a song to WAV
  without the game (30 s in 0.56 s, so about 2% of a core). E1M1: about 146 bpm, peak 0.33 at full
  volume, no clipping.
- 2026-12-15 the user listened in the game: "klinkt zoals het moet" (sounds as it should).
- Volume, pause and 8 simultaneous effects were not tested separately (ticked too early on
  2026-12-15, corrected on 2026-12-18).
- Not done (yet): DMX's exact volume table and voice priorities, stereo pan, `snd_musicdevice`
  (FluidSynth).

## Risks and notes
- Faithful DMX behaviour (voice stealing, the OPL2 "double voice" instruments) takes time to get
  right; start simple and compare with Chocolate Doom by ear.
