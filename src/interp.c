// Interpolation between tics for rendering at the display rate (task 03.4); see interp.h.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "interp.h"
#include "m_argv.h"
#include "p_local.h"
#include "platform/platform.h"
#include "r_state.h"

// Moves larger than this in one tic are jumps (teleports, or a new thing in the memory block of
// one that was removed), not motion. The fastest things move about 30 units per tic.
#define MAX_STEP_XY (128 * FRACUNIT)
#define MAX_STEP_Z (512 * FRACUNIT)

typedef struct {
    mobj_t *mo; // NULL = free slot
    mobjtype_t type;
    fixed_t x, y, z;
    angle_t angle;
} prev_mobj_t;

typedef struct {
    mobj_t *mo;
    fixed_t x, y, z;
    angle_t angle;
} saved_mobj_t;

static boolean initialized, enabled, have_forced;
static fixed_t forced_frac;

// Previous tic: things (open addressing on the pointer), sectors and players.
static prev_mobj_t *table;
static int table_size; // power of two
static fixed_t *prev_floor, *prev_ceiling;
static int prev_sectors; // entries valid in prev_floor/prev_ceiling; 0 = none
static int sectors_alloc;
static boolean have_players;
static boolean level_started; // the first tic of a level is still to come
static fixed_t prev_viewz[MAXPLAYERS];
static fixed_t prev_psp[MAXPLAYERS][NUMPSPRITES][2];

// What D3_InterpBegin overwrote.
static boolean active;
static saved_mobj_t *saved;
static int saved_count, saved_alloc;
static fixed_t *saved_floor, *saved_ceiling;
static fixed_t saved_viewz[MAXPLAYERS];
static fixed_t saved_psp[MAXPLAYERS][NUMPSPRITES][2];

static void init(void)
{
    if (initialized)
        return;
    initialized = true;
    enabled = !M_CheckParm("-tics35");
    // Tests: render every frame at this fraction, even in -timedemo (DOOM3D_INTERP_FRAC=0.5).
    const char *f = getenv("DOOM3D_INTERP_FRAC");
    if (f) {
        have_forced = true;
        forced_frac = (fixed_t)(atof(f) * FRACUNIT);
        if (forced_frac < 0)
            forced_frac = 0;
        if (forced_frac > FRACUNIT)
            forced_frac = FRACUNIT;
    }
}

static void *grow(void *p, int count, size_t size)
{
    void *q = realloc(p, (size_t)count * size);
    if (!q)
        abort();
    return q;
}

static unsigned slot_of(const mobj_t *mo)
{
    return (unsigned)(((uintptr_t)mo >> 4) * 2654435761u) & (unsigned)(table_size - 1);
}

static boolean is_mobj(const thinker_t *th)
{
    return th->function.acp1 == (actionf_p1)P_MobjThinker;
}

void D3_InterpLevelStart(void)
{
    if (table)
        memset(table, 0, (size_t)table_size * sizeof *table);
    prev_sectors = 0;
    have_players = false;
    level_started = true;
}

void D3_InterpSaveTic(void)
{
    init();
    if (!enabled)
        return;

    int count = 0;
    for (thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next)
        if (is_mobj(th))
            count++;
    if (table_size < 2 * count + 64) {
        while (table_size < 2 * count + 64)
            table_size = table_size ? table_size * 2 : 1024;
        table = grow(table, table_size, sizeof *table);
    }
    memset(table, 0, (size_t)table_size * sizeof *table);
    for (thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next) {
        if (!is_mobj(th))
            continue;
        mobj_t *mo = (mobj_t *)th;
        unsigned i = slot_of(mo);
        while (table[i].mo)
            i = (i + 1) & (unsigned)(table_size - 1);
        table[i] = (prev_mobj_t){mo, mo->type, mo->x, mo->y, mo->z, mo->angle};
    }

    if (sectors_alloc < numsectors) {
        sectors_alloc = numsectors;
        prev_floor = grow(prev_floor, sectors_alloc, sizeof *prev_floor);
        prev_ceiling = grow(prev_ceiling, sectors_alloc, sizeof *prev_ceiling);
        saved_floor = grow(saved_floor, sectors_alloc, sizeof *saved_floor);
        saved_ceiling = grow(saved_ceiling, sectors_alloc, sizeof *saved_ceiling);
    }
    for (int i = 0; i < numsectors; i++) {
        prev_floor[i] = sectors[i].floorheight;
        prev_ceiling[i] = sectors[i].ceilingheight;
    }
    prev_sectors = numsectors;

    // Before the first tic of a level the players' view is not set up yet (P_SetupLevel marks it
    // with viewz = 1, P_CalcHeight sets it): interpolating from there put the first frames' eyes
    // below the floor, which left the previous level's picture in the gaps.
    have_players = !level_started;
    level_started = false;
    if (!have_players)
        return;
    for (int p = 0; p < MAXPLAYERS; p++) {
        prev_viewz[p] = players[p].viewz;
        for (int s = 0; s < NUMPSPRITES; s++) {
            prev_psp[p][s][0] = players[p].psprites[s].sx;
            prev_psp[p][s][1] = players[p].psprites[s].sy;
        }
    }
}

