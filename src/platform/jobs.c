/* See jobs.h. */
#include "jobs.h"
#include "platform.h"

#include <stdatomic.h>
#include <stdio.h>

int jobs_helpers;
unsigned jobs_naps, jobs_busy_us[3];

/* The batch: written by the caller before it sets `job_next` to 0 (release); a thread takes piece
 * i = job_next++ (acquire) and reads the batch only when i is one of its pieces - between batches
 * `job_next` is IDLE, so a helper that wakes late finds nothing. job_n is checked after taking i: a
 * helper left over from the last batch that takes a piece of the new one does it like any other. */
int jobs_wander;
#define IDLE 0x40000000
static void (*job_fn)(void *ctx, int i);
static void *job_ctx;
static atomic_int job_n, job_next = IDLE;
static atomic_uchar job_done[JOBS_MAX];

static int work_one(void)
{
    /* (nothing left: do not count on - a long wait would count up to IDLE and past it) */
    if (atomic_load_explicit(&job_next, memory_order_relaxed) >= atomic_load_explicit(&job_n, memory_order_relaxed)) return 0;
    int i = atomic_fetch_add_explicit(&job_next, 1, memory_order_acq_rel);
    if (i >= atomic_load_explicit(&job_n, memory_order_relaxed)) return 0;
    job_fn(job_ctx, i);
    atomic_store_explicit(&job_done[i], 1, memory_order_release);
    return 1;
}

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>

#define HELPERS_MAX 3
static SceUID go[HELPERS_MAX];

static int helper_main(SceSize args, void *argp)
{
    int k = *(int *)argp;
    (void)args;
    for (;;) {
        sceKernelWaitSema(go[k], 1, NULL);
        uint64_t t = plat_ticks_us();
        while (work_one()) {}
        jobs_busy_us[k] += (unsigned)(plat_ticks_us() - t);
    }
    return 0;
}

static void helpers_start(void)
{
    static int tried;
    if (tried) return;
    tried = 1;
    /* the game on core 0 (free to wander, it was on a helper's core much of the time, and that helper waited) */
    if (!jobs_wander) sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), 0x10000);
    static const int mask[HELPERS_MAX] = { 0x20000 /* core 1 */, 0x40000 /* core 2 */, 0x80000 /* core 3 */ };
    for (int c = 0; c < HELPERS_MAX; c++) {
        int k = jobs_helpers;
        char name[24];
        snprintf(name, sizeof name, "tomi_jobs%d", c + 1);
        go[k] = sceKernelCreateSema(name, 0, 0, 1, NULL);
        SceUID t = go[k] >= 0 ? sceKernelCreateThread(name, helper_main, 0x10000100, 0x40000, 0, mask[c], NULL) : -1;
        if (t >= 0 && sceKernelStartThread(t, sizeof k, &k) >= 0) {
            jobs_helpers++;
            continue;
        }
        plat_log(PLAT_LOG_INFO, "jobs: no helper on core %d (0x%x)", c + 1, (unsigned)t);
        if (t >= 0) sceKernelDeleteThread(t);
        if (go[k] >= 0) sceKernelDeleteSema(go[k]);
    }
    plat_log(PLAT_LOG_INFO, "jobs: %d helper threads; the main thread: cores 0x%x, priority 0x%x", jobs_helpers,
             (unsigned)sceKernelGetThreadCpuAffinityMask(sceKernelGetThreadId()),
             (unsigned)sceKernelGetThreadCurrentPriority());
}

static void helpers_wake(int n)
{
    helpers_start();
    if (n < 2) n = 2;       /* (one whose core is busy does not hold up a single piece) */
    for (int k = 0; k < jobs_helpers && k < n; k++) sceKernelSignalSema(go[k], 1);   /* (full already: it is awake) */
}
/* Waiting for a helper's piece: usually it is done in a moment, so look again at once - but not for ever. The Vita
 * shares a core between threads of the same priority only when the running one sleeps, and the main thread is not bound
 * to a core: when the helper's core was taken by the sound and the main thread ended up there too, its endless look kept
 * the helper from ever going on, and the game stood still (18HOLE1, 2026-12-02). */
