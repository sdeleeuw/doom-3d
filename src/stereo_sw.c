// Stereo with the original software renderer (tasks 03.1 and 03.2); see stereo_sw.h.
//
// Geometry (parallel cameras with a shifted projection centre, the software version of the
// off-axis frustum in src/xr): the eyes sit e = ipd/2 to the left and right of the player's view
// point. An object straight ahead at distance d lands, for the left eye, focal * e / d pixels right
// of that eye's centre. Moving the left eye's centre left by shift = focal * e / screen_dist (and
// the right eye's centre right) gives zero disparity at the screen distance, uncrossed disparity
// (behind the screen) further away and crossed disparity (in front) closer by.
//
// Resolution and field of view: each eye renders into its own buffer at view_w x view_h with square
// pixels and the horizontal FOV of the glasses, so the picture can fill the eye's whole view (the
// glasses show it at exactly that FOV). All renderer globals that depend on the view are swapped
// as a set ("view context"): the 2D code (status bar, HUD, border, menu) keeps seeing the vanilla
// 320x200 values.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "gl/level.h"
#include "i_system.h"
#include "i_video.h"
#include "interp.h"
#include "m_argv.h"
#include "m_menu.h"
#include "platform/platform.h"
#include "r_local.h"
#include "st_stuff.h"
#include "stereo_sw.h"
#include "v_video.h"

void R_InitTextureMapping(void); // r_main.c, not in a header
void R_SetupFrame(player_t *player); // r_main.c, not in a header
void R_DrawPlayerSprites(void);      // r_things.c, not in a header

extern int viewwindowx, viewwindowy, scaledviewwidth;
extern void (*transcolfunc)(void); // r_main.c, not in a header

#define DISTMAP 2 // r_main.c: light distance step for the wall light table

// Width of a vanilla full-width view: the reference for light levels and the wall scale clamp.
#define VANILLA_FOCAL 160
// Fills the 3D view window of screens[0] before 2D drawing; pixels still holding it afterwards
// let the 3D layer through. Index 247 is the colour editors use for "transparent" and rare in art.
#define KEY 247

// Head motion (task 03.3). Y-shearing only approximates looking up or down, worse the further you
// look; beyond MAX_PITCH the picture stops following the head.
#define MAX_PITCH_DEG 35.0
// Overscan: enough for the head's roll at render time plus ROLL_MARGIN_DEG (rounded up to
// ROLL_STEP_DEG, so the view size changes in steps), up to MAX_ROLL_DEG, and MARGIN extra on each
// axis for head motion between rendering and showing.
#define ROLL_MARGIN_DEG 3.0
#define ROLL_STEP_DEG 2.0
#define MAX_ROLL_DEG 30.0
#define MARGIN 1.06
// DOOM was drawn for 320x200 shown on a 4:3 monitor: pixels 1.2 times as high as wide, so on a CRT
// the world looked 1.2 times taller than its map units say. With -tallpixels the eye views render
// with rows that tall and the presentation stretches them, like that. The default is square pixels:
// on the glasses the user preferred the proportions without the stretch.
#define PIXEL_ASPECT 1.2
// viewangletox only knows angles with a tangent below 2 (r_main.c).
#define MAX_HALF_TAN 1.9

// Every renderer global that depends on the view size, field of view or projection centre.
typedef struct {
    int viewwidth, viewheight, scaledviewwidth, viewwindowx, viewwindowy, detailshift;
    int centerx, centery;
    fixed_t centerxfrac, centeryfrac, projection;
    void (*colfunc)(void), (*basecolfunc)(void), (*fuzzcolfunc)(void), (*transcolfunc)(void);
    void (*spanfunc)(void);
    int r_pitch, r_rows, r_fieldofview;
    fixed_t r_lightscale, r_maxscale, pspritescale, pspriteiscale;
    angle_t clipangle;
    byte *ylookup[MAXHEIGHT];
    int columnofs[MAXWIDTH];
    int viewangletox[FINEANGLES / 2];
    angle_t xtoviewangle[MAXWIDTH + 1];
    fixed_t distscale[MAXWIDTH];
    fixed_t yslope[MAXHEIGHT];
    short screenheightarray[MAXWIDTH];
    lighttable_t *scalelight[LIGHTLEVELS][MAXLIGHTSCALE];
} view_context_t;

