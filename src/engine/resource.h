// Resource lookup: every file of the game by its name, across the mounted .ttarch archives.
// (The original's FileSysBase / ResourceFinder with archive priorities; here the archives are
// searched in the order they were mounted, which the caller chooses.)
#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "meta/meta.h"
#include "ttarch.h"

namespace tt {

// set by whoever reads from a thread of its own (anim/read_ahead): called when the archives are about to
// close, returns once that thread has let go of them for good
extern void (*g_resource_closing)();

class ResourceSystem {
public:
    ~ResourceSystem();
    // Mounts an archive (path below the data root). false if it cannot be opened.
    bool mount(const std::string &rel_path);
    // Mounts every *.ttarch directly in a folder below the data root, sorted by name (the
    // archives' names start with their order: 0_, 1_, 2_ ...). Returns how many.
    // One file of another chapter's archive (path below the data root as it is now); nothing if this chapter has it or that one
    // does not.
    bool borrow(const std::string &rel_path, const std::string &name);
    int mount_folder(const std::string &rel_dir, const std::vector<std::string> &names);

    bool exists(const std::string &name) const;
    bool load(const std::string &name, std::vector<uint8_t> &out);
    // the first `n` bytes (all of a shorter file): what a file says of itself - a sound's or a voice
    // line's length - without reading the rest (a location's music is 1 - 1.4 MB). TOMI_HEAD_WHOLE=1: all of it.
    bool load_head(const std::string &name, size_t n, std::vector<uint8_t> &out);
    // a whole file in pieces, letting other threads read in between: for a big file on a thread of its
    // own (no g_resource_load_tick: that is the main thread's)
    bool load_apart(const std::string &name, std::string &out);
    // For reading many files at once (render/load_many.h): where a file lies, and the lock that
    // every read of an archive holds.
    struct Where { TTArchive *ar; const TTArchive::Entry *e; int order; };   // order: the archive's place among the mounted
    bool find(const std::string &name, Where &out) const;
    // held while an archive is read, by everyone but the background thread (which steps back for them)
    class Turn {
    public:
        explicit Turn(ResourceSystem &r) : r_(r) { r_.front_.fetch_add(1); r_.read_lock_.lock(); }
        ~Turn();
        Turn(const Turn &) = delete;
        Turn &operator=(const Turn &) = delete;
    private:
        ResourceSystem &r_;
    };
    // someone else than the background thread reads now, or waits to
    bool wanted() const { return front_.load(std::memory_order_relaxed) > 0; }
    // The calling thread reads behind the others from now on (the background thread, anim/read_ahead.cpp): a
    // chunk at a time, when nobody else reads, unpacked into a buffer of its own outside the lock. It took
    // turns with the game before, file by file, each throwing away the chunk the other had just unpacked and
    // would need again: 1.1 s for a handful of sounds on the Vita. TOMI_READ_ANY_TURN=1: as before.
    static void read_behind();
    size_t file_count() const { return index_.size(); }
    // lower-case names that start with `prefix` and end with `suffix`, sorted
    std::vector<std::string> names(const std::string &prefix, const std::string &suffix) const;

private:
    bool read_apart(const Where &w, uint8_t *dst);
    void behind_lock();
    std::mutex read_lock_;   // (the update and the drawing load from two threads: game_main)
    std::atomic<int> front_{0};              // who reads now or waits to (Turn)
    std::atomic<uint64_t> front_last_{0};    // when the last of them was done (plat_ticks_us)
    std::vector<std::unique_ptr<TTArchive>> archives_;
    std::unordered_map<std::string, Where> index_;   // lower-case name -> first archive that has it
};

std::string lower(std::string s);

// What a file says of itself - its class's own members, without what follows them (a sound's or a voice
// line's length): from its first 4 KB, or from all of it when they are not enough (long voice lines).
bool load_described(ResourceSystem &res, const std::string &name, const char *type, MetaValue &out);

// The caches of parsed files that the update and the drawing share (clips, skeletons, chore
// animations and look-ats, fonts): held for a lookup and, on a miss, for the load (the update runs
// beside the drawing: game_main, docs/frame-snapshot.md). Recursive: a chore's animations load its clips.
std::recursive_mutex &shared_cache_lock();
// Bumped when entries are removed (flush_anim_caches, anim/mixer.h): each thread then forgets what it
// had looked up. And the loading screen's count (game_main): what was parsed since it began is kept.
extern std::atomic<uint32_t> g_cache_gen, g_anim_epoch;

// When something kept was last asked for, on a clock of seconds of play (game_main; it starts a new second at each location's
// loading): when the memory gets short, what was used longest ago goes first (flush_anim_caches).
extern std::atomic<uint32_t> g_use_clock;
struct UsedMark {
    mutable std::atomic<uint32_t> at{0};
    UsedMark() = default;
    UsedMark(const UsedMark &o) : at(o.at.load(std::memory_order_relaxed)) {}
    UsedMark &operator=(const UsedMark &o) { at.store(o.at.load(std::memory_order_relaxed), std::memory_order_relaxed); return *this; }
    void now() const {
        const uint32_t t = g_use_clock.load(std::memory_order_relaxed);
        if (at.load(std::memory_order_relaxed) != t) at.store(t, std::memory_order_relaxed);   // (written once a second: the threads share it)
    }
};

// A cache of parsed files shared by the threads: each thread remembers what it has looked up (no
// lock then - the drawing and the update look clips up hundreds of times a frame); a miss takes the
// lock only to look and to add - the file is read and parsed outside it, so one thread's big chore
// does not stall the other (r44: 1.3 s frames at LeChuck's line). Two threads may parse the same
// file once each; the first one kept. Entries are never removed.
void log_read(const std::string &key);   // debug, TOMI_READ_LOG=1: said for each one the game itself reads, not the read-ahead thread
template <class T, class Make>
const T *shared_cached(std::map<std::string, std::unique_ptr<T>> &cache, const std::string &key, Make make) {
    thread_local std::unordered_map<const void *, std::unordered_map<std::string, const T *>> mine;
    thread_local uint32_t mine_gen = 0;
    if (const uint32_t gen = g_cache_gen.load(std::memory_order_acquire); gen != mine_gen) { mine.clear(); mine_gen = gen; }
    std::unordered_map<std::string, const T *> &m = mine[&cache];
    auto hit = m.find(key);
    if (hit != m.end()) return hit->second;
    {
        std::lock_guard<std::recursive_mutex> g(shared_cache_lock());
        auto it = cache.find(key);
        if (it != cache.end()) return m[key] = it->second.get();
    }
    log_read(key);
    std::unique_ptr<T> made = make();
    std::lock_guard<std::recursive_mutex> g(shared_cache_lock());
    auto it = cache.find(key);
    if (it == cache.end()) it = cache.emplace(key, std::move(made)).first;
    return m[key] = it->second.get();
}
// the same without reading anything: false when it has not been read yet
template <class T>
bool shared_there(std::map<std::string, std::unique_ptr<T>> &cache, const std::string &key, const T *&out) {
    std::lock_guard<std::recursive_mutex> g(shared_cache_lock());
    const auto it = cache.find(key);
    if (it == cache.end()) return false;
    out = it->second.get();
    return true;
}

// run at every resource load (the loading screen: Resource loading calls ResourceSetLoadingCall's
// code); null: nothing
extern void (*g_resource_load_tick)();

}  // namespace tt
