// The 3D view and the 2D screen over it; see view3d.h.

#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "gl/level.h"
#include "i_system.h"
#include "i_video.h"
#include "interp.h"
#include "m_menu.h"
#include "platform/platform.h"
#include "r_local.h"
#include "st_stuff.h"
#include "v_video.h"
#include "view3d.h"

void R_SetupFrame(player_t *player); // r_main.c, not in a header
void R_DrawPlayerSprites(void);      // r_things.c, not in a header

extern int viewwindowx, viewwindowy, scaledviewwidth;

// Fills the 3D view window of screens[0] before 2D drawing; pixels still holding it afterwards
// let the 3D world through. Index 247 is the colour editors use for "transparent" and rare in art.
#define KEY 247

static byte overlay[SCREENWIDTH * SCREENHEIGHT], mask[SCREENWIDTH * SCREENHEIGHT];
static byte fuzz[SCREENWIDTH * SCREENHEIGHT]; // the weapon while invisible: mask values
static boolean frame_has_world;

// While the player is invisible the weapon is drawn with the fuzz effect, which darkens the pixels
// behind it. Those are not in screens[0], so turn the weapon into mask values that darken the
// world, with the same noise as a spectre (gl/sprites.c), and give the pixels back to the key.
static void take_fuzzy_weapon(const player_t *player)
{
    static unsigned frame;
    static boolean have_fuzz;
    int left = player->powers[pw_invisibility];
    boolean fuzzy = left > 4 * 32 || left & 8; // as in R_DrawPSprite
    if (have_fuzz)
        memset(fuzz, 0, sizeof fuzz);
    have_fuzz = fuzzy;
    if (!fuzzy)
        return;
    frame++;
    for (int y = viewwindowy; y < viewwindowy + viewheight; y++)
        for (int x = viewwindowx; x < viewwindowx + scaledviewwidth; x++) {
            int i = y * SCREENWIDTH + x;
            if (screens[0][i] == KEY)
                continue;
            unsigned h = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ frame * 83492791u;
            h = (h ^ h >> 13) * 1274126177u;
            fuzz[i] = (byte)(38 + (h >> 24) * 2 / 5); // 15 to 55 % darker
            screens[0][i] = KEY;
        }
}

void D3_RenderPlayerView(player_t *player)
{
    // Between tics, render an interpolated state; the real one is back afterwards.
    fixed_t frac = D3_InterpFrac();
    D3_InterpBegin(frac);
    frame_has_world = I_WorldGL();
    if (frame_has_world) {
        GL_CaptureView(player, frac);
        for (int y = 0; y < viewheight; y++)
            memset(screens[0] + (viewwindowy + y) * SCREENWIDTH + viewwindowx, KEY, scaledviewwidth);
        // The weapon: drawn by the original code into the 2D screen, so it lies on the
        // panel exactly as on a monitor, over the world.
        R_SetupFrame(player);
        R_DrawPlayerSprites();
        take_fuzzy_weapon(player);
    } else {
        R_RenderPlayerView(player);
    }
    D3_InterpEnd();
}

static boolean shown_world; // the last frame shown had a 3D world

// Tics to fade the old screen out and the new one in.
#define FADE_OUT_TICS 8
#define FADE_IN_TICS 12

boolean D3_FadeWipe(void)
{
    if (!I_FadeWipes())
        return false;
    boolean new_world = frame_has_world;
    // The old screen's world is still captured (gl/level.h) unless the new screen captured its own;
    // then there is nothing to fade out from, and it starts black.
    boolean old_world = shown_world && !new_world;
    fixed_t out = shown_world && new_world ? 0 : FADE_OUT_TICS * FRACUNIT;
    fixed_t in = FADE_IN_TICS * FRACUNIT;

    int start = I_GetTime();
    fixed_t start_frac = I_GetTimeFrac();
    for (;;) {
        fixed_t t = (I_GetTime() - start) * FRACUNIT + I_GetTimeFrac() - start_frac;
        if (t >= out + in)
            break;
        boolean fading_in = t >= out;
        memcpy(screens[0], screens[fading_in ? 3 : 2], SCREENWIDTH * SCREENHEIGHT);
        M_Drawer(); // menu is drawn even on top of wipes
        frame_has_world = fading_in ? new_world : old_world;
        I_SetBrightness(fading_in ? (float)(t - out) / in : 1.0f - (float)t / out);
        I_FinishUpdate();
    }
    I_SetBrightness(1.0f);
    memcpy(screens[0], screens[3], SCREENWIDTH * SCREENHEIGHT);
    frame_has_world = false;
    return true;
}

boolean D3_WorldFrame(d3_world_frame_t *f)
{
    shown_world = frame_has_world;
    if (!frame_has_world)
        return false;
    frame_has_world = false;

    // What 2D drawing left alone lets the world through: the key in the view window, and the
    // border around a reduced view where it still equals the back screen (screens[1]).
    memcpy(overlay, screens[0], sizeof overlay);
    int border_rows = scaledviewwidth != SCREENWIDTH ? SCREENHEIGHT - ST_HEIGHT : 0;
    for (int y = 0; y < SCREENHEIGHT; y++) {
        boolean in_rows = y >= viewwindowy && y < viewwindowy + viewheight;
        for (int x = 0; x < SCREENWIDTH; x++) {
            int i = y * SCREENWIDTH + x;
            if (in_rows && x >= viewwindowx && x < viewwindowx + scaledviewwidth)
                mask[i] = screens[0][i] != KEY ? 1 : fuzz[i];
            else if (y < border_rows)
                mask[i] = screens[0][i] != screens[1][i];
            else
                mask[i] = 1;
        }
    }
    f->overlay = overlay;
    f->mask = mask;
    return true;
}
