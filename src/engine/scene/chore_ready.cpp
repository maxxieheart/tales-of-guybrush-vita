// See chore_ready.h.
#include "scene/chore_ready.h"

#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#include "anim/mixer.h"
#include "anim/pose.h"
#include "anim/read_ahead.h"
#include "dialog/lipsync.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/style.h"

namespace tt {

namespace {

struct Ready {
    std::unique_ptr<ChoreData> data;
    std::vector<SoundSystem::ChoreSound> sounds;
    std::vector<SubtitleSystem::Line> lines;
    bool has_data = false, has_sounds = false, has_lines = false;   // still to be handed over (none: the game has what it wants of it)
    uint32_t epoch = 0;                                             // g_anim_epoch when made or last named
};
// (never destroyed: the background thread is detached, anim/read_ahead.cpp)
std::mutex &g_lock = *new std::mutex;
std::unordered_map<std::string, Ready> &g_ready = *new std::unordered_map<std::string, Ready>;
std::vector<std::string> &g_pictures = *new std::vector<std::string>;   // ready_chore_pictures'

// what a chore takes over from one played inside it: its attachments, its lines and its sounds (the background thread's own: the
// game may have taken the rest away)
struct Inner {
    std::unique_ptr<ChoreData> data;   // (only its attachments; null: cannot be read)
    std::vector<SubtitleSystem::Line> lines;
    std::vector<SoundSystem::ChoreSound> sounds;
};
std::map<std::string, Inner> &g_inner = *new std::map<std::string, Inner>;

bool on() {
    static const bool v = [] {
        if (getenv("TOMI_NO_READY_CHORES")) return false;
        PlatFile *f = plat_file_open("ready-chores-off.txt");
        if (f) plat_file_close(f);
        return f == nullptr;
    }();
    return v;
}

bool a_chore(const std::string &n) { return n.size() > 6 && n.compare(n.size() - 6, 6, ".chore") == 0; }

void make(ResourceSystem &res, const std::string &key, bool for_outer, int depth, std::vector<std::string> *named);

const Inner &inner(ResourceSystem &res, const std::string &key, int depth, std::vector<std::string> *named) {
    auto it = g_inner.find(key);
    if (it != g_inner.end()) return it->second;
    if (depth < 6) make(res, key, true, depth, named);
    return g_inner[key];
}

// what a chore's values give somebody (ready_chore_make's `named`)
struct Given {
    std::vector<std::string> files;
    std::map<std::string, std::pair<std::set<std::string>, std::set<std::string>>> styles;   // by agent: its guides, its moods
};
Given given_by(const ChoreData &d) {
    static const uint64_t kGuide = crc64("Style Guide"), kMood = crc64("Style Idle");
    Given g;
    for (const ChoreData::PropTrack &t : d.props)
        for (const auto &k : t.keys) {
            if (const std::string &s = k.second.s; !s.empty()) {
                if (t.key == kGuide) g.styles[t.agent_lower].first.insert(lower(s));
                else if (a_chore(lower(s))) g.files.push_back(lower(s));   // (a keep-alive of its own: "User Idle 1", or for a mood)
                else if (t.key == kMood) g.styles[t.agent_lower].second.insert(lower(s));
            }
            for (const char *m : {"mhChore", "mhAnim"})
                if (const MetaValue *f = k.second.member(m); f && !f->s.empty()) g.files.push_back(lower(f->s));
        }
    return g;
}
// (the background thread: a style guide is read for its moods' files)
void add_given(ResourceSystem &res, const Given &g, std::vector<std::string> &named) {
    named.insert(named.end(), g.files.begin(), g.files.end());
    for (const auto &s : g.styles)
        for (const std::string &guide : s.second.first) style_files(res, guide, s.second.second, named);
}

void make(ResourceSystem &res, const std::string &key, bool for_outer, int depth, std::vector<std::string> *named) {
    const uint32_t epoch = g_anim_epoch.load(std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(g_lock);
        auto it = g_ready.find(key);
        if (it != g_ready.end()) it->second.epoch = epoch;
        if (it != g_ready.end() && !for_outer) return;
    }
    const std::shared_ptr<const MetaValue> pv = parsed_chore(res, key);   // (held: the three below find it taken apart)
    if (!pv) return;   // (the game says so when it plays it)
    Ready r;
    r.epoch = epoch;
    r.data = make_chore_data(*pv, key, [&](const std::string &sub) { return inner(res, sub, depth + 1, named).data.get(); });
    r.sounds = SoundSystem::make_chore_sounds(*pv, load_chore_anims(res, key), [&](const std::string &sub) { return inner(res, sub, depth + 1, named).sounds; });
    r.lines = SubtitleSystem::make_chore_lines(*pv, key, [&](const std::string &sub) { return inner(res, sub, depth + 1, named).lines; });
    r.has_data = r.has_sounds = r.has_lines = true;
    // a mood's mouth shapes, too: the table its "Phoneme Table" key names, with its animations
    for (const ChoreData::PropTrack &t : r.data->props)
        for (const auto &k : t.keys) warm_phoneme_table(res, k.second.s);
    if (named) add_given(res, given_by(*r.data), *named);
    Inner &in = g_inner[key];
    in.data = std::make_unique<ChoreData>();
    in.data->attachments = r.data->attachments;
    in.lines = r.lines;
    in.sounds = r.sounds;
    std::lock_guard<std::mutex> lk(g_lock);
    if (g_pictures.size() < 4096)   // (a test program without a picture never asks for them)
        for (const ChoreData::TexTrack &t : r.data->tex)
            for (const auto &n : t.names) if (!n.second.empty()) g_pictures.push_back(n.second);
    g_ready.emplace(key, std::move(r));   // (not in place of one that is there: the game has that one, or takes it)
}

// the entry with something left of it, or null (then marked: the game makes it itself)
Ready *entry(const std::string &key) {
    if (!on() || !a_chore(key)) return nullptr;
    auto r = g_ready.emplace(key, Ready());
    if (r.second) r.first->second.epoch = g_anim_epoch.load(std::memory_order_relaxed);
    return &r.first->second;
}

}  // namespace

void ready_chore_make(ResourceSystem &res, const std::string &chore, std::vector<std::string> *named) {
    if (on() && a_chore(chore)) make(res, chore, false, 0, named);
}

void chore_names_ahead(ResourceSystem &res, const ChoreData &d) {
    if (!read_ahead_named()) return;
    Given g = given_by(d);
    if (g.files.empty() && g.styles.empty()) return;
    ResourceSystem *r = &res;
    read_ahead_job(res, [r, g = std::move(g)] {
        std::vector<std::string> named, chores;
        add_given(*r, g, named);
        for (const std::string &n : named) {
            if (a_chore(n)) chores.push_back(n);
            else load_clip(*r, n);
        }
        read_ahead_queue(*r, "what the scene names", std::move(chores), true);
    });
}

bool ready_chore_data(const std::string &chore, std::unique_ptr<ChoreData> &out) {
    std::lock_guard<std::mutex> lk(g_lock);
    Ready *r = entry(chore);
    if (!r || !r->has_data) return false;
    out = std::move(r->data);
    r->has_data = false;
    return true;
}

bool ready_chore_sounds(const std::string &chore, std::vector<SoundSystem::ChoreSound> &out) {
    std::lock_guard<std::mutex> lk(g_lock);
    Ready *r = entry(chore);
    if (!r || !r->has_sounds) return false;
    out = std::move(r->sounds);
    r->sounds = {};
    r->has_sounds = false;
    return true;
}

bool ready_chore_lines(const std::string &chore, std::vector<SubtitleSystem::Line> &out) {
    std::lock_guard<std::mutex> lk(g_lock);
    Ready *r = entry(chore);
    if (!r || !r->has_lines) return false;
    out = std::move(r->lines);
    r->lines = {};
    r->has_lines = false;
    return true;
}

std::vector<std::string> ready_chore_pictures() {
    std::lock_guard<std::mutex> lk(g_lock);
    std::vector<std::string> v;
    v.swap(g_pictures);
    return v;
}

void ready_chores_flush(uint32_t epoch) {
    std::lock_guard<std::mutex> lk(g_lock);
    size_t left = 0;
    for (auto it = g_ready.begin(); it != g_ready.end();) {
        const Ready &r = it->second;
        // (one the game has taken stays, as a mark: it keeps what it took, and nobody has to make it again)
        if ((r.has_data || r.has_sounds || r.has_lines) && r.epoch < epoch && !interface_chore(it->first)) { it = g_ready.erase(it); left++; }
        else ++it;
    }
    g_inner.clear();
    if (left) plat_log(PLAT_LOG_DEBUG, "chores made ready: %zu of the last location never played", left);
}

}  // namespace tt