fixed_t D3_InterpFrac(void)
{
    init();
    if (!enabled)
        return FRACUNIT;
    if (have_forced)
        return forced_frac;
    // -timedemo runs one tic per frame; netgames keep vanilla timing; behind = show the newest.
    if (singletics || netgame || gametic != maketic)
        return FRACUNIT;
    return I_GetTimeFrac();
}

static fixed_t lerp(fixed_t a, fixed_t b, fixed_t frac)
{
    return a + FixedMul(b - a, frac);
}

static const prev_mobj_t *find(const mobj_t *mo)
{
    if (!table)
        return NULL;
    for (unsigned i = slot_of(mo); table[i].mo; i = (i + 1) & (unsigned)(table_size - 1))
        if (table[i].mo == mo)
            return &table[i];
    return NULL;
}

// The thing was there last tic, as the same type, and didn't jump since.
static boolean moved_smoothly(const mobj_t *mo)
{
    const prev_mobj_t *p = mo ? find(mo) : NULL;
    return p && p->type == mo->type && abs(mo->x - p->x) <= MAX_STEP_XY && abs(mo->y - p->y) <= MAX_STEP_XY &&
           abs(mo->z - p->z) <= MAX_STEP_Z;
}

void D3_InterpBegin(fixed_t frac)
{
    active = false;
    if (frac >= FRACUNIT || !enabled || gamestate != GS_LEVEL)
        return;
    active = true;
    saved_count = 0;

    for (thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next) {
        if (!is_mobj(th))
            continue;
        mobj_t *mo = (mobj_t *)th;
        if (!moved_smoothly(mo))
            continue;
        const prev_mobj_t *p = find(mo);
        if (p->x == mo->x && p->y == mo->y && p->z == mo->z && (!mo->player || p->angle == mo->angle))
            continue;
        if (saved_count == saved_alloc) {
            saved_alloc = saved_alloc ? saved_alloc * 2 : 256;
            saved = grow(saved, saved_alloc, sizeof *saved);
        }
        saved[saved_count++] = (saved_mobj_t){mo, mo->x, mo->y, mo->z, mo->angle};
        mo->x = lerp(p->x, mo->x, frac);
        mo->y = lerp(p->y, mo->y, frac);
        mo->z = lerp(p->z, mo->z, frac);
        // Only players turn smoothly; monsters turn in 45° steps in vanilla and keep doing so.
        if (mo->player)
            mo->angle = p->angle + (angle_t)FixedMul((int)(mo->angle - p->angle), frac);
    }

    if (prev_sectors == numsectors) {
        for (int i = 0; i < numsectors; i++) {
            saved_floor[i] = sectors[i].floorheight;
            saved_ceiling[i] = sectors[i].ceilingheight;
            sectors[i].floorheight = lerp(prev_floor[i], saved_floor[i], frac);
            sectors[i].ceilingheight = lerp(prev_ceiling[i], saved_ceiling[i], frac);
        }
    }

    for (int p = 0; p < MAXPLAYERS; p++) {
        saved_viewz[p] = players[p].viewz;
        for (int s = 0; s < NUMPSPRITES; s++) {
            saved_psp[p][s][0] = players[p].psprites[s].sx;
            saved_psp[p][s][1] = players[p].psprites[s].sy;
        }
        if (!have_players || !playeringame[p])
            continue;
        // viewz follows the player's thing: not across a jump (teleport), whatever its height.
        if (abs(players[p].viewz - prev_viewz[p]) <= MAX_STEP_Z && moved_smoothly(players[p].mo))
            players[p].viewz = lerp(prev_viewz[p], players[p].viewz, frac);
        for (int s = 0; s < NUMPSPRITES; s++) {
            pspdef_t *psp = &players[p].psprites[s];
            psp->sx = lerp(prev_psp[p][s][0], psp->sx, frac);
            psp->sy = lerp(prev_psp[p][s][1], psp->sy, frac);
        }
    }
}

void D3_InterpEnd(void)
{
    if (!active)
        return;
    active = false;
    for (int i = 0; i < saved_count; i++) {
        mobj_t *mo = saved[i].mo;
        mo->x = saved[i].x;
        mo->y = saved[i].y;
        mo->z = saved[i].z;
        mo->angle = saved[i].angle;
    }
    if (prev_sectors == numsectors) {
        for (int i = 0; i < numsectors; i++) {
            sectors[i].floorheight = saved_floor[i];
            sectors[i].ceilingheight = saved_ceiling[i];
        }
    }
    for (int p = 0; p < MAXPLAYERS; p++) {
        players[p].viewz = saved_viewz[p];
        for (int s = 0; s < NUMPSPRITES; s++) {
            players[p].psprites[s].sx = saved_psp[p][s][0];
            players[p].psprites[s].sy = saved_psp[p][s][1];
        }
    }
}

boolean D3_InterpNoWait(void)
{
    init();
    return enabled && !netgame && !singletics && I_DisplayPaced();
}
