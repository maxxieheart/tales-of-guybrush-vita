/* PS Vita backend, shared part: data root, logging, memory, files, time (VitaSDK).
   The same job as src/platform/pc/plat_pc.c, with the Vita's own system calls:
   files through sceIo* (paths like "ux0:data/tomi/Pack/MonkeyIsland101.ttarch"), the clock through
   sceKernelGetProcessTimeWide, the log to <data root>/log.txt and to sceClibPrintf (which
   Vita3K shows live in its own log, vita3k.log).
   The window / GL part lives in plat_vita_gl.c. */
#include "platform.h"
#include "plat_vita.h"

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#define PLAT_PATH_MAX 1024

/* The C library's heap. VitaSDK's default is small; levels are loaded whole (up to ~20 MB)
   next to 4 MB of game memory. 160 MB (128 before 2026-12-17) leaves the rest of the Vita's
   ~220 MB for vitaGL: the dock's load ran the 128 MB heap out (114.6 MB used, std::bad_alloc on the
   Vita and in Vita3K alike) while vitaGL had 53 MB free once location changes free the
   models and pictures left behind (Renderer::release_unused). */
/* 136 since location changes free the animations too (flush_anim_caches: Vita3K's dock 125 -> 88 MB,
   ~105 while loading): 160 starved vitaGL - the Vita had 0.1 MB of RAM and no VRAM left and
   the way to the jungle crashed (2026-12-17) */
int _newlib_heap_size_user = 136 * 1024 * 1024;

/* 136 MB is for an app of the standard 256 MB. The .vpk now asks for the extended memory (param.sfo
   ATTRIBUTE2 = 12, CMakeLists.txt): 365 MB, 109 more - then the C heap gets 200 MB and vitaGL about 45 MB
   more than it had. Which of the two it is is not known before the program runs (an app installed before
   and only its eboot.bin replaced still has the old param.sfo), so the heap's size is chosen here: the
   C library's start-up calls this before anything else (newlib crt0.c), through the linker's --wrap. */
#define HEAP_EXTENDED (200 * 1024 * 1024)
#define EXTENDED_FROM (300 * 1024 * 1024)   /* free main memory at the start: ~250 MB or ~360 MB */
static int g_user_free_at_start;
void __real__init_vita_heap(void);
void __wrap__init_vita_heap(void)
{
    SceKernelFreeMemorySizeInfo fi;
    sceClibMemset(&fi, 0, sizeof fi);
    fi.size = sizeof fi;
    if (sceKernelGetFreeMemorySize(&fi) >= 0) g_user_free_at_start = fi.size_user;
    if (g_user_free_at_start >= EXTENDED_FROM) _newlib_heap_size_user = HEAP_EXTENDED;
    __real__init_vita_heap();
}

void plat_vita_memory_report(void)
{
    plat_log(PLAT_LOG_INFO, "memory: %.0f MB free at the start, C heap %d MB - %s", g_user_free_at_start / 1048576.0,
             _newlib_heap_size_user >> 20, g_user_free_at_start >= EXTENDED_FROM ? "the extended memory"
             : "the standard memory (install the .vpk once with VitaShell to get 109 MB more: param.sfo ATTRIBUTE2 = 12)");
}

static char g_data_root[512] = PLAT_VITA_DATA_ROOT;
static SceUID g_log_fd = -1;
static uint64_t g_start_us;
static void (*g_log_hook)(const char *line);

void plat_set_data_root(const char *path)
{
    snprintf(g_data_root, sizeof g_data_root, "%s", path);
    size_t n = strlen(g_data_root);
    while (n > 1 && (g_data_root[n - 1] == '/' || g_data_root[n - 1] == '\\'))
        g_data_root[--n] = '\0';
}

