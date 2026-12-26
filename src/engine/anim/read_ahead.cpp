// See read_ahead.h.
#include "anim/read_ahead.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

#include "anim/lookat.h"
#include "anim/mixer.h"
#include "anim/pose.h"
#include "platform.h"
#include "resource.h"
#include "scene/chore_ready.h"

#ifdef __vita__
#include <pthread.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace tt {

namespace {

struct Item {
    std::string chore;
    std::string what;   // (for the log: the dialog it came from; empty for a nested chore)
    int depth = 0;
    uint32_t epoch = 0;   // g_anim_epoch when queued (a location's loading bumps it): a hold drops older ones
};

// (never destroyed: the thread is detached and still waits on them when the program ends - glibc's
// condition variable then waits for it for ever, and the program never exits)
std::mutex &g_q_lock = *new std::mutex;   // the queue
std::condition_variable &g_q_cv = *new std::condition_variable;
std::deque<Item> g_queue;
std::deque<std::function<void()>> g_jobs;   // read_ahead_job's, done first
std::deque<std::function<void()>> g_last;   // ... and those done when nothing else waits, one at a time
ResourceSystem *g_res = nullptr;
std::mutex &g_work_lock = *new std::mutex;   // held while one chore is read; ReadAheadHold takes it
std::atomic<int> g_wanted{0};                // someone waits for it to stop the thread

// The thread's turn at a chore or a job. It let go of the lock between two chores and had it again before whoever waited for it
// woke up: a location change, or the program's end, could stand there until the whole queue was read.
std::unique_lock<std::mutex> work_turn() {
    while (g_wanted.load() > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return std::unique_lock<std::mutex>(g_work_lock);
}
void stop_work() {   // (until g_work_lock.unlock())
    g_wanted.fetch_add(1);
    g_work_lock.lock();
    g_wanted.fetch_sub(1);
}
bool g_started = false;
bool g_told = false;                 // (the thread's own: "waiting for memory" logged once a wait)
unsigned g_gen = 0;                  // advanced by each hold that dropped items (under g_q_lock)
std::atomic<bool> g_closed{false};             // the archives are closing (read_ahead_close): nothing more is read (under g_work_lock)

// a dialog's progress, for one line when its last chore is read
struct Batch {
    std::string what;
    uint64_t t0 = 0, busy_us = 0;
    int chores = 0, clips = 0;
};
Batch g_batch;

int read_one(ResourceSystem &res, const Item &it, std::vector<Item> &nested) {
    int clips = 0;
    std::vector<std::string> named;
    ready_chore_make(res, it.chore, read_ahead_named() ? &named : nullptr);   // (what the game makes of it when it starts; the next ones find it taken apart)
    for (const std::string &n : named) {
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".anm") == 0) { if (load_clip(res, n)) clips++; }
        else if (n != it.chore && it.depth < 3) nested.push_back({n, std::string(), it.depth + 1, it.epoch});
    }
    if (it.depth == 0) chore_lookat_paths(res, it.chore);   // (its own and its inner chores')
    load_chore_lookats(res, it.chore);
    if (const ChoreAnims *ca = load_chore_anims(res, it.chore))
        for (const auto &r : ca->res) {
            const std::string &n = r.anm;
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".anm") == 0) {
                if (load_clip(res, n)) clips++;
            } else if (n.size() > 6 && n.compare(n.size() - 6, 6, ".chore") == 0 && n != it.chore && it.depth < 3) {
                nested.push_back({n, std::string(), it.depth + 1, it.epoch});
            }
        }
    return clips;
}

// (tests: TOMI_READ_AHEAD_SLOW=n: n ms more for each chore and job - what the game asks for is then often not read yet, as on the Vita)
void slower() {
    static const int slow = getenv("TOMI_READ_AHEAD_SLOW") ? atoi(getenv("TOMI_READ_AHEAD_SLOW")) : 0;
    if (slow > 0) std::this_thread::sleep_for(std::chrono::milliseconds(slow));
}

// the jobs waiting, one after the other; false: the archives are closing
bool run_jobs() {
    for (;;) {
        std::function<void()> job;
        {
            std::lock_guard<std::mutex> lk(g_q_lock);
            if (g_jobs.empty()) return true;
            job = std::move(g_jobs.front());
            g_jobs.pop_front();
        }
        slower();
        const auto work = work_turn();
        if (g_closed) return false;
        job();
    }
}

