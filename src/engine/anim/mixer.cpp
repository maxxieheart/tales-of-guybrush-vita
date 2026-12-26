#include "anim/mixer.h"

#include <cstdlib>

#include <algorithm>
#include <cmath>
#include <functional>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "anim/read_ahead.h"
#include "meta/meta.h"
#include "platform.h"
#include "resource.h"
#include "scene/chore_ready.h"

namespace tt {

namespace {

bool ends_with(const std::string &s, const char *e) {
    size_t n = strlen(e);
    return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}

// the value's mName (in its AnimationValueInterfaceBase base class), searched depth first
const MetaValue *find_member(const MetaValue &v, const char *name, int depth = 0) {
    if (const MetaValue *m = v.member(name)) return m;
    if (depth > 4) return nullptr;
    for (size_t i = 0; i < v.names.size() && i < v.items.size(); i++)
        if (v.names[i].compare(0, 10, "Baseclass_") == 0)
            if (const MetaValue *m = find_member(v.items[i], name, depth + 1)) return m;
    return nullptr;
}


}  // namespace

static std::map<std::string, std::unique_ptr<ChoreAnims>> g_chore_anims;

bool ChoreAnims::names(const std::string &agent_lower) const { return std::binary_search(agents.begin(), agents.end(), agent_lower); }

bool default_lost() {
    static const bool v = getenv("TOMI_DEFAULT_LOST") != nullptr;
    return v;
}

bool plays_default(const ChoreAnims::Res &r, const ChoreAnims &inner) {
    static const std::string def = "default";
    return !default_lost() && r.agent != def && !r.agent.empty() && inner.names(def) && !inner.names(r.agent);
}

bool inner_for_all() {
    static const bool v = getenv("TOMI_INNER_FOR_ALL") != nullptr;
    return v;
}

bool InnerFor::has(const std::string &agent_lower) const { return all || std::find(who.begin(), who.end(), agent_lower) != who.end(); }

InnerFor inner_for(const ChoreAnims &outer, int index, const ChoreAnims *inner, const InnerFor &of, const std::string &on) {
    static const std::string def = "default";
    InnerFor f;
    if (inner_for_all()) return f;
    f.all = false;
    for (const ChoreAnims::Res &q : outer.res) {
        if (q.index != index) continue;
        if (q.agent.empty()) { f.all = true; f.who.clear(); return f; }
        if (!of.has(q.agent)) continue;
        f.who.push_back(q.agent);
        if (q.agent == def && !on.empty()) f.who.push_back(on);   // (called by its own name in there)
        if (inner && q.agent != def && inner->names(def) && !inner->names(q.agent)) f.who.push_back(def);
    }
    return f;
}

namespace {
struct ParsedChore { std::string key; std::shared_ptr<const MetaValue> v; size_t size = 0; };
std::mutex g_parsed_lock;
std::deque<ParsedChore> g_parsed;   // the last one first
}  // namespace

std::shared_ptr<const MetaValue> parsed_chore(ResourceSystem &res, const std::string &key) {
    {
        std::lock_guard<std::mutex> lk(g_parsed_lock);
        for (auto it = g_parsed.begin(); it != g_parsed.end(); ++it)
            if (it->key == key) {
                std::rotate(g_parsed.begin(), it, it + 1);
                return g_parsed.front().v;
            }
    }
    std::vector<uint8_t> buf;
    MetaReader r;
    auto v = std::make_shared<MetaValue>();
    if (!res.load(key, buf) || !r.parse(buf.data(), buf.size(), "Chore", *v)) return nullptr;
    std::deque<ParsedChore> gone;   // (taken down outside the lock: thousands of small pieces)
    std::lock_guard<std::mutex> lk(g_parsed_lock);
    g_parsed.push_front({key, v, buf.size()});
    size_t size = 0;
    for (size_t i = 1; i < g_parsed.size();)
        if (i >= 6 || (size += g_parsed[i].size) > 64 * 1024) {
            gone.push_back(std::move(g_parsed[i]));
            g_parsed.erase(g_parsed.begin() + (long)i);
        } else {
            i++;
        }
    return v;
}

static const ChoreAnims *read_chore_anims(ResourceSystem &res, const std::string &key);
const ChoreAnims *load_chore_anims(ResourceSystem &res, const std::string &chore) {
    const ChoreAnims *ca = read_chore_anims(res, lower(chore));
    if (ca) ca->used.now();
    return ca;
}
static const ChoreAnims *read_chore_anims(ResourceSystem &res, const std::string &key) {
    auto &cache = g_chore_anims;
    return shared_cached(cache, key, [&] {
    std::unique_ptr<ChoreAnims> ca;
    const std::shared_ptr<const MetaValue> pv = parsed_chore(res, key);
    if (pv) {
        const MetaValue &v = *pv;
        ca = std::make_unique<ChoreAnims>();
        ca->born = g_anim_epoch.load(std::memory_order_relaxed);
        if (const MetaValue *l = v.member("mLength")) ca->length = (float)l->f;
        const MetaValue *rs = v.member("mResources"), *ags = v.member("mAgents");
        if (rs && ags)
            for (const auto &ag : ags->items) {
                const MetaValue *nm = ag.member("mAgentName"), *idx = ag.member("mResources");
                if (nm) ca->agents.push_back(lower(nm->s));
                if (!nm || !idx) continue;
                for (const auto &i : idx->items) {
                    if (i.i < 0 || i.i >= (int64_t)rs->items.size()) continue;
                    const MetaValue &cr = rs->items[(size_t)i.i];
                    const MetaValue *obj = cr.member("mhObject");
                    std::string on = obj ? lower(obj->s) : std::string();
                    while (!on.empty() && on.back() == ' ') on.pop_back();   // (names with a trailing space)
                    if (!(ends_with(on, ".anm") || ends_with(on, ".chore"))) continue;
                    if (const MetaValue *en = cr.member("mbEnabled"); en && !en->i) continue;
                    ChoreAnims::Res rr;
                    rr.agent = lower(nm->s);
                    rr.anm = on;
                    rr.index = (int)i.i;
                    if (const MetaValue *p = cr.member("mPriority")) rr.priority = (int)p->i;
                    if (const MetaValue *rl = cr.member("mResLength")) rr.length = (float)rl->f;
                    if (const MetaValue *np = cr.member("mbNoPose")) rr.pose = np->i == 0;
                    if (const MetaValue *fl = cr.member("mFlags")) rr.stay = ((fl->items.empty() ? fl->i : fl->items[0].i) & 1) != 0;
                    if (const MetaValue *gi = cr.member("mResourceGroupInclude"))
                        for (size_t i = 0; i + 1 < gi->items.size(); i += 2)
                            rr.include.push_back({lower(gi->items[i].s), (float)gi->items[i + 1].f});
                    if (const MetaValue *bl = cr.member("mBlocks"))
                        for (const auto &b : bl->items) {
                            const MetaValue *s0 = b.member("mStartTime"), *s1 = b.member("mEndTime");
                            if (s0 && s1) rr.blocks.push_back({(float)s0->f, (float)s1->f});
                        }
                    const MetaValue *ctl = cr.member("mControlAnimation");
                    const MetaValue *vals = ctl ? ctl->member("mValues") : nullptr;
                    if (vals)
                        for (const auto &cv : vals->items) {
                            if (cv.type != "KeyframedValue<float>") continue;
                            const MetaValue *n = find_member(cv, "mName");
                            if (!n) continue;
                            if ((uint64_t)n->i == crc64("time")) load_keys(cv, rr.time);
                            else if ((uint64_t)n->i == crc64("contribution")) load_keys(cv, rr.contribution);
                        }
                    ca->res.push_back(std::move(rr));
                }
            }
        // nested chores that belong to no agent (the opening's fx_lightningstorm.chore): kept under
        // the agent "" - the property pass (chore_play.cpp) applies their keyed values
        if (rs) {
            std::set<int64_t> used;
            if (ags)
                for (const auto &ag : ags->items)
                    if (const MetaValue *idx = ag.member("mResources"))
                        for (const auto &i : idx->items) used.insert(i.i);
            for (size_t ri = 0; ri < rs->items.size(); ri++) {
                if (used.count((int64_t)ri)) continue;
                const MetaValue &cr = rs->items[ri];
                const MetaValue *obj = cr.member("mhObject");
                std::string on = obj ? lower(obj->s) : std::string();
                while (!on.empty() && on.back() == ' ') on.pop_back();   // ("fx_lightningstorm.chore " in the opening)
                if (!ends_with(on, ".chore")) continue;
                if (const MetaValue *en = cr.member("mbEnabled"); en && !en->i) continue;
                ChoreAnims::Res rr;
                rr.anm = on;
                rr.index = (int)ri;
                if (const MetaValue *p = cr.member("mPriority")) rr.priority = (int)p->i;
                if (const MetaValue *bl = cr.member("mBlocks"))
                    for (const auto &b : bl->items) {
                        const MetaValue *s0 = b.member("mStartTime"), *s1 = b.member("mEndTime");
                        if (s0 && s1) rr.blocks.push_back({(float)s0->f, (float)s1->f});
                    }
                const MetaValue *ctl = cr.member("mControlAnimation");
                if (const MetaValue *vals = ctl ? ctl->member("mValues") : nullptr)
                    for (const auto &cv : vals->items) {
                        if (cv.type != "KeyframedValue<float>") continue;
                        const MetaValue *n = find_member(cv, "mName");
                        if (!n) continue;
                        if ((uint64_t)n->i == crc64("time")) load_keys(cv, rr.time);
                        else if ((uint64_t)n->i == crc64("contribution")) load_keys(cv, rr.contribution);
                    }
                ca->res.push_back(std::move(rr));
            }
        }
    }
    if (ca) std::sort(ca->agents.begin(), ca->agents.end());
    if (ca)
        for (size_t i = 0; i < ca->res.size(); i++) ca->by_agent[ca->res[i].agent].push_back(i);
    return ca;
    });
}

namespace {
// (TOMI_BY_BLOCKS=1) a held pose's frame: the clip's last key before its end - a clip's time was wrapped
// at its full length to its first frame (pose.cpp, clip_time): sk14_lechuckswordingut_tograbguybrush's root
// is -0.82 back at 4.13 s and -1.01 at 4.267 s, its first frame's; the real game holds the -0.82 (oracle
// demoendpose.txt / demoendguy.txt: LeChuck's root, wrists and the held Guybrush). Once per clip.
static std::mutex g_held_lock;
static std::map<const AnimClip *, float> g_held_memo;

float held_time(const AnimClip &clip) {
    auto &memo = g_held_memo;
    std::lock_guard<std::mutex> lk(g_held_lock);
    auto it = memo.find(&clip);
    if (it != memo.end()) return it->second;
    float best = -1;
    for (const auto &tr : clip.tracks)
        for (uint32_t k = 0; k < tr.n; k++)
            if (tr.time[k] < clip.length - 1e-3f && tr.time[k] > best) best = tr.time[k];
    const float v = best >= 0 ? best : clip.length;
    memo[&clip] = v;
    return v;
}
thread_local bool g_holding = false;   // (chore_layers: adding the held poses)
thread_local float g_nest_count = 1;   // (chore_layers: how much the inner chores being gone through count, together)
}  // namespace

bool keys_by_blocks() {
    static const bool v = getenv("TOMI_BY_BLOCKS") != nullptr;
    return v;
}

bool nest_linear() {
    static const bool v = getenv("TOMI_NEST_LINEAR") != nullptr;
    return v;
}

float resource_weight(const ChoreAnims::Res &r, float t) {
    if (!keys_by_blocks() && r.pose && !r.contribution.empty()) return sample(r.contribution, t, 1.0f);
    bool inside = r.blocks.empty();   // (no contribution keys, or not to be held: its blocks after all - none in chapter 1)
    for (const auto &b : r.blocks) if (t >= b.first && t <= b.second) inside = true;
    return !inside ? 0.0f : r.contribution.empty() ? 1.0f : sample(r.contribution, t, 1.0f);
}

void chore_layers(ResourceSystem &res, const ChoreAnims &c, const std::string &agent_lower, float t, float scale,
                  int group, std::vector<AnimLayer> &out, bool looping) {
    static thread_local int depth = 0;   // (the update and the drawing both build layers: per thread)
    const ChoreAnims::Res *held = nullptr;   // the pose resource whose block ended last
    float held_end = -1e30f;
    // every pose resource whose blocks have all ended (and none holds the time): its last frame.
    // One list per nesting level: a nested chore's resource runs chore_layers again, and with one
    // list per thread that call emptied the caller's - in the end cut-scene a nested chore playing
    // over 15.7 - 17.5 s wiped the held sk14_lechuckswordingut_tograbguybrush (Guybrush up in
    // LeChuck's grip, the cutlass on him), and he dropped to the deck until it ended; the real game
    // holds him the whole time (oracle demoendsword.txt). TOMI_HOLD_SHARED=1: one list, as before.
    static const bool hold_shared = getenv("TOMI_HOLD_SHARED") != nullptr;
    // (a fixed array: a nested call never moves the caller's list; the nesting stops at depth 4)
    static thread_local std::vector<std::pair<const ChoreAnims::Res *, float>> held_lists[8];
    const size_t level = hold_shared ? 0 : (size_t)(depth < 7 ? depth : 7);
    std::vector<std::pair<const ChoreAnims::Res *, float>> &held_all = held_lists[level];
    held_all.clear();
    auto add = [&](const ChoreAnims::Res &r, float tt, float w, int prio_shift) {
        if (!r.resolved.v.load(std::memory_order_acquire)) {   // (once: a name lookup per layer per frame otherwise)
            std::lock_guard<std::recursive_mutex> lock(shared_cache_lock());   // (two threads may meet here)
            if (!r.resolved.v.load(std::memory_order_relaxed)) {
                if (ends_with(r.anm, ".chore")) r.sub = load_chore_anims(res, r.anm);
                else r.clip = load_clip(res, r.anm);
                r.resolved.v.store(true, std::memory_order_release);
            }
        }
        if (ends_with(r.anm, ".chore")) {
            const ChoreAnims *sub = depth < 4 ? r.sub : nullptr;
            if (!sub) return;
            // a time key of 1 is the resource's own length (mResLength), not the animation's: the
            // opening's sk14_lechuck_voodooanimb (4.17 s) has mResLength 2.667 over a 2.667 s block, so
            // it plays at its own speed and never reaches its arms-down end (the real LeChuck's wrists
            // over 114.6-117.3 s, oracle bonesweep.txt; spread over the block they dropped at 116.8 s).
            // TOMI_TIME_BY_CLIP=1: by the animation's length, as before.
            static const bool by_clip = getenv("TOMI_TIME_BY_CLIP") != nullptr;
            float st = r.time.empty() ? tt : sample(r.time, tt, 0.0f) * (r.length > 0 && !by_clip ? r.length : sub->length);
            size_t from = out.size();
            // its contribution counts twice, as it does for the inner chores' keyed values (chore_play.cpp, oracle
            // demoendlights.txt): once in its own animations' and once more where its mix enters this chore's. Elaine
            // struggling in the ropes (sk03_elainetiedup_struggled.chore fading in and out over 1.6 s, four such fades in
            // the 30 s of oracle decksweep.txt): her head 20 - 23 mm off in the fades, now 1 mm as in between.
            // TOMI_NEST_LINEAR=1: once, as before.
            const float outer_count = g_nest_count;
            if (!nest_linear()) g_nest_count *= w > 1 ? 1 : w;
            depth++;
            chore_layers(res, *sub, agent_lower, st, w > 1 ? 1 : w, group, out);
            if (plays_default(r, *sub)) {
                static const std::string def = "default";
                chore_layers(res, *sub, def, st, w > 1 ? 1 : w, group, out);
            }
            depth--;
            g_nest_count = outer_count;
            // the nested chore is mixed on its own and enters this chore's mix as one value at its
            // resource's priority (mix() below); TOMI_MIX_OLD=1 (the port's earlier ranks): its
            // layers above this chore's own by 1000 x that priority
            for (size_t i = from; i < out.size(); i++) {
                out[i].priority += r.priority * 1000 + prio_shift;
                if (r.stay) out[i].stay = true;
                if (depth < AnimLayer::kMaxNest) {
                    out[i].nest_prio[depth] = r.priority + prio_shift;
                    out[i].nest_id[depth] = &r;
                }
            }
            return;
        }
        const AnimClip *clip = r.clip;
        if (!clip) return;
        AnimLayer l;
        l.clip = clip;
        static const bool by_clip = getenv("TOMI_TIME_BY_CLIP") != nullptr;   // (see the nested chores above)
        l.time = r.time.empty() ? tt : sample(r.time, tt, 0.0f) * (r.length > 0 && !by_clip ? r.length : clip->length);
        static const bool hold_at_end = getenv("TOMI_HOLD_AT_END") != nullptr;   // (the closing key, as before)
        if (g_holding && !hold_at_end) { const float ht = held_time(*clip); if (l.time > ht) l.time = ht; }
        // (its time keys never lead past its end; at it the clip shows its last frame - pose.cpp, clip_time)
        if (l.time > clip->length && !end_wraps()) l.time = clip->length;
        l.weight = (w > 1 ? 1 : w) * g_nest_count;
        l.group = group;
        l.priority = r.priority + prio_shift;
        l.include = r.include.empty() ? nullptr : &r.include;
        l.stay = r.stay;
        if (depth < AnimLayer::kMaxNest) {
            l.nest = depth + 1;
            l.nest_prio[depth] = r.priority + prio_shift;
            l.nest_id[depth] = &r;
        }
        out.push_back(l);
    };
    auto mine = c.by_agent.find(agent_lower);   // (only this agent's resources)
    if (mine == c.by_agent.end()) return;
    bool added_now = false;   // (a resource of the agent's plays at t)
    if (static const char *rd = getenv("TOMI_RES_DUMP"); rd && agent_lower == rd) {   // debug: the agent's resources, once per chore
        static thread_local std::set<const ChoreAnims *> seen;   // (per thread: a few repeats at most)
        if (seen.insert(&c).second)
            for (size_t ri : mine->second) {
                const ChoreAnims::Res &r = c.res[ri];
                std::string bl;
                for (const auto &b : r.blocks) bl += " " + std::to_string(b.first).substr(0, 6) + "-" + std::to_string(b.second).substr(0, 6);
                plat_log(PLAT_LOG_INFO, "res %s prio %d pose %d length %.3f contrib keys %zu blocks%s", r.anm.c_str(), r.priority, (int)r.pose,
                         r.length, r.contribution.size(), bl.c_str());
                for (const auto &k : r.time)
                    plat_log(PLAT_LOG_INFO, "    time key %.3f -> %.4f (tangent %d%s)", k.time, k.value, k.tangent, k.interpolate ? "" : ", held");
                for (const auto &k : r.contribution)
                    plat_log(PLAT_LOG_INFO, "    contribution key %.3f -> %.4f (tangent %d%s)", k.time, k.value, k.tangent, k.interpolate ? "" : ", held");
            }
    }
    // An animation counts at every moment of its chore as its keys say: the contribution key how much, the time key where in it,
    // before the first key as the first one says, after the last as the last one does - always at its own priority. Its blocks
    // (the bars the animators saw) say nothing here. An arm that points on between two blocks, a pose held after the last one,
    // the first frame held before the first one, the ships tilted from the start, Guybrush's idle at its loop's start: all of
    // that is in the keys, and each had a rule of its own in the port, some with the wrong rank (a held pose was put under
    // whatever plays: Winslow's arm on the tilting ship dropped 0.5 m at every gesture's end, the monkeys fell out of their
    // hiding holes). Against the real game's bones (oracle bonesweep.txt, decksweep.txt, demoend*.txt, beachmarshallbones.txt):
    // Guybrush in the opening 12 -> 1 mm off on average, Elaine 4 -> 2, LeChuck's head 1.16 -> 0.91 degrees, MonkeyA 16 -> 11 mm
    // with none of its 0.28 m leaps left, nothing worse. TOMI_BY_BLOCKS=1: by the blocks, with those rules, as before.
    if (!keys_by_blocks()) {
        for (size_t ri : mine->second) {
            const ChoreAnims::Res &r = c.res[ri];
            const float w = resource_weight(r, t) * scale;
            if (w > 0.001f) add(r, t, w, 0);
        }
        return;
    }
    for (size_t ri : mine->second) {
        const ChoreAnims::Res &r = c.res[ri];
        if (!r.blocks.empty()) {
            bool inside = false, before_all = true;
            for (const auto &b : r.blocks) {
                if (t >= b.first && t <= b.second) inside = true;
                else if (r.pose && b.second < t && b.second > held_end) { held = &r; held_end = b.second; }
                if (b.first <= t) before_all = false;
            }
            if (!inside && r.pose) {
                float last = -1e30f;
                bool later = false;
                for (const auto &b : r.blocks) { if (b.second < t && b.second > last) last = b.second; if (b.first > t) later = true; }
                if (last > -1e29f && !later) held_all.push_back({&r, last});
                // a looping chore before this resource's first block of the loop: its pose from the
                // loop before (its last block's end). Guybrush's deck idle
                // adv_demo_guybrushkeepaliveanxious (60 s) starts its body idle 0.198 s into each loop:
                // with nothing held he stood in the rest pose - the T-pose - for ~5 frames every 53 s
                // (Guybrush showed his T-pose now and then). TOMI_NO_LOOP_HOLD=1: as before.
                static const bool no_loop_hold = getenv("TOMI_NO_LOOP_HOLD") != nullptr;
                if (looping && depth == 0 && last <= -1e29f && !no_loop_hold) {
                    float end = -1e30f;
                    for (const auto &b : r.blocks) if (b.second > end) end = b.second;
                    if (end > t) held_all.push_back({&r, end});
                }
            }
            // before its first block a resource still plays where its contribution keys already
            // stand above 0 (at its time keys' first value): the opening's
            // sk14_action_lechuckputjacquesonrailing.chore (block 80.54 - 94.88 s, time keys from
            // 80.54 s) has its contribution at 1 from 78.31 s, and the real LeChuck turns to its first
            // frame there - facing the camera over 78.5 - 80.5 s, where the port kept the
            // sk14_idle_holdmonkey turn (oracle bonesweep.txt). TOMI_NO_CONTRIB_EARLY=1: blocks only.
            static const bool no_early = getenv("TOMI_NO_CONTRIB_EARLY") != nullptr;
            if (!inside && before_all && !no_early && !r.contribution.empty() && t >= r.contribution.front().time &&
                sample(r.contribution, t, 0.0f) > 0.001f)
                inside = true;
            if (!inside) continue;
        }
        float w = r.contribution.empty() ? 1.0f : sample(r.contribution, t, 1.0f);
        w *= scale;
        if (w <= 0.001f) continue;
        add(r, t, w, 0);
        added_now = true;
    }
    // the held poses: each finished pose resource's frame at its last block's end, weight 1 (times
    // the chore's) - under the chore's playing resources but over the agent's idles (their mix
    // bases -10000 / -20000 / -30000), the later-ended over the earlier. The end cut-scene's
    // sk14_lechuckswordingut_tograbguybrush (block 11.52 - 15.78 s) keeps LeChuck in its last frame
    // until 21.4 s in the real game - his root 0.9 m back (oracle demoendpose.txt: root z -8.21 at
    // 18.7 s; the agent stays at -7.32, demoendagent.txt); the port kept only the last-ended
    // resource (a head gesture, ended 18.37 s) and under the idles, so he stood up in front of the
    // cut-scene camera, which was inside him (strange shots filled the whole screen).
    // TOMI_HOLD_LAST_ONLY=1: as before (the last-ended one, under everything).
    static const bool hold_last_only = getenv("TOMI_HOLD_LAST_ONLY") != nullptr;
    if (hold_last_only) {
        if (held) add(*held, held_end, scale, -1000000);
    } else {
        static const bool held_full = getenv("TOMI_HOLD_FULL") != nullptr;
        for (const auto &h : held_all) {
            int shift = -6000 + (int)(h.second * 4.0f);   // (later-ended higher; chores up to ~250 s)
            if (shift > -1000) shift = -1000;
            // at the resource's contribution now (TOMI_HOLD_FULL=1: 1): keys after the block still
            // steer the held pose - the end cut-scene's sk14_lechuckswordingut_tograbguybrush (block
            // 11.52 - 15.78 s) keeps its contribution at 1 until 24.18 s, then 0: the real game holds
            // Guybrush up in LeChuck's grip until then and has him on the deck from 24.9 s (oracle
            // demoendguynode.txt). TOMI_HOLD_WEIGHT_AT_END=1: the contribution where the block ended.
            static const bool weight_at_end = getenv("TOMI_HOLD_WEIGHT_AT_END") != nullptr;
            float w = scale;
            if (!held_full && !h.first->contribution.empty())
                w *= sample(h.first->contribution, weight_at_end ? h.second : t, 1.0f);
            if (static const bool hl = getenv("TOMI_HOLD_LOG") != nullptr; hl)
                plat_log(PLAT_LOG_INFO, "held %s at %.2f weight %.3f (%s, t %.2f, depth %d)", h.first->anm.c_str(), h.second, w, agent_lower.c_str(), t, depth);
            if (w > 0.001f) {
                const bool was = g_holding;
                g_holding = true;
                add(*h.first, h.second, w, shift);
                g_holding = was;
            }
        }
    }
    // nothing of the agent's has played in this chore yet (none plays, none ended): the bones take
    // the first frame of the pose resource to come first, over the agent's idles (as a held pose).
    // The beach arrival's Marshall stands 0.9 m back, still, at the first frame of
    // sk20_action_pirateAWalkToStop (block from 17.94 s) over 13 - 17.7 s in the real game (oracle
    // beachmarshallbones.txt) - the port had his idle at his node, his legs filling the shot; the
    // real Guybrush likewise does not move off screen in the opening (bonesweep.txt).
    // TOMI_NO_FIRST_FRAME_HOLD=1: as before (the agent's idle).
    static const bool no_first_hold = getenv("TOMI_NO_FIRST_FRAME_HOLD") != nullptr;
    if (!no_first_hold && !added_now && held_all.empty() && !held && depth == 0) {
        const ChoreAnims::Res *next = nullptr;
        float next_start = 1e30f;
        for (size_t ri : mine->second) {
            const ChoreAnims::Res &r = c.res[ri];
            if (!r.pose) continue;
            for (const auto &b : r.blocks)
                if (b.first > t && b.first < next_start) { next = &r; next_start = b.first; }
        }
        if (next) {
            bool bones = ends_with(next->anm, ".chore");
            if (!bones) {
                if (!next->resolved.v.load(std::memory_order_acquire)) {
                    std::lock_guard<std::recursive_mutex> lock(shared_cache_lock());
                    if (!next->resolved.v.load(std::memory_order_relaxed)) {
                        next->clip = load_clip(res, next->anm);
                        next->resolved.v.store(true, std::memory_order_release);
                    }
                }
                bones = next->clip && !next->clip->tracks.empty();
            }
            float w = scale * (next->contribution.empty() ? 1.0f : sample(next->contribution, next_start, 1.0f));
            int shift = -6000 + (int)(next_start * 4.0f);
            if (shift > -1000) shift = -1000;
            if (bones && w > 0.001f) add(*next, next_start, w, shift);
        }
    }
    // before any block of the chore has ended, an animation of the agent's own node (no bones: the
    // ships' water movement) holds the first frame of its block to come: the real game's
    // obj_shipPirateB stands tilted -0.57 deg, 0.002 up from 0 s, the first frame of the opening's
    // obj_shippirate_watermovementviolent (its block 65.69 - 121.46 s), and Guybrush on it at
    // (-18.283, 1.279, -128.279) (oracle shipbguy.txt; the port had it level, Guybrush 0.07 lower).
    // Not for bones: the same for LeChuck's animations bends his wrists at 0.3 s, which the real
    // game does not (oracle bonesweep.txt).
    if (!held) {
        const ChoreAnims::Res *next = nullptr;
        float next_start = 1e30f;
        for (size_t ri : mine->second) {
            const ChoreAnims::Res &r = c.res[ri];
            if (!r.pose || ends_with(r.anm, ".chore")) continue;
            float first = 1e30f;
            for (const auto &b : r.blocks) if (b.first > t && b.first < first) first = b.first;
            if (first >= next_start) continue;
            if (!r.resolved.v.load(std::memory_order_acquire)) {
                std::lock_guard<std::recursive_mutex> lock(shared_cache_lock());
                if (!r.resolved.v.load(std::memory_order_relaxed)) {
                    r.clip = load_clip(res, r.anm);
                    r.resolved.v.store(true, std::memory_order_release);
                }
            }
            if (!r.clip || !(r.clip->has_node || r.clip->has_node_const) || !r.clip->tracks.empty()) continue;
            next = &r;
            next_start = first;
        }
        if (next) add(*next, next_start, scale, -1000000);
    }
}

namespace {

// how much a layer counts on a bone (ChoreAgentInst::AddAnimatedValue 0x20c56c): with no groups
// named, fully; else the sum over the resource's groups of the bone's membership times the
// group's include, clamped to 0..1 (0: the bone is not animated by it)
float group_weight(const std::vector<std::pair<std::string, float>> &include, const SkeletonData::Bone &b) {
    float w = 0;
    for (const auto &inc : include)
        for (const auto &g : b.groups)
            if (g.first == inc.first) w += g.second * inc.second;
    return w < 0 ? 0 : w > 1 ? 1 : w;
}

// Per skeleton, made once and kept (skeletons, clips and chores' include lists live as long as
// the game): each include list's weight on every bone, and which bones a clip has tracks for.
// (The mix runs on the helper threads: one lock around the lookups.)
std::mutex g_mask_lock;
std::map<std::pair<const void *, const void *>, std::unique_ptr<std::vector<float>>> g_masks;
std::map<std::pair<const void *, const void *>, std::unique_ptr<std::vector<char>>> g_tracked;
std::map<std::pair<const void *, const void *>, std::unique_ptr<std::vector<const AnimClip::Track *>>> g_track_ptrs;

const std::vector<float> *bone_masks(const SkeletonData &skel, const std::vector<std::pair<std::string, float>> *include) {
    if (!include) return nullptr;   // (every bone fully)
    std::lock_guard<std::mutex> lk(g_mask_lock);
    auto &slot = g_masks[{&skel, include}];
    if (!slot) {
        slot.reset(new std::vector<float>(skel.bones.size()));
        for (size_t i = 0; i < skel.bones.size(); i++) (*slot)[i] = group_weight(*include, skel.bones[i]);
    }
    return slot.get();
}

const std::vector<char> &tracked_bones(const SkeletonData &skel, const AnimClip &clip) {
    std::lock_guard<std::mutex> lk(g_mask_lock);
    auto &slot = g_tracked[{&skel, &clip}];
    if (!slot) {
        slot.reset(new std::vector<char>(skel.bones.size()));
        for (size_t i = 0; i < skel.bones.size(); i++) (*slot)[i] = clip.track(skel.bones[i].name) ? 1 : 0;
    }
    return *slot;
}
// per bone its track in the clip (null: none), for pose_local
const std::vector<const AnimClip::Track *> &track_ptrs(const SkeletonData &skel, const AnimClip &clip) {
    std::lock_guard<std::mutex> lk(g_mask_lock);
    auto &slot = g_track_ptrs[{&skel, &clip}];
    if (!slot) {
        slot.reset(new std::vector<const AnimClip::Track *>(skel.bones.size(), nullptr));
        for (size_t i = 0; i < skel.bones.size(); i++) (*slot)[i] = clip.track(skel.bones[i].name);
    }
    return *slot;
}

Transform blend(const Transform &a, const Transform &b, float k) {
    Quat q = b.rot;
    if (a.rot.x * q.x + a.rot.y * q.y + a.rot.z * q.z + a.rot.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    return {normalized({a.rot.x + (q.x - a.rot.x) * k, a.rot.y + (q.y - a.rot.y) * k, a.rot.z + (q.z - a.rot.z) * k,
                        a.rot.w + (q.w - a.rot.w) * k}),
            a.trans + (b.trans - a.trans) * k};
}

// The original's blend (AnimationMixer_ComputeValue 0x1f2a54 with AnimationMixerAccumulater<
// Transform>), per bone, at every level of a tree: the agent's controllers, each mixed on its own;
// in a chore, its resources by their own priorities, a nested chore again mixed on its own and
// entering as one value at its resource's priority. At each level: the values by priority,
// highest first; those of one priority averaged by their weights, the group counting as much as
// its largest weight; lower groups only until a weight of ~1 is reached. Then from the lowest
// group taken, each higher group pulls the value towards its own by (its weight / the largest);
// the level's result counts by the largest weight. At the top the controllers rank by
// AnimLayer::rank, then by the order they started (later on top), and the result stands over
// the rest pose by its weight.
// (scratch kept per thread: the mix runs on the helper threads for every posed agent each frame;
// reusing the memory avoids the allocator, slow and shared between the cores on the Vita)
struct MixScratch {
    struct Node {
        long long prio = 0;
        int leaf = -1, parent = -1;
        int first = 0, count = 0;   // its children in `kids`, highest priority first
    };
    struct Val { Transform v; float c = 0; bool on = false; };
    struct Grp { Transform v; float c; };
    std::vector<Transform> lt, g;               // the layers' parent-relative transforms (nl x nb)
    std::vector<char> lt_ok;
    std::vector<const std::vector<char> *> tb;
    std::vector<const std::vector<const AnimClip::Track *> *> tp;
    std::vector<const std::vector<float> *> mw;
    std::vector<Node> nodes;
    std::vector<int> kids, fill, groups;
    std::vector<int> sets[AnimLayer::kMaxNest + 2];
    std::vector<char> taken;                    // layers already in their inner chore's node
    std::vector<Val> val;
    std::vector<Grp> grps;
};

// the steps of mix_original (and of MixSplit): which layers count and the priority tree;
// the layers' keys read; the bones mixed (got: which of them any layer counts on)
void mix_prepare(MixScratch &sc, const SkeletonData &skel, const std::vector<AnimLayer> &layers);
void mix_sample(MixScratch &sc, const SkeletonData &skel, const std::vector<AnimLayer> &layers, size_t l0, size_t l1);
void mix_bones(const MixScratch &sc, const SkeletonData &skel, const std::vector<AnimLayer> &layers, std::vector<Transform> &local,
               size_t b0, size_t b1, char *got = nullptr);

void mix_original(const SkeletonData &skel, const std::vector<AnimLayer> &layers, std::vector<Transform> &local, char *got = nullptr) {
    static thread_local MixScratch sc;
    mix_prepare(sc, skel, layers);
    mix_sample(sc, skel, layers, 0, layers.size());
    mix_bones(sc, skel, layers, local, 0, skel.bones.size(), got);
}

// the parent-relative place each bone starts from: its rest, or where ended animations left it
void start_pose(const SkeletonData &skel, const HeldPose *held, const std::vector<char> *held_at, std::vector<Transform> &local) {
    const size_t nb = skel.bones.size();
    local.resize(nb);
    for (size_t i = 0; i < nb; i++) local[i] = {skel.bones[i].local_rot, skel.bones[i].local_pos};
    if (!held || !held_at || held->local.size() != nb || held_at->size() != nb) return;
    for (size_t i = 0; i < nb; i++) if ((*held_at)[i]) local[i] = held->local[i];
}

void mix_sample(MixScratch &sc, const SkeletonData &skel, const std::vector<AnimLayer> &layers, size_t l0, size_t l1) {
    const size_t nb = skel.bones.size();
    static thread_local std::vector<Transform> g;
    for (size_t li = l0; li < l1 && li < layers.size(); li++) {
        if (!sc.lt_ok[li]) continue;   // (it counts nowhere: mix_prepare)
        const AnimLayer &l = layers[li];
        const std::vector<char> &tb = *sc.tb[li];
        Transform *out = &sc.lt[li * nb];
        // each tracked bone's parent-relative transform straight from its keys (pose_local);
        // TOMI_POSE_ROUNDTRIP=1: through the agent's frame and back, as before (the same up to rounding)
        static const bool roundtrip = getenv("TOMI_POSE_ROUNDTRIP") != nullptr;
        // TOMI_TRACK_BY_NAME=1: each bone's track looked up by name, as before
        static const bool by_name = getenv("TOMI_TRACK_BY_NAME") != nullptr;
        if (!roundtrip && !by_name) {
            pose_local(skel, *l.clip, l.time, sc.tp[li]->data(), out);
        } else if (!roundtrip) {
            pose_local(skel, *l.clip, l.time, tb, out);
        } else {
            pose(skel, *l.clip, l.time, g);
            for (size_t i = 0; i < nb && i < g.size(); i++) {
                if (!tb[i]) continue;
                int p = skel.bones[i].parent;
                out[i] = p >= 0 && (size_t)p < i ? bone_local(g[i], g[(size_t)p]) : g[i];
            }
        }
    }
}

void mix_prepare(MixScratch &sc, const SkeletonData &skel, const std::vector<AnimLayer> &layers) {
    const size_t nb = skel.bones.size(), nl = layers.size();
    // per layer: the bones it animates, its mask, and whether it counts somewhere (then its pose is
    // read: mix_sample)
    sc.lt.resize(nl * nb);
    sc.lt_ok.assign(nl, 0);
    sc.tb.resize(nl);
    sc.tp.resize(nl);
    sc.mw.resize(nl);
    for (size_t li = 0; li < nl; li++) {
        const AnimLayer &l = layers[li];
        sc.tb[li] = &tracked_bones(skel, *l.clip);
        sc.tp[li] = &track_ptrs(skel, *l.clip);
        sc.mw[li] = bone_masks(skel, l.include);
        if (l.weight <= 0.0001f) continue;
        const std::vector<char> &tb = *sc.tb[li];
        const std::vector<float> *mw = sc.mw[li];
        bool counts = false;
        for (size_t i = 0; i < nb && !counts; i++) counts = tb[i] && (!mw || (*mw)[i] > 0);
        if (!counts) continue;
        sc.lt_ok[li] = 1;
    }
    // the tree: node 0 the root; a node is always made before its children
    auto &nodes = sc.nodes;
    nodes.clear();
    nodes.push_back({});
    auto add_node = [&](long long prio, int leaf, int parent) {
        MixScratch::Node n;
        n.prio = prio;
        n.leaf = leaf;
        n.parent = parent;
        nodes.push_back(n);
        return (int)nodes.size() - 1;
    };
    // the layers of sc.sets[lv] under `parent` at nesting level lv
    std::function<void(int, int)> build = [&](int lv, int parent) {
        std::vector<int> &set = sc.sets[lv];
        for (size_t a = 0; a < set.size(); a++) {
            const int li = set[a];
            if (li < 0) continue;   // (taken with an earlier one's nested chore)
            const AnimLayer &l = layers[(size_t)li];
            if (l.nest <= lv + 1) { add_node(l.nest == 0 ? l.priority : l.nest_prio[lv], li, parent); continue; }
            const int n = add_node(l.nest_prio[lv], -1, parent);
            std::vector<int> &sub = sc.sets[lv + 1];   // the layers of the same nested chore
            sub.clear();
            for (size_t b = a; b < set.size(); b++)
                if (set[b] >= 0) {
                    const AnimLayer &m = layers[(size_t)set[b]];
                    if (m.nest > lv + 1 && m.nest_id[lv] == l.nest_id[lv]) { sub.push_back(set[b]); set[b] = -1; }
                }
            build(lv + 1, n);
        }
    };
    static const bool tree = getenv("TOMI_MIX_TREE") != nullptr;   // (each controller mixed on its own, to compare)
    if (tree) {
        sc.groups.clear();   // the controllers (layer groups)
        for (size_t li = 0; li < nl; li++)
            if (std::find(sc.groups.begin(), sc.groups.end(), layers[li].group) == sc.groups.end()) sc.groups.push_back(layers[li].group);
        for (int gr : sc.groups) {
            std::vector<int> &set = sc.sets[0];
            set.clear();
            int rank = 0;
            for (size_t li = 0; li < nl; li++)
                if (layers[li].group == gr) { set.push_back((int)li); rank = layers[li].rank; }
            build(0, add_node((long long)rank * 1000000 + gr, -1, 0));
        }
    } else {
        // one level: every layer a value of the bone's mix, ranked by its controller's height (rank_base:
        // style idles -10000, dialog background chores -20000, agents' walk idles -30000, else 0) and,
        // within one height, by its resource's priority. The walk idles are
        // under every chore: in the real game stopping MonkeyC's hold idle (adv_demo_monkeysinhold,
        // which animates MonkeyA - C) changes none of the monkeys while the opening animates them -
        // MonkeyB's and MonkeyC's hands, the held MonkeyA (oracle holdstopcheck.txt, holdoff.txt) -
        // so its left-hand appear (10) / idle (6) / wave (9) must not lift the held MonkeyA's arm
        // over the opening's held pose (1 + 1) (Elaine's line, oracle elainemonkey.txt). And
        // LeChuck's sk14_idle_holdmonkey (1 + 1 = 2) is over his walk idle and under his head
        // gestures (40), as the real game's head turn in the monkey close-up shows.
        // TOMI_IDLE_BASE=n: another base for the walk idles (-3: the port's rule before).
        static const bool nest_sum = getenv("TOMI_NEST_SUM") != nullptr;   // (an inner chore's priorities added up, as before)
        sc.taken.assign(nl, 0);
        for (size_t li = 0; li < nl; li++) {
            const AnimLayer &l = layers[li];
            static const long long idle_base = getenv("TOMI_IDLE_BASE") ? atoll(getenv("TOMI_IDLE_BASE")) : -30000;
            long long prio = mix_height(l.rank, l.base) + (l.rank == -3 ? (idle_base + 30000) * 1000000 : 0);
            if (l.nest == 0) prio += l.priority;
            if (l.nest <= 1 || nest_sum) {
                for (int k = 0; k < l.nest; k++) prio += l.nest_prio[k];
                add_node(prio, (int)li, 0);
                continue;
            }
            // a chore played inside the chore: mixed on its own, it enters at the priority of the resource that plays it.
            // The real opening, 54.3 - 61.2 s: LeChuck lowers the monkey with sk14_idle_leChuckDemon.anm (left arm, priority 2,
            // contribution 0.4667) over his sk14_idle_holdmonkey.chore (1; its animation in it 1) - his hand is where 0.4667 of
            // the one and the rest of the other put it. With the priorities added up (1 + 1 = 2) the two were averaged and the
            // hand and the monkey stayed 0.14 - 0.22 m higher (oracle bonesweep.txt).
            if (sc.taken[li]) continue;   // (with an earlier layer of the same inner chore)
            const int n = add_node(prio + l.nest_prio[0], -1, 0);
            std::vector<int> &sub = sc.sets[1];
            sub.clear();
            for (size_t b = li; b < nl; b++) {
                const AnimLayer &m = layers[b];
                if (m.nest > 1 && m.group == l.group && m.rank == l.rank && m.base == l.base && m.nest_id[0] == l.nest_id[0] && m.nest_prio[0] == l.nest_prio[0]) {
                    sub.push_back((int)b);
                    sc.taken[b] = 1;
                }
            }
            build(1, n);
        }
    }
    // the children lists, then each sorted by priority (highest first; equal: the order made)
    const int nn = (int)nodes.size();
    for (auto &n : nodes) n.count = 0;
    for (int i = 1; i < nn; i++) nodes[(size_t)nodes[(size_t)i].parent].count++;
    int at = 0;
    for (auto &n : nodes) { n.first = at; at += n.count; }
    sc.kids.resize((size_t)at);
    sc.fill.assign((size_t)nn, 0);
    for (int i = 1; i < nn; i++) {
        const int p = nodes[(size_t)i].parent;
        sc.kids[(size_t)(nodes[(size_t)p].first + sc.fill[(size_t)p]++)] = i;
    }
    for (auto &n : nodes)
        std::stable_sort(sc.kids.begin() + n.first, sc.kids.begin() + n.first + n.count,
                         [&](int a, int b) { return nodes[(size_t)a].prio > nodes[(size_t)b].prio; });
}

void mix_bones(const MixScratch &sc, const SkeletonData &skel, const std::vector<AnimLayer> &layers, std::vector<Transform> &local,
               size_t b0, size_t b1, char *got) {
    const size_t nb = skel.bones.size();
    const auto &nodes = sc.nodes;
    const int nn = (int)nodes.size();
    static thread_local std::vector<MixScratch::Val> val;   // (per thread: bone ranges mix side by side)
    static thread_local std::vector<MixScratch::Grp> grps;
    val.resize((size_t)nn);
    for (size_t i = b0; i < b1 && i < nb; i++) {
        for (int ni = nn - 1; ni >= 0; ni--) {   // (children before parents)
            const MixScratch::Node &n = nodes[(size_t)ni];
            MixScratch::Val &out = val[(size_t)ni];
            out.on = false;
            if (n.leaf >= 0) {
                const size_t li = (size_t)n.leaf;
                if (!sc.lt_ok[li] || !(*sc.tb[li])[i]) continue;
                const float w = layers[li].weight * (sc.mw[li] ? (*sc.mw[li])[i] : 1.0f);
                if (w <= 0.0001f) continue;
                out.v = sc.lt[li * nb + i];
                out.c = w;
                out.on = true;
                continue;
            }
            grps.clear();
            float cmax = 0;
            for (int k = 0; k < n.count && cmax <= 0.99f;) {
                const long long prio = nodes[(size_t)sc.kids[(size_t)(n.first + k)]].prio;
                Vec3 ts{0, 0, 0};
                Quat qs{0, 0, 0, 0}, ref{0, 0, 0, 1};
                float wsum = 0, wmax = 0;
                bool have = false;
                for (; k < n.count && nodes[(size_t)sc.kids[(size_t)(n.first + k)]].prio == prio; k++) {
                    const MixScratch::Val &kv = val[(size_t)sc.kids[(size_t)(n.first + k)]];
                    if (!kv.on) continue;
                    const float w = kv.c;
                    Quat q = kv.v.rot;
                    if (!have) { ref = q; have = true; }
                    else if (ref.x * q.x + ref.y * q.y + ref.z * q.z + ref.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                    ts = ts + kv.v.trans * w;
                    qs = {qs.x + q.x * w, qs.y + q.y * w, qs.z + q.z * w, qs.w + q.w * w};
                    wsum += w;
                    if (w > wmax) wmax = w;
                }
                if (wsum <= 0) continue;
                grps.push_back({{normalized(qs), ts * (1.0f / wsum)}, wmax});
                if (wmax > cmax) cmax = wmax;
            }
            if (grps.empty()) continue;
            Transform v = grps.back().v;
            for (size_t gi = grps.size() - 1; gi-- > 0;) v = blend(v, grps[gi].v, grps[gi].c / cmax);
            out.v = v;
            out.c = cmax > 1 ? 1 : cmax;
            out.on = true;
        }
        const MixScratch::Val &root = val[0];
        if (root.on) local[i] = blend(local[i], root.v, root.c);
        if (got) got[i] = root.on ? 1 : 0;
    }
}

}  // namespace

struct MixSplit::State : MixScratch {};
MixSplit::MixSplit() = default;
MixSplit::~MixSplit() = default;

void mix_split_prepare(MixSplit &m, const SkeletonData &skel, std::vector<AnimLayer> layers, const HeldPose *held, const std::vector<char> *held_at) {
    m.skel = &skel;
    m.layers = std::move(layers);
    start_pose(skel, held, held_at, m.local);
    if (!m.st) m.st = std::make_unique<MixSplit::State>();
    mix_prepare(*m.st, skel, m.layers);
}
void mix_split_sample(MixSplit &m, size_t l0, size_t l1) { mix_sample(*m.st, *m.skel, m.layers, l0, l1); }
void mix_split_bones(MixSplit &m, size_t b0, size_t b1) { mix_bones(*m.st, *m.skel, m.layers, m.local, b0, b1); }
void mix_split_finish(MixSplit &m, std::vector<Transform> &out) {
    const size_t nb = m.skel->bones.size();
    out.assign(nb, Transform{});
    for (size_t i = 0; i < nb; i++) {
        int p = m.skel->bones[i].parent;
        out[i] = p >= 0 && (size_t)p < i ? bone_chain(m.local[i], out[(size_t)p]) : m.local[i];
    }
}

void mix(const SkeletonData &skel, std::vector<AnimLayer> layers, std::vector<Transform> &out, const HeldPose *held, const std::vector<char> *held_at) {
    size_t nb = skel.bones.size();
    std::vector<Transform> local;
    start_pose(skel, held, held_at, local);
    static const bool old_mix = getenv("TOMI_MIX_OLD") != nullptr;   // (the port's earlier blend, to compare)
    if (!old_mix) {
        mix_original(skel, layers, local);
        out.assign(nb, Transform{});
        for (size_t i = 0; i < nb; i++) {
            int p = skel.bones[i].parent;
            out[i] = p >= 0 && (size_t)p < i ? bone_chain(local[i], out[(size_t)p]) : local[i];
        }
        return;
    }
    // priority decides across all the agent's layers, whichever chore they come from; the start
    // order (group) only breaks ties. (Ordering by group first let a later-started idle chore at
    // priority 1 undo LeChuck's sk14_idle_holdmonkey at 1001 - his body turn towards Elaine.)
    static const bool by_group = getenv("TOMI_MIX_BY_GROUP") != nullptr;   // (the old order, to compare)
    std::stable_sort(layers.begin(), layers.end(), [](const AnimLayer &a, const AnimLayer &b) {
        if (by_group) return a.group != b.group ? a.group < b.group : a.priority < b.priority;
        return a.priority != b.priority ? a.priority < b.priority : a.group < b.group;
    });
    std::vector<Transform> g;
    for (const auto &l : layers) {
        pose(skel, *l.clip, l.time, g);
        for (size_t i = 0; i < nb && i < g.size(); i++) {
            if (!l.clip->track(skel.bones[i].name)) continue;
            int p = skel.bones[i].parent;
            Transform want = p >= 0 && (size_t)p < i ? bone_local(g[i], g[(size_t)p]) : g[i];
            Transform &o = local[i];
            float k = l.weight;
            o.trans = o.trans + (want.trans - o.trans) * k;
            Quat q = want.rot;
            if (o.rot.x * q.x + o.rot.y * q.y + o.rot.z * q.z + o.rot.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
            o.rot = normalized({o.rot.x + (q.x - o.rot.x) * k, o.rot.y + (q.y - o.rot.y) * k,
                                o.rot.z + (q.z - o.rot.z) * k, o.rot.w + (q.w - o.rot.w) * k});
        }
    }
    out.assign(nb, Transform{});
    for (size_t i = 0; i < nb; i++) {
        int p = skel.bones[i].parent;
        out[i] = p >= 0 && (size_t)p < i ? bone_chain(local[i], out[(size_t)p]) : local[i];
    }
}

// ---- what ended animations leave behind -------------------------------------------------------------------------------

bool poses_kept() {
    static const bool v = getenv("TOMI_POSE_NOT_KEPT") == nullptr;
    return v;
}

namespace {
std::mutex g_sets_lock;
uint32_t g_sets_gen = 0;   // (the chores and clips they were made from can go: flush_anim_caches)
std::map<std::pair<std::pair<const void *, const void *>, std::string>, BoneSet> g_sets;

BoneSet kept_set(const SkeletonData &skel, const void *of, const std::string &agent, bool *whole, const std::function<bool(std::vector<char> &)> &make) {
    const auto key = std::make_pair(std::make_pair((const void *)&skel, of), agent);
    const uint32_t gen = g_cache_gen.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> lk(g_sets_lock);
        if (g_sets_gen != gen || g_sets.size() > 500) { g_sets.clear(); g_sets_gen = gen; }
        const auto it = g_sets.find(key);
        if (it != g_sets.end()) return it->second;
    }
    auto set = std::make_shared<std::vector<char>>(skel.bones.size(), 0);
    if (!make(*set)) {   // (something of it has not been read yet: made again next time)
        if (whole) *whole = false;
        return set;
    }
    std::lock_guard<std::mutex> lk(g_sets_lock);
    if (g_sets_gen == gen) g_sets[key] = set;
    return set;
}

// false: an animation of it has not been read yet
bool add_chore_bones(const SkeletonData &skel, const ChoreAnims &c, const std::string &agent, std::vector<char> &on, int depth) {
    const auto mine = c.by_agent.find(agent);
    if (mine == c.by_agent.end()) return true;
    bool all = true;
    for (size_t ri : mine->second) {
        const ChoreAnims::Res &r = c.res[ri];
        const AnimClip *clip = nullptr;
        const ChoreAnims *sub = nullptr;
        if (r.resolved.v.load(std::memory_order_acquire)) { clip = r.clip; sub = r.sub; }
        else if (!(ends_with(r.anm, ".chore") ? shared_there(g_chore_anims, r.anm, sub) : clip_there(r.anm, clip))) { all = false; continue; }
        if (sub) {
            if (depth >= 4) continue;   // (as chore_layers)
            all = add_chore_bones(skel, *sub, agent, on, depth + 1) && all;
            if (plays_default(r, *sub)) all = add_chore_bones(skel, *sub, "default", on, depth + 1) && all;
        } else if (clip) {
            const std::vector<char> &tb = tracked_bones(skel, *clip);
            const std::vector<float> *mw = bone_masks(skel, r.include.empty() ? nullptr : &r.include);
            for (size_t i = 0; i < on.size(); i++) if (tb[i] && (!mw || (*mw)[i] > 0)) on[i] = 1;
        }
    }
    return all;
}
}  // namespace

BoneSet chore_bones(const SkeletonData &skel, const ChoreAnims &c, const std::string &agent_lower, bool *whole) {
    return kept_set(skel, &c, agent_lower, whole, [&](std::vector<char> &on) { return add_chore_bones(skel, c, agent_lower, on, 0); });
}

BoneSet clip_bones(const SkeletonData &skel, const AnimClip &clip) {
    return kept_set(skel, &clip, std::string(), nullptr, [&](std::vector<char> &on) { on = tracked_bones(skel, clip); return true; });
}

std::shared_ptr<const HeldPose> hold_pose(const SkeletonData &skel, const HeldPose *was, const std::vector<char> &bones, const std::vector<AnimLayer> &layers) {
    const size_t nb = skel.bones.size();
    std::vector<Transform> rest, now;
    std::vector<char> got(nb, 0);
    start_pose(skel, nullptr, nullptr, rest);
    now = rest;
    mix_original(skel, layers, now, got.data());
    // (a hair's breadth from its rest is at its rest: a door that closes to 0.01 degrees)
    auto apart = [](const Transform &a, const Transform &b) {
        const float *x = &a.rot.x, *y = &b.rot.x;
        float same = 0, turned = 0;
        for (int c = 0; c < 4; c++) { same = std::max(same, std::fabs(x[c] - y[c])); turned = std::max(turned, std::fabs(x[c] + y[c])); }   // (q and -q: the same)
        return std::min(same, turned) > 1e-4f || std::max({std::fabs(a.trans.x - b.trans.x), std::fabs(a.trans.y - b.trans.y), std::fabs(a.trans.z - b.trans.z)}) > 1e-4f;
    };
    auto h = std::make_shared<HeldPose>();
    if (was && was->skel == &skel && was->local.size() == nb) *h = *was;
    else { h->skel = &skel; h->local = rest; h->on.assign(nb, 0); }
    bool any = false;
    for (size_t i = 0; i < nb; i++) {
        if (i < bones.size() && bones[i]) {
            h->on[i] = got[i] && apart(now[i], rest[i]);
            h->local[i] = h->on[i] ? now[i] : rest[i];
        }
        any = any || h->on[i];
    }
    if (!any) return nullptr;
    return h;
}

void flush_lookats(const std::function<bool(const std::string &)> &go);   // (anim/lookat.cpp)
void footsteps_flush(const std::set<const void *> *gone);                 // (scene/footsteps.cpp)

namespace {
size_t chore_size(const std::string &name, const ChoreAnims &ca) {
    size_t n = sizeof ca + 2 * name.capacity() + 64;
    for (const auto &a : ca.agents) n += sizeof a + a.capacity();
    for (const auto &r : ca.res)
        n += sizeof r + r.agent.capacity() + r.anm.capacity() + (r.time.capacity() + r.contribution.capacity()) * sizeof(r.time[0]) +
             r.blocks.capacity() * sizeof(r.blocks[0]) + r.include.capacity() * sizeof(r.include[0]);
    return n;
}

// the ones used longest ago, `want` bytes of them, under the locks of flush_anim_caches
void flush_oldest(const std::set<std::string> &roots, size_t want, uint32_t since, size_t &freed_chores, size_t &freed_clips, size_t &freed_bytes) {
    static const uint32_t kStays = UINT32_MAX;
    const uint32_t epoch = g_anim_epoch.load();
    // when each was used last: itself, or a chore that it is part of (which holds on to it: Res::clip, Res::sub)
    std::unordered_map<std::string, uint32_t> chores, clips;
    std::vector<std::pair<uint32_t, const std::string *>> by;
    for (const auto &kv : g_chore_anims) {
        if (!kv.second) continue;
        const uint32_t used = kv.second->used.at.load(std::memory_order_relaxed);
        by.push_back({kv.second->born >= epoch || used >= since || interface_chore(kv.first) ? kStays : used, &kv.first});
    }
    std::vector<const std::string *> todo;
    auto reach = [&](const std::string &name, uint32_t at) {
        if (ends_with(name, ".chore")) { if (chores.try_emplace(name, at).second) todo.push_back(&name); }
        else clips.try_emplace(name, at);   // (the latest first: what is there stays)
    };
    auto go_through = [&](uint32_t at) {
        while (!todo.empty()) {
            const auto it = g_chore_anims.find(*todo.back());
            todo.pop_back();
            if (it == g_chore_anims.end() || !it->second) continue;
            for (const auto &r : it->second->res) reach(r.anm, at);
        }
    };
    std::set<std::string> now;
    for (const std::string &r : roots) if (!r.empty()) now.insert(lower(r));
    // ... and what the place that has just opened waits for: the background thread had not come to the docks' people yet when their animations,
    // last used before the beach, went as the oldest - to be read again at once (play9, 2026-12-24). TOMI_FLUSH_WANTED=1: they go, as before
    static const bool wanted_goes = getenv("TOMI_FLUSH_WANTED") != nullptr;
    if (!wanted_goes) for (const std::string &c : read_ahead_waiting()) now.insert(c);
    for (const std::string &r : now) reach(r, kStays);
    go_through(kStays);
    std::sort(by.begin(), by.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &b : by) { reach(*b.second, b.first); go_through(b.first); }
    // how much was used when, and up to when it has to go for `want`
    std::map<uint32_t, size_t> size;
    for (const auto &kv : g_chore_anims) if (kv.second) size[chores[kv.first]] += chore_size(kv.first, *kv.second);
    each_clip([&](const std::string &name, const AnimClip *c, size_t n) {
        if (!c) return;
        const uint32_t used = c->used.at.load(std::memory_order_relaxed);
        uint32_t &at = clips.try_emplace(name, 0).first->second;
        at = std::max(at, c->born >= epoch || used >= since ? kStays : used);
        size[at] += n;
    });
    uint32_t cut = 0;
    size_t sum = 0;
    for (const auto &s : size) {
        if (s.first == kStays || sum >= want) break;
        sum += s.second;
        cut = s.first;
    }
    if (!sum) return;
    std::set<const void *> gone;
    std::set<std::string> gone_chores;
    for (auto it = g_chore_anims.begin(); it != g_chore_anims.end();) {
        if (!it->second || chores[it->first] > cut) { ++it; continue; }
        for (const auto &r : it->second->res) gone.insert(&r.include);
        freed_bytes += chore_size(it->first, *it->second);
        gone_chores.insert(it->first);
        it = g_chore_anims.erase(it);
        freed_chores++;
    }
    flush_clips([&](const std::string &name, const AnimClip *c) { return c && clips[name] <= cut; }, freed_clips, freed_bytes, gone);
    // what was remembered of them
    flush_lookats([&](const std::string &chore) { return gone_chores.count(chore) != 0; });
    ready_chores_flush(epoch);
    {
        std::lock_guard<std::mutex> lk(g_mask_lock);
        auto drop = [&](auto &memo) {
            for (auto it = memo.begin(); it != memo.end();) it = gone.count(it->first.second) ? memo.erase(it) : std::next(it);
        };
        drop(g_masks);
        drop(g_tracked);
        drop(g_track_ptrs);
    }
    {
        std::lock_guard<std::mutex> lk(g_held_lock);
        for (auto it = g_held_memo.begin(); it != g_held_memo.end();) it = gone.count(it->first) ? g_held_memo.erase(it) : std::next(it);
    }
    footsteps_flush(&gone);
    g_cache_gen.fetch_add(1, std::memory_order_acq_rel);
}
}  // namespace

void flush_anim_caches(const std::set<std::string> &roots, size_t &freed_chores, size_t &freed_clips, size_t &freed_bytes, size_t want, uint32_t since) {
    ReadAheadHold hold;   // (the background read-ahead: stopped, its queue dropped - anim/read_ahead.h)
    std::lock_guard<std::recursive_mutex> g(shared_cache_lock());
    if (want) { flush_oldest(roots, want, since, freed_chores, freed_clips, freed_bytes); return; }
    const uint32_t epoch = g_anim_epoch.load();
    std::set<std::string> keep_chores, keep_clips;
    std::vector<std::string> todo;
    auto add = [&](const std::string &name) {
        if (name.empty()) return;
        const std::string n = lower(name);
        if (ends_with(n, ".chore")) { if (keep_chores.insert(n).second) todo.push_back(n); }
        else keep_clips.insert(n);
    };
    for (const std::string &r : roots) add(r);
    for (const auto &kv : g_chore_anims) if (kv.second && kv.second->born >= epoch) add(kv.first);
    while (!todo.empty()) {   // what the kept chores use (their nested chores' too)
        const std::string n = todo.back();
        todo.pop_back();
        auto it = g_chore_anims.find(n);
        if (it == g_chore_anims.end() || !it->second) continue;
        for (const auto &r : it->second->res) add(r.anm);
    }
    for (auto it = g_chore_anims.begin(); it != g_chore_anims.end();) {
        if (keep_chores.count(it->first) || (it->second && it->second->born >= epoch)) { ++it; continue; }
        it = g_chore_anims.erase(it);
        freed_chores++;
    }
    std::set<const void *> gone;
    flush_clips([&](const std::string &name, const AnimClip *c) { return !keep_clips.count(name) && !(c && c->born >= epoch); }, freed_clips,
                freed_bytes, gone);
    flush_lookats([&](const std::string &chore) { return !keep_chores.count(chore); });
    ready_chores_flush(epoch);
    { std::lock_guard<std::mutex> lk(g_parsed_lock); g_parsed.clear(); }
    { std::lock_guard<std::mutex> lk(g_mask_lock); g_masks.clear(); g_tracked.clear(); g_track_ptrs.clear(); }
    { std::lock_guard<std::mutex> lk(g_held_lock); g_held_memo.clear(); }
    footsteps_flush(nullptr);
    g_cache_gen.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace tt
