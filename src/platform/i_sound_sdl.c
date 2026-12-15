// Sound interface (replaces linuxdoom-1.10/i_sound.c and the sndserv process): sound effects are
// mixed in software into an SDL3 audio stream, together with the music (task 06.1, OPL emulation
// in src/music/; -nomusic turns it off).
//
// Options: -nosound / -nosfx (no output; -headless implies it), -pitchshift (random pitch variation
// as in this source release; the DOS v1.9 executable didn't do it), -sndnearest (nearest-neighbour
// resampling for a grittier sound; default is linear).

#include <stdio.h>
#include <string.h>

#include "i_sound.h"
#include "i_system.h"
#include "m_argv.h"
#include "music/opl_music.h"
#include "w_wad.h"
#include "z_zone.h"

// After the DOOM headers, see i_video_sdl.c.
#include <SDL3/SDL.h>

#define MIX_RATE 44100
#define MIX_CHANNELS 16
#define NORM_PITCH 128

// A decoded sound effect: unsigned 8-bit samples as stored in the DS* lumps.
typedef struct {
    const byte *samples;
    int length;
    int rate;
} sound_t;

typedef struct {
    const sound_t *sound;  // NULL = free
    double pos;            // in source samples
    double step;           // source samples per output sample
    float left, right;     // gains
    int handle;
} channel_t;

static SDL_AudioStream *stream;
static channel_t channels[MIX_CHANNELS];
static sound_t sounds[NUMSFX];
static int next_handle = 1;
static boolean pitch_shift, nearest;

// Reads a DMX sound lump: u16 format (3), u16 sample rate, u32 sample count, samples. The samples
// carry 16 bytes of padding at both ends, which DMX didn't play.
static void load_sound(int id)
{
    sfxinfo_t *sfx = &S_sfx[id];
    if (sfx->link) {
        sfx->data = sfx->link->data;
        return;
    }
    // The shareware IWAD lacks the DOOM II sounds; like vanilla, fall back to the pistol.
    char name[9];
    snprintf(name, sizeof name, "ds%s", sfx->name);
    sfx->lumpnum = W_CheckNumForName(name);
    if (sfx->lumpnum < 0)
        sfx->lumpnum = W_GetNumForName("dspistol");
    const byte *lump = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
    int size = W_LumpLength(sfx->lumpnum);
    sound_t *s = &sounds[id];
    if (size >= 8 && (lump[0] | lump[1] << 8) == 3) {
        int length = lump[4] | lump[5] << 8 | lump[6] << 16 | lump[7] << 24;
        if (length > size - 8)
            length = size - 8;
        s->samples = lump + 8;
        s->length = length;
        s->rate = lump[2] | lump[3] << 8;
        if (s->length > 48) {
            s->samples += 16;
            s->length -= 32;
        }
    }
    // s_sound.c only checks that data is set; it never reads it.
    sfx->data = s;
}

static void SDLCALL mix(void *userdata, SDL_AudioStream *as, int additional, int total)
{
    (void)userdata, (void)total;
    float buf[1024 * 2];
    int frames = additional / (int)(2 * sizeof(float));
    while (frames > 0) {
        int n = frames < 1024 ? frames : 1024;
        memset(buf, 0, sizeof(float) * 2 * n);
        for (int c = 0; c < MIX_CHANNELS; c++) {
            channel_t *ch = &channels[c];
            if (!ch->sound)
                continue;
            const sound_t *s = ch->sound;
            for (int i = 0; i < n; i++) {
                int p = (int)ch->pos;
                if (p >= s->length) {
                    ch->sound = NULL;
                    break;
                }
                float v;
                if (nearest || p + 1 >= s->length) {
                    v = s->samples[p];
                } else {
                    float t = (float)(ch->pos - p);
                    v = s->samples[p] + (s->samples[p + 1] - s->samples[p]) * t;
                }
                v = (v - 128.0f) / 128.0f;
                buf[2 * i] += v * ch->left;
                buf[2 * i + 1] += v * ch->right;
                ch->pos += ch->step;
            }
        }
        OPL_MusicRender(buf, n); // task 06.1
        for (int i = 0; i < 2 * n; i++)
            buf[i] = buf[i] > 1.0f ? 1.0f : buf[i] < -1.0f ? -1.0f : buf[i];
        SDL_PutAudioStreamData(as, buf, (int)(sizeof(float) * 2 * n));
        frames -= n;
    }
}

void I_InitSound(void)
{
    pitch_shift = M_CheckParm("-pitchshift") != 0;
    nearest = M_CheckParm("-sndnearest") != 0;
    for (int i = 1; i < NUMSFX; i++)
        load_sound(i);

    if (M_CheckParm("-nosound") || M_CheckParm("-nosfx") || M_CheckParm("-headless"))
        return;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        fprintf(stderr, "I_InitSound: no audio (%s)\n", SDL_GetError());
        return;
    }
    SDL_AudioSpec spec = {.format = SDL_AUDIO_F32, .channels = 2, .freq = MIX_RATE};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, mix, NULL);
    if (!stream) {
        fprintf(stderr, "I_InitSound: cannot open audio device (%s)\n", SDL_GetError());
        return;
    }
    if (!M_CheckParm("-nomusic") && !OPL_MusicInit(MIX_RATE))
        fprintf(stderr, "I_InitSound: no GENMIDI lump, no music\n");
    SDL_ResumeAudioStreamDevice(stream);
}

