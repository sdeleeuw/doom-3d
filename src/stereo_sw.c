// Stereo with the original software renderer (task 03.1); see stereo_sw.h.
//
// Geometry (parallel cameras with a shifted projection centre, the software version of the
// off-axis frustum in src/xr): the eyes sit e = ipd/2 to the left and right of the player's view
// point. An object straight ahead at distance d lands, for the left eye, focal * e / d pixels right
// of that eye's centre. Moving the left eye's centre left by shift = focal * e / screen_dist (and
// the right eye's centre right) gives zero disparity at the screen distance, uncrossed disparity
// (behind the screen) further away and crossed disparity (in front) closer by.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "m_argv.h"
#include "platform/platform.h"
#include "r_local.h"
#include "stereo_sw.h"
#include "v_video.h"

void R_InitTextureMapping(void); // r_main.c, not in a header

// Decision B5: 1 m = 32 map units (the player is 56 units, 1.75 m, tall).
#define UNITS_PER_METER 32.0

// The projection tables that depend on the projection centre.
typedef struct {
    int centerx;
    fixed_t centerxfrac;
    angle_t clipangle;
    int viewangletox[FINEANGLES / 2];
    angle_t xtoviewangle[SCREENWIDTH + 1];
    fixed_t distscale[SCREENWIDTH];
} projection_t;

enum { CENTER, LEFT, RIGHT };
static projection_t proj[3];
static int built_viewwidth = -1, built_viewheight, built_detail;
static fixed_t built_shift;

static byte view[2][SCREENWIDTH * SCREENHEIGHT]; // per eye, 3D view only (full-frame layout)
static byte eye_frame[2][SCREENWIDTH * SCREENHEIGHT];
static boolean frame_is_stereo;

static void save_projection(projection_t *p)
{
    p->centerx = centerx;
    p->centerxfrac = centerxfrac;
    p->clipangle = clipangle;
    memcpy(p->viewangletox, viewangletox, sizeof p->viewangletox);
    memcpy(p->xtoviewangle, xtoviewangle, sizeof p->xtoviewangle);
    memcpy(p->distscale, distscale, sizeof p->distscale);
}

static void load_projection(const projection_t *p)
{
    centerx = p->centerx;
    centerxfrac = p->centerxfrac;
    clipangle = p->clipangle;
    memcpy(viewangletox, p->viewangletox, sizeof viewangletox);
    memcpy(xtoviewangle, p->xtoviewangle, sizeof xtoviewangle);
    memcpy(distscale, p->distscale, sizeof distscale);
}

static void build_eye(projection_t *p, fixed_t centre)
{
    centerxfrac = centre;
    centerx = centre >> FRACBITS;
    R_InitTextureMapping(); // ~1M steps: only when the view size or the shift changes
    for (int i = 0; i < viewwidth; i++)
        distscale[i] = FixedDiv(FRACUNIT, abs(finecosine[xtoviewangle[i] >> ANGLETOFINESHIFT]));
    save_projection(p);
}

// Rebuilds the eye tables after a view size change (R_ExecuteSetViewSize leaves the centre
// tables in the globals) or an IPD/distance change.
static void update_projections(fixed_t shift)
{
    if (viewwidth != built_viewwidth || viewheight != built_viewheight || detailshift != built_detail) {
        save_projection(&proj[CENTER]);
        built_viewwidth = viewwidth;
        built_viewheight = viewheight;
        built_detail = detailshift;
        built_shift = -1;
    }
    if (shift == built_shift)
        return;
    build_eye(&proj[LEFT], proj[CENTER].centerxfrac - shift);
    build_eye(&proj[RIGHT], proj[CENTER].centerxfrac + shift);
    load_projection(&proj[CENTER]);
    built_shift = shift;
}

static void copy_view(byte *dst)
{
    for (int y = 0; y < viewheight; y++) {
        int ofs = (viewwindowy + y) * SCREENWIDTH + viewwindowx;
        memcpy(dst + ofs, screens[0] + ofs, scaledviewwidth);
    }
}

void D3_RenderPlayerView(player_t *player)
{
    float ipd_m, dist_m;
    frame_is_stereo = false;
    if (!I_StereoEyes(&ipd_m, &dist_m)) {
        R_RenderPlayerView(player);
        return;
    }

    double half_ipd = ipd_m * UNITS_PER_METER / 2;
    int p = M_CheckParm("-eyesep"); // debug: exaggerate the separation (map units between the eyes)
    if (p && p < myargc - 1)
        half_ipd = atof(myargv[p + 1]) / 2;
    double screen_units = dist_m * UNITS_PER_METER;
    double focal = (double)projection / FRACUNIT; // pixels
    fixed_t shift = (fixed_t)lround(focal * half_ipd / screen_units * FRACUNIT);
    update_projections(shift);

    // Right eye first, so the left eye's render stays in screens[0] for the 2D drawing on top.
    load_projection(&proj[RIGHT]);
    r_eyeoffset = (fixed_t)lround(half_ipd * FRACUNIT);
    R_RenderPlayerView(player);
    copy_view(view[1]);

    load_projection(&proj[LEFT]);
    r_eyeoffset = -(fixed_t)lround(half_ipd * FRACUNIT);
    R_RenderPlayerView(player);
    copy_view(view[0]);

    load_projection(&proj[CENTER]);
    r_eyeoffset = 0;
    frame_is_stereo = true;
}

void D3_StereoCancel(void)
{
    frame_is_stereo = false;
}

boolean D3_StereoFrame(const byte **left, const byte **right)
{
    if (!frame_is_stereo)
        return false;
    frame_is_stereo = false;

    // The left eye is screens[0] as drawn. For the right eye, every view pixel that 2D drawing
    // (HUD messages, menu) did not change is replaced by the right eye's render.
    memcpy(eye_frame[0], screens[0], sizeof eye_frame[0]);
    memcpy(eye_frame[1], screens[0], sizeof eye_frame[1]);
    for (int y = 0; y < viewheight; y++) {
        int ofs = (viewwindowy + y) * SCREENWIDTH + viewwindowx;
        for (int x = 0; x < scaledviewwidth; x++)
            if (screens[0][ofs + x] == view[0][ofs + x])
                eye_frame[1][ofs + x] = view[1][ofs + x];
    }
    *left = eye_frame[0];
    *right = eye_frame[1];
    return true;
}
