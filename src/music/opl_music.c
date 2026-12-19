// Music on an emulated OPL3; see opl_music.h.
//
// Written from the formats' descriptions (MUS, GENMIDI, the OPL register map), with Chocolate
// Doom's i_oplmusic.c as a reference for how DMX behaves, not as copied code. Simplifications, to
// be refined by ear: frequencies are computed exactly rather than taken from DMX's table (which
// lies an octave above MIDI tuning, see set_frequency), the volume curve is approximated, voices
// are stolen oldest first, and the music is mono (both speakers).
//
// MUS: a header ("MUS" 0x1A, score length and offset, ...) and a score of events at 140 ticks per
// second. Event byte: bit 7 = a delay follows, bits 4-6 type, bits 0-3 channel (15 = percussion).
// GENMIDI: "#OPL_II#", then 175 instruments of 36 bytes (128 melodic, 47 percussion for notes 35-81),
// each one or two OPL2 voices (two operators each).

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "doomtype.h"
#include "music/opl_music.h"
#include "w_wad.h"
#include "z_zone.h"

#include "nuked-opl3/opl3.h"

#define NUM_VOICES 18 // OPL3: two banks of nine two-operator channels
#define MUS_TICK_RATE 140.0
#define OPL_RATE 49716.0 // the chip's own sample rate (14.318 MHz / 288)
#define NUM_INSTRUMENTS 175
#define PERCUSSION_CHANNEL 15

typedef struct {
    uint8_t tremolo, attack, sustain, waveform, scale, level; // registers 0x20, 0x60, 0x80, 0xE0, 0x40
} op_t;

typedef struct {
    op_t mod, car;
    uint8_t feedback; // register 0xC0: feedback and connection (bit 0: additive)
    int base_note;    // added to the note
} instr_voice_t;

typedef struct {
    boolean fixed;  // fixed pitch (percussion): always fixed_note
    boolean double_voice;
    int fine_tune;  // the second voice's detune, 128 = none
    int fixed_note;
    instr_voice_t voice[2];
} instrument_t;

typedef struct {
    int instrument;
    int volume;     // controller 3, 0..127
    int last_velocity;
    double bend;    // semitones
} channel_t;

typedef struct {
    boolean on;
    int channel, key; // the MUS channel and note it plays
    int velocity;
    const instr_voice_t *iv; // what is programmed
    int note;         // the note it sounds, before bend
    double detune;    // semitones
    unsigned age;
} voice_t;

static boolean ready;
static opl3_chip chip;
static instrument_t instruments[NUM_INSTRUMENTS];
static channel_t channels[16];
static voice_t voices[NUM_VOICES];
static unsigned clock_age;

static const uint8_t *score, *score_end, *pos;
static boolean playing, paused, looping;
static double until_event, samples_per_tick;
static float gain;

static const uint8_t op_offset[9] = {0, 1, 2, 8, 9, 10, 16, 17, 18};

static void write_reg(int voice, int reg, int value)
{
    OPL3_WriteReg(&chip, (uint16_t)((voice / 9) * 0x100 + reg), (uint8_t)value);
}

static void write_op(int voice, boolean carrier, int reg, int value)
{
    write_reg(voice, reg + op_offset[voice % 9] + (carrier ? 3 : 0), value);
}

static op_t read_op(const uint8_t *p)
{
    return (op_t){p[0], p[1], p[2], p[3], p[4], p[5]};
}

boolean OPL_MusicInit(int rate)
{
    int lump = W_CheckNumForName("GENMIDI");
    if (lump < 0 || W_LumpLength(lump) < 8 + NUM_INSTRUMENTS * 36)
        return false;
    const uint8_t *g = W_CacheLumpNum(lump, PU_CACHE); // copied below
    if (memcmp(g, "#OPL_II#", 8) != 0)
        return false;
    for (int i = 0; i < NUM_INSTRUMENTS; i++) {
        const uint8_t *p = g + 8 + i * 36;
        int flags = p[0] | p[1] << 8;
        instrument_t *in = &instruments[i];
        in->fixed = (flags & 1) != 0;
        in->double_voice = (flags & 4) != 0;
        in->fine_tune = p[2];
        in->fixed_note = p[3];
        for (int v = 0; v < 2; v++) {
            const uint8_t *q = p + 4 + v * 16; // modulator (6), feedback, carrier (6), unused, base note (2)
            in->voice[v] = (instr_voice_t){read_op(q), read_op(q + 7), q[6], (int16_t)(q[14] | q[15] << 8)};
        }
    }
    OPL3_Reset(&chip, (uint32_t)rate);
    OPL3_WriteReg(&chip, 0x105, 0x01); // OPL3 mode: 18 voices
    OPL3_WriteReg(&chip, 0x104, 0x00); // no four-operator voices
    OPL3_WriteReg(&chip, 0x01, 0x20);  // waveform select
    OPL3_WriteReg(&chip, 0x08, 0x40);  // note select
    OPL3_WriteReg(&chip, 0xBD, 0x00);  // melodic mode
    for (int v = 0; v < NUM_VOICES; v++)
        voices[v] = (voice_t){.channel = -1};
    samples_per_tick = rate / MUS_TICK_RATE;
    gain = 1.0f;
    ready = true;
    return true;
}