void I_ShutdownSound(void)
{
    if (stream)
        SDL_DestroyAudioStream(stream);
    stream = NULL;
}

void I_UpdateSound(void) {}
void I_SubmitSound(void) {}
void I_SetChannels(void) {}

int I_GetSfxLumpNum(sfxinfo_t *sfx)
{
    char namebuf[9];
    snprintf(namebuf, sizeof namebuf, "ds%s", sfx->name);
    return W_GetNumForName(namebuf);
}

// vol 0..15: this source passes the menu volume unscaled (the "*8" to DMX's 0..127 is commented
// out in d_main.c). sep 0..255 with 128 in the middle, low values to the left; same curve as the
// original Linux mixer: a channel fades out quadratically toward the other side.
static void set_params(channel_t *ch, int vol, int sep, int pitch)
{
    float v = vol > 15 ? 1.0f : vol / 15.0f;
    sep += 1;
    ch->left = v * (1.0f - (float)(sep * sep) / 65536.0f);
    sep = 257 - sep;
    ch->right = v * (1.0f - (float)(sep * sep) / 65536.0f);
    if (!pitch_shift)
        pitch = NORM_PITCH;
    ch->step = (double)ch->sound->rate / MIX_RATE * SDL_pow(2.0, (pitch - NORM_PITCH) / 64.0);
}

static channel_t *find_channel(int handle)
{
    for (int c = 0; c < MIX_CHANNELS; c++)
        if (channels[c].sound && channels[c].handle == handle)
            return &channels[c];
    return NULL;
}

int I_StartSound(int id, int vol, int sep, int pitch, int priority)
{
    (void)priority;  // s_sound.c already picked which sound to drop
    const sfxinfo_t *sfx = &S_sfx[id];
    const sound_t *s = sfx->data;
    int handle = next_handle++;
    if (!stream || !s || !s->length)
        return handle;

    SDL_LockAudioStream(stream);
    // A free slot, or else the one that has played longest.
    channel_t *ch = &channels[0];
    for (int c = 0; c < MIX_CHANNELS; c++) {
        if (!channels[c].sound) {
            ch = &channels[c];
            break;
        }
        if (channels[c].handle < ch->handle)
            ch = &channels[c];
    }
    ch->sound = s;
    ch->pos = 0;
    ch->handle = handle;
    set_params(ch, vol, sep, pitch);
    SDL_UnlockAudioStream(stream);
    return handle;
}

void I_StopSound(int handle)
{
    if (!stream)
        return;
    SDL_LockAudioStream(stream);
    channel_t *ch = find_channel(handle);
    if (ch)
        ch->sound = NULL;
    SDL_UnlockAudioStream(stream);
}

int I_SoundIsPlaying(int handle)
{
    if (!stream)
        return 0;
    SDL_LockAudioStream(stream);
    int playing = find_channel(handle) != NULL;
    SDL_UnlockAudioStream(stream);
    return playing;
}

void I_UpdateSoundParams(int handle, int vol, int sep, int pitch)
{
    if (!stream)
        return;
    SDL_LockAudioStream(stream);
    channel_t *ch = find_channel(handle);
    if (ch)
        set_params(ch, vol, sep, pitch);
    SDL_UnlockAudioStream(stream);
}

// Music (task 06.1): one song at a time, on the emulated OPL3 (src/music/opl_music.c), mixed in
// with the sound effects.
static void *song_data;

void I_InitMusic(void) {}

void I_ShutdownMusic(void)
{
    I_StopSong(1);
}

void I_SetMusicVolume(int volume)
{
    if (!stream)
        return;
    SDL_LockAudioStream(stream);
    OPL_MusicVolume(volume);
    SDL_UnlockAudioStream(stream);
}

static void pause_song(boolean paused)
{
    if (!stream)
        return;
    SDL_LockAudioStream(stream);
    OPL_MusicPause(paused);
    SDL_UnlockAudioStream(stream);
}

void I_PauseSong(int handle)
{
    (void)handle;
    pause_song(true);
}

void I_ResumeSong(int handle)
{
    (void)handle;
    pause_song(false);
}

int I_RegisterSong(void *data)
{
    song_data = data;
    return 1;
}

void I_PlaySong(int handle, int looping)
{
    (void)handle;
    if (!stream || !song_data)
        return;
    SDL_LockAudioStream(stream);
    OPL_MusicStart(song_data, looping != 0);
    SDL_UnlockAudioStream(stream);
}

void I_StopSong(int handle)
{
    (void)handle;
    if (!stream)
        return;
    SDL_LockAudioStream(stream);
    OPL_MusicStop();
    SDL_UnlockAudioStream(stream);
}

void I_UnRegisterSong(int handle)
{
    I_StopSong(handle); // the lump may be freed after this
    song_data = NULL;
}
