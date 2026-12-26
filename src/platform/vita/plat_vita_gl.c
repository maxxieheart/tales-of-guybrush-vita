/* PS Vita backend, window part: vitaGL on the 960x544 screen + the buttons (platform.h,
   "window + OpenGL context"). Drawing goes through gfx_gl.c, the same code as on the PC.
   vitaGL builds its fixed-function shaders at run time with the system's shader compiler,
   so ur0:data/libshacccg.suprx must be installed (docs/vita-testing.md). */
#include "platform.h"
#include "gfx_gl.h"

#include <psp2/kernel/sysmem.h>
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/touch.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vitaGL.h>
#include <vitashark.h>

static void cache_dirs_begin(const char *root);   /* (below, with plat_first_start_step) */
#ifdef TOMI_VITAGL_HOOKS
GLboolean vglTomiFinish(uint32_t limit_us);       /* tools/vita/vitagl_tomi.patch (see plat_video_sync) */
#endif

#define SCREEN_W 960
#define SCREEN_H 544

/* The programs for the pixels in the graphics chip's lower precision, enough for colours and much quicker (vitaGL has one setting for all its
   programs, and the corners' places need the full one): vitaGL's call of the compiler goes through here (--wrap, CMakeLists.txt) */
int plat_full_precision;            /* game.txt "full-precision" (tests) */
SceGxmProgram *__real_shark_compile_shader_extended(const char *src, uint32_t *size, shark_type type, shark_opt opt, int32_t math, int32_t precision, int32_t ints);
SceGxmProgram *__wrap_shark_compile_shader_extended(const char *src, uint32_t *size, shark_type type, shark_opt opt, int32_t math, int32_t precision, int32_t ints)
{
    if (type == SHARK_FRAGMENT_SHADER && !plat_full_precision) { opt = SHARK_OPT_UNSAFE; math = precision = ints = 1; }
    return __real_shark_compile_shader_extended(src, size, type, opt, math, precision, ints);
}

static int      g_ready;
static int      g_screen_w = SCREEN_W, g_screen_h = SCREEN_H;   /* the drawing's size (res-720.txt: smaller) */
static int      g_nosync;   /* no-sync.txt: no wait for the GPU before a frame's drawing (a test) */
static int      g_sleep_wait;   /* gpu-wait-sleep.txt: that wait with sceGxmFinish, as before (plat_video_sync) */
static uint32_t g_prev_buttons;

