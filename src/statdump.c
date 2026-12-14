#include "statdump.h"

#include <stdio.h>

#include "doomstat.h"
#include "i_system.h"
#include "info.h"
#include "m_argv.h"
#include "p_local.h"
#include "r_state.h"

// Only the game RNG: M_Random (rndindex) also serves menus, sound and the screen wipe, whose use
// depends on real time.
extern int prndindex;

// FNV-1a over 32-bit values: a compact fingerprint of everything that moves.
static uint32_t hash_add(uint32_t h, int32_t v)
{
    for (int i = 0; i < 4; i++) {
        h ^= (uint32_t)v >> (8 * i) & 0xff;
        h *= 16777619u;
    }
    return h;
}

void D3_StatDump(void)
{
    int p = M_CheckParm("-statdump");
    if (!p || p >= myargc - 1)
        return;
    const char *path = myargv[p + 1];
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "statdump: cannot write %s\n", path);
        return;
    }

    fprintf(f, "gametic %d\nepisode %d\nmap %d\nskill %d\nleveltime %d\n", gametic, gameepisode, gamemap,
            gameskill, leveltime);
    fprintf(f, "prndindex %d\n", prndindex);
    fprintf(f, "totalkills %d\ntotalitems %d\ntotalsecret %d\n", totalkills, totalitems, totalsecret);

    for (int i = 0; i < MAXPLAYERS; i++) {
        if (!playeringame[i])
            continue;
        const player_t *pl = &players[i];
        const mobj_t *mo = pl->mo;
        fprintf(f, "player%d.pos %d %d %d\n", i, mo ? mo->x : 0, mo ? mo->y : 0, mo ? mo->z : 0);
        fprintf(f, "player%d.angle %u\n", i, mo ? mo->angle : 0);
        fprintf(f, "player%d.health %d\nplayer%d.armor %d %d\n", i, pl->health, i, pl->armorpoints,
                pl->armortype);
        fprintf(f, "player%d.ammo", i);
        for (int a = 0; a < NUMAMMO; a++)
            fprintf(f, " %d", pl->ammo[a]);
        fprintf(f, "\nplayer%d.weapons", i);
        for (int w = 0; w < NUMWEAPONS; w++)
            fprintf(f, " %d", pl->weaponowned[w]);
        fprintf(f, "\nplayer%d.readyweapon %d\n", i, pl->readyweapon);
        fprintf(f, "player%d.kills %d\nplayer%d.items %d\nplayer%d.secrets %d\n", i, pl->killcount, i,
                pl->itemcount, i, pl->secretcount);
    }

    // All map objects in thinker order, and all sectors.
    uint32_t h = 2166136261u;
    int count = 0;
    for (thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next) {
        if (th->function.acp1 != (actionf_p1)P_MobjThinker)
            continue;
        const mobj_t *mo = (const mobj_t *)th;
        int32_t fields[] = {mo->x, mo->y, mo->z, (int32_t)mo->angle, mo->type, mo->health,
                            mo->flags, (int32_t)(mo->state - states), mo->tics, mo->momx, mo->momy,
                            mo->momz};
        for (size_t k = 0; k < sizeof fields / sizeof fields[0]; k++)
            h = hash_add(h, fields[k]);
        count++;
    }
    fprintf(f, "mobjs %d\nmobjhash %08x\n", count, h);

    h = 2166136261u;
    for (int i = 0; i < numsectors; i++) {
        const sector_t *s = &sectors[i];
        h = hash_add(h, s->floorheight);
        h = hash_add(h, s->ceilingheight);
        h = hash_add(h, s->lightlevel);
        h = hash_add(h, s->special);
    }
    fprintf(f, "sectorhash %08x\n", h);
    fclose(f);
}