const char *plat_data_root(void) { return g_data_root; }
size_t plat_heap_free_now(void)
{
    /* the room a big block can still find: the heap's untouched end in full, its gaps (freed blocks
       between ones in use) at half - the Vita crashed with 46 MB "free" by limit - used, the
       arena at 132.8 of 136 MB and a texture's few MB finding no gap (2026-12-21) */
    struct mallinfo mi = mallinfo();
    const size_t limit = (size_t)_newlib_heap_size_user, arena = (size_t)mi.arena, gaps = (size_t)mi.fordblks;
    const size_t untouched = limit > arena ? limit - arena : 0;
    return untouched + gaps / 2;
}
/* mallinfo goes through every gap, behind the heap's lock. The background reader asked before each chore, and after some megabytes of animations had
   gone there were ten thousand gaps and more (play9, 2026-12-24) */
size_t plat_heap_free(void)
{
    static volatile uint32_t at;     /* (ms; 0: never) */
    static volatile size_t left;
    const uint32_t now = (uint32_t)(plat_ticks_us() / 1000) | 1;
    if (!at || now - at >= 100) { left = plat_heap_free_now(); at = now; }
    return left;
}

/* ---- logging ------------------------------------------------------------------------ */

static void log_start_writer(void);
int plat_vita_log_open(void) { return plat_vita_log_open_as("log"); }

int plat_vita_log_open_as(const char *name)
{
    char path[PLAT_PATH_MAX], old[PLAT_PATH_MAX];
    g_start_us = plat_ticks_us();
    sceIoMkdir(g_data_root, 0777);   /* fails harmlessly if it exists */
    snprintf(path, sizeof path, "%s/%s.txt", g_data_root, name);
    /* the older ones: <name>-previous.txt, -previous2.txt ... -previous4.txt (choosing another chapter starts the
       program anew) */
    for (int i = 4; i >= 1; i--) {
        char from[PLAT_PATH_MAX];
        if (i > 1) snprintf(old, sizeof old, "%s/%s-previous%d.txt", g_data_root, name, i);
        else snprintf(old, sizeof old, "%s/%s-previous.txt", g_data_root, name);
        if (i > 2) snprintf(from, sizeof from, "%s/%s-previous%d.txt", g_data_root, name, i - 1);
        else if (i == 2) snprintf(from, sizeof from, "%s/%s-previous.txt", g_data_root, name);
        else snprintf(from, sizeof from, "%s", path);
        sceIoRemove(old);
        sceIoRename(from, old);
    }
    g_log_fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (g_log_fd >= 0) log_start_writer();
    return g_log_fd >= 0 ? 0 : -1;
}

/* Writing to the memory card from the game's thread: a line costs the real Vita up to ~50 ms
   (an earlier port's notes), and the game logs every second while it plays. Lines go into a buffer
   instead; a writer thread of low priority on core 1 puts them on the card about every half
   second (and at once when the buffer fills or the log closes). */
#define LOG_BUF (64 * 1024)
static char g_log_buf[2][LOG_BUF];
static int g_log_len, g_log_cur;   /* bytes waiting in g_log_buf[g_log_cur] */
static SceUID g_log_lock = -1, g_log_write_lock = -1, g_log_thread = -1;
static volatile int g_log_stop;

static void log_lock(void) { if (g_log_lock >= 0) sceKernelLockMutex(g_log_lock, 1, NULL); }
static void log_unlock(void) { if (g_log_lock >= 0) sceKernelUnlockMutex(g_log_lock, 1); }

/* the waiting lines to the card (the buffers swap, so new lines need not wait for the write) */
static void log_flush(void)
{
    /* one flush at a time: the buffer being written is not swapped back in before its write ends */
    if (g_log_write_lock >= 0) sceKernelLockMutex(g_log_write_lock, 1, NULL);
    log_lock();
    int n = g_log_len, b = g_log_cur;
    g_log_len = 0;
    g_log_cur ^= 1;
    log_unlock();
    if (n > 0 && g_log_fd >= 0) sceIoWrite(g_log_fd, g_log_buf[b], (SceSize)n);
    if (g_log_write_lock >= 0) sceKernelUnlockMutex(g_log_write_lock, 1);
}

static int log_writer(SceSize args, void *argp)
{
    (void)args; (void)argp;
    while (!g_log_stop) {
        sceKernelDelayThread(500000);
        log_flush();
    }
    return 0;
}