int plat_video_init(const char *title, int w, int h)
{
    (void)title; (void)w; (void)h;
    if (g_ready) return 0;
    /* 8 MB pool for vitaGL's immediate-mode / client-array copies; other memory on demand.
       vglInit* returns GL_FALSE also when it only fell back to smaller pools (sheep-vita),
       so the result is logged, not treated as failure. */
    /* the physically contiguous memory (26 MB) is left alone: vitaGL never used it, and the films' decoder needs it
       (movie_vita.c). The last size is the system dialogs' (as vglInitExtended). */
    /* GXM's per-frame buffers, larger than its defaults: with the PC files a frame of the opening has
       ~300 draws and ~80 k triangles (iPad files: ~100 / ~35 k), and the screen showed tiles of an
       earlier frame and half-drawn rain - the parameter buffer (triangles binned per screen tile;
       16 MB default) and the vertex ring (each draw's constants, ~5 KB with the bone table; 2 MB
       default) overflowing. 32 / 8 / 1 / 0.25 MB here; <data root>/gxm.txt ("param vertex
       fragment vdm", in KB) overrides them (tests). */
    {
        unsigned param = 32u << 10, vertex = 8u << 10, fragment = 1u << 10, vdm = 256;
        char path[600];
        snprintf(path, sizeof path, "%s/gxm.txt", plat_data_root());
        FILE *f = fopen(path, "r");
        if (f) {
            unsigned a = 0, b = 0, c = 0, d = 0;
            if (fscanf(f, "%u %u %u %u", &a, &b, &c, &d) >= 1) {
                if (a) param = a;
                if (b) vertex = b;
                if (c) fragment = c;
                if (d) vdm = d;
            }
            fclose(f);
        }
        vglSetParamBufferSize(param << 10);
        vglSetVertexBufferSize(vertex << 10);
        vglSetFragmentBufferSize(fragment << 10);
        vglSetVDMBufferSize(vdm << 10);
        plat_log(PLAT_LOG_INFO, "GXM buffers: parameter %u KB, vertex ring %u KB, fragment ring %u KB, VDM ring %u KB%s",
                 param, vertex, fragment, vdm, f ? " (gxm.txt)" : "");
    }
    /* tests: double-buffer.txt = two screen buffers instead of vitaGL's three; no-sync.txt = no
       wait for the GPU before a frame's drawing (plat_video_sync) */
    {
        char path[600];
        snprintf(path, sizeof path, "%s/double-buffer.txt", plat_data_root());
        FILE *f = fopen(path, "r");
        if (f) { fclose(f); vglUseTripleBuffering(GL_FALSE); plat_log(PLAT_LOG_INFO, "double-buffer.txt: two screen buffers"); }
        snprintf(path, sizeof path, "%s/no-sync.txt", plat_data_root());
        f = fopen(path, "r");
        if (f) { fclose(f); g_nosync = 1; plat_log(PLAT_LOG_INFO, "no-sync.txt: no wait for the GPU before drawing"); }
        snprintf(path, sizeof path, "%s/gpu-wait-sleep.txt", plat_data_root());
        f = fopen(path, "r");
        if (f) { fclose(f); g_sleep_wait = 1; }
#ifndef TOMI_VITAGL_HOOKS
        g_sleep_wait = 1;
#endif
        plat_log(PLAT_LOG_INFO, "GPU wait: %s", g_sleep_wait ? "sleeping until the chip's signal (glFinish)" : "looking at the chip's counter");
    }
    /* msaa.txt: smoothed edges, 4 samples a pixel (58 fps against 60 there); off
       until measured here. msaa.txt holding "2": 2 samples. */
    SceGxmMultisampleMode msaa = SCE_GXM_MULTISAMPLE_NONE;
    {
        char path[600];
        snprintf(path, sizeof path, "%s/msaa.txt", plat_data_root());
        FILE *f = fopen(path, "r");
        if (f) {
            int n = 4;
            if (fscanf(f, "%d", &n) != 1) n = 4;
            fclose(f);
            msaa = n == 2 ? SCE_GXM_MULTISAMPLE_2X : SCE_GXM_MULTISAMPLE_4X;
            plat_log(PLAT_LOG_INFO, "msaa.txt: %d samples a pixel", n == 2 ? 2 : 4);
        }
    }
    {   /* vitaGL's shader cache (our build has HAVE_SHADER_CACHE - CMakeLists.txt; the SDK's ignores this):
           its own folder name reads the title id into 12 bytes unterminated - "TOMI00001" and garbage,
           no folder, nothing kept (Vita3K, 2026-12-17) - so the folder is given */
        char path[600];
        snprintf(path, sizeof path, "%s/vgl_shader_cache", plat_shared_data_root());
        vglSetShaderCachePath(path);
        cache_dirs_begin(path);
    }
    {   /* the size the game draws at: the screen's 960 x 544, or a smaller one the Vita's display scales up
           for nothing - fewer pixels for the GPU, the frame's bigger part (60 fps wanted, 2026-12-21).
           res-720.txt: 720 x 408 (56 % of the pixels), res-640.txt: 640 x 368 (45 %) */
        char path[600];
        snprintf(path, sizeof path, "%s/res-720.txt", plat_data_root());
        FILE *f = fopen(path, "r");
        if (f) { fclose(f); g_screen_w = 720; g_screen_h = 408; }
        snprintf(path, sizeof path, "%s/res-640.txt", plat_data_root());
        f = fopen(path, "r");
        if (f) { fclose(f); g_screen_w = 640; g_screen_h = 368; }
        if (plat_resolution_chosen() == 1 && g_screen_w == SCREEN_W) { g_screen_w = 720; g_screen_h = 408; }   /* (Settings) */
        plat_log(PLAT_LOG_INFO, "drawing at %d x %d", g_screen_w, g_screen_h);
    }
    GLboolean full = vglInitWithCustomThreshold(0x800000, g_screen_w, g_screen_h, 0x1000000, 0, 0x10000000, 0x8C6000, msaa);
    plat_log(PLAT_LOG_INFO, "vitaGL started%s", full ? "" : " (with smaller memory pools)");
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);   /* the sticks too (plat_poll_pad) */
    sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    g_ready = 1;
    return 0;
}

