// Network interface (replaces linuxdoom-1.10/i_net.c). Single player only: the UDP code from 1997
// is out of scope for this project.

#include <stdlib.h>

#include "d_net.h"
#include "doomstat.h"
#include "i_net.h"
#include "i_system.h"
#include "m_argv.h"

void I_InitNetwork(void)
{
    doomcom = calloc(1, sizeof(*doomcom));
    if (!doomcom)
        I_Error("I_InitNetwork: out of memory");

    int i = M_CheckParm("-dup");
    doomcom->ticdup = (i && i < myargc - 1) ? myargv[i + 1][0] - '0' : 1;
    if (doomcom->ticdup < 1)
        doomcom->ticdup = 1;
    if (doomcom->ticdup > 9)
        doomcom->ticdup = 9;
    doomcom->extratics = M_CheckParm("-extratic") ? 1 : 0;

    if (M_CheckParm("-net"))
        I_Error("Network games are not supported");

    netgame = false;
    doomcom->id = DOOMCOM_ID;
    doomcom->numplayers = doomcom->numnodes = 1;
    doomcom->deathmatch = false;
    doomcom->consoleplayer = 0;
}

void I_NetCmd(void)
{
    I_Error("I_NetCmd: no network support");
}
