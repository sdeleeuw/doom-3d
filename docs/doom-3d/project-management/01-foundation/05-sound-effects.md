# 01.5 — Sound effects via SDL3

**Status:** open · **Size:** M · **Depends on:** 01.4

## Goal
All sound effects play again, with the original volume and stereo distribution, via SDL3 audio. Music
follows later in [06.1](../06-finishing/01-music.md).

## Background
- `s_sound.c` is platform-independent. It picks channels (`numChannels`, default 8), computes
  volume and **separation** (0–255, left↔right) from the position of the source relative to the
  player (`S_AdjustSoundParams`) and calls the `I_*` sound API: `I_StartSound(id, vol, sep, pitch,
  priority)`, `I_UpdateSoundParams`, `I_StopSound`, `I_SoundIsPlaying`, `I_GetSfxLumpNum`.
- The Linux version (`i_sound.c`) did its own mixing to `/dev/dsp` (OSS) or via the separate `sndserv/`
  process. Both are obsolete.
- Sound lumps `DS*`: header `uint16 format (3)`, `uint16 samplerate (11025)`, `uint32 number of samples`,
  followed by 8-bit **unsigned** PCM. A few effects have a different sample rate; read it from the header.
- Pitch variation (`snd_pitch`) was in the original DOS version but is mostly disabled in this code.

## Approach
1. `src/platform/i_sound_sdl.c`:
   - `SDL_OpenAudioDeviceStream` with 44.1 or 48 kHz stereo float, and a custom mixer callback;
   - on `I_StartSound`: load the lump (cache per sfx), convert to float, resample to the mix rate.
     Linear interpolation is enough; nearest sounds more authentic, so make it configurable;
   - mix channels with `vol` (0–127) and `sep` (0 = left, 255 = right) into a left/right gain,
     like the original (`I_StartSound` in `i_sound.c` shows the old formula);
   - thread-safe hand-off of start/stop/parameters to the audio thread (`SDL_LockAudioStream`
     or a small lock-free queue).
2. Music API (`I_RegisterSong`, `I_PlaySong`, …) as stubs for now.
3. `-nosound`/`-nosfx` keep working.

## Files
- new: `src/platform/i_sound_sdl.c`
- removed from the build: `linuxdoom-1.10/i_sound.c`, `sndserv/`

## Acceptance criteria
- [ ] Weapons, doors, monsters and pickups are audible in E1M1.
- [ ] A sound to the right of the player is heard on the right; far away sounds quieter.
- [ ] No crackling or stuttering, even with many simultaneous sounds (all 8 channels in use).
- [ ] SFX volume in the menu works.

## Risks and notes
- Later, on the glasses, left and right must follow the **head** rather than just the player.
  That can then be done with the same `sep` (see [06.2](../06-finishing/02-controls-and-comfort.md)).
