/* PC backend, shared part: data root, logging, memory, files, time.
   C library + POSIX directory scanning (MinGW provides dirent.h).
   Window/input/drawing live in plat_sdl.c (game) or plat_headless.c (tests). */
#include "platform.h"

#include <ctype.h>
#if defined(_WIN32) && !defined(__MINGW32__)
#define PLAT_NO_DIRENT 1   /* the MSVC library (e.g. clang in the oracle build): Windows ignores case */
#else
#include <dirent.h>
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define PLAT_PATH_MAX 1024

static char g_data_root[PLAT_PATH_MAX] = ".";

void plat_set_data_root(const char *path)
{
    snprintf(g_data_root, sizeof g_data_root, "%s", path);
    size_t n = strlen(g_data_root);
    while (n > 1 && (g_data_root[n - 1] == '/' || g_data_root[n - 1] == '\\'))
        g_data_root[--n] = '\0';
}

const char *plat_data_root(void) { return g_data_root; }
size_t plat_heap_free(void)
{
    /* (tests: TOMI_HEAP_FREE=n - as if n MB were left, as on the Vita after a while) */
    static long mb = -1;
    if (mb < 0) { const char *v = getenv("TOMI_HEAP_FREE"); mb = v && atol(v) > 0 ? atol(v) : 1024; }
    return (size_t)mb << 20;
}
size_t plat_heap_free_now(void) { return plat_heap_free(); }
int plat_resolution_chosen(void) { return 0; }
void plat_resolution_choose(int choice) { (void)choice; }

/* ---- logging ------------------------------------------------------------------------ */

void plat_log(PlatLogLevel level, const char *fmt, ...)
{
    static const char *names[] = { "debug", "info", "warn", "error" };
    FILE *out = level >= PLAT_LOG_WARN ? stderr : stdout;
    va_list ap;
    fprintf(out, "[%s] ", names[level]);
    va_start(ap, fmt);
    vfprintf(out, fmt, ap);
    va_end(ap);
    fputc('\n', out);
}

/* ---- memory ------------------------------------------------------------------------- */

void *plat_alloc(size_t bytes)
{
    void *p = calloc(1, bytes ? bytes : 1);
    if (!p) {
        plat_log(PLAT_LOG_ERROR, "out of memory (%zu bytes)", bytes);
        abort();
    }
    return p;
}

void plat_free(void *p) { free(p); }

/* ---- files -------------------------------------------------------------------------- */

struct PlatFile { FILE *fp; long size; };

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
}

/* Resolve rel_path below the data root one component at a time, matching each
   component case-insensitively. Writes the real path to out. Returns 0 on success. */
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
#ifdef PLAT_NO_DIRENT
        snprintf(found, sizeof found, "%s", part);
#else
        DIR *d = opendir(cur);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != NULL) {
                if (strcmp(e->d_name, part) == 0) { snprintf(found, sizeof found, "%s", e->d_name); break; }
                if (!found[0] && ieq(e->d_name, part)) snprintf(found, sizeof found, "%s", e->d_name);
            }
            closedir(d);
        }
#endif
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
    if (resolve_path(rel_path, real, sizeof real) != 0) return NULL;
    FILE *fp = fopen(real, "rb");
    if (!fp) return NULL;
    PlatFile *f = plat_alloc(sizeof *f);
    f->fp = fp;
    fseek(fp, 0, SEEK_END);
    f->size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    return f;
}

long   plat_file_size(PlatFile *f) { return f->size; }
size_t plat_file_read(PlatFile *f, void *dst, size_t bytes) { return fread(dst, 1, bytes, f->fp); }
int    plat_file_seek(PlatFile *f, long offset) { return fseek(f->fp, offset, SEEK_SET); }

void plat_file_close(PlatFile *f)
{
    if (!f) return;
    fclose(f->fp);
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

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0755)
#endif

static char g_save_root[PLAT_PATH_MAX] = "saves";

void plat_set_save_root(const char *path)
{
    snprintf(g_save_root, sizeof g_save_root, "%s", path);
    size_t n = strlen(g_save_root);
    while (n > 1 && (g_save_root[n - 1] == '/' || g_save_root[n - 1] == '\\'))
        g_save_root[--n] = '\0';
}
const char *plat_save_root(void) { return g_save_root; }

static char g_shared_data[PLAT_PATH_MAX], g_shared_saves[PLAT_PATH_MAX];   /* (platform.h; empty: not set) */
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
    if (!name || !*name || strchr(name, '/') || strchr(name, '\\') || strstr(name, "..")) return -1;
    int n = snprintf(out, size, "%s/%s%s", save_root_of(name), name, suffix);
    return n < 0 || (size_t)n >= size ? -1 : 0;
}

/* A save that another program holds for a moment (Windows: a virus scanner, right after it was written) is there all the same, and it is waited
 * for, up to a second. It was taken for a missing one: not deleted, not read, not written over (tests/save_later_check.cpp). */
#ifdef _WIN32
static int save_there(const char *path)
{
    const DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static int save_held(int *tries)                           /* after a failure: 1 - once more */
{
    const DWORD e = GetLastError();
    if ((e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION) || ++*tries > 100) return 0;
    Sleep(10);
    return 1;
}
#else
static int save_there(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp) fclose(fp);
    return fp != NULL;
}
static int save_held(int *tries) { (void)tries; return 0; }
#endif
static FILE *save_open(const char *path, const char *mode)
{
    int tries = 0;
    FILE *fp;
    while (!(fp = fopen(path, mode)) && save_held(&tries)) {}
    return fp;
}
static int save_remove(const char *path)
{
    int tries = 0, r;
    while ((r = remove(path)) != 0 && save_held(&tries)) {}
    return r;
}