// Volume curve for velocities and channel volumes (0..127 -> 0..127), close to DMX's table.
static int curve(int v)
{
    return (int)lround(127.0 * pow(v / 127.0, 0.65));
}

static int level_for(int inst_level, int volume)
{
    return 0x3f - (0x3f - inst_level) * volume / 127;
}

static void set_volume(int v)
{
    voice_t *vo = &voices[v];
    int volume = curve(vo->velocity) * curve(channels[vo->channel].volume) / 127;
    const instr_voice_t *iv = vo->iv;
    write_op(v, true, 0x40, (iv->car.scale & 0xc0) | level_for(iv->car.level & 0x3f, volume));
    if (iv->feedback & 1) // additive: the modulator is heard too
        write_op(v, false, 0x40, (iv->mod.scale & 0xc0) | level_for(iv->mod.level & 0x3f, volume));
}

static void set_frequency(int v, boolean key_on)
{
    voice_t *vo = &voices[v];
    double note = vo->note + vo->detune + channels[vo->channel].bend;
    // DMX's frequency table lies an octave above MIDI tuning (note 69 gives 880 Hz); GENMIDI is made
    // for it: most instruments halve it again with a carrier multiplier of 0 (x 0.5).
    double freq = 880.0 * pow(2.0, (note - 69.0) / 12.0);
    int block = 0;
    double fnum = freq * 1048576.0 / OPL_RATE;
    while (fnum >= 1024.0 && block < 7) {
        fnum /= 2;
        block++;
    }
    int f = (int)lround(fnum);
    if (f > 1023)
        f = 1023;
    write_reg(v, 0xA0 + v % 9, f & 0xff);
    write_reg(v, 0xB0 + v % 9, (key_on ? 0x20 : 0) | block << 2 | f >> 8);
}

static void key_off(int v)
{
    voice_t *vo = &voices[v];
    if (!vo->on)
        return;
    set_frequency(v, false);
    vo->on = false;
    vo->age = ++clock_age;
}

static void program(int v, const instr_voice_t *iv)
{
    if (voices[v].iv == iv)
        return;
    const op_t *ops[2] = {&iv->mod, &iv->car};
    for (int c = 0; c < 2; c++) {
        write_op(v, c, 0x40, 0x3f); // silent while changing
        write_op(v, c, 0x20, ops[c]->tremolo);
        write_op(v, c, 0x60, ops[c]->attack);
        write_op(v, c, 0x80, ops[c]->sustain);
        write_op(v, c, 0xE0, ops[c]->waveform);
    }
    write_op(v, false, 0x40, (iv->mod.scale & 0xc0) | (iv->mod.level & 0x3f));
    write_reg(v, 0xC0 + v % 9, (iv->feedback & 0x0f) | 0x30); // both speakers
    voices[v].iv = iv;
}

// A free voice (the one released longest ago), else the one playing longest.
static int allocate(void)
{
    int best = -1;
    for (int v = 0; v < NUM_VOICES; v++)
        if (!voices[v].on && (best < 0 || voices[v].age < voices[best].age))
            best = v;
    if (best >= 0)
        return best;
    for (int v = 0; v < NUM_VOICES; v++)
        if (best < 0 || voices[v].age < voices[best].age)
            best = v;
    // Stolen: its release must not be heard on the new instrument.
    voices[best].on = true;
    key_off(best);
    return best;
}

static void note_on(int ch, int key, int velocity)
{
    int index = channels[ch].instrument;
    if (ch == PERCUSSION_CHANNEL) {
        if (key < 35 || key > 81)
            return;
        index = 128 + key - 35;
    }
    const instrument_t *in = &instruments[index];
    for (int i = 0; i < (in->double_voice ? 2 : 1); i++) {
        int v = allocate();
        voice_t *vo = &voices[v];
        program(v, &in->voice[i]);
        vo->on = true;
        vo->channel = ch;
        vo->key = key;
        vo->velocity = velocity;
        vo->note = (in->fixed ? in->fixed_note : key) + in->voice[i].base_note;
        vo->detune = i == 1 ? (in->fine_tune - 128) / 64.0 : 0.0;
        vo->age = ++clock_age;
        set_volume(v);
        set_frequency(v, true);
    }
}

