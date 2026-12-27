#include "resource.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "platform.h"

namespace tt {

std::string lower(std::string s) {
    for (auto &c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}

bool ResourceSystem::mount(const std::string &rel_path) {
    auto ar = std::make_unique<TTArchive>();
    if (!ar->open(rel_path.c_str())) {
        plat_log(PLAT_LOG_WARN, "resource: cannot mount %s: %s", rel_path.c_str(), ar->error().c_str());
        return false;
    }
    for (const auto &e : ar->entries()) index_.emplace(lower(e.name), Where{ar.get(), &e, (int)archives_.size()});
    archives_.push_back(std::move(ar));
    // Slips of the game's own scripts: files asked for under a name that none has. flotsamjungleday.lua (chapter 1) wants the
    // merfolk's tool open once the idols are, by "..._open.chore". TOMI_NAME_SLIPS=1: not found, as before.
    static const char *const slips[][2] = {{"obj_toolmerfolkoyster_open.chore", "obj_toolmerfolkoysteropen.chore"}};
    static const bool as_asked = getenv("TOMI_NAME_SLIPS") != nullptr;
    if (!as_asked)
        for (const auto &s : slips) {
            auto it = index_.find(s[1]);
            if (it != index_.end()) index_.emplace(s[0], it->second);
        }
    return true;
}

bool ResourceSystem::borrow(const std::string &rel_path, const std::string &name) {
    if (index_.count(lower(name))) return false;
    auto ar = std::make_unique<TTArchive>();
    if (!ar->open(rel_path.c_str())) return false;
    for (const auto &e : ar->entries())
        if (lower(e.name) == lower(name)) {
            index_.emplace(lower(name), Where{ar.get(), &e, (int)archives_.size()});
            archives_.push_back(std::move(ar));
            return true;
        }
    return false;
}

int ResourceSystem::mount_folder(const std::string &rel_dir, const std::vector<std::string> &names) {
    std::vector<std::string> sorted = names;
    std::sort(sorted.begin(), sorted.end());
    int n = 0;
    for (const auto &nm : sorted) n += mount(rel_dir.empty() ? nm : rel_dir + "/" + nm);
    return n;
}

std::vector<std::string> ResourceSystem::names(const std::string &prefix, const std::string &suffix) const {
    std::vector<std::string> out;
    for (const auto &kv : index_) {
        const std::string &n = kv.first;
        if (n.size() >= prefix.size() + suffix.size() && n.compare(0, prefix.size(), prefix) == 0 &&
            n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0)
            out.push_back(n);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool ResourceSystem::exists(const std::string &name) const { return index_.count(lower(name)) != 0; }

bool ResourceSystem::find(const std::string &name, Where &out) const {
    auto it = index_.find(lower(name));
    if (it == index_.end()) return false;
    out = it->second;
    return true;
}

void (*g_resource_load_tick)() = nullptr;
void (*g_resource_closing)() = nullptr;

ResourceSystem::~ResourceSystem() { if (g_resource_closing) g_resource_closing(); }

bool ResourceSystem::load_head(const std::string &name, size_t n, std::vector<uint8_t> &out) {
    static const bool whole = getenv("TOMI_HEAD_WHOLE") != nullptr;
    if (whole) return load(name, out);
    if (g_resource_load_tick) g_resource_load_tick();
    auto it = index_.find(lower(name));
    if (it == index_.end()) return false;
    const TTArchive::Entry &e = *it->second.e;
    out.resize(std::min<size_t>(n, e.size));
    Turn g(*this);
    return it->second.ar->read_range(e.offset, (uint32_t)out.size(), out.data());
}

static thread_local bool t_behind = false;

void ResourceSystem::read_behind() { t_behind = getenv("TOMI_READ_ANY_TURN") == nullptr; }

void log_read(const std::string &key) {
    static const bool on = getenv("TOMI_READ_LOG") != nullptr;
    if (on && !t_behind) plat_log(PLAT_LOG_INFO, "read now: %s", key.c_str());
}

ResourceSystem::Turn::~Turn() {
    r_.read_lock_.unlock();
    r_.front_last_.store(plat_ticks_us(), std::memory_order_relaxed);
    r_.front_.fetch_sub(1);
}

// for the background thread: the lock once nobody else reads, wants to, or did in the last 3 ms (they read
// in runs) - after 0.2 s of that in any case
void ResourceSystem::behind_lock() {
    if (t_behind)
        for (const uint64_t t0 = plat_ticks_us();;) {
            const uint64_t now = plat_ticks_us(), last = front_last_.load(std::memory_order_relaxed);
            if (front_.load() == 0 && (now < last || now - last > 3000) && read_lock_.try_lock()) return;
            if (now - t0 > 200000) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    read_lock_.lock();
}

bool ResourceSystem::read_apart(const Where &w, uint8_t *dst) {
    TTArchive &ar = *w.ar;
    const TTArchive::Entry &e = *w.e;
    if (!ar.compressed()) {
        const uint32_t piece = 128 * 1024;
        for (uint32_t at = 0; at < e.size; at += piece) {
            behind_lock();
            const bool ok = ar.read_range(e.offset + at, std::min(piece, e.size - at), dst + at);
            read_lock_.unlock();
            if (!ok) return false;
        }
        return true;
    }
    struct Chunk { const TTArchive *ar = nullptr; size_t i = 0; std::vector<uint8_t> data; };
    static thread_local Chunk kept;   // the one this thread unpacked last (files lie many to a chunk)
    const size_t size = ar.chunk_size();
    for (uint64_t at = e.offset, end = at + e.size; at < end;) {
        const size_t i = (size_t)(at / size), from = (size_t)(at % size);
        if (kept.ar != &ar || kept.i != i) {
            TTArchive::Packed packed;
            behind_lock();
            const bool ok = ar.read_packed(i, 1, packed);
            read_lock_.unlock();
            kept.ar = nullptr;
            kept.data.resize(size);
            size_t got = 0;
            if (!ok || !ar.unpack(packed.bytes(i), ar.packed_size(i), kept.data.data(), size, got)) return false;
            kept.data.resize(got);
            kept.ar = &ar;
            kept.i = i;
        }
        if (from >= kept.data.size()) return false;
        const size_t k = (size_t)std::min<uint64_t>(kept.data.size() - from, end - at);
        memcpy(dst, kept.data.data() + from, k);
        dst += k;
        at += k;
    }
    return true;
}

bool ResourceSystem::load_apart(const std::string &name, std::string &out) {
    auto it = index_.find(lower(name));
    if (it == index_.end()) return false;
    out.resize(it->second.e->size);
    return read_apart(it->second, (uint8_t *)&out[0]);
}

bool load_described(ResourceSystem &res, const std::string &name, const char *type, MetaValue &out) {
    std::vector<uint8_t> buf;
    const size_t head = 4096;
    if (!res.load_head(name, head, buf)) return false;
    {
        MetaReader r;
        if (r.parse_head(buf.data(), buf.size(), type, out)) return true;
    }
    if (buf.size() != head) return false;   // (that was all of it)
    out = MetaValue();
    MetaReader r;
    return res.load(name, buf) && r.parse_head(buf.data(), buf.size(), type, out);
}

bool ResourceSystem::load(const std::string &name, std::vector<uint8_t> &out) {
    if (g_resource_load_tick) g_resource_load_tick();
    auto it = index_.find(lower(name));
    if (it == index_.end()) return false;
    if (t_behind) {
        out.resize(it->second.e->size);
        return read_apart(it->second, out.data());
    }
    Turn g(*this);   // (the archives' files and buffers: one reader at a time)
    return it->second.ar->read(*it->second.e, out);
}

std::atomic<uint32_t> g_cache_gen{1}, g_anim_epoch{1}, g_use_clock{1};

std::recursive_mutex &shared_cache_lock() {
    static std::recursive_mutex m;
    return m;
}

}  // namespace tt
