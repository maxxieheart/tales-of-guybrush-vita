#include "dialog/lipsync.h"

#include <cstdlib>

#include "anim/compressed_keys.h"
#include "anim/pose.h"
#include "anim/read_ahead.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"

namespace tt {

namespace {

// CatmullRomCurve<float> through p0..p3, at u in [0, 1] between p1 and p2
float catmull_rom(float p0, float p1, float p2, float p3, float u) {
    return 0.5f * (2 * p1 + (-p0 + p2) * u + (2 * p0 - 5 * p1 + 4 * p2 - p3) * u * u +
                   (-p0 + 3 * p1 - 3 * p2 + p3) * u * u * u);
}

using Table = std::map<uint64_t, std::string>;

const Table &phoneme_table(ResourceSystem &res, const std::string &key) {
    static std::map<std::string, std::unique_ptr<Table>> &cache = *new std::map<std::string, std::unique_ptr<Table>>;   // (shared with the background thread)
    return *shared_cached(cache, key, [&] {
        auto t = std::make_unique<Table>();
        std::vector<uint8_t> buf;
        MetaReader r;
        MetaValue v;
        if (!res.load(key, buf) || !r.parse(buf.data(), buf.size(), "PhonemeTable", v)) {
            plat_log(PLAT_LOG_WARN, "lip sync: cannot read the phoneme table %s", key.c_str());
            return t;
        }
        if (const MetaValue *m = v.member("mAnimations")) {   // Map<Symbol, PhonemeEntry>
            for (size_t k = 0; k + 1 < m->items.size(); k += 2) {
                const MetaValue *anim = m->items[k + 1].member("mAnimation");   // AnimOrChore
                const MetaValue *h = anim ? anim->member("mhAnim") : nullptr;
                if (h) (*t)[m->items[k].sym()] = h->s;
            }
        }
        return t;
    });
}

std::vector<std::string> mouths(const Table &t) {
    std::vector<std::string> clips;
    for (const auto &kv : t) if (kv.second.size() > 4) clips.push_back(lower(kv.second));
    return clips;
}

}  // namespace

void warm_phoneme_table(ResourceSystem &res, const std::string &name) {
    if (name.size() < 8 || lower(name).compare(name.size() - 7, 7, ".ptable") != 0) return;
    for (const std::string &c : mouths(phoneme_table(res, lower(name)))) load_clip(res, c);
}

const std::map<uint64_t, std::string> &LipSyncSystem::table(const std::string &name, ScriptManager &sm) {
    const std::string key = lower(name);
    const Table &t = phoneme_table(sm.resources(), key);
    // its mouths are read now, in the background: each was read by the drawing at the first word that needed it, eleven or so in
    // a mood's first two seconds (asked for once a location: they go with it)
    if (uint32_t &at = read_at_[key]; at != g_anim_epoch.load(std::memory_order_relaxed)) {
        at = g_anim_epoch.load(std::memory_order_relaxed);
        read_ahead_clips(sm.resources(), mouths(t));
    }
    return t;
}

void LipSyncSystem::phoneme_key(const std::string &agent_name, const PhonemeKeyValue &key, ScriptManager &sm) {
    World &w = sm.world();
    Agent *a = w.find_agent(agent_name);
    if (!a || !a->props) return;
    // LipSync::OnSetupAgent 0xb4138: agents whose properties have module_lipsync.prop up the tree
    if (!a->props->has_parent("module_lipsync.prop", w.props())) return;
    if (const PropertySetKey *en = a->props->find(crc64("Phoneme Enable"), w.props()))
        if (en->value.kind == MetaValue::Bool && !en->value.i) return;
    const PropertySetKey *tk = a->props->find(crc64("Phoneme Table"), w.props());
    if (!tk || tk->value.s.empty()) return;
    if (key.phoneme < 0 || key.phoneme >= 13) return;
    std::string ph = kPhonemeNames[key.phoneme];
    {   // (log when an agent's table changes: moods switch it)
        static std::map<std::string, std::string> last;
        std::string &l = last[lower(agent_name)];
        if (l != tk->value.s) { l = tk->value.s; plat_log(PLAT_LOG_DEBUG, "lipsync %s: table %s", agent_name.c_str(), l.c_str()); }
    }
    const auto &t = table(tk->value.s, sm);
    auto anim = t.find(crc64(ph));             // PhonemeTable::GetPhonemeAnimation
    if (anim == t.end()) return;               // _CreatePhonemeEntry: no animation, no entry
    AgentLipSync &ls = agents_[lower(agent_name)];   // (lower case: the renderer asks so)
    // TableEntry::StartPhonemeEntry: the phoneme's entry (restarted if it plays) with the key's
    // timings, on top of the others
    Entry *e = nullptr;
    for (auto &x : ls.active) if (x.phoneme == ph) e = &x;
    if (!e) { ls.active.emplace_back(); e = &ls.active.back(); }
    e->phoneme = ph;
    e->animation = anim->second;
    e->time = 0;
    e->fade_in = key.fade_in;
    e->hold = key.hold;
    e->fade_out = key.fade_out;
    e->target = key.contribution;
    e->priority = ls.next_priority;
    if (getenv("TOMI_LIPSYNC_LOG"))
        plat_log(PLAT_LOG_DEBUG, "lip sync %s: %s -> %s (%.2f/%.2f/%.2f, %.2f)", agent_name.c_str(), ph.c_str(),
                 e->animation.c_str(), e->fade_in, e->hold, e->fade_out, e->target);
    ls.next_priority += 100;
}

void LipSyncSystem::update(float dt) {
    for (auto it = agents_.begin(); it != agents_.end();) {
        AgentLipSync &ls = it->second;
        for (size_t i = 0; i < ls.active.size();) {
            Entry &e = ls.active[i];
            float total = e.fade_in + e.hold + e.fade_out, t = e.time, T = e.target;
            if (t < total) {
                if (t < e.fade_in) e.contribution = catmull_rom(0, 0, T, T, e.fade_in > 0 ? t / e.fade_in : 1);
                else if (t < e.fade_in + e.hold) e.contribution = catmull_rom(0, T, T, 0, e.hold > 0 ? (t - e.fade_in) / e.hold : 1);
                else e.contribution = catmull_rom(T, T, 0, 0, e.fade_out > 0 ? (t - e.fade_in - e.hold) / e.fade_out : 1);
                e.time += dt;
            }
            if (e.time >= total) ls.active.erase(ls.active.begin() + i);   // StopPhonemeEntry
            else i++;
        }
        if (ls.active.empty()) {
            ls.next_priority = 11100;   // PeriodicCall: no entry left
            it = agents_.erase(it);
        } else {
            ++it;
        }
    }
}

const std::vector<LipSyncSystem::Entry> *LipSyncSystem::entries(const std::string &agent) const {
    auto it = agents_.find(lower(agent));
    return it == agents_.end() ? nullptr : &it->second.active;
}

}  // namespace tt
