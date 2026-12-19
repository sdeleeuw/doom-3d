// System interface (replaces linuxdoom-1.10/i_system.c): time, memory, exit and errors.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d_net.h"
#include "doomdef.h"
#include "doomstat.h"
#include "g_game.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_misc.h"
#include "platform.h"
#include "statdump.h"

// After the DOOM headers: <stdbool.h> (via SDL) then redefines true/false as macros with the
// same values as DOOM's boolean enum, instead of breaking the enum definition.
#include <SDL3/SDL.h>

// Zone heap in MiB. Vanilla used 6; 64-bit structs are larger, and memory is cheap.
int mb_used = 64;

static Uint64 basetime_ns;

static ticcmd_t emptycmd;

ticcmd_t *I_BaseTiccmd(void)
{
    return &emptycmd;
}

void I_Tactile(int on, int off, int total)
{
    (void)on, (void)off, (void)total;
}

byte *I_ZoneBase(int *size)
{
    int p = M_CheckParm("-mb");
    if (p && p < myargc - 1)
        mb_used = atoi(myargv[p + 1]);
    if (mb_used < 4)
        mb_used = 4;
    *size = mb_used * 1024 * 1024;
    byte *zone = malloc(*size);
    if (!zone)
        I_Error("I_ZoneBase: cannot allocate %i MiB", mb_used);
    return zone;
}

static Uint64 elapsed_ns(void)
{
    return SDL_GetTicksNS() - basetime_ns;
}

int I_GetTime(void)
{
    return (int)(elapsed_ns() * TICRATE / SDL_NS_PER_SECOND);
}

fixed_t I_GetTimeFrac(void)
{
    Uint64 part = elapsed_ns() * TICRATE % SDL_NS_PER_SECOND;
    return (fixed_t)(part * FRACUNIT / SDL_NS_PER_SECOND);
}

void I_Init(void)
{
    basetime_ns = SDL_GetTicksNS();
    I_InitSound();
}

void I_Quit(void)
{
    if (demorecording)
        G_CheckDemoStatus(); // writes the demo, then ends through I_Error
    D3_StatDump();
    D_QuitNetGame();
    I_ShutdownSound();
    I_ShutdownMusic();
    M_SaveDefaults();
    I_ShutdownGraphics();
    SDL_Quit();
    exit(0);
}

void I_WaitVBL(int count)
{
    // The picture keeps following the head, also while the quit sound plays.
    Uint64 end = SDL_GetTicksNS() + (Uint64)count * SDL_NS_PER_SECOND / 70;
    while (SDL_GetTicksNS() < end)
        I_Idle();
}

void I_BeginRead(void) {}
void I_EndRead(void) {}

byte *I_AllocLow(int length)
{
    byte *mem = calloc(1, length);
    if (!mem)
        I_Error("I_AllocLow: cannot allocate %i bytes", length);
    return mem;
}

extern boolean demorecording;

void I_Error(char *error, ...)
{
    static boolean in_error;
    va_list argptr;

    va_start(argptr, error);
    fprintf(stderr, "Error: ");
    vfprintf(stderr, error, argptr);
    fprintf(stderr, "\n");
    va_end(argptr);
    fflush(stderr);

    // The shutdown below can fail and call I_Error again.
    if (!in_error) {
        in_error = true;
        if (demorecording)
            G_CheckDemoStatus();
        D_QuitNetGame();
        I_ShutdownGraphics();
        SDL_Quit();
    }
    exit(-1);
}