static void breathe(int looked)
{
    if (looked < 2000) { __asm__ volatile("yield"); return; }
    jobs_naps++;
    sceKernelDelayThread(50);
}
#else
/* The PC: no helpers, the caller does every piece itself, in order - unless TOMI_JOBS=1 .. 3 asks for that
 * many, as on the Vita (tests: the same program under a thread checker; and a quicker PC). */
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#endif

#define HELPERS_MAX 3
#ifdef _WIN32
static HANDLE go[HELPERS_MAX];
static DWORD WINAPI helper_main(LPVOID argp)
{
    const int k = (int)(INT_PTR)argp;
    for (;;) {
        WaitForSingleObject(go[k], INFINITE);
        while (work_one()) {}
    }
    return 0;
}
static int helper_start(int k)
{
    go[k] = CreateSemaphoreA(NULL, 0, 1, NULL);
    HANDLE t = go[k] ? CreateThread(NULL, 0, helper_main, (LPVOID)(INT_PTR)k, 0, NULL) : NULL;
    if (t) CloseHandle(t);
    return t != NULL;
}
static void helper_go(int k) { ReleaseSemaphore(go[k], 1, NULL); }     /* (full already: it is awake) */
static void breathe(int looked) { if (looked > 200) SwitchToThread(); }
#else
static sem_t go[HELPERS_MAX];
static void *helper_main(void *argp)
{
    const int k = (int)(intptr_t)argp;
    for (;;) {
        while (sem_wait(&go[k]) != 0) {}
        while (work_one()) {}
    }
    return NULL;
}
static int helper_start(int k)
{
    pthread_t t;
    if (sem_init(&go[k], 0, 0) != 0 || pthread_create(&t, NULL, helper_main, (void *)(intptr_t)k) != 0) return 0;
    pthread_detach(t);
    return 1;
}
static void helper_go(int k) { sem_post(&go[k]); }
static void breathe(int looked) { if (looked > 200) sched_yield(); }
#endif

static void helpers_wake(int n)
{
    static int tried;
    if (!tried) {
        tried = 1;
        const char *v = getenv("TOMI_JOBS");
        const int want = v ? atoi(v) : 0;
        while (jobs_helpers < want && jobs_helpers < HELPERS_MAX && helper_start(jobs_helpers)) jobs_helpers++;
        if (jobs_helpers) plat_log(PLAT_LOG_INFO, "jobs: %d helper threads (TOMI_JOBS)", jobs_helpers);
    }
    if (n < 2) n = 2;
    for (int k = 0; k < jobs_helpers && k < n; k++) helper_go(k);
}
#endif

void jobs_start(void (*fn)(void *ctx, int i), void *ctx, int n)
{
    if (n > JOBS_MAX) n = JOBS_MAX;
    for (int i = 0; i < n; i++) atomic_store_explicit(&job_done[i], 0, memory_order_relaxed);
    job_fn = fn;
    job_ctx = ctx;
    atomic_store_explicit(&job_n, n > 0 ? n : 0, memory_order_relaxed);
    if (n <= 0) return;
    atomic_store_explicit(&job_next, 0, memory_order_release);
    helpers_wake(n);
}

void jobs_wait(int i)
{
    if (i < 0 || i >= atomic_load_explicit(&job_n, memory_order_relaxed)) return;
    for (int looked = 0; !atomic_load_explicit(&job_done[i], memory_order_acquire);)
        if (!work_one()) breathe(looked++);      /* (a helper has it: it is nearly done) */
}

void jobs_wait_done(int i)
{
    if (i < 0 || i >= atomic_load_explicit(&job_n, memory_order_relaxed)) return;
    for (int looked = 0; !atomic_load_explicit(&job_done[i], memory_order_acquire);) breathe(looked++);
}

void jobs_finish(void)
{
    int n = atomic_load_explicit(&job_n, memory_order_relaxed);
    for (int i = 0; i < n; i++) jobs_wait(i);
    atomic_store_explicit(&job_next, IDLE, memory_order_release);
    atomic_store_explicit(&job_n, 0, memory_order_relaxed);
}