static void note_off(int ch, int key)
{
    for (int v = 0; v < NUM_VOICES; v++)
        if (voices[v].on && voices[v].channel == ch && voices[v].key == key)
            key_off(v);
}

static void all_off(int ch) // ch < 0: every channel
{
    for (int v = 0; v < NUM_VOICES; v++)
        if (ch < 0 || voices[v].channel == ch)
            key_off(v);
}

static void reset_channels(void)
{
    for (int c = 0; c < 16; c++)
        channels[c] = (channel_t){.volume = 127, .last_velocity = 127};
}

static void controller(int ch, int ctrl, int value)
{
    channel_t *c = &channels[ch];
    switch (ctrl) {
    case 0: // instrument
        c->instrument = value & 127;
        break;
    case 3: // volume
        c->volume = value & 127;
        for (int v = 0; v < NUM_VOICES; v++)
            if (voices[v].on && voices[v].channel == ch)
                set_volume(v);
        break;
    default: // bank, modulation, pan, expression, reverb, chorus, sustain, soft: not used by DMX's OPL
        break;
    }
}

static void bend(int ch, int value)
{
    channels[ch].bend = (value - 128) / 64.0; // two semitones either way
    for (int v = 0; v < NUM_VOICES; v++)
        if (voices[v].on && voices[v].channel == ch)
            set_frequency(v, true);
}

static int next(void)
{
    return pos < score_end ? *pos++ : 0;
}

// Plays events up to the next delay; that delay in ticks (0 when the song has stopped).
static int play_events(void)
{
    for (int guard = 0; guard < 100000; guard++) {
        if (pos >= score_end) {
            playing = false;
            all_off(-1);
            return 0;
        }
        int ev = next();
        int ch = ev & 15;
        switch ((ev >> 4) & 7) {
        case 0:
            note_off(ch, next() & 127);
            break;
        case 1: {
            int key = next();
            if (key & 128)
                channels[ch].last_velocity = next() & 127;
            note_on(ch, key & 127, channels[ch].last_velocity);
            break;
        }
        case 2:
            bend(ch, next());
            break;
        case 3: {
            int sys = next();
            if (sys == 10 || sys == 11) // all sounds off, all notes off
                all_off(ch);
            else if (sys == 14) { // reset controllers
                channels[ch].volume = 127;
                channels[ch].bend = 0;
            }
            break;
        }
        case 4: {
            int ctrl = next();
            int value = next();
            controller(ch, ctrl, value);
            break;
        }
        case 5: // end of measure
            break;
        case 6: // end of the score
            all_off(-1);
            if (!looping) {
                playing = false;
                return 0;
            }
            pos = score;
            continue; // no delay comes with this event
        default:
            pos++;
            break;
        }
        if (ev & 128) {
            int delay = 0, b;
            do {
                b = next();
                delay = delay * 128 + (b & 127);
            } while (b & 128);
            if (delay > 0)
                return delay;
        }
    }
    playing = false; // a broken score
    return 0;
}

boolean OPL_MusicStart(const void *data, boolean loop)
{
    if (!ready)
        return false;
    const uint8_t *d = data;
    if (memcmp(d, "MUS\x1a", 4) != 0)
        return false;
    int length = d[4] | d[5] << 8, start = d[6] | d[7] << 8;
    all_off(-1);
    reset_channels();
    score = d + start;
    score_end = score + length;
    pos = score;
    looping = loop;
    paused = false;
    playing = true;
    until_event = 0;
    return true;
}

void OPL_MusicStop(void)
{
    playing = false;
    score = score_end = pos = NULL;
    if (ready)
        all_off(-1);
}

void OPL_MusicPause(boolean p)
{
    paused = p;
    if (p && ready)
        all_off(-1);
}

void OPL_MusicVolume(int volume)
{
    if (volume > 15)
        volume = 15;
    if (volume < 0)
        volume = 0;
    gain = volume / 15.0f;
}

void OPL_MusicRender(float *buf, int frames)
{
    if (!ready)
        return;
    float scale = gain * 1.5f / 32768.0f;
    int i = 0;
    while (i < frames) {
        if (playing && !paused) {
            while (playing && until_event <= 0) {
                int ticks = play_events();
                until_event += ticks * samples_per_tick;
            }
        }
        int n = frames - i;
        if (playing && !paused && until_event < n)
            n = (int)ceil(until_event);
        if (n < 1)
            n = 1;
        for (int k = 0; k < n; k++, i++) {
            int16_t s[2];
            OPL3_GenerateResampled(&chip, s);
            buf[2 * i] += s[0] * scale;
            buf[2 * i + 1] += s[1] * scale;
        }
        if (playing && !paused)
            until_event -= n;
    }
}