#define SWAP_SCALAR(dir, field) (dir ? (c->field = field) : (field = c->field))
#define SWAP_ARRAY(dir, field) (dir ? memcpy(c->field, field, sizeof c->field) : memcpy(field, c->field, sizeof c->field))

// dir 1: globals -> context, dir 0: context -> globals.
static void swap_context(view_context_t *c, int dir)
{
    SWAP_SCALAR(dir, viewwidth);
    SWAP_SCALAR(dir, viewheight);
    SWAP_SCALAR(dir, scaledviewwidth);
    SWAP_SCALAR(dir, viewwindowx);
    SWAP_SCALAR(dir, viewwindowy);
    SWAP_SCALAR(dir, detailshift);
    SWAP_SCALAR(dir, centerx);
    SWAP_SCALAR(dir, centery);
    SWAP_SCALAR(dir, centerxfrac);
    SWAP_SCALAR(dir, centeryfrac);
    SWAP_SCALAR(dir, projection);
    SWAP_SCALAR(dir, colfunc);
    SWAP_SCALAR(dir, basecolfunc);
    SWAP_SCALAR(dir, fuzzcolfunc);
    SWAP_SCALAR(dir, transcolfunc);
    SWAP_SCALAR(dir, spanfunc);
    SWAP_SCALAR(dir, r_pitch);
    SWAP_SCALAR(dir, r_rows);
    SWAP_SCALAR(dir, r_fieldofview);
    SWAP_SCALAR(dir, r_lightscale);
    SWAP_SCALAR(dir, r_maxscale);
    SWAP_SCALAR(dir, pspritescale);
    SWAP_SCALAR(dir, pspriteiscale);
    SWAP_SCALAR(dir, clipangle);
    SWAP_ARRAY(dir, ylookup);
    SWAP_ARRAY(dir, columnofs);
    SWAP_ARRAY(dir, viewangletox);
    SWAP_ARRAY(dir, xtoviewangle);
    SWAP_ARRAY(dir, distscale);
    SWAP_ARRAY(dir, yslope);
    SWAP_ARRAY(dir, screenheightarray);
    SWAP_ARRAY(dir, scalelight);
}

static view_context_t vanilla_ctx, eye_ctx[2];
static byte eye_buf[2][MAXWIDTH * MAXHEIGHT];
static struct {
    int w, h, fov, base_w;
    fixed_t shift;
} built = {-1, -1, -1, -1, -1};

static byte overlay[SCREENWIDTH * SCREENHEIGHT], mask[SCREENWIDTH * SCREENHEIGHT];
static boolean frame_is_stereo;
static d3_stereo_frame_t frame;

static fixed_t focal_for(int w, int fov)
{
    return FixedDiv((w / 2) << FRACBITS, finetangent[FINEANGLES / 4 + fov / 2]);
}

// The horizon at row cy (y-shearing): centery and the rows' slopes for the flats.
static void set_centery(int cy)
{
    centery = cy;
    centeryfrac = cy << FRACBITS;
    // Rows use the same focal length as columns (in row units: they are shown PIXEL_ASPECT tall).
    for (int y = 0; y < viewheight; y++)
        yslope[y] = FixedDiv(projection, abs(((y - cy) << FRACBITS) + FRACUNIT / 2));
}

