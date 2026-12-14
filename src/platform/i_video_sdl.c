// Video and input (replaces linuxdoom-1.10/i_video.c): SDL3 window with a GLES 3 context. The
// 8-bit frame is uploaded as an index texture and turned into colour by a palette lookup in the
// shader, so palette flashes (I_SetPalette) cost nothing.
//
// Options: -window (default) or -fullscreen, -1 .. -6 window scale, -headless (no window; for
// tests). DOOM3D_SCREENSHOT=file.png writes frame DOOM3D_SCREENSHOT_FRAME (default 60) as PNG and
// quits, so output can be checked without looking at the screen. Alt+Enter toggles fullscreen.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d_main.h"
#include "doomdef.h"
#include "doomstat.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "v_video.h"

// After the DOOM headers: <stdbool.h> (via SDL) then redefines true/false as macros with the
// same values as DOOM's boolean enum, instead of breaking the enum definition.
#include <GLES3/gl3.h>
#include <SDL3/SDL.h>

#include "stb_image_write.h"

// Vanilla DOOM was shown at 320x200 on a 4:3 screen: pixels 1.2 times taller than wide.
#define DISPLAY_HEIGHT 240

static boolean headless;
static SDL_Window *window;
static SDL_GLContext glctx;
static GLuint program, vao, screen_tex, palette_tex;
static byte palette_rgba[256 * 4];
static boolean palette_dirty = true;
static boolean mouse_grabbed;
static boolean keys_down[256];
static int mouse_buttons;
static float mouse_dx, mouse_dy;
static const char *shot_path;
static int shot_frame = 60, frame_count;

static const char *vertex_src =
    "#version 300 es\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "    uv = vec2(p.x, 1.0 - p.y);\n"  // row 0 of the frame at the top
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char *fragment_src =
    "#version 300 es\n"
    "precision mediump float;\n"
    "uniform sampler2D screen;\n"
    "uniform sampler2D palette;\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    int index = int(texture(screen, uv).r * 255.0 + 0.5);\n"
    "    color = texelFetch(palette, ivec2(index, 0), 0);\n"
    "}\n";

static GLuint compile(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        I_Error("Shader compile error: %s", log);
    }
    return s;
}

static void init_gl(void)
{
    program = glCreateProgram();
    glAttachShader(program, compile(GL_VERTEX_SHADER, vertex_src));
    glAttachShader(program, compile(GL_FRAGMENT_SHADER, fragment_src));
    glLinkProgram(program);
    GLint ok;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
        I_Error("Shader link error");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "screen"), 0);
    glUniform1i(glGetUniformLocation(program, "palette"), 1);

    glGenVertexArrays(1, &vao);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);

    GLuint tex[2];
    glGenTextures(2, tex);
    screen_tex = tex[0];
    palette_tex = tex[1];
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, screen_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, SCREENWIDTH, SCREENHEIGHT, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, palette_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
}

void I_InitGraphics(void)
{
    static boolean initialized;
    if (initialized)
        return;
    initialized = true;

    shot_path = getenv("DOOM3D_SCREENSHOT");
    const char *frame = getenv("DOOM3D_SCREENSHOT_FRAME");
    if (frame)
        shot_frame = atoi(frame);

    headless = M_CheckParm("-headless") != 0;
    if (headless)
        return;

    if (!SDL_Init(SDL_INIT_VIDEO))
        I_Error("SDL_Init(VIDEO) failed: %s", SDL_GetError());

    int scale = 3;
    for (int s = 1; s <= 6; s++) {
        char opt[4] = {'-', (char)('0' + s), 0};
        if (M_CheckParm(opt))
            scale = s;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (M_CheckParm("-fullscreen"))
        flags |= SDL_WINDOW_FULLSCREEN;
    window = SDL_CreateWindow("DOOM 3D", SCREENWIDTH * scale, DISPLAY_HEIGHT * scale, flags);
    if (!window)
        I_Error("SDL_CreateWindow failed: %s", SDL_GetError());
    glctx = SDL_GL_CreateContext(window);
    if (!glctx)
        I_Error("SDL_GL_CreateContext failed: %s", SDL_GetError());
    SDL_GL_MakeCurrent(window, glctx);
    SDL_GL_SetSwapInterval(1);

    init_gl();
}

void I_ShutdownGraphics(void)
{
    if (mouse_grabbed && window)
        SDL_SetWindowRelativeMouseMode(window, false);
    if (glctx)
        SDL_GL_DestroyContext(glctx);
    if (window)
        SDL_DestroyWindow(window);
    glctx = NULL;
    window = NULL;
}

void I_SetPalette(byte *palette)
{
    for (int i = 0; i < 256; i++) {
        palette_rgba[i * 4 + 0] = gammatable[usegamma][*palette++];
        palette_rgba[i * 4 + 1] = gammatable[usegamma][*palette++];
        palette_rgba[i * 4 + 2] = gammatable[usegamma][*palette++];
        palette_rgba[i * 4 + 3] = 255;
    }
    palette_dirty = true;
}

void I_UpdateNoBlit(void) {}

void I_ReadScreen(byte *scr)
{
    memcpy(scr, screens[0], SCREENWIDTH * SCREENHEIGHT);
}

// Writes the frame as PNG: the real window contents when there is a window, otherwise the 8-bit
// frame through the palette.
static void write_screenshot(int w, int h)
{
    boolean ok;
    if (headless) {
        byte *rgb = malloc(SCREENWIDTH * SCREENHEIGHT * 3);
        for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; i++)
            memcpy(rgb + i * 3, palette_rgba + screens[0][i] * 4, 3);
        ok = stbi_write_png(shot_path, SCREENWIDTH, SCREENHEIGHT, 3, rgb, SCREENWIDTH * 3);
        free(rgb);
    } else {
        byte *rgba = malloc((size_t)w * h * 4);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        stbi_flip_vertically_on_write(1);
        ok = stbi_write_png(shot_path, w, h, 4, rgba, w * 4);
        free(rgba);
    }
    printf("Screenshot %s: %s\n", shot_path, ok ? "saved" : "FAILED");
    I_Quit();
}

