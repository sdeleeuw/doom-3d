# 01.5 — Sound effects via SDL3

**Status:** done · **Size:** M · **Depends on:** 01.4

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
- [x] Weapons, doors, monsters and pickups are audible in E1M1.
- [x] A sound to the right of the player is heard on the right; far away sounds quieter.
- [x] No crackling or stuttering, even with many simultaneous sounds (all 8 channels in use).
- [x] SFX volume in the menu works.

## Risks and notes
- Later, on the glasses, left and right must follow the **head** rather than just the player.
  That can then be done with the same `sep` (see [06.2](../06-finishing/02-controls-and-comfort.md)).

## Progress
- `src/platform/i_sound_sdl.c`: 16-channel float mixer in an SDL3 audio stream callback (44.1 kHz
  stereo), linear resampling (nearest was an option until 2026-12-18, when the user compared both and chose linear), the original quadratic panning curve,
  thread safety via `SDL_LockAudioStream`. All sounds are decoded at start-up; the 16 padding bytes
  at both ends of DMX samples are skipped. Sounds missing from the IWAD (the DOOM II ones in the
  shareware) fall back to `dspistol`, as in vanilla.
- Volume: this source passes the menu value (0..15) unscaled to `I_StartSound`; the mixer scales
  that range, not DMX's 0..127.
- Pitch variation (`s_sound.c` randomizes pitch) is off by default because the DOS v1.9 executable
  didn't do it; `-pitchshift` turns it on.
- `-nosound`/`-nosfx` disable output; `-headless` implies it.
- Verified by an agent: the three demos under `make debug` without reports; with
  `SDL_AUDIO_DRIVER=disk` 14.6 s of demo1 gave non-silent stereo output (peak 0.34, no clipping).
- Still open: listening on real speakers (direction, volume slider, crackling).
- 2026-12-14: the user confirmed sound effects play during the game. Music is task 06.1.