void loop() {
    ResourceSystem::read_behind();   // (the game's own reads go first)
    plat_blocks_keep((size_t)6 << 20);   // (what one chore gives back the next one takes: a million blocks at a place, blocks.cpp)
    for (;;) {
        if (!run_jobs()) return;
        // the memory first: below 40 MB of free C heap it waits (a location's read-ahead is asked for
        // while the last one's animations are still kept - they go at the end of its loading,
        // flush_anim_caches; and what this reads stays until the next location's)
        if (plat_heap_free() < ((size_t)40 << 20)) {
            if (!g_told) {
                plat_blocks_give_back();
                std::lock_guard<std::mutex> lk(g_q_lock);
                plat_log(PLAT_LOG_INFO, "read-ahead %s: waiting for memory after %d chores, %d animations",
                         g_batch.what.c_str(), g_batch.chores, g_batch.clips);
            }
            g_told = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        Item it;
        unsigned gen;
        ResourceSystem *res;
        {
            std::unique_lock<std::mutex> lk(g_q_lock);
            g_q_cv.wait(lk, [] { return !g_queue.empty() || !g_jobs.empty() || !g_last.empty(); });
            if (g_jobs.empty() && g_queue.empty()) {
                g_jobs.push_back(std::move(g_last.front()));
                g_last.pop_front();
            }
            if (!g_jobs.empty()) continue;
            it = g_queue.front();
            g_queue.pop_front();
            gen = g_gen;
            res = g_res;
        }
        slower();
        const auto work = work_turn();
        if (g_closed) return;
        {
            // (a hold dropped items since it was taken: this one too, if it was as old)
            std::lock_guard<std::mutex> lk(g_q_lock);
            if (gen != g_gen && it.epoch != g_anim_epoch.load()) continue;
        }
        g_told = false;   // (the next wait is told again)
        const uint64_t t0 = plat_ticks_us();
        std::vector<Item> nested;
        const int clips = read_one(*res, it, nested);
        const uint64_t dt = plat_ticks_us() - t0;
        std::lock_guard<std::mutex> lk(g_q_lock);
        for (auto n = nested.rbegin(); n != nested.rend(); ++n) g_queue.push_front(*n);   // (next: its own)
        g_batch.busy_us += dt;
        g_batch.chores++;
        g_batch.clips += clips;
        if (g_queue.empty()) {
            plat_log(PLAT_LOG_INFO, "read-ahead %s: %d chores, %d animations read in the background in %.1f s (%.1f s of reading)",
                     g_batch.what.c_str(), g_batch.chores, g_batch.clips, (plat_ticks_us() - g_batch.t0) / 1e6,
                     g_batch.busy_us / 1e6);
            g_batch = Batch{};
        }
    }
}

#ifdef __vita__
// (a pthread: the C++ mutex and condition variable are pthread ones - from a thread made with
// sceKernelCreateThread, std::condition_variable::wait crashed at once, pte_osSemaphoreCancellablePend,
// the Vita 2026-12-22). Its priority and cores are set from inside: 0x10000110, under the update
// (0x10000102) and the pose helpers (0x10000100) - it runs when cores 1 and 2 have nothing else.
void *entry(void *) {
    sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x10000110);
    sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), 0x60000);
    loop();
    return nullptr;
}
#endif

// the program ends (or the archives go): waits for the chore being read, then nothing more is - the
// detached thread read on from closed archives otherwise (a crash at the exit, found with
// AddressSanitizer 2026-12-22)
void read_ahead_close() {
    stop_work();
    g_closed = true;
    {
        std::lock_guard<std::mutex> lk(g_q_lock);
        g_queue.clear();
        g_jobs.clear();
        g_last.clear();
    }
    g_work_lock.unlock();
}

void start() {
    if (g_started) return;
    g_started = true;
    g_resource_closing = read_ahead_close;
#ifdef __vita__
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);   // (a chore's parse recurses)
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    const int r = pthread_create(&t, &a, entry, nullptr);
    pthread_attr_destroy(&a);
    if (r == 0) {
        plat_log(PLAT_LOG_INFO, "read-ahead thread: started (cores 1-2, under the update)");
        return;
    }
    plat_log(PLAT_LOG_WARN, "read-ahead thread: not started (%d)", r);
    g_started = false;
#else
    std::thread(loop).detach();
    plat_log(PLAT_LOG_INFO, "read-ahead thread: started");
#endif
}

}  // namespace

bool read_ahead_inline() {
    static const bool v = [] {
        if (getenv("TOMI_READ_AHEAD_INLINE")) return true;
        PlatFile *f = plat_file_open("read-ahead-inline.txt");
        if (f) plat_file_close(f);
        return f != nullptr;
    }();
    return v;
}