static void update_mouse_grab(void)
{
    boolean want = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) && gamestate == GS_LEVEL &&
                   !menuactive && !paused && !demoplayback;
    if (want != mouse_grabbed) {
        SDL_SetWindowRelativeMouseMode(window, want);
        mouse_grabbed = want;
        mouse_dx = mouse_dy = 0;
    }
}

void I_FinishUpdate(void)
{
    frame_count++;
    if (headless) {
        if (shot_path && frame_count == shot_frame)
            write_screenshot(0, 0);
        return;
    }

    update_mouse_grab();

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, screen_tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCREENWIDTH, SCREENHEIGHT, GL_RED, GL_UNSIGNED_BYTE, screens[0]);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, palette_tex);
    if (palette_dirty) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, palette_rgba);
        palette_dirty = false;
    }

    // Letterbox to 4:3 so the picture keeps its original proportions.
    int w, h;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    int vw = w, vh = w * DISPLAY_HEIGHT / SCREENWIDTH;
    if (vh > h) {
        vh = h;
        vw = h * SCREENWIDTH / DISPLAY_HEIGHT;
    }
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport((w - vw) / 2, (h - vh) / 2, vw, vh);
    glUseProgram(program);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    if (shot_path && frame_count == shot_frame)
        write_screenshot(w, h);
    SDL_GL_SwapWindow(window);
}

void I_StartFrame(void) {}

static int translate_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_RIGHT: return KEY_RIGHTARROW;
    case SDLK_LEFT: return KEY_LEFTARROW;
    case SDLK_UP: return KEY_UPARROW;
    case SDLK_DOWN: return KEY_DOWNARROW;
    case SDLK_ESCAPE: return KEY_ESCAPE;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return KEY_ENTER;
    case SDLK_TAB: return KEY_TAB;
    case SDLK_F1: return KEY_F1;
    case SDLK_F2: return KEY_F2;
    case SDLK_F3: return KEY_F3;
    case SDLK_F4: return KEY_F4;
    case SDLK_F5: return KEY_F5;
    case SDLK_F6: return KEY_F6;
    case SDLK_F7: return KEY_F7;
    case SDLK_F8: return KEY_F8;
    case SDLK_F9: return KEY_F9;
    case SDLK_F10: return KEY_F10;
    case SDLK_F11: return KEY_F11;
    case SDLK_F12: return KEY_F12;
    case SDLK_BACKSPACE:
    case SDLK_DELETE: return KEY_BACKSPACE;
    case SDLK_PAUSE: return KEY_PAUSE;
    case SDLK_EQUALS:
    case SDLK_KP_PLUS: return KEY_EQUALS;
    case SDLK_MINUS:
    case SDLK_KP_MINUS: return KEY_MINUS;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT: return KEY_RSHIFT;
    case SDLK_LCTRL:
    case SDLK_RCTRL: return KEY_RCTRL;
    case SDLK_LALT:
    case SDLK_RALT:
    case SDLK_LGUI:
    case SDLK_RGUI: return KEY_RALT;
    default:
        // SDL keycodes for printable keys are the unshifted ASCII characters, as DOOM expects.
        return (key >= ' ' && key <= '~') ? (int)key : 0;
    }
}

static void post_key(evtype_t type, int key)
{
    event_t ev = {.type = type, .data1 = key};
    keys_down[key & 0xff] = type == ev_keydown;
    D_PostEvent(&ev);
}

static void post_mouse(int dx, int dy)
{
    event_t ev = {.type = ev_mouse, .data1 = mouse_buttons, .data2 = dx, .data3 = dy};
    D_PostEvent(&ev);
}

static void release_all_keys(void)
{
    for (int k = 0; k < 256; k++)
        if (keys_down[k])
            post_key(ev_keyup, k);
    if (mouse_buttons) {
        mouse_buttons = 0;
        post_mouse(0, 0);
    }
}

void I_StartTic(void)
{
    if (headless)
        return;

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
            I_Quit();
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)) {
                boolean fs = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
                SDL_SetWindowFullscreen(window, !fs);
                break;
            }
            int key = translate_key(e.key.key);
            if (key)
                post_key(e.type == SDL_EVENT_KEY_DOWN ? ev_keydown : ev_keyup, key);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            // Same bit layout as the X11 version: left 1, middle 2, right 4.
            int bit = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2
                    : e.button.button == SDL_BUTTON_RIGHT ? 4 : 0;
            if (!bit)
                break;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                mouse_buttons |= bit;
            else
                mouse_buttons &= ~bit;
            post_mouse(0, 0);
            break;
        }
        case SDL_EVENT_MOUSE_MOTION:
            if (mouse_grabbed) {
                mouse_dx += e.motion.xrel;
                mouse_dy += e.motion.yrel;
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            release_all_keys();
            break;
        default:
            break;
        }
    }

    // One motion event per tic, scaled by 4 like the X11 version; keep the fractional rest.
    int dx = (int)(mouse_dx * 4), dy = (int)(mouse_dy * 4);
    if (dx || dy) {
        mouse_dx -= dx / 4.0f;
        mouse_dy -= dy / 4.0f;
        post_mouse(dx, -dy);
    }
}