static void log_start_writer(void)
{
    if (g_log_thread >= 0) return;
    g_log_lock = sceKernelCreateMutex("tomi_log", 0, 0, NULL);
    g_log_write_lock = sceKernelCreateMutex("tomi_log_write", 0, 0, NULL);
    g_log_thread = sceKernelCreateThread("tomi_log", log_writer, 0x10000110 /* below the game's */, 0x4000, 0,
                                         0x20000 /* core 1 */, NULL);
    if (g_log_thread >= 0) sceKernelStartThread(g_log_thread, 0, NULL);
}

void plat_vita_log_close(void)
{
    if (g_log_thread >= 0) {
        g_log_stop = 1;
        sceKernelWaitThreadEnd(g_log_thread, NULL, NULL);
        sceKernelDeleteThread(g_log_thread);
        g_log_thread = -1;
    }
    log_flush();
    log_flush();   /* (both buffers) */
    if (g_log_fd >= 0) sceIoClose(g_log_fd);
    g_log_fd = -1;
}

void plat_vita_set_log_hook(void (*hook)(const char *line)) { g_log_hook = hook; }

/* newlib on the Vita prints %zu / %zd / %td literally and then misreads the following
   arguments (found in bugs-vita / time-busters-vita): size_t and ptrdiff_t are 32-bit here,
   so the length letter is simply dropped; intmax_t ('j') is 64-bit and becomes "ll". */
static const char *fix_format(const char *fmt, char *buf, size_t cap)
{
    size_t o = 0;
    const char *p = fmt;
    while (*p) {
        if (o + 4 >= cap) return fmt;
        if (*p != '%') { buf[o++] = *p++; continue; }
        buf[o++] = *p++;
        if (*p == '%') { buf[o++] = *p++; continue; }
        while (*p && strchr("-+ #0123456789.*", *p)) {
            if (o + 4 >= cap) return fmt;
            buf[o++] = *p++;
        }
        if (*p == 'z' || *p == 't') { p++; continue; }
        if (*p == 'j') { p++; buf[o++] = 'l'; buf[o++] = 'l'; }
    }
    buf[o] = '\0';
    return buf;
}

void plat_vita_write_line(const char *text)
{
    char line[1200];
    uint64_t t = plat_ticks_us() - g_start_us;
    int n = snprintf(line, sizeof line, "[%u.%03u] %s\n", (unsigned)(t / 1000000u),
                     (unsigned)(t / 1000u % 1000u), text);
    if (n < 0) return;
    if (n >= (int)sizeof line) n = (int)sizeof line - 1;
    if (g_log_fd >= 0) {
        if (g_log_thread < 0) {
            sceIoWrite(g_log_fd, line, (SceSize)n);
        } else {
            log_lock();
            int full = g_log_len + n > LOG_BUF;
            if (!full) { memcpy(g_log_buf[g_log_cur] + g_log_len, line, (size_t)n); g_log_len += n; }
            log_unlock();
            if (full) { log_flush(); log_lock(); memcpy(g_log_buf[g_log_cur] + g_log_len, line, (size_t)n); g_log_len += n; log_unlock(); }
        }
    }
    sceClibPrintf("%s", line);
}

void plat_log(PlatLogLevel level, const char *fmt, ...)
{
    static const char *names[] = { "debug", "info", "warn", "error" };
    char fixed[512], msg[1024], line[1100];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fix_format(fmt, fixed, sizeof fixed), ap);
    va_end(ap);
    snprintf(line, sizeof line, "[%s] %s", names[level], msg);
    plat_vita_write_line(line);
    if (g_log_hook) g_log_hook(line);
}

/* ---- memory ------------------------------------------------------------------------- */

void *plat_alloc(size_t bytes)
{
    void *p = calloc(1, bytes ? bytes : 1);
    if (!p) {
        plat_log(PLAT_LOG_ERROR, "out of memory (%u bytes)", (unsigned)bytes);
        abort();
    }
    return p;
}