static int save_write_now(const char *name, const void *data, size_t bytes)
{
    char path[PLAT_PATH_MAX], tmp[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path) || save_path(name, ".tmp", tmp, sizeof tmp)) return -1;
    make_dir(save_root_of(name));                          /* (fails harmlessly when it is there) */
#ifndef _WIN32
    if (getenv("TOMI_SAVE_SLOW")) usleep((useconds_t)(1000 * atoi(getenv("TOMI_SAVE_SLOW"))));   /* (tests: a card that takes n ms) */
#endif
    FILE *fp = save_open(tmp, "wb");
    if (!fp) return -1;
    int bad = fwrite(data, 1, bytes, fp) != bytes;
    bad |= fflush(fp) != 0;
    bad |= fclose(fp) != 0;
    if (bad) { remove(tmp); return -1; }
#ifdef _WIN32
    for (int tries = 0; !MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);)
        if (!save_held(&tries)) { remove(tmp); return -1; }
#else
    if (rename(tmp, path) != 0) { remove(tmp); return -1; }
#endif
    return 0;
}

void plat_trophy_unlock(int id) { plat_log(PLAT_LOG_INFO, "TROPHY %d earned", id); }

static int save_delete_now(const char *name)
{
    char path[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path)) return -1;
    if (!save_there(path)) return 0;
    return save_remove(path) == 0 ? 0 : -1;
}

/* ---- the background save writer ---- */
static void later_work(void);
#ifdef _WIN32
static HANDLE g_later_thread;
static SRWLOCK g_later_lock = SRWLOCK_INIT;
static void later_lock(void) { AcquireSRWLockExclusive(&g_later_lock); }
static void later_unlock(void) { ReleaseSRWLockExclusive(&g_later_lock); }
static DWORD WINAPI later_entry(LPVOID arg) { (void)arg; later_work(); return 0; }
static int later_start(void) { g_later_thread = CreateThread(NULL, 0, later_entry, NULL, 0, NULL); return g_later_thread ? 0 : -1; }
static void later_join(void) { WaitForSingleObject(g_later_thread, INFINITE); CloseHandle(g_later_thread); }
#else
#include <pthread.h>
static pthread_t g_later_thread;
static pthread_mutex_t g_later_lock = PTHREAD_MUTEX_INITIALIZER;
static void later_lock(void) { pthread_mutex_lock(&g_later_lock); }
static void later_unlock(void) { pthread_mutex_unlock(&g_later_lock); }
static void *later_entry(void *arg) { (void)arg; later_work(); return NULL; }
static int later_start(void) { return pthread_create(&g_later_thread, NULL, later_entry, NULL); }
static void later_join(void) { pthread_join(g_later_thread, NULL); }
#endif
#include "save_later.h"

int plat_save_exists(const char *name)
{
    const int later = later_has(name, NULL, NULL);
    if (later >= 0) return later;
    char path[PLAT_PATH_MAX];
    return save_path(name, "", path, sizeof path) == 0 && save_there(path);
}

void *plat_save_read(const char *name, size_t *size_out)
{
    void *waits = NULL;
    if (later_has(name, &waits, size_out) >= 0) return waits;
    char path[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path)) return NULL;
    FILE *fp = save_open(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size < 0) { fclose(fp); return NULL; }
    void *buf = plat_alloc((size_t)size + 1);
    size_t got = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    if (got != (size_t)size) { plat_free(buf); return NULL; }
    if (size_out) *size_out = (size_t)size;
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
    DIR *d = opendir(plat_data_root());
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        fn(e->d_name, user);
        n++;
    }
    closedir(d);
    return n;
}

int plat_save_list(void (*fn)(const char *name, void *user), void *user)
{
    LaterNames later;
    later_names(&later);
    int n = later_list(&later, fn, user);
    DIR *d = opendir(g_save_root);
    if (!d) return n;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *nm = e->d_name;
        size_t len = strlen(nm);
        if (nm[0] == '.' || (len > 4 && !strcmp(nm + len - 4, ".tmp")) || later_named(&later, nm)) continue;
        char path[PLAT_PATH_MAX];
        if (save_path(nm, "", path, sizeof path) || !save_there(path)) continue;   /* files only */
        fn(nm, user);
        n++;
    }
    closedir(d);
    return n;
}

/* ---- time --------------------------------------------------------------------------- */

uint64_t plat_ticks_us(void)
{
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (uint64_t)(now.QuadPart * 1000000.0 / (double)freq.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
#endif
}

/* ---- silent sound stand-ins: only where sound_mix.c (the real output, PC and Vita) is not
   built in - the recomp oracle builds compile this file alone. The project's build defines
   TOMI_HAVE_SOUND_MIX. ------------------------------------------------------------------ */
#ifndef TOMI_HAVE_SOUND_MIX

void plat_sfx_play(int voice, int wave, const int32_t level[5], float pitch, int loop)
{
    (void)voice; (void)wave; (void)level; (void)pitch; (void)loop;
}
void plat_sfx_set_level(int voice, const int32_t level[5]) { (void)voice; (void)level; }
void plat_sfx_stop(int voice) { (void)voice; }
int plat_sfx_status(int voice) { (void)voice; return 0; }
void plat_sfx_pause(int voice, int paused) { (void)voice; (void)paused; }

/* ---- music streams (none on the PC build yet) ------------------------------------------- */

int plat_stream_play(const char *name) { (void)name; return -1; }
void plat_stream_language(const char *prefix) { (void)prefix; }
void plat_stream_stop(int handle) { (void)handle; }
void plat_stream_set_level(int handle, const int32_t level[5]) { (void)handle; (void)level; }
int plat_stream_playing(int handle) { (void)handle; return 0; }
void plat_sound_echo(const PlatEcho *e) { (void)e; }
#endif
