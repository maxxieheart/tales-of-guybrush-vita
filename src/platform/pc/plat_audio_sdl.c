/* PC audio output for the engine's mixer (platform.h plat_audio_*): an SDL2 audio device whose
   callback (SDL's audio thread) pulls the mix. TOMI_NO_SOUND=1: nothing is opened. */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stdlib.h>

#include "platform.h"

static SDL_AudioDeviceID g_dev;
static PlatAudioFill g_fill;
static void *g_user;

static int g_rate = 44100;

static void callback(void *user, Uint8 *stream, int len)
{
    (void)user;
    int16_t *s = (int16_t *)stream;
    int n = len / 4;
    g_fill(s, n, g_user);
    /* about every 5 s: the loudest sample (is the mix silent?) */
    static int peak, frames;
    for (int i = 0; i < n * 2; i++) { int v = s[i] < 0 ? -s[i] : s[i]; if (v > peak) peak = v; }
    frames += n;
    if (frames >= g_rate * 5) { plat_log(PLAT_LOG_INFO, "audio: peak %d over the last 5 s", peak); peak = 0; frames = 0; }
}

int plat_audio_open(int rate, PlatAudioFill fill, void *user)
{
    const char *no = getenv("TOMI_NO_SOUND");
    if (no && *no && *no != '0') return -1;
    if (g_dev) return 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { plat_log(PLAT_LOG_ERROR, "SDL audio: %s", SDL_GetError()); return -1; }
    g_fill = fill;
    g_user = user;
    SDL_AudioSpec want, got;
    SDL_zero(want);
    want.freq = rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    want.callback = callback;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);   /* SDL converts if the device differs */
    if (!g_dev) { plat_log(PLAT_LOG_ERROR, "SDL_OpenAudioDevice: %s", SDL_GetError()); return -1; }
    SDL_PauseAudioDevice(g_dev, 0);
    g_rate = got.freq;
    plat_log(PLAT_LOG_INFO, "audio: %s, %d Hz, %d channels, format 0x%x (driver %s)",
             SDL_GetAudioDeviceName(0, 0) ? SDL_GetAudioDeviceName(0, 0) : "default device", got.freq, got.channels,
             (unsigned)got.format, SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    return 0;
}

void plat_audio_close(void)
{
    if (!g_dev) return;
    SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
}
