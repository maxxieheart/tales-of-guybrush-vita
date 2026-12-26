/* PC backend, window part: SDL2 window + OpenGL context and input (platform.h, "window + OpenGL
   context"). Drawing goes through gfx_gl.c / gl_api.c, the same code the Vita uses with vitaGL.
   Sound is separate (plat_audio_sdl.c). */
#include "platform.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl_api.h"

static SDL_Window   *g_win;
static SDL_GLContext g_gl;
int plat_video_init(const char *title, int w, int h)
{
    SDL_SetMainReady();   /* main() is our own, not SDL_main */
    /* TOMI_WINDOW=<w>x<h>: another window size (automated runs with a software OpenGL: small is fast) */
    const char *size = getenv("TOMI_WINDOW");
    if (size && sscanf(size, "%dx%d", &w, &h) != 2) plat_log(PLAT_LOG_WARN, "TOMI_WINDOW: not <w>x<h>");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        plat_log(PLAT_LOG_ERROR, "SDL_Init: %s", SDL_GetError());
        return -1;
    }
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);     /* (the fog's share, for the shadows) */
    /* TOMI_HIDDEN_WINDOW=1: no window on screen (automated runs that only save a picture) */
    const char *hide = getenv("TOMI_HIDDEN_WINDOW");
    Uint32 wflags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (hide && *hide && *hide != '0') wflags |= SDL_WINDOW_HIDDEN;
    g_win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, wflags);
    if (!g_win) { plat_log(PLAT_LOG_ERROR, "SDL_CreateWindow: %s", SDL_GetError()); return -1; }
    g_gl = SDL_GL_CreateContext(g_win);
    if (!g_gl) { plat_log(PLAT_LOG_ERROR, "SDL_GL_CreateContext: %s", SDL_GetError()); return -1; }
    SDL_GL_SetSwapInterval(1);
    if (gl_api_load(SDL_GL_GetProcAddress) != 0) return -1;   /* OpenGL 2 functions (gl_api.h) */
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
    return 0;
}

void plat_video_shutdown(void)
{
    if (g_gl) SDL_GL_DeleteContext(g_gl);
    if (g_win) SDL_DestroyWindow(g_win);
    g_gl = NULL;
    g_win = NULL;
    SDL_Quit();
}

void plat_video_drawable_size(int *w, int *h) { SDL_GL_GetDrawableSize(g_win, w, h); }

/* SDL key -> Windows virtual-key code (0: none) */
static int vk_of(SDL_Keycode k)
{
    if (k >= 'a' && k <= 'z') return k - 'a' + 'A';
    if (k >= '0' && k <= '9') return k;
    if (k >= SDLK_F1 && k <= SDLK_F12) return 112 + (k - SDLK_F1);
    switch (k) {
    case SDLK_BACKSPACE: return 8;  case SDLK_TAB: return 9;     case SDLK_RETURN: return 13;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return 16;  case SDLK_LCTRL: case SDLK_RCTRL: return 17;
    case SDLK_LALT: case SDLK_RALT: return 18;      case SDLK_ESCAPE: return 27;
    case SDLK_SPACE: return 32;     case SDLK_PAGEUP: return 33;  case SDLK_PAGEDOWN: return 34;
    case SDLK_END: return 35;       case SDLK_HOME: return 36;    case SDLK_LEFT: return 37;
    case SDLK_UP: return 38;        case SDLK_RIGHT: return 39;   case SDLK_DOWN: return 40;
    case SDLK_DELETE: return 46;
    default: return 0;
    }
}