/* vitaGL has no shut-down call: it stays up until the app exits (plat_video_init again
   is then a no-op). */
void plat_video_shutdown(void) {}

void plat_video_drawable_size(int *w, int *h) { *w = g_screen_w; *h = g_screen_h; }

/* Settings' "Resolution" (platform.h): resolution.txt in the save folder, "performance" or "full" */
static int g_res_choice = -1;
int plat_resolution_chosen(void)
{
    if (g_res_choice < 0) {
        size_t n = 0;
        char *d = (char *)plat_save_read("resolution.txt", &n);
        g_res_choice = d && n >= 4 && memcmp(d, "perf", 4) == 0 ? 1 : 0;
        if (d) plat_free(d);
    }
    return g_res_choice;
}
void plat_resolution_choose(int choice)
{
    g_res_choice = choice == 1 ? 1 : 0;
    const char *t = g_res_choice ? "performance\n" : "full\n";
    if (plat_save_write("resolution.txt", t, strlen(t)) != 0) plat_log(PLAT_LOG_WARN, "resolution: cannot write resolution.txt");
    plat_log(PLAT_LOG_INFO, "resolution: %s from the next start (Settings, remembered)", g_res_choice ? "performance (720 x 408)" : "full (960 x 544)");
}

/* The game's input (platform.h PlatEvent): the front touch screen is the mouse (the iPad's own way:
   a tap clicks, a drag walks), the buttons are the PC keys its input maps bind (tmp/snap/imapdump
   .txt: the PC build has no pad "use" - objects are used by clicking them):
     START Esc (menu), SELECT / TRIANGLE I (inventory open / close), CROSS Enter (choose in dialogs,
     the inventory, the menu), SQUARE E (examine the inventory item), L C (combine in the inventory)
     and F4 (the hotspots while held), R Shift (run while held), CIRCLE the right mouse button at the
     last touch (look at what is there; drop the item in hand), the d-pad the arrow keys.
   (on the Vita: X did nothing and the inventory's examine / combine could not be reached.)
   The panel reports 1920 x 1088. */
static int      g_touch_down;
static float    g_touch_x, g_touch_y;
static uint32_t g_event_buttons;

int plat_poll_events(PlatEvent *out, int max)
{
    int n = 0;
    /* every sample since the last frame (the panel samples at 60 Hz, the game polls at 30): a quick tap
       that lands and lifts between two frames is still seen as a press and a release */
    SceTouchData ts[8];
    memset(ts, 0, sizeof ts);
    int got = sceTouchPeek(SCE_TOUCH_PORT_FRONT, ts, 8);
    static uint64_t last_stamp;
    for (int i = 1; i < got; i++)                     /* oldest first, whatever order they come in */
        for (int j = i; j > 0 && ts[j - 1].timeStamp > ts[j].timeStamp; j--) {
            SceTouchData tmp = ts[j]; ts[j] = ts[j - 1]; ts[j - 1] = tmp;
        }
    for (int i = 0; i < got && n + 2 <= max; i++) {
        const SceTouchData *t = &ts[i];
        if (t->timeStamp <= last_stamp) continue;
        last_stamp = t->timeStamp;
        int down = t->reportNum > 0;
        float x = g_touch_x, y = g_touch_y;
        if (down) { x = t->report[0].x / 1920.0f; y = t->report[0].y / 1088.0f; }
        if (down && !g_touch_down) {                          /* the finger lands: there, then press */
            memset(&out[n], 0, sizeof out[n]); out[n].type = PLAT_EV_MOVE; out[n].x = x; out[n].y = y; n++;
            memset(&out[n], 0, sizeof out[n]); out[n].type = PLAT_EV_DOWN; out[n].x = x; out[n].y = y; out[n].clicks = 1; n++;
        } else if (down && g_touch_down && (x != g_touch_x || y != g_touch_y)) {
            memset(&out[n], 0, sizeof out[n]); out[n].type = PLAT_EV_MOVE; out[n].x = x; out[n].y = y; n++;
        } else if (!down && g_touch_down) {                   /* lifted: released where it was */
            memset(&out[n], 0, sizeof out[n]); out[n].type = PLAT_EV_UP; out[n].x = x; out[n].y = y; out[n].clicks = 1; n++;
        }
        g_touch_down = down;
        g_touch_x = x;
        g_touch_y = y;
    }
    /* key < 0: mouse button -key - 1 at the last touch */
    static const struct { uint32_t button; int key; } map[] = {
        { SCE_CTRL_START, 27 }, { SCE_CTRL_CIRCLE, -2 }, { SCE_CTRL_SELECT, 73 }, { SCE_CTRL_TRIANGLE, 73 },
        { SCE_CTRL_CROSS, 13 }, { SCE_CTRL_SQUARE, 69 }, { SCE_CTRL_LTRIGGER, 67 }, { SCE_CTRL_LTRIGGER, 115 },
        { SCE_CTRL_RTRIGGER, 16 },
        { SCE_CTRL_LEFT, 37 }, { SCE_CTRL_UP, 38 }, { SCE_CTRL_RIGHT, 39 }, { SCE_CTRL_DOWN, 40 },
    };
    SceCtrlData pad;
    memset(&pad, 0, sizeof pad);
    sceCtrlPeekBufferPositive(0, &pad, 1);
    uint32_t changed = pad.buttons ^ g_event_buttons;
    for (size_t i = 0; i < sizeof map / sizeof map[0] && n < max; i++) {
        if (!(changed & map[i].button)) continue;
        memset(&out[n], 0, sizeof out[n]);
        const int press = (pad.buttons & map[i].button) != 0;
        if (map[i].key < 0) {
            out[n].type = press ? PLAT_EV_DOWN : PLAT_EV_UP;
            out[n].button = -map[i].key - 1;
            out[n].clicks = 1;
        } else {
            out[n].type = press ? PLAT_EV_KEY_DOWN : PLAT_EV_KEY_UP;
            out[n].key = map[i].key;
        }
        out[n].x = g_touch_x; out[n].y = g_touch_y;
        n++;
    }
    g_event_buttons = pad.buttons;
    return n;
}

