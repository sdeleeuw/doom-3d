#ifndef D3_MUSIC_OPL_MUSIC_H
#define D3_MUSIC_OPL_MUSIC_H

// Music (task 06.1): DOOM's MUS songs played on an emulated OPL3 (Nuked-OPL3) with the game's
// GENMIDI instrument bank, as the DOS version's AdLib / Sound Blaster music.
//
// The game thread calls the functions below with the audio stream locked; the audio thread calls
// OPL_MusicRender from the mixer, also under that lock.

#include "doomtype.h"

// Reads GENMIDI and sets up the chip for output at `rate` Hz. False if the WAD has no GENMIDI.
boolean OPL_MusicInit(int rate);

// `data`: a MUS lump, which must stay valid until OPL_MusicStop. False if it is not MUS.
boolean OPL_MusicStart(const void *data, boolean looping);
void OPL_MusicStop(void);
void OPL_MusicPause(boolean paused);

// 0 (silent) .. 15, as snd_MusicVolume.
void OPL_MusicVolume(int volume);

// Adds `frames` stereo frames of music to `buf` (interleaved floats, full scale 1.0).
void OPL_MusicRender(float *buf, int frames);

#endif