void read_ahead_queue(ResourceSystem &res, const std::string &what, std::vector<std::string> chores, bool first) {
    if (chores.empty() || g_closed) return;
    start();
    std::lock_guard<std::mutex> lk(g_q_lock);
    g_res = &res;
    if (g_batch.what.empty()) {
        g_batch.what = what;
        g_batch.t0 = plat_ticks_us();
    } else if (g_batch.what.find(what) == std::string::npos) {
        g_batch.what += ", " + what;
    }
    const uint32_t epoch = g_anim_epoch.load();
    g_queue.insert(first ? g_queue.begin() : g_queue.end(), chores.size(), Item());
    auto at = first ? g_queue.begin() : g_queue.end() - (long)chores.size();
    for (auto &c : chores) *at++ = {std::move(c), what, 0, epoch};
    g_q_cv.notify_one();
}

bool interface_chore(const std::string &name) {
    static const bool off = getenv("TOMI_NO_INTERFACE_AHEAD") != nullptr;
    return !off && name.compare(0, 3, "ui_") == 0 && name.size() > 6 && name.compare(name.size() - 6, 6, ".chore") == 0;
}

void read_ahead_interface(ResourceSystem &res) {
    if (read_ahead_inline() || !interface_chore("ui_.chore")) return;
    read_ahead_queue(res, "the interface", res.names("ui_", ".chore"));
}

void read_ahead_job(ResourceSystem &, std::function<void()> job, bool last) {
    if (g_closed) return;
    start();
    if (!g_started) { job(); return; }   // (no thread to be had: here and now)
    std::lock_guard<std::mutex> lk(g_q_lock);
    (last ? g_last : g_jobs).push_back(std::move(job));
    g_q_cv.notify_one();
}

bool read_ahead_thread() {
    if (g_closed || read_ahead_inline()) return false;
    start();
    return g_started;
}

void read_ahead_clips(ResourceSystem &res, std::vector<std::string> clips) {
    static const bool off = getenv("TOMI_NO_PRELOAD") != nullptr;
    if (off || clips.empty() || read_ahead_inline()) return;
    ResourceSystem *r = &res;
    read_ahead_job(res, [r, clips = std::move(clips)] { for (const std::string &c : clips) load_clip(*r, c); });
}

bool read_ahead_named() {
    static const bool v = [] {
        if (getenv("TOMI_NO_NAMED_AHEAD") || getenv("TOMI_NO_PRELOAD") || read_ahead_inline()) return false;
        for (const char *n : {"named-ahead-off.txt", "no-preload.txt"})
            if (PlatFile *f = plat_file_open(n)) { plat_file_close(f); return false; }
        return true;
    }();
    return v;
}

void names_in_text(ResourceSystem &res, const std::vector<uint8_t> &t, const char *ending, std::vector<std::string> &out) {
    auto in_word = [&](size_t i) { return i < t.size() && (isalnum(t[i]) || t[i] == '_' || t[i] == '-' || t[i] == '\''); };
    for (size_t i = 0; i < t.size(); i++) {
        size_t e = i;
        while (in_word(e)) e++;
        if (e - i >= 6) {
            const std::string n = lower(std::string((const char *)t.data() + i, e - i)) + ending;
            if (n.compare(0, 3, "ui_") != 0 && res.exists(n) && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
        }
        i = e;
    }
}

ReadAheadHold::ReadAheadHold() {
    stop_work();
    // what was queued before this location's loading began goes (the last location's dialogs); the
    // new location's stays queued, read after the flush
    std::lock_guard<std::mutex> lk(g_q_lock);
    const uint32_t now = g_anim_epoch.load();
    size_t dropped = 0;
    for (auto i = g_queue.begin(); i != g_queue.end();) {
        if (i->epoch != now) { i = g_queue.erase(i); dropped++; }
        else ++i;
    }
    if (dropped) {
        plat_log(PLAT_LOG_INFO, "read-ahead: %zu chores of the last location left unread (the rest when used)", dropped);
        g_gen++;
        if (g_queue.empty()) g_batch = Batch{};
    }
}

ReadAheadHold::~ReadAheadHold() { g_work_lock.unlock(); }

std::vector<std::string> read_ahead_waiting() {
    std::lock_guard<std::mutex> lk(g_q_lock);
    std::vector<std::string> out;
    out.reserve(g_queue.size());
    for (const Item &i : g_queue) out.push_back(i.chore);
    return out;
}

}  // namespace tt
