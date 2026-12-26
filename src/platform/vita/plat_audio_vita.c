/* Vita audio output for the engine's mixer (platform.h plat_audio_*): an sceAudioOut BGM port
   (stereo, 1024-frame grains) fed by its own thread on core 2, double-buffered: the mix of the
   next grain is made while the last one plays (sceAudioOutOutput waits for it). */
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>

#include "platform.h"

#define GRAIN 1024

static int g_port = -1;
static SceUID g_thread = -1;
static volatile int g_run;
static PlatAudioFill g_fill;
static void *g_user;

static int audio_main(SceSize args, void *argp)
{
    (void)args; (void)argp;
    static int16_t buf[2][GRAIN * 2];
    int k = 0, grains = 0, peak = 0;
    while (g_run) {
        g_fill(buf[k], GRAIN, g_user);
        for (int i = 0; i < GRAIN * 2; i++) { int v = buf[k][i] < 0 ? -buf[k][i] : buf[k][i]; if (v > peak) peak = v; }
        if (++grains % 220 == 0) {   /* about every 5 s: is the mix silent? */
            plat_log(PLAT_LOG_INFO, "audio: peak %d over the last 5 s", peak);
            peak = 0;
        }
        sceAudioOutOutput(g_port, buf[k]);
        k ^= 1;
    }
    sceAudioOutOutput(g_port, NULL);   /* wait for the last grain */
    return 0;
}

int plat_audio_open(int rate, PlatAudioFill fill, void *user)
{
    if (g_port >= 0) return 0;
    g_fill = fill;
    g_user = user;
    g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
    if (g_port < 0) { plat_log(PLAT_LOG_ERROR, "audio: sceAudioOutOpenPort 0x%x", g_port); return -1; }
    int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
    sceAudioOutSetVolume(g_port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
    g_run = 1;
    g_thread = sceKernelCreateThread("tomi_audio", audio_main, 0x100000F0, 0x80000, 0, 0x40000, NULL);
    if (g_thread < 0) {
        plat_log(PLAT_LOG_ERROR, "audio: no thread 0x%x", g_thread);
        sceAudioOutReleasePort(g_port);
        g_port = -1;
        return -1;
    }
    sceKernelStartThread(g_thread, 0, NULL);
    plat_log(PLAT_LOG_INFO, "audio: port %d open, %d Hz stereo", g_port, rate);
    return 0;
}

void plat_audio_close(void)
{
    if (g_port < 0) return;
    g_run = 0;
    sceKernelWaitThreadEnd(g_thread, NULL, NULL);
    sceKernelDeleteThread(g_thread);
    sceAudioOutReleasePort(g_port);
    g_port = -1;
    g_thread = -1;
}