void plat_poll_input(PlatInput *in)
{
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    uint32_t pressed = pad.buttons & ~g_prev_buttons;
    g_prev_buttons = pad.buttons;
    in->confirm = (pressed & SCE_CTRL_CROSS) != 0;
    in->next = (pressed & SCE_CTRL_TRIANGLE) != 0;
    if (pressed & (SCE_CTRL_START | SCE_CTRL_CIRCLE)) in->quit = 1;
    in->left = (pad.buttons & SCE_CTRL_LEFT) != 0;
    in->right = (pad.buttons & SCE_CTRL_RIGHT) != 0;
    in->up = (pad.buttons & SCE_CTRL_UP) != 0;
    in->down = (pad.buttons & SCE_CTRL_DOWN) != 0;
    in->raise = (pad.buttons & SCE_CTRL_RTRIGGER) != 0;
    in->lower = (pad.buttons & SCE_CTRL_LTRIGGER) != 0;
    in->fast = (pad.buttons & SCE_CTRL_SQUARE) != 0;
}

void plat_video_interval(int n) { eglSwapInterval(0, n); }
extern volatile int vita_common_dialog_on;    /* (trophy_vita.c) */
void plat_video_present(void)
{
    vglSwapBuffers(vita_common_dialog_on ? GL_TRUE : GL_FALSE);   /* (GL_TRUE: the system draws its dialog) */
    gfx_gl_drawing = 1;
}

/* Before a frame's drawing: until the GPU has finished the last one. With the PC files the GPU
   needs ~80 - 100 ms a frame in the opening and the game handed it one every ~60 ms; vitaGL let a
   screen buffer be shown or reused before its tiles were drawn - the screen showed tiles of an
   earlier frame or half-drawn ones (four test runs on the real Vita: only the run that waited was
   clean). Called after the game's update, so that still overlaps the GPU's work.
   glFinish (sceGxmFinish) sleeps until the chip's signal. Now and then the signal seems not to reach it: seven frames of 494
   to 524 ms in this wait in the Vita's logs of 2026-12-21 to 23 (64 minutes), four of them within ten minutes, with
   nothing new on the screen. So the game looks at the number the chip writes at the end of each scene instead (vglTomiFinish).
   gpu-wait-sleep.txt in the data folder: as before. Not proved: that the signal is what goes missing. If the chip itself
   stood still, frames of ~500 ms in "GPU sync" will still be in the log. */
