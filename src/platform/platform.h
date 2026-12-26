/*
 * Platform layer: the only interface between the game core (src/game) and the OS.
 *
 * Backends:
 *   src/platform/pc/    Windows / Linux (C library; plat_sdl.c: SDL2 + OpenGL)
 *   src/platform/vita/  PS Vita (VitaSDK; plat_vita_gl.c: vitaGL)
 *
 * The original game called the PS2 / Xbox system libraries (file I/O, D3D8, DSOUND, XACT...)
 * directly; in the port all of that goes through functions declared here.
 */
#ifndef TOMI_PLATFORM_H
#define TOMI_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- start-up -------------------------------------------------------------------- */

/* Root folder of the extracted disc (WORLDS/, UI/, SOUND/, FMV/; PS2 or Xbox).
   PC: from the command line or TOMI_DATA; Vita: ux0:data/tomi/. */
void        plat_set_data_root(const char *path);
const char *plat_data_root(void);
/* the files directly in the data root (names only, no folders): the game mounts its .ttarch files */
int plat_data_list(void (*fn)(const char *name, void *user), void *user);

/* ---- logging --------------------------------------------------------------------- */

typedef enum { PLAT_LOG_DEBUG, PLAT_LOG_INFO, PLAT_LOG_WARN, PLAT_LOG_ERROR } PlatLogLevel;

void plat_log(PlatLogLevel level, const char *fmt, ...)
#if defined(__MINGW32__)
    __attribute__((format(gnu_printf, 2, 3)))   /* built with __USE_MINGW_ANSI_STDIO */
#elif defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

/* ---- files ----------------------------------------------------------------------- */

typedef struct PlatFile PlatFile;

/* Open a file below the data root for reading. `rel_path` uses '/' separators;
   matching is case-insensitive on every platform (the game's own names are upper case,
   the Xbox disc mixed case). Returns NULL if the file does not exist - callers must
   handle that, missing files are normal. */
PlatFile *plat_file_open(const char *rel_path);
long      plat_file_size(PlatFile *f);
size_t    plat_file_read(PlatFile *f, void *dst, size_t bytes);
int       plat_file_seek(PlatFile *f, long offset);   /* from start; 0 = ok */
void      plat_file_close(PlatFile *f);

/* Convenience: read a whole file. Returns NULL if missing; *size_out gets the size.
   Free with plat_free. */
void *plat_file_load(const char *rel_path, size_t *size_out);

/* ---- save data ------------------------------------------------------------------- */

/* The game's own writable folder for save games: PC a folder given here (default "saves" in
   the working folder, made when first written); Vita ux0:data/<title id>/. `name` is a plain
   file name (no folders). */
void  plat_set_save_root(const char *path);
const char *plat_save_root(void);
/* What the chapters share when another one than the first is played (src/app/episodes.h): the compiled shaders
   (plat_shared_data_root, the first one's data folder) and the port's own settings - the save files named "port-..." and
   resolution.txt are read and written in `saves` then. Never set: the data and save folders themselves. */
void  plat_set_shared_roots(const char *data, const char *saves);
const char *plat_shared_data_root(void);
/* Write a whole file so that a crash or power cut leaves the old one or the new one, never
   half of each (written to "<name>.tmp", then put in place). 0 = ok. */
int   plat_save_write(const char *name, const void *data, size_t bytes);
/* As plat_save_write, but on a thread of its own: the data is copied and the call returns at once (0: it will be written).
   Reading that file, asking for it or listing the folder needs no waiting either: what is still to be written is found in memory
   (save_later.h). The Vita's memory card took ~1.1 s for the 246 KB autosave at the opening's end. */
int   plat_save_write_async(const char *name, const void *data, size_t bytes);
void  plat_save_flush(void);   /* until all of that is written (the game's quit calls it) */
int   plat_save_exists(const char *name);   /* 1 = there is a file of that name */
/* Read a whole file; NULL if it is not there. Free with plat_free. */
void *plat_save_read(const char *name, size_t *size_out);
int   plat_save_delete(const char *name);   /* 0 = gone (or was never there); on the disk a moment later, as a write */
/* The files in the save folder (plain names, not the ".tmp" halves of an unfinished write), one
   call of `fn` each, in no set order. Returns how many (0 when the folder is not there yet). */