// R_ExecuteSetViewSize for one eye: own buffer, rows PIXEL_ASPECT (or 1) columns tall, field of view `fov` (fine angles)
// and the projection centre moved `shift` (fixed-point pixels) to the right. Weapon and sky are
// scaled for a view base_w wide (the view without overscan).
static void setup_eye(byte *buf, int w, int h, int fov, fixed_t shift, int base_w)
{
    scaledviewwidth = viewwidth = w;
    viewheight = h;
    viewwindowx = viewwindowy = 0;
    detailshift = 0;
    r_pitch = w;
    r_rows = h;
    for (int y = 0; y < h; y++)
        ylookup[y] = buf + y * w;
    for (int x = 0; x < w; x++)
        columnofs[x] = x;
    colfunc = basecolfunc = R_DrawColumn;
    fuzzcolfunc = R_DrawFuzzColumn;
    transcolfunc = R_DrawTranslatedColumn;
    spanfunc = R_DrawSpan;

    r_fieldofview = fov;
    projection = focal_for(w, fov);
    centerxfrac = ((w / 2) << FRACBITS) + shift;
    centerx = centerxfrac >> FRACBITS;
    R_InitTextureMapping();
    set_centery(h / 2);

    pspritescale = FRACUNIT * base_w / SCREENWIDTH;
    pspriteiscale = FRACUNIT * SCREENWIDTH / base_w;
    for (int x = 0; x < w; x++) {
        screenheightarray[x] = h;
        distscale[x] = FixedDiv(FRACUNIT, abs(finecosine[xtoviewangle[x] >> ANGLETOFINESHIFT]));
    }

    // Light and the wall scale clamp as in a vanilla full-width view at the same distance: the
    // scale here is projection / VANILLA_FOCAL times larger.
    r_lightscale = FixedDiv(VANILLA_FOCAL << FRACBITS, projection);
    r_maxscale = FixedMul(64 * FRACUNIT, FixedDiv(projection, VANILLA_FOCAL << FRACBITS));
    for (int i = 0; i < LIGHTLEVELS; i++) {
        int startmap = ((LIGHTLEVELS - 1 - i) * 2) * NUMCOLORMAPS / LIGHTLEVELS;
        for (int j = 0; j < MAXLIGHTSCALE; j++) {
            int level = startmap - j / DISTMAP;
            if (level < 0)
                level = 0;
            if (level >= NUMCOLORMAPS)
                level = NUMCOLORMAPS - 1;
            scalelight[i][j] = colormaps + level * 256;
        }
    }
}

static int arg_int(const char *name, int def)
{
    int p = M_CheckParm((char *)name);
    return (p && p < myargc - 1) ? atoi(myargv[p + 1]) : def;
}