void plat_video_sync(void)
{
    if (g_nosync) return;
#ifdef TOMI_VITAGL_HOOKS
    if (!g_sleep_wait) {
        static int missed;
        if (!vglTomiFinish(1000000)) {
            plat_log(PLAT_LOG_WARN, "GPU wait: the chip's counter did not come within a second");
            if (++missed == 3) {
                g_sleep_wait = 1;
                plat_log(PLAT_LOG_WARN, "GPU wait: sleeping until the chip's signal from here on");
            }
        }
    } else
#endif
    glFinish();
    gfx_gl_drawing = 0;   /* (pictures may be handed over now: gfx_gl.c upload_begin) */
}

/* vitaGL's cache keeps a shader in <root>/v2/{v,f}/<first hash byte>/: 512 folders, made inside
   vglInit on a first start (~50 s of a black screen on the Vita, 2026-12-18). Only v/00 and
   f/00 are made before it - it then skips its loop - and the rest a few at a time from
   plat_first_start_step, while the game shows how far it is. (2: vitaGL's SHADER_CACHE_MAGIC.) */
static char g_cache_dirs[600];
static int g_cache_dir_next = -1;   /* 1 .. 510: the next folder to make; -1: none to make */

static void cache_dirs_begin(const char *root)
{
    char p[700];
    sceIoMkdir(root, 0777);
    snprintf(g_cache_dirs, sizeof g_cache_dirs, "%s/v2", root);
    sceIoMkdir(g_cache_dirs, 0777);
    snprintf(p, sizeof p, "%s/v", g_cache_dirs); sceIoMkdir(p, 0777);
    snprintf(p, sizeof p, "%s/f", g_cache_dirs); sceIoMkdir(p, 0777);
    SceIoStat st;
    snprintf(p, sizeof p, "%s/f/FF", g_cache_dirs);
    if (sceIoGetstat(p, &st) >= 0) return;   /* (made before) */
    snprintf(p, sizeof p, "%s/v/00", g_cache_dirs); sceIoMkdir(p, 0777);
    snprintf(p, sizeof p, "%s/f/00", g_cache_dirs); sceIoMkdir(p, 0777);
    g_cache_dir_next = 1;
    plat_log(PLAT_LOG_INFO, "shader cache: a first start - its folders are made with a progress bar");
}

float plat_first_start_step(void)
{
    if (g_cache_dir_next < 0) return -1.0f;
    char p[700];
    for (int k = 0; k < 8 && g_cache_dir_next <= 510; k++, g_cache_dir_next++) {
        const int i = g_cache_dir_next <= 255 ? g_cache_dir_next : g_cache_dir_next - 255;
        snprintf(p, sizeof p, "%s/%s/%02X", g_cache_dirs, g_cache_dir_next <= 255 ? "v" : "f", i);
        sceIoMkdir(p, 0777);
    }
    if (g_cache_dir_next > 510) { g_cache_dir_next = -1; plat_log(PLAT_LOG_INFO, "shader cache: folders made"); return 1.0f; }
    return (float)(g_cache_dir_next - 1) / 510.0f;
}

void plat_video_memory_line(char *buf, size_t n)
{
    struct mallinfo mi = mallinfo();
    snprintf(buf, n, "C heap %.1f MB used (arena %.1f MB); vitaGL free: RAM %.1f MB, VRAM %.1f MB, phycont %.1f MB",
             mi.uordblks / 1048576.0, mi.arena / 1048576.0, vglMemFree(VGL_MEM_RAM) / 1048576.0,
             vglMemFree(VGL_MEM_VRAM) / 1048576.0, vglMemFree(VGL_MEM_PHYCONT) / 1048576.0);
}

size_t plat_video_memory_free(void)
{
    return vglMemFree(VGL_MEM_RAM) + vglMemFree(VGL_MEM_VRAM) + vglMemFree(VGL_MEM_PHYCONT);
}

/* vitaGL has no say in this: what is free of the video memory is taken away from it meanwhile */
void plat_video_ram_first(int on)
{
    static void *held[96];
    static int n = 0;
    if (on) {
        /* (a request that finds no room at all makes vitaGL wait for its clean-up, a second each time) */
        if (vglMemFree(VGL_MEM_RAM) < ((size_t)16 << 20)) return;
        size_t s = vglMemFree(VGL_MEM_VRAM);
        while (n < (int)(sizeof held / sizeof held[0]) && s >= 16384) {
            void *p = vglAlloc((uint32_t)s, VGL_MEM_VRAM);
            if (p) held[n++] = p;
            else s = s / 4 * 3;
        }
    } else {
        while (n > 0) vglFree(held[--n]);
    }
}