int plat_poll_events(PlatEvent *out, int max)
{
    SDL_Event e;
    int n = 0, w = 1, h = 1;
    if (g_win) SDL_GetWindowSize(g_win, &w, &h);
    while (n < max && SDL_PollEvent(&e)) {
        PlatEvent *o = &out[n];
        memset(o, 0, sizeof *o);
        switch (e.type) {
        case SDL_QUIT: o->type = PLAT_EV_QUIT; n++; break;
        case SDL_MOUSEMOTION:
            o->type = PLAT_EV_MOVE; o->x = (float)e.motion.x / w; o->y = (float)e.motion.y / h; n++; break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            if (e.button.button != SDL_BUTTON_LEFT && e.button.button != SDL_BUTTON_RIGHT && e.button.button != SDL_BUTTON_MIDDLE) break;
            o->type = e.type == SDL_MOUSEBUTTONDOWN ? PLAT_EV_DOWN : PLAT_EV_UP;
            o->x = (float)e.button.x / w; o->y = (float)e.button.y / h;
            o->button = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : 2;
            o->clicks = e.button.clicks;
            n++; break;
        case SDL_MOUSEWHEEL: {
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            if (!e.wheel.y) break;
            o->type = PLAT_EV_WHEEL; o->button = e.wheel.y > 0 ? 1 : -1;
            o->x = (float)mx / w; o->y = (float)my / h; n++; break;
        }
        case SDL_KEYDOWN: case SDL_KEYUP:
            if (e.key.repeat) break;
            o->key = vk_of(e.key.keysym.sym);
            if (!o->key) break;
            o->type = e.type == SDL_KEYDOWN ? PLAT_EV_KEY_DOWN : PLAT_EV_KEY_UP; n++; break;
        default: break;
        }
    }
    return n;
}

void plat_poll_input(PlatInput *in)
{
    SDL_Event e;
    in->confirm = 0;
    in->next = 0;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: in->quit = 1; break;
        case SDL_KEYDOWN:
            if (e.key.repeat) break;
            if (e.key.keysym.sym == SDLK_ESCAPE) in->quit = 1;
            if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE) in->confirm = 1;
            if (e.key.keysym.sym == SDLK_TAB) in->next = 1;
            break;
        case SDL_MOUSEBUTTONDOWN: in->confirm = 1; break;
        case SDL_CONTROLLERBUTTONDOWN:
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A) in->confirm = 1;
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_Y) in->next = 1;
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_START) in->quit = 1;
            break;
        case SDL_CONTROLLERDEVICEADDED: SDL_GameControllerOpen(e.cdevice.which); break;
        }
    }
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    in->left = k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A];
    in->right = k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D];
    in->up = k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W];
    in->down = k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S];
    in->raise = k[SDL_SCANCODE_E] || k[SDL_SCANCODE_PAGEUP];
    in->lower = k[SDL_SCANCODE_Q] || k[SDL_SCANCODE_PAGEDOWN];
    in->fast = k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT];
}

void plat_video_interval(int n) { SDL_GL_SetSwapInterval(n); }
void plat_video_present(void) { SDL_GL_SwapWindow(g_win); }

void plat_video_memory_line(char *buf, size_t n) { if (n) buf[0] = 0; }
size_t plat_video_memory_free(void)
{   /* (tests: TOMI_VIDEO_FREE=megabytes) */
    static size_t mb = 0;
    if (!mb) { const char *v = getenv("TOMI_VIDEO_FREE"); mb = v && atoi(v) > 0 ? (size_t)atoi(v) : 1024; }
    return mb << 20;
}
void plat_video_ram_first(int on) { (void)on; }
float plat_first_start_step(void) { return -1.0f; }

/* ---- the game's pad (platform.h PlatPad) ---------------------------------------------- */

static float pad_axis(Sint16 v, int flip)
{
    float f = v / 32767.0f;
    if (f < -1.0f) f = -1.0f;
    return flip ? -f : f;
}

void plat_video_sync(void) {}   /* (the Vita waits for its GPU here) */

/* a radial dead zone (XInput's suggested 7849 / 32767 for the left stick, about 0.24), the rest
   scaled back to 0 .. 1 */
static void dead_zone(float *x, float *y)
{
    float m = sqrtf(*x * *x + *y * *y);
    const float dz = 0.24f;
    if (m < dz) { *x = *y = 0.0f; return; }
    float s = (m > 1.0f ? 1.0f : m);
    s = (s - dz) / (1.0f - dz) / m;
    *x *= s; *y *= s;
}

int plat_back_touch;