void plat_free(void *p) { free(p); }

/* ---- files -------------------------------------------------------------------------- */

struct PlatFile { SceUID fd; long size; };

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
}

/* Resolve rel_path below the data root one component at a time, matching each component
   case-insensitively (as plat_pc.c). The Vita's memory card (exFAT) already ignores case,
   so this only matters if a name differs in more than case; it is kept for the same
   behaviour on every platform. Returns 0 on success. */
static int resolve_path(const char *rel_path, char *out, size_t out_size)
{
    char cur[PLAT_PATH_MAX];
    snprintf(cur, sizeof cur, "%s", g_data_root);
    const char *p = rel_path;
    while (*p == '/' || *p == '\\') p++;
    while (*p) {
        char part[256];
        size_t n = 0;
        while (*p && *p != '/' && *p != '\\' && n < sizeof part - 1) part[n++] = *p++;
        part[n] = '\0';
        while (*p == '/' || *p == '\\') p++;
        if (n == 0 || strcmp(part, ".") == 0) continue;

        char found[300] = "";
        SceUID d = sceIoDopen(cur);
        if (d >= 0) {
            SceIoDirent e;
            memset(&e, 0, sizeof e);
            while (sceIoDread(d, &e) > 0) {
                if (strcmp(e.d_name, part) == 0) { snprintf(found, sizeof found, "%s", e.d_name); break; }
                if (!found[0] && ieq(e.d_name, part)) snprintf(found, sizeof found, "%s", e.d_name);
                memset(&e, 0, sizeof e);
            }
            sceIoDclose(d);
        }
        if (!found[0]) return -1;
        size_t len = strlen(cur);
        snprintf(cur + len, sizeof cur - len, "/%s", found);
    }
    snprintf(out, out_size, "%s", cur);
    return 0;
}

PlatFile *plat_file_open(const char *rel_path)
{
    char real[PLAT_PATH_MAX];
    const char *p = rel_path;
    while (*p == '/' || *p == '\\') p++;
    /* fast path: the name as given (the memory card ignores case); else search */
    snprintf(real, sizeof real, "%s/%s", g_data_root, p);
    SceUID fd = sceIoOpen(real, SCE_O_RDONLY, 0);
    if (fd < 0) {
        if (resolve_path(rel_path, real, sizeof real) != 0) return NULL;
        fd = sceIoOpen(real, SCE_O_RDONLY, 0);
        if (fd < 0) return NULL;
    }
    PlatFile *f = plat_alloc(sizeof *f);
    f->fd = fd;
    f->size = (long)sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    return f;
}

long plat_file_size(PlatFile *f) { return f->size; }

size_t plat_file_read(PlatFile *f, void *dst, size_t bytes)
{
    size_t done = 0;
    while (done < bytes) {   /* sceIoRead may return less than asked */
        int got = sceIoRead(f->fd, (char *)dst + done, (SceSize)(bytes - done));
        if (got <= 0) break;
        done += (size_t)got;
    }
    return done;
}

int plat_file_seek(PlatFile *f, long offset)
{
    return sceIoLseek(f->fd, offset, SCE_SEEK_SET) == offset ? 0 : -1;
}

void plat_file_close(PlatFile *f)
{
    if (!f) return;
    sceIoClose(f->fd);
    plat_free(f);
}

void *plat_file_load(const char *rel_path, size_t *size_out)
{
    PlatFile *f = plat_file_open(rel_path);
    if (!f) return NULL;
    size_t size = (size_t)plat_file_size(f);
    void *buf = plat_alloc(size);
    size_t got = plat_file_read(f, buf, size);
    plat_file_close(f);
    if (got != size) { plat_free(buf); return NULL; }
    if (size_out) *size_out = size;
    return buf;
}

/* ---- save data ---------------------------------------------------------------------- */

/* the app's own folder (the title id), apart from the read-only game data in ux0:data/tomi */
static char g_save_root[512] = PLAT_VITA_SAVE_ROOT;