/* ---- the game's pad (platform.h PlatPad) ---------------------------------------------- */

/* a stick byte (0..255, 128 = centre) to -1 .. 1 */
static float stick(unsigned char v) { float f = ((int)v - 128) / 127.0f; return f < -1.0f ? -1.0f : f > 1.0f ? 1.0f : f; }

/* a radial dead zone (about XInput's 0.24), the rest scaled back to 0 .. 1. Full from 0.85 on: the game runs from 0.9 (below it
   the hero walks), and many Vita sticks do not get to 1 all round */
static void dead_zone(float *x, float *y)
{
    float m = sqrtf(*x * *x + *y * *y);
    const float dz = 0.24f;
    if (m < dz) { *x = *y = 0.0f; return; }
    const float full = 0.85f;
    float s = (m > full ? full : m);
    s = (s - dz) / (full - dz) / m;
    *x *= s; *y *= s;
}

int plat_back_touch;

void plat_poll_pad(PlatPad *p)
{
    SceCtrlData pad, ext;
    memset(&pad, 0, sizeof pad);
    memset(&ext, 0, sizeof ext);
    sceCtrlPeekBufferPositive(0, &pad, 1);           /* the Vita's own buttons and sticks */
    /* a PS TV pad's L1 / R1 / L3 / R3. Only on a PS TV: on a Vita this call gives its own L / R as L1 / R1 as well, so L was the left
       trigger and White (the parry before the bow) and R the right trigger and Black (the jump back with the killing move) */
    static int tv = -1;
    if (tv < 0) tv = sceKernelIsPSVitaTV() > 0;
    if (tv && sceCtrlPeekBufferPositiveExt2(0, &ext, 1) >= 0)
        pad.buttons |= ext.buttons & (SCE_CTRL_L1 | SCE_CTRL_R1 | SCE_CTRL_L3 | SCE_CTRL_R3);
    static const struct { uint32_t sce; int bit; } B[] = {
        { SCE_CTRL_CROSS, PAD_A }, { SCE_CTRL_CIRCLE, PAD_B }, { SCE_CTRL_SQUARE, PAD_X },
        { SCE_CTRL_TRIANGLE, PAD_Y }, { SCE_CTRL_START, PAD_START }, { SCE_CTRL_SELECT, PAD_BACK },
        { SCE_CTRL_UP, PAD_UP }, { SCE_CTRL_DOWN, PAD_DOWN }, { SCE_CTRL_LEFT, PAD_LEFT },
        { SCE_CTRL_RIGHT, PAD_RIGHT },
        { SCE_CTRL_LTRIGGER, PAD_LTRIG }, { SCE_CTRL_RTRIGGER, PAD_RTRIG },   /* the Vita's L / R */
        { SCE_CTRL_L1, PAD_WHITE }, { SCE_CTRL_R1, PAD_BLACK },              /* a PS TV pad's L1 / R1 */
        { SCE_CTRL_L3, PAD_LTHUMB }, { SCE_CTRL_R3, PAD_RTHUMB } };
    uint32_t h = 0;
    for (size_t b = 0; b < sizeof B / sizeof B[0]; b++) if (pad.buttons & B[b].sce) h |= 1u << B[b].bit;
    /* the rear touch pad (1920 x 890 on the Vita): left half White, right half Black. Only when asked for (game.txt "back-touch"):
       the fingers rest there, and Black is the jump back */
    SceTouchData t;
    memset(&t, 0, sizeof t);
    if (plat_back_touch && sceTouchPeek(SCE_TOUCH_PORT_BACK, &t, 1) >= 0)
        for (unsigned i = 0; i < t.reportNum && i < 8; i++) h |= 1u << (t.report[i].x < 960 ? PAD_WHITE : PAD_BLACK);
    float lx = stick(pad.lx), ly = -stick(pad.ly), rx = stick(pad.rx), ry = -stick(pad.ry);
    dead_zone(&lx, &ly);
    dead_zone(&rx, &ry);
    p->held = h;
    p->axis[0] = lx; p->axis[1] = ly; p->axis[2] = rx; p->axis[3] = ry;
    p->connected = 1;
}
