# 06.1 — Music

**Status:** open · **Size:** M · **Depends on:** 01.5 (can run in parallel from M1)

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
- [ ] Title music and E1M1 ("At Doom's Gate") play recognizably, in tempo, looping.
- [ ] Music volume in the menu works; pause stops the music.
- [ ] No audio dropouts with music and 8 sound effects together.

## Risks and notes
- Faithful DMX behaviour (voice stealing, the OPL2 "double voice" instruments) takes time to get
  right; start simple and compare with Chocolate Doom by ear.