int   plat_save_list(void (*fn)(const char *name, void *user), void *user);

/* ---- trophies ----------------------------------------------------------------------- */

/* A trophy of the pack (tools/vita_trophies.py, id = its place there) earned: the Vita's own (sceNpTrophy, through the
   NoTrpDrm plugin; without the plugin nothing happens, logged once), the PC a log line. Returns at once. */
void  plat_trophy_unlock(int id);

/* ---- memory ---------------------------------------------------------------------- */

void *plat_alloc(size_t bytes);    /* zero-filled; aborts on failure */
void  plat_free(void *p);

/* ---- time ------------------------------------------------------------------------ */

uint64_t plat_ticks_us(void);      /* monotonic microseconds */

/* ---- sound effects -------------------------------------------------------------- */

/* The game decides which effect plays on which of its 48 voices and how loud
   (src/game/world/sound.c); the platform only makes the sound. `wave` is the effect's
   place in the level's bank (Xbox SOUND/WB_<level>.xwb order, = its SOUND/<level>.tbl
   entry); `level` = front-left, front-right, rear-left, rear-right and how much of it
   goes to the echo (plat_sound_echo), in 1/100 dB (-10000..0; a stereo output uses the first
   two and the last); `pitch` in octaves (0 = as recorded,
   frequency x 2^pitch); `loop`: repeat until stopped. Starting a voice that still plays
   replaces its wave. */
void plat_sfx_play(int voice, int wave, const int32_t level[5], float pitch, int loop);
void plat_sfx_set_level(int voice, const int32_t level[5]);
void plat_sfx_stop(int voice);
/* DirectSound-style status: 1 = still sounding, 4 = looping (0 = finished / never started) */
int  plat_sfx_status(int voice);
void plat_sfx_pause(int voice, int paused);   /* held where it is / goes on */

/* Music and ambience streams from the level's streaming wave bank (Xbox SOUND/<level>.xwb
   streams by name, e.g. "01WEALT1", "01WEALT1_AMBIENT", "..._L" for the looping forms; the
   game decides which, when and how loud: src/game/world/music.c). play returns a handle >= 0,
   -1 if there is no such stream; level = front-left, front-right, rear-left, rear-right, echo in
   1/100 dB (-10000..0; music: the first four the same, no echo); playing = not yet ended. */
int  plat_stream_play(const char *name);
/* "DE_", "FR_" ...: a stream that is there with this before its name is played instead (the spoken lines in another language); "": none */
void plat_stream_language(const char *prefix);
void plat_stream_stop(int handle);
void plat_stream_set_level(int handle, const int32_t level[5]);
int  plat_stream_playing(int handle);

/* Load the sounds of a level (its Xbox name, e.g. "01WEAT1"; SOUND/WB_<level>.xwb, S_WB_, S_SB_
   under the data root's xbox/ folder): the waves plat_sfx_play numbers and the streams
   plat_stream_play names. Voices and streams of the level before are stopped. 0 = ok. On the
   Vita the sound output starts with the first call (sound_mix.c). */
int  plat_sound_level(const char *level);
/* The echo of the place (DirectSound's I3DL2 listener, the Xbox's SetI3DL2Listener): what the
   voices send to it comes back as reflections and a fading reverberation. Levels in 1/100 dB
   (room -10000: none), times in seconds, diffusion / density in per cent. */
typedef struct {
    int32_t room, room_hf;                     /* the whole echo; its part above hf_reference */
    float   rolloff, decay, decay_hf_ratio;    /* seconds to -60 dB; the same for the highs, as a factor */
    int32_t reflections;
    float   reflections_delay;
    int32_t reverb;
    float   reverb_delay, diffusion, density, hf_reference;
} PlatEcho;
void plat_sound_echo(const PlatEcho *e);
/* 1: everything is mixed as usual but the output is silence (automated test runs). */
void plat_sound_mute(int mute);