static void render_view(player_t *player, fixed_t frac)
{
    float ipd_m, dist_m, fov_deg, aspect, units_per_m;
    frame_is_stereo = false;
    if (I_WorldGL()) { // epic 04: the GPU renderer draws the world when the frame is shown
        GL_CaptureView(player, frac);
        for (int y = 0; y < viewheight; y++)
            memset(screens[0] + (viewwindowy + y) * SCREENWIDTH + viewwindowx, KEY, scaledviewwidth);
        // The weapon (task 04.7, first version): drawn by the original code into the 2D screen, so
        // it lies on the panel exactly as on a monitor, over the world.
        R_SetupFrame(player);
        R_DrawPlayerSprites();
        frame_is_stereo = true;
        frame = (d3_stereo_frame_t){.world = true};
        return;
    }
    if (!I_StereoEyes(&ipd_m, &dist_m, &fov_deg, &aspect, &units_per_m)) {
        R_RenderPlayerView(player);
        return;
    }
    float head_yaw = 0, head_pitch = 0, head_roll = 0;
    unsigned head_turn = 0;
    boolean posed = I_HeadView(&head_yaw, &head_pitch, &head_roll, frac, &head_turn);

    // Eye resolution: -eyewidth (default 960) at the eye's aspect ratio, within MAXWIDTH x MAXHEIGHT.
    int base_w = arg_int("-eyewidth", 960);
    base_w = base_w < 64 ? 64 : base_w > MAXWIDTH ? MAXWIDTH : base_w;
    int base_h = (int)lroundf(base_w / aspect);
    if (base_h > MAXHEIGHT) {
        base_h = MAXHEIGHT;
        base_w = (int)lroundf(base_h * aspect);
    }
    base_w &= ~1;
    double half_tan = tan(fov_deg * M_PI / 360.0);
    double focal0 = base_w / 2 / half_tan;

    // Overscan around the eye's frustum (only with head motion): the rendered view is tan_w x tan_h
    // (half extents as tangents), so that rotated by the head's roll it still covers the frustum.
    double over_w = 1, over_h = 1;
    if (posed) {
        double r = fabs(head_roll) * 180.0 / M_PI + ROLL_MARGIN_DEG;
        r = fmin(ceil(r / ROLL_STEP_DEG) * ROLL_STEP_DEG, MAX_ROLL_DEG) * M_PI / 180.0;
        over_w = (cos(r) + sin(r) / aspect) * MARGIN;
        over_h = (cos(r) + sin(r) * aspect) * MARGIN;
    }
    double tan_w = fmin(over_w * half_tan, MAX_HALF_TAN);
    int fov = 2 * (int)lround(atan(tan_w) * FINEANGLES / (2 * M_PI)); // fine angles, even
    int w = (int)lround(2 * focal0 * tan(fov * M_PI / FINEANGLES)) & ~1;
    w = w > MAXWIDTH ? MAXWIDTH : w;
    double focal = (double)focal_for(w, fov) / FRACUNIT;
    double py = M_CheckParm("-tallpixels") ? PIXEL_ASPECT : 1.0; // height of a row, in columns
    int h = (int)lround(2 * focal * over_h * half_tan / aspect / py) & ~1;
    h = h > MAXHEIGHT ? MAXHEIGHT : h;

    double half_ipd = ipd_m * units_per_m / 2;
    int p = M_CheckParm("-eyesep"); // debug: exaggerate the separation (map units between the eyes)
    if (p && p < myargc - 1)
        half_ipd = atof(myargv[p + 1]) / 2;
    fixed_t shift = (fixed_t)lround(focal * half_ipd / (dist_m * units_per_m) * FRACUNIT);

    // Pitch: the horizon moves focal * tan(pitch) down when looking up.
    double pitch = posed ? fmax(-MAX_PITCH_DEG, fmin(MAX_PITCH_DEG, head_pitch * 180.0 / M_PI)) * M_PI / 180.0 : 0;
    int cy = h / 2 + (int)lround(focal * tan(pitch) / py);

    // The weapon (task 03.5): placed over the 2D panel exactly as the original places it in a
    // full-width view window, which sits above the status bar: same size relative to the panel, the
    // same bottom edge, and clipped at the bottom of that window (the top of the status bar).
    // Otherwise it would be drawn for the whole eye's view and end up behind the status bar. A
    // reduced view size doesn't matter: in stereo the 3D view always fills the eye's view.
    {
        float panel_w, panel_h;
        I_PanelFraction(&panel_w, &panel_h);
        double half_rows = focal * half_tan / aspect / py; // half the eye's view, in rows
        double cols_per_px = panel_w * 2 * focal * half_tan / SCREENWIDTH; // eye columns per 2D pixel
        int window_h = viewheight == SCREENHEIGHT ? SCREENHEIGHT : SCREENHEIGHT - ST_HEIGHT;
        double s = cols_per_px; // a full-width window draws the weapon at one 2D pixel per pixel
#define PANEL_ROW(r) (h / 2.0 + half_rows * panel_h * (2.0 * (r) / SCREENHEIGHT - 1))
        r_weaponscale = (fixed_t)lround(s * FRACUNIT);
        r_weaponcentery = (int)lround(PANEL_ROW(window_h / 2.0 + 100) - 100 * s);
        r_weaponbottom = (int)lround(PANEL_ROW(window_h));
        r_weaponbottom = r_weaponbottom > h ? h : r_weaponbottom;
#undef PANEL_ROW
    }

    swap_context(&vanilla_ctx, 1);
    if (w != built.w || h != built.h || fov != built.fov || shift != built.shift || base_w != built.base_w) {
        for (int e = 0; e < 2; e++) {
            setup_eye(eye_buf[e], w, h, fov, e ? shift : -shift, base_w);
            swap_context(&eye_ctx[e], 1);
        }
        built.w = w;
        built.h = h;
        built.fov = fov;
        built.shift = shift;
        built.base_w = base_w;
    }
    for (int e = 0; e < 2; e++) {
        swap_context(&eye_ctx[e], 0);
        if (centery != cy) {
            set_centery(cy);
            swap_context(&eye_ctx[e], 1);
        }
        r_eyeoffset = (fixed_t)lround((e ? half_ipd : -half_ipd) * FRACUNIT);
        r_headyaw = head_turn;
        R_RenderPlayerView(player);
    }
    r_eyeoffset = 0;
    r_headyaw = 0;
    r_weaponscale = 0;
    swap_context(&vanilla_ctx, 0);

    for (int y = 0; y < viewheight; y++)
        memset(screens[0] + (viewwindowy + y) * SCREENWIDTH + viewwindowx, KEY, scaledviewwidth);
    frame_is_stereo = true;
    frame = (d3_stereo_frame_t){
        .view = {eye_buf[0], eye_buf[1]},
        .view_w = w,
        .view_h = h,
        .tan_w = (float)(w / 2 / focal),
        .tan_h = (float)(h * py / 2 / focal),
        .posed = posed,
        .pose_yaw = head_yaw,
        .pose_pitch = (float)pitch,
    };
}