void plat_set_save_root(const char *path)
{
    snprintf(g_save_root, sizeof g_save_root, "%s", path);
    size_t n = strlen(g_save_root);
    while (n > 1 && (g_save_root[n - 1] == '/' || g_save_root[n - 1] == '\\'))
        g_save_root[--n] = '\0';
}
const char *plat_save_root(void) { return g_save_root; }

static char g_shared_data[512], g_shared_saves[512];   /* (platform.h; empty: not set) */
void plat_set_shared_roots(const char *data, const char *saves)
{
    snprintf(g_shared_data, sizeof g_shared_data, "%s", data);
    snprintf(g_shared_saves, sizeof g_shared_saves, "%s", saves);
}
const char *plat_shared_data_root(void) { return g_shared_data[0] ? g_shared_data : plat_data_root(); }
static const char *save_root_of(const char *name)
{
    return g_shared_saves[0] && (!strncmp(name, "port-", 5) || !strcmp(name, "resolution.txt")) ? g_shared_saves : g_save_root;
}

static int save_path(const char *name, const char *suffix, char *out, size_t size)
{
    if (!name || !*name || strchr(name, '/') || strchr(name, '\\') || strchr(name, ':') || strstr(name, ".."))
        return -1;
    int n = snprintf(out, size, "%s/%s%s", save_root_of(name), name, suffix);
    return n < 0 || (size_t)n >= size ? -1 : 0;
}

static int save_write_now(const char *name, const void *data, size_t bytes)
{
    char path[PLAT_PATH_MAX], tmp[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path) || save_path(name, ".tmp", tmp, sizeof tmp)) return -1;
    sceIoMkdir(save_root_of(name), 0777);                  /* fails harmlessly when it is there */
    SceUID fd = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return -1;
    const uint8_t *p = data;
    size_t left = bytes;
    int bad = 0;
    while (left && !bad) {   /* (in small pieces: what else reads from the card meanwhile - a voice, a sound - comes in between) */
        int n = sceIoWrite(fd, p, (SceSize)(left > 0x8000 ? 0x8000 : left));
        if (n <= 0) bad = 1; else { p += n; left -= (size_t)n; }
        if (left) sceKernelDelayThread(500);
    }
    if (sceIoClose(fd) < 0) bad = 1;
    if (bad) { sceIoRemove(tmp); return -1; }
    /* sceIoRename does not replace an existing file: the old one goes first. A power cut in
       between leaves the complete .tmp (plat_save_read falls back to it). */
    sceIoRemove(path);
    if (sceIoRename(tmp, path) < 0) { sceIoRemove(tmp); return -1; }
    return 0;
}

static int save_delete_now(const char *name)
{
    char path[PLAT_PATH_MAX], tmp[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path) || save_path(name, ".tmp", tmp, sizeof tmp)) return -1;
    sceIoRemove(tmp);
    SceIoStat st;
    if (sceIoGetstat(path, &st) < 0) return 0;      /* was never there */
    return sceIoRemove(path) < 0 ? -1 : 0;
}

/* ---- the background save writer ---- */
static void later_work(void);
static SceUID g_later_thread = -1, g_later_mutex = -1;
/* (made at the first look at a save file, the program's start: before any other thread runs) */
static void later_lock(void)
{
    if (g_later_mutex < 0) g_later_mutex = sceKernelCreateMutex("tomi_save", 0, 0, NULL);
    sceKernelLockMutex(g_later_mutex, 1, NULL);
}
static void later_unlock(void) { sceKernelUnlockMutex(g_later_mutex, 1); }
static int later_entry(SceSize args, void *argp) { (void)args; (void)argp; later_work(); return sceKernelExitThread(0); }
static int later_start(void)
{
    /* a low priority (0x10000110, under the update and the posing helpers), any core, 64 KB */
    g_later_thread = sceKernelCreateThread("tomi_save", later_entry, 0x10000110, 0x10000, 0, 0, NULL);
    if (g_later_thread < 0) return -1;
    if (sceKernelStartThread(g_later_thread, 0, NULL) >= 0) return 0;
    sceKernelDeleteThread(g_later_thread);
    return -1;
}
static void later_join(void) { sceKernelWaitThreadEnd(g_later_thread, NULL, NULL); sceKernelDeleteThread(g_later_thread); }
#include "save_later.h"