/* ---- audio output (the engine's mixer) ---------------------------------------------
   The engine mixes its sounds itself (src/engine/sound/sound_system.h); the platform only
   pulls the mix from its own audio thread: `fill` writes `frames` stereo 16-bit frames at
   `rate`. PC: SDL2 audio (pc/plat_audio_sdl.c; TOMI_NO_SOUND=1 opens nothing); Vita: an
   sceAudioOut BGM port fed by a thread (vita/plat_audio_vita.c). 0 = ok. */
typedef void (*PlatAudioFill)(int16_t *out, int frames, void *user);
int  plat_audio_open(int rate, PlatAudioFill fill, void *user);
void plat_audio_close(void);

/* ---- window + OpenGL context ------------------------------------------------------
   Only for programs that draw (the game, gl_demo); the headless tests do not link it.
   PC: SDL2 window + OpenGL 1.x context (pc/plat_sdl.c). Vita: vitaGL on the 960x544
   screen (vita/plat_vita_gl.c). Drawing itself goes through gfx_gl.h on both. */

typedef struct {
    int quit;        /* window closed / Esc (PC), START or CIRCLE (Vita) */
    int confirm;     /* Enter / Space / mouse click (PC), CROSS (Vita): pressed this frame */
    int left, right; /* arrow keys or A / D (PC), d-pad (Vita): held */
    int up, down;    /* arrow keys or W / S (PC), d-pad (Vita): held */
    int raise, lower;/* E / Q or Page Up / Down (PC), R / L shoulder (Vita): held */
    int fast;        /* Shift (PC), SQUARE (Vita): held */
    int next;        /* Tab / controller Y (PC), TRIANGLE (Vita): pressed this frame */
} PlatInput;

/* The game's pad: the Xbox controller as the original reads it (ClPad), for the game program
   (src/main.c). `held` bit n = the game's pad button n is held, in the game's own numbering
   (the Xbox's table 0x1CB8B8, decoded 2026-11-28: ClPad number -> XInput digital bit or analog
   button): */
enum {
    PAD_BACK = 0, PAD_START = 1, PAD_UP = 2, PAD_DOWN = 3, PAD_LEFT = 4, PAD_RIGHT = 5,
    PAD_LTRIG = 6, PAD_BLACK = 7, PAD_LTHUMB = 8, PAD_Y = 11, PAD_A = 12, PAD_X = 13, PAD_B = 14,
    PAD_WHITE = 15, PAD_RTRIG = 16, PAD_RTHUMB = 17
};
/* axis: left x, left y, right x, right y (-1 .. 1, y > 0 = up; dead zone applied).
   PC: an SDL game controller (Xbox layout; LB = White, RB = Black) and the keyboard, laid out
   as Vita3K's keys: W A S D left stick, I J K L right stick, arrows d-pad, X = A, C = B, Z = X,
   V = Y (also Space = A), Q / E = left / right trigger, U / O = White / Black, F / H = stick
   clicks, Enter = Start, Right Shift / Backspace = Back. Vita: CROSS = A, CIRCLE = B, SQUARE = X,
   TRIANGLE = Y, L / R = the triggers, START, SELECT = Back, d-pad, both sticks; White / Black =
   the rear touch pad's left / right half when plat_back_touch is on (on a PS TV: L1 / R1), stick clicks: L3 / R3 (PS TV). */
typedef struct {
    uint32_t held;
    float axis[4];
    int connected;
    int quit;        /* the window was closed (PC) */
} PlatPad;
void plat_poll_pad(PlatPad *p);
/* Vita: wait until the GPU has finished the last frame (call before drawing the next); PC: nothing */
void plat_video_sync(void);
extern int plat_back_touch;                             /* Vita: 1 = the rear touch pad is White / Black (default 0) */

int  plat_video_init(const char *title, int w, int h);  /* 0 = ok; Vita ignores w, h */
void plat_video_shutdown(void);
void plat_video_drawable_size(int *w, int *h);          /* pixels of the GL back buffer */
void plat_poll_input(PlatInput *in);
void plat_video_interval(int vblanks);                  /* 1: 60 pictures a second, 2: 30 */
void plat_video_present(void);                          /* swap buffers (waits for vblank) */
/* one line on the memory left (Vita: C heap in use, vitaGL's free RAM / VRAM / physically contiguous
   pools; PC: empty) - for logs at level changes */