void D3_RenderPlayerView(player_t *player)
{
    // Task 03.4: between tics, render an interpolated state; the real one is back afterwards.
    fixed_t frac = D3_InterpFrac();
    D3_InterpBegin(frac);
    render_view(player, frac);
    D3_InterpEnd();
}

static boolean shown_stereo; // the last frame shown had a 3D view

// Task 03.5: tics to fade the old screen out and the new one in.
#define FADE_OUT_TICS 8
#define FADE_IN_TICS 12

boolean D3_FadeWipe(void)
{
    if (!I_FadeWipes())
        return false;
    boolean new_stereo = frame_is_stereo;
    // The old screen's views are still in the eye buffers unless the new screen rendered its own;
    // then there is nothing to fade out from, and it starts black.
    boolean old_stereo = shown_stereo && !new_stereo;
    fixed_t out = shown_stereo && new_stereo ? 0 : FADE_OUT_TICS * FRACUNIT;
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
        frame_is_stereo = fading_in ? new_stereo : old_stereo;
        I_SetBrightness(fading_in ? (float)(t - out) / in : 1.0f - (float)t / out);
        I_FinishUpdate();
    }
    I_SetBrightness(1.0f);
    memcpy(screens[0], screens[3], SCREENWIDTH * SCREENHEIGHT);
    frame_is_stereo = false;
    return true;
}

boolean D3_StereoFrame(d3_stereo_frame_t *f)
{
    shown_stereo = frame_is_stereo;
    if (!frame_is_stereo)
        return false;
    frame_is_stereo = false;

    // What 2D drawing left alone lets the 3D view through: the key in the view window, and the
    // border around a reduced view where it still equals the back screen (screens[1]).
    memcpy(overlay, screens[0], sizeof overlay);
    int border_rows = scaledviewwidth != SCREENWIDTH ? SCREENHEIGHT - ST_HEIGHT : 0;
    for (int y = 0; y < SCREENHEIGHT; y++) {
        boolean in_rows = y >= viewwindowy && y < viewwindowy + viewheight;
        for (int x = 0; x < SCREENWIDTH; x++) {
            int i = y * SCREENWIDTH + x;
            if (in_rows && x >= viewwindowx && x < viewwindowx + scaledviewwidth)
                mask[i] = screens[0][i] != KEY;
            else if (y < border_rows)
                mask[i] = screens[0][i] != screens[1][i];
            else
                mask[i] = 1;
        }
    }
    *f = frame;
    f->overlay = overlay;
    f->mask = mask;
    return true;
}