void plat_poll_pad(PlatPad *p)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) p->quit = 1;
        else if (e.type == SDL_CONTROLLERDEVICEADDED) SDL_GameControllerOpen(e.cdevice.which);
    }
    uint32_t h = 0;
    float ax[4] = { 0, 0, 0, 0 };
    /* the keyboard, as Vita3K lays out the Vita's buttons */
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    if (k[SDL_SCANCODE_X] || k[SDL_SCANCODE_SPACE]) h |= 1u << PAD_A;
    if (k[SDL_SCANCODE_C]) h |= 1u << PAD_B;
    if (k[SDL_SCANCODE_Z]) h |= 1u << PAD_X;
    if (k[SDL_SCANCODE_V]) h |= 1u << PAD_Y;
    if (k[SDL_SCANCODE_Q]) h |= 1u << PAD_LTRIG;
    if (k[SDL_SCANCODE_E]) h |= 1u << PAD_RTRIG;
    if (k[SDL_SCANCODE_U]) h |= 1u << PAD_WHITE;
    if (k[SDL_SCANCODE_O]) h |= 1u << PAD_BLACK;
    if (k[SDL_SCANCODE_F]) h |= 1u << PAD_LTHUMB;
    if (k[SDL_SCANCODE_H]) h |= 1u << PAD_RTHUMB;
    if (k[SDL_SCANCODE_RETURN]) h |= 1u << PAD_START;
    if (k[SDL_SCANCODE_RSHIFT] || k[SDL_SCANCODE_BACKSPACE]) h |= 1u << PAD_BACK;
    if (k[SDL_SCANCODE_UP]) h |= 1u << PAD_UP;
    if (k[SDL_SCANCODE_DOWN]) h |= 1u << PAD_DOWN;
    if (k[SDL_SCANCODE_LEFT]) h |= 1u << PAD_LEFT;
    if (k[SDL_SCANCODE_RIGHT]) h |= 1u << PAD_RIGHT;
    ax[0] = (float)(k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A]);
    ax[1] = (float)(k[SDL_SCANCODE_W] - k[SDL_SCANCODE_S]);
    ax[2] = (float)(k[SDL_SCANCODE_L] - k[SDL_SCANCODE_J]);
    ax[3] = (float)(k[SDL_SCANCODE_I] - k[SDL_SCANCODE_K]);
    /* the first game controller (Xbox layout) */
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) continue;
        SDL_GameController *gc = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!gc) gc = SDL_GameControllerOpen(i);
        if (!gc) continue;
        static const struct { int sdl, pad; } B[] = {
            { SDL_CONTROLLER_BUTTON_A, PAD_A }, { SDL_CONTROLLER_BUTTON_B, PAD_B },
            { SDL_CONTROLLER_BUTTON_X, PAD_X }, { SDL_CONTROLLER_BUTTON_Y, PAD_Y },
            { SDL_CONTROLLER_BUTTON_BACK, PAD_BACK }, { SDL_CONTROLLER_BUTTON_START, PAD_START },
            { SDL_CONTROLLER_BUTTON_LEFTSTICK, PAD_LTHUMB }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, PAD_RTHUMB },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PAD_WHITE }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PAD_BLACK },
            { SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_DOWN },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_RIGHT } };
        for (size_t b = 0; b < sizeof B / sizeof B[0]; b++)
            if (SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)B[b].sdl)) h |= 1u << B[b].pad;
        if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) h |= 1u << PAD_LTRIG;
        if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000) h |= 1u << PAD_RTRIG;
        float lx = pad_axis(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX), 0);
        float ly = pad_axis(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY), 1);
        float rx = pad_axis(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX), 0);
        float ry = pad_axis(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY), 1);
        dead_zone(&lx, &ly);
        dead_zone(&rx, &ry);
        if (lx || ly) { ax[0] = lx; ax[1] = ly; }
        if (rx || ry) { ax[2] = rx; ax[3] = ry; }
        break;
    }
    p->held = h;
    memcpy(p->axis, ax, sizeof ax);
    p->connected = 1;
}