void plat_video_memory_line(char *buf, size_t n);
/* the graphics memory left, all kinds together (the Vita: vitaGL's; the PC: a lot) */
size_t plat_video_memory_free(void);
/* 1: what is handed to the graphics chip from now on goes into main memory, not into the faster video memory (the Vita: vitaGL takes
   video memory while there is any): for what stays loaded all the time and is seldom drawn. 0: as usual */
void plat_video_ram_first(int on);
/* A first start's own work before the game (the Vita: vitaGL's shader cache folders, ~50 s on the
   memory card): call until it returns -1; each call does a little and says how far it is (0..1), so
   the caller can show a progress bar. -1: nothing (left) to do. The PC: always -1. */
float plat_first_start_step(void);
/* The C heap's room left (the Vita: its fixed heap minus what is in use; the PC: a lot) - for work
   that is only worth doing while memory is plentiful (the dialogs' read-ahead). The Vita: up to 0.1 s old,
   unless it is asked for afresh: counting goes through every gap, and nobody gets memory meanwhile. */
size_t plat_heap_free(void);
size_t plat_heap_free_now(void);
/* The small blocks of memory that each thread keeps for itself (operator new and delete, blocks.cpp):
   on or off for all; how much the calling thread may keep (a thread that takes much apart and throws it away again);
   all that it keeps back to the heap; a line for the log, empty when they are not built in */
void plat_blocks_use(int on);
void plat_blocks_keep(size_t bytes);
void plat_blocks_give_back(void);
void plat_blocks_line(char *buf, size_t n);
/* The drawing size chosen in Settings ("Resolution": 0 full, 1 performance - the Vita's 720 x 408,
   which its display scales up; the GPU's share of a frame). Remembered (resolution.txt in the save
   folder) and used from the next start: the Vita's drawing size is fixed when vitaGL starts.
   plat_resolution_chosen: what Settings shows (the saved choice); the PC: always 0, nothing done. */
int  plat_resolution_chosen(void);
void plat_resolution_choose(int choice);

/* Raw input for the game's input maps (src/engine/input): the events since the last call, at most
   `max`; returns their number. Positions are relative to the window (0..1, y down). Keys are
   Windows virtual-key codes (the codes the .imap files use: 13 Enter, 27 Esc, 32 Space, 37..40
   arrows, '0'..'9', 'A'..'Z', 112.. F1..). PC: SDL mouse, wheel and keyboard. Vita: front touch
   as the mouse (not yet: returns only quit). */
enum { PLAT_EV_QUIT = 1, PLAT_EV_MOVE, PLAT_EV_DOWN, PLAT_EV_UP, PLAT_EV_WHEEL, PLAT_EV_KEY_DOWN, PLAT_EV_KEY_UP };
typedef struct {
    int type;        /* PLAT_EV_* */
    float x, y;      /* pointer position (all pointer events) */
    int button;      /* DOWN / UP: 0 left, 1 right, 2 middle; WHEEL: +1 up, -1 down */
    int clicks;      /* DOWN / UP: 2 for the second click of a double click */
    int key;         /* KEY_*: virtual-key code */
} PlatEvent;
int plat_poll_events(PlatEvent *out, int max);

/* ---- videos (the cut-scenes: tools/formats/video.py made MP4s of the Bink files) --------
   One at a time. Vita: the system's player (sceAvPlayer, H.264 + AAC in hardware), its
   picture shown straight from the decoder's memory, its sound through the sound mixer.
   PC: not there yet (open returns -1). Needs plat_video_init first. */
int      plat_movie_open(const char *rel_path);   /* e.g. "video/wea1_2.mp4"; 0 = playing */
int      plat_movie_update(void);                 /* once a frame: 2 a new picture, 1 playing, 0 ended / none */
unsigned plat_movie_texture(int *w, int *h);      /* GL texture of the latest picture; 0 = none yet */
uint64_t plat_movie_time_ms(void);                /* where the video is */
void     plat_movie_loop(int on);                 /* from its end on to its start again */
void     plat_movie_close(void);



#ifdef __cplusplus
}
#endif
#endif /* TOMI_PLATFORM_H */
