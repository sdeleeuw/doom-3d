// Renders a MUS lump through the OPL music player to a WAV file (task 06.1), to check music without
// running the game:  build/mus_render wads/doom1.wad D_E1M1 out.wav [seconds]
// Implements the few WAD functions the player needs on a plain file read.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "music/opl_music.h"
#include "w_wad.h"
#include "z_zone.h"

static uint8_t *wad;
static int numlumps_, dir;

static const uint8_t *entry(int i)
{
    return wad + dir + 16 * i;
}

static int le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24;
}

int W_CheckNumForName(char *name)
{
    for (int i = numlumps_ - 1; i >= 0; i--)
        if (!strncasecmp((const char *)entry(i) + 8, name, 8))
            return i;
    return -1;
}

int W_LumpLength(int lump)
{
    return le32(entry(lump) + 4);
}

void *W_CacheLumpNum(int lump, int tag)
{
    (void)tag;
    return wad + le32(entry(lump));
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s WAD LUMP OUT.wav [seconds]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f)
        return 1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    wad = malloc((size_t)size);
    if (!wad || fread(wad, 1, (size_t)size, f) != (size_t)size)
        return 1;
    fclose(f);
    numlumps_ = le32(wad + 4);
    dir = le32(wad + 8);
    int lump = W_CheckNumForName(argv[2]);
    const int rate = 44100;
    int seconds = argc > 4 ? atoi(argv[4]) : 20;
    if (lump < 0 || !OPL_MusicInit(rate) || !OPL_MusicStart(W_CacheLumpNum(lump, 0), 1)) {
        fprintf(stderr, "can't play %s\n", argv[2]);
        return 1;
    }
    OPL_MusicVolume(15);
    int frames = rate * seconds;
    float *buf = calloc((size_t)frames * 2, sizeof *buf);
    int16_t *pcm = malloc((size_t)frames * 4);
    OPL_MusicRender(buf, frames);
    int clipped = 0;
    for (int i = 0; i < frames * 2; i++) {
        float v = buf[i];
        clipped += v > 1.0f || v < -1.0f;
        v = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
        pcm[i] = (int16_t)(v * 32767);
    }
    FILE *out = fopen(argv[3], "wb");
    uint32_t data = (uint32_t)frames * 4, riff = 36 + data, fmt = 16, byterate = rate * 4, srate = rate;
    uint16_t pcmfmt = 1, ch = 2, align = 4, bits = 16;
    fwrite("RIFF", 1, 4, out), fwrite(&riff, 4, 1, out), fwrite("WAVEfmt ", 1, 8, out), fwrite(&fmt, 4, 1, out);
    fwrite(&pcmfmt, 2, 1, out), fwrite(&ch, 2, 1, out), fwrite(&srate, 4, 1, out), fwrite(&byterate, 4, 1, out);
    fwrite(&align, 2, 1, out), fwrite(&bits, 2, 1, out), fwrite("data", 1, 4, out), fwrite(&data, 4, 1, out);
    fwrite(pcm, 4, (size_t)frames, out);
    fclose(out);
    printf("%s: %d s, %d clipped samples\n", argv[3], seconds, clipped);
    return 0;
}