static void *read_whole(const char *path, size_t *size_out)
{
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return NULL;
    SceOff size = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    if (size < 0 || size > 0x7fffffff) { sceIoClose(fd); return NULL; }
    uint8_t *buf = plat_alloc((size_t)size + 1);
    size_t got = 0;
    while (got < (size_t)size) {
        int n = sceIoRead(fd, buf + got, (SceSize)((size_t)size - got));
        if (n <= 0) break;
        got += (size_t)n;
    }
    sceIoClose(fd);
    if (got != (size_t)size) { plat_free(buf); return NULL; }
    if (size_out) *size_out = (size_t)size;
    return buf;
}

int plat_save_exists(const char *name)
{
    const int later = later_has(name, NULL, NULL);
    if (later >= 0) return later;
    char path[PLAT_PATH_MAX], tmp[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path) || save_path(name, ".tmp", tmp, sizeof tmp)) return 0;
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0 || sceIoGetstat(tmp, &st) >= 0;   /* (the .tmp: plat_save_read says why) */
}

void *plat_save_read(const char *name, size_t *size_out)
{
    void *waits = NULL;
    if (later_has(name, &waits, size_out) >= 0) return waits;
    char path[PLAT_PATH_MAX], tmp[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path) || save_path(name, ".tmp", tmp, sizeof tmp)) return NULL;
    void *buf = read_whole(path, size_out);
    if (buf) return buf;
    /* the file is missing but a .tmp is there: the power went between removing the old file
       and renaming the new one (the .tmp is complete - it is only renamed once closed) */
    buf = read_whole(tmp, size_out);
    if (buf && sceIoRename(tmp, path) < 0) {}   /* put it in place for next time */
    return buf;
}

int plat_save_delete(const char *name)
{
    char path[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path) || strlen(name) >= sizeof g_later[0].name) return -1;
    if (plat_save_exists(name)) later_add(name, NULL, 0);
    return 0;
}

int plat_data_list(void (*fn)(const char *name, void *user), void *user)
{
    SceUID d = sceIoDopen(g_data_root);
    if (d < 0) return 0;
    int n = 0;
    SceIoDirent e;
    while (sceIoDread(d, &e) > 0) {
        if (e.d_name[0] == '.' || SCE_S_ISDIR(e.d_stat.st_mode)) continue;
        fn(e.d_name, user);
        n++;
    }
    sceIoDclose(d);
    return n;
}

int plat_save_list(void (*fn)(const char *name, void *user), void *user)
{
    LaterNames later;
    later_names(&later);
    int n = later_list(&later, fn, user);
    SceUID d = sceIoDopen(g_save_root);
    if (d < 0) return n;
    SceIoDirent e;
    while (sceIoDread(d, &e) > 0) {
        const char *nm = e.d_name;
        size_t len = strlen(nm);
        if (nm[0] == '.' || SCE_S_ISDIR(e.d_stat.st_mode)) continue;
        if (len > 4 && !strcmp(nm + len - 4, ".tmp")) {
            /* a .tmp whose file is missing (power cut between remove and rename): plat_save_read
               finds it under the plain name, so it is listed under that */
            char plain[256], path[PLAT_PATH_MAX];
            SceIoStat st;
            if (len - 4 >= sizeof plain) continue;
            memcpy(plain, nm, len - 4);
            plain[len - 4] = '\0';
            if (later_named(&later, plain) || save_path(plain, "", path, sizeof path) || sceIoGetstat(path, &st) >= 0) continue;
            fn(plain, user);
        } else {
            if (later_named(&later, nm)) continue;
            fn(nm, user);
        }
        n++;
    }
    sceIoDclose(d);
    return n;
}

/* ---- time --------------------------------------------------------------------------- */

uint64_t plat_ticks_us(void) { return (uint64_t)sceKernelGetProcessTimeWide(); }
