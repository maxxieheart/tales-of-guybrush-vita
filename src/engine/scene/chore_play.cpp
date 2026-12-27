#include <set>
// Chore playback (agent blocking transforms) and navigation cameras (iPad Chore*.cpp, NavCam.cpp).
#include <algorithm>
#include <functional>
#include <unordered_map>
#include <cmath>
#include <cstdlib>

#include "platform.h"
#include "resource.h"
#include "props/property_set.h"
#include "scene/chore_ready.h"
#include "scene/world.h"
#include "anim/mixer.h"
#include "anim/pose.h"
#include "anim/lookat.h"
#include "profile.h"

namespace tt {

namespace {

// debug: TOMI_POS_TRACE=<agent> logs each chore write of that agent's local transform that moves it
// a chore's agent by name: "default" is the agent playing it (ChoreInst::GetRemappedAgentName; the
// glow balls' idle fx_voodooglowball_swirlvoodoo keys its "default" agent's scale and alpha)
Agent *chore_agent(World &w, const Controller &c, const std::string &name) {
    if (c.owner && name.size() == 7 && lower(name) == "default") return c.owner;
    return w.find_agent(name);
}

void trace_pos(const Agent *a, const char *how, const std::string &chore) {
    static const char *want = getenv("TOMI_POS_TRACE");
    if (!want || lower(a->name) != lower(want)) return;
    static Vec3 last{1e9f, 1e9f, 1e9f};
    const Vec3 &t = a->local.trans;
    if (std::fabs(t.x - last.x) + std::fabs(t.y - last.y) + std::fabs(t.z - last.z) < 0.005f) return;
    last = t;
    plat_log(PLAT_LOG_INFO, "pos %s: %.3f %.3f %.3f by %s of %s", a->name.c_str(), t.x, t.y, t.z, how, chore.c_str());
}

// the first KeyframedValue<Transform> with samples in a resource's control animation
const MetaValue *value_name(const MetaValue &v, int depth);
bool blocking_track(const MetaValue &res, TransformKeys &out, FloatKeys *contribution = nullptr) {
    const MetaValue *ca = res.member("mControlAnimation");
    const MetaValue *vals = ca ? ca->member("mValues") : nullptr;
    if (!vals) return false;
    if (contribution)
        for (const auto &v : vals->items)
            if (v.type == "KeyframedValue<float>")
                if (const MetaValue *n = value_name(v, 0); n && (uint64_t)n->i == crc64("contribution")) load_keys(v, *contribution);
    // A Transform value whose mFlags has bit 0 set is off: demo_use_jacques_e1_16's "Guybrush
    // blocking" (0x4000101; the others 0x4000100) keys him onto the upper deck, and the real
    // Guybrush stays where he is (oracle usejacques.txt). TOMI_BLOCKING_FLAG1=1: used, as before;
    // TOMI_BLOCKING_FLAG1_LOG=1: lists the skipped ones.
    static const bool use_flag1 = getenv("TOMI_BLOCKING_FLAG1") != nullptr;
    for (const auto &v : vals->items) {
        if (v.type != "KeyframedValue<Transform>") continue;
        if (!use_flag1)
            if (const MetaValue *fl = v.member("mFlags"); fl && ((uint64_t)fl->i & 1)) {
                if (getenv("TOMI_BLOCKING_FLAG1_LOG")) {
                    const MetaValue *rn = res.member("mResName");
                    plat_log(PLAT_LOG_INFO, "blocking track off (flags %llx): %s", (unsigned long long)fl->i, rn ? rn->s.c_str() : "?");
                }
                continue;
            }
        if (load_keys(v, out) && !out.empty()) return true;
    }
    return false;
}

bool flag(const MetaValue *m, const char *name) {
    const MetaValue *x = m->member(name);
    return x && x->i != 0;
}

// ChoreAgent::Attachment (mbDoAttach, mbLeaveAttachedWhenComplete, mbAttachPreserveWorldPos,
// mAttachPos, mAttachQuat, mAttachTo, mAttachToNode)
void read_attachment(const MetaValue &ag, const std::string &agent, ChoreData &cd) {
    const MetaValue *m = ag.member("mAttachment");
    if (!m || !flag(m, "mbDoAttach")) return;
    ChoreData::Attach at;
    at.agent = agent;
    if (const MetaValue *x = m->member("mAttachTo")) at.to = x->s;
    if (const MetaValue *x = m->member("mAttachToNode")) at.node = x->s;
    at.keep_world = flag(m, "mbAttachPreserveWorldPos");
    at.leave = flag(m, "mbLeaveAttachedWhenComplete");
    if (const MetaValue *x = m->member("mAttachPos"); x && x->items.size() >= 3)
        at.at.trans = {(float)x->items[0].f, (float)x->items[1].f, (float)x->items[2].f};
    if (const MetaValue *x = m->member("mAttachQuat"); x && x->items.size() >= 4)
        at.at.rot = {(float)x->items[0].f, (float)x->items[1].f, (float)x->items[2].f, (float)x->items[3].f};
    cd.attachments.push_back(at);
}

// a keyed value's name: mName in its AnimationValueInterfaceBase base class
const MetaValue *value_name(const MetaValue &v, int depth) {
    if (const MetaValue *m = v.member("mName")) return m;
    if (depth > 4) return nullptr;
    for (size_t i = 0; i < v.names.size() && i < v.items.size(); i++)
        if (v.names[i].compare(0, 10, "Baseclass_") == 0)
            if (const MetaValue *m = value_name(v.items[i], depth + 1)) return m;
    return nullptr;
}

// equal values (objects such as AnimOrChore / Color: member by member)
bool same_value(const MetaValue &x, const MetaValue &y) {
    if (x.i != y.i || x.f != y.f || x.s != y.s || x.items.size() != y.items.size()) return false;
    for (size_t k = 0; k < x.items.size(); k++)
        if (!same_value(x.items[k], y.items[k])) return false;
    return true;
}

// same_value(x, a float MetaValue of f) without making one
bool same_float(const MetaValue &x, float f) {
    return x.i == 0 && x.f == (double)f && x.s.empty() && x.items.empty();
}

// Keyed colours and sizes go from key to key as numbers do (KeyframedValue<T>::ComputeValue is one for all): the port
// held each until the next key - the opening's green swirl grew in jumps and its fill lights switched colour at once.
// TOMI_KEYS_HELD=1: as before.
bool keys_held() {
    static const bool v = getenv("TOMI_KEYS_HELD") != nullptr;
    return v;
}

// an agent resource's keyed properties
void read_prop_tracks(const MetaValue &res, const std::string &agent, ChoreData &cd) {
    const MetaValue *ia = res.member("mbIsAgentResource");
    if (!ia || !ia->i) return;
    const MetaValue *ca = res.member("mControlAnimation");
    const MetaValue *vals = ca ? ca->member("mValues") : nullptr;
    if (!vals) return;
    for (const auto &v : vals->items) {
        if (v.type.compare(0, 15, "KeyframedValue<") != 0) continue;
        std::string inner = v.type.substr(15, v.type.size() - 16);
        // handles: only the phoneme table (a mood's mouth shapes, e.g. sk03_elaine_angry.ptable - the
        // speaker's LipSync reads "Phoneme Table" at each key) and the model (the finale's
        // env_shipguybrushdeck_cs_endepisode_e1_36.chore gives obj_shipPirateB another ship at 31.5 s)
        if (inner == "Transform" || inner == "PhonemeKey" ||
            (inner.compare(0, 7, "Handle<") == 0 && inner != "Handle<PhonemeTable>" && (inner != "Handle<D3DMesh>" || keys_held()))) continue;
        const MetaValue *nm = value_name(v, 0), *smp = v.member("mSamples");
        if (!nm || !smp || smp->items.empty()) continue;
        ChoreData::PropTrack t;
        t.agent = agent;
        t.agent_lower = lower(agent);
        t.agent_crc = crc64(agent);
        t.key = (uint64_t)nm->i;
        t.is_color = inner == "Color";
        if (inner == "float") {
            t.is_float = true;
            if (!load_keys(v, t.fkeys)) continue;
        } else {
            for (const auto &x : smp->items) {
                const MetaValue *tm = x.member("mTime"), *val = x.member("mValue");
                if (tm && val) t.keys.push_back({(float)tm->f, *val});
            }
            if ((inner == "Color" || inner == "Vector3") && t.keys.size() > 1 && !keys_held()) {
                const size_t n = t.keys.front().second.items.size();
                t.comp.resize(n);
                for (const auto &x : smp->items) {
                    const MetaValue *tm = x.member("mTime"), *val = x.member("mValue"), *tg = x.member("mTangentMode"),
                                    *ip = x.member("mbInterpolateToNextKey");
                    if (!tm || !val || val->items.size() != n) { t.comp.clear(); break; }
                    for (size_t q = 0; q < n; q++) t.comp[q].push_back({(float)tm->f, tg ? (int)tg->i : 3, !ip || ip->i != 0, (float)val->items[q].f});
                }
            }
        }
        cd.props.push_back(std::move(t));
    }
}

}  // namespace

// ChoreAgentInst::PlaybackActivated 0x20beac, per agent of the chore with mbDoAttach. Activated:
// with mAttachTo "nothing" Node::UnAttach(keep world position), else Node::AttachTo(the agent, mAttachTo's node, keep world position)
// (with mAttachToNode: that bone of the target's skeleton, Agent::attach_node); without
// mbAttachPreserveWorldPos the local transform becomes mAttachPos / mAttachQuat. Deactivated
// (stopped or ended): Node::UnAttach(keep world position) 0x320dc4, unless
// mbLeaveAttachedWhenComplete. In the opening dialog's chore (demo_cs_demoopening_e1_25) Guybrush
// rides obj_shipPirateB this way: his blocking track is relative to the ship.
void chore_activation(World &w, Controller &c, bool on) {
    c.activated = on;
    if (!c.data) return;
    // nested chores' agents too: the real PC game (oracle, tests/oracle/monkey.txt) has MonkeyA on
    // LeChuckDemon from 2 s after New Game to the end of the opening, though the nested
    // sk14_action_raisemonkey block that attaches it starts at 31 s - the nested agents are
    // activated with the chore, not by their block's time
    static const bool windows = getenv("TOMI_NESTED_WINDOWS") != nullptr;   // (the old way, by time)
    for (const auto &at : c.data->attachments) {
        if (at.t1 >= 0 && windows) continue;   // (nested: by time, apply_chore)
        Agent *a = chore_agent(w, c, at.agent);
        if (!a) continue;
        if (const char *tr = getenv("TOMI_POS_TRACE"); tr && lower(a->name) == lower(tr))   // debug
            plat_log(PLAT_LOG_INFO, "attachment %s %s -> %s node '%s' keep %d leave %d t %.2f..%.2f of %s", on ? "on" : "off", a->name.c_str(),
                     at.to.c_str(), at.node.c_str(), at.keep_world, at.leave, at.t0, at.t1, c.chore.c_str());
        if (on) {
            if (lower(at.to) == "nothing") {
                // let go, where it is. In chapter 5 Guybrush rides the ferryman's boat to the Crossroads and an idle with
                // this lets him off: left on the boat, his place was counted from it, and nothing there could be used.
                // TOMI_NO_NOTHING_DETACH=1: stays attached, as before
                static const bool stays = getenv("TOMI_NO_NOTHING_DETACH") != nullptr;
                if (!stays && a->parent) {
                    attach(a, nullptr, true);
                    a->attach_node = 0;
                }
                continue;
            }
            Agent *to = chore_agent(w, c, at.to);
            if (!to) continue;
            attach(a, to, at.keep_world);
            if (!at.keep_world) { a->local = at.at; a->node_held = false; trace_pos(a, "attach", c.chore); }
            // mAttachToNode: a bone of the target's skeleton (sk14_action_raisemonkey: MonkeyA on
            // LeChuckDemon's wrist_L) - the renderer places the agent at that bone's current pose
            a->attach_node = at.node.empty() ? 0 : crc64(at.node);
        } else if (!at.leave && a->parent) {
            attach(a, nullptr, true);
            a->attach_node = 0;
        }
        // left attached: the node value it took from this chore stays (Agent::node_held)
        if (!on && at.leave && a->node_by == &c && !getenv("TOMI_NO_NODE_HOLD")) {
            a->node_held = true;
            a->node_held_local = a->local;
        }
    }
}

int World::preload_chore(const std::string &chore, int depth) {
    int clips = 0;
    if (chore.empty() || depth > 3) return 0;
    chore_data(chore);
    if (depth == 0) chore_lookat_paths(res_, chore);
    load_chore_lookats(res_, chore);
    if (const ChoreAnims *ca = load_chore_anims(res_, chore))
        for (const auto &r : ca->res) {
            const std::string &n = r.anm;
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".anm") == 0) { if (load_clip(res_, n)) clips++; }
            else if (n.size() > 6 && n.compare(n.size() - 6, 6, ".chore") == 0 && n != lower(chore)) clips += preload_chore(n, depth + 1);
        }
    return clips;
}

// What the game plays of a chore, out of its parsed file (key: its lower-case name). chore_data: the same of a chore played inside
// it (null: cannot be read).
std::unique_ptr<ChoreData> make_chore_data(const MetaValue &v, const std::string &key,
                                           const std::function<const ChoreData *(const std::string &)> &chore_data) {
    auto cd = std::make_unique<ChoreData>();
    if (const MetaValue *l = v.member("mLength")) cd->length = (float)l->f;
    const MetaValue *res = v.member("mResources"), *ags = v.member("mAgents");
    std::set<size_t> nested_seen;   // nested chore resources already taken (listed per agent)
    // texture resources: their keyed transform values, with the agents they belong to
    std::map<size_t, std::vector<std::string>> res_agents;
    if (res && ags)
        for (const auto &ag : ags->items) {
            const MetaValue *nm = ag.member("mAgentName"), *idx = ag.member("mResources");
            if (nm && idx)
                for (const auto &i : idx->items)
                    if (i.i >= 0) res_agents[(size_t)i.i].push_back(lower(nm->s));
        }
    size_t ri_at = 0;
    if (res)
        for (const auto &rr : res->items) {
            const size_t ri = ri_at++;
            const MetaValue *obj = rr.member("mhObject");
            std::string on = obj ? lower(obj->s) : std::string();
            while (!on.empty() && on.back() == ' ') on.pop_back();
            if (on.size() < 6 || on.compare(on.size() - 6, 6, ".d3dtx") != 0) continue;
            if (const MetaValue *en = rr.member("mbEnabled"); en && !en->i) continue;
            const MetaValue *ca = rr.member("mControlAnimation");
            const MetaValue *vals = ca ? ca->member("mValues") : nullptr;
            if (!vals) continue;
            for (const auto &vv : vals->items) {
                if (vv.type == "KeyframedValue<String>") {   // texture swap: the keyed names
                    ChoreData::TexTrack t;
                    t.texture = on;
                    t.agents = res_agents[ri];
                    if (const MetaValue *smp = vv.member("mSamples"))
                        for (const auto &x : smp->items) {
                            const MetaValue *tm = x.member("mTime"), *val = x.member("mValue");
                            if (tm && val) {
                                // (trailing dots and spaces dropped: the credits' flight swaps Guybrush's
                                // hand to "sk20_guybrush_handpox.d3dtx." - not found, it was drawn
                                // without a texture, an orange patch on the Vita)
                                std::string nm = lower(val->s);
                                while (!nm.empty() && (nm.back() == '.' || nm.back() == ' ')) nm.pop_back();
                                t.names.push_back({(float)tm->f, std::move(nm)});
                            }
                        }
                    if (!t.names.empty()) cd->tex.push_back(std::move(t));
                    continue;
                }
                if (vv.type != "KeyframedValue<float>") continue;
                const MetaValue *fl = vv.member("mFlags");
                int type = fl ? (int)(((uint32_t)fl->i >> 24) & 0xff) : 0;
                if (type < 0x11 || type > 0x1f || type == 0x17) continue;
                ChoreData::TexTrack t;
                t.texture = on;
                t.agents = res_agents[ri];
                t.type = type;
                if (load_keys(vv, t.keys) && !t.keys.empty()) cd->tex.push_back(std::move(t));
            }
        }
    if (res && ags)
        for (const auto &ag : ags->items) {
            const MetaValue *nm = ag.member("mAgentName"), *idx = ag.member("mResources");
            if (nm) read_attachment(ag, nm->s, *cd);
            if (!nm || !idx) continue;
            bool blocking = false;
            for (const auto &i : idx->items) {
                if (i.i < 0 || i.i >= (int64_t)res->items.size()) continue;
                // a nested chore: its attachments (MonkeyA on LeChuckDemon's wrist_L in
                // sk14_action_raisemonkey.chore, inside the opening) during its blocks
                if (const MetaValue *ob = res->items[(size_t)i.i].member("mhObject")) {
                    std::string sub = lower(ob->s);
                    if (sub.size() > 6 && sub.compare(sub.size() - 6, 6, ".chore") == 0 && sub != key &&
                        !nested_seen.count((size_t)i.i)) {
                        nested_seen.insert((size_t)i.i);
                        float t0 = 1e30f, t1 = -1e30f;
                        if (const MetaValue *bl = res->items[(size_t)i.i].member("mBlocks"))
                            for (const auto &bk : bl->items) {
                                const MetaValue *s0 = bk.member("mStartTime"), *s1 = bk.member("mEndTime");
                                if (s0 && s1) { t0 = std::min(t0, (float)s0->f); t1 = std::max(t1, (float)s1->f); }
                            }
                        if (t1 < t0) { t0 = 0; t1 = cd->length; }
                        const std::vector<std::string> &listed = res_agents[(size_t)i.i];   // (whom it counts for: InnerFor)
                        const MetaValue *en = res->items[(size_t)i.i].member("mbEnabled");
                        if (const ChoreData *nd = !inner_for_all() && en && !en->i ? nullptr : chore_data(sub))
                            for (ChoreData::Attach at : nd->attachments) {
                                const std::string whom = lower(at.agent);
                                if (!inner_for_all() && whom != "default" && std::find(listed.begin(), listed.end(), whom) == listed.end()) continue;
                                at.t0 = t0;
                                at.t1 = t1;
                                // its "default" is the agent listing it here (fx_paperFlap.chore, under
                                // obj_paper2 in paperidle_beach.chore, attaches its "default" to
                                // obj_paper_parent: the real paper's parent; as this chore's own
                                // "default" it attached the parent to itself). TOMI_NESTED_DEFAULT_OWNER=1:
                                // as before.
                                static const bool default_owner = getenv("TOMI_NESTED_DEFAULT_OWNER") != nullptr;
                                if (!default_owner && lower(at.agent) == "default" && lower(nm->s) != "default") at.agent = nm->s;
                                if (!default_owner && lower(at.to) == "default" && lower(nm->s) != "default") at.to = nm->s;
                                cd->attachments.push_back(at);
                            }
                    }
                }
                read_prop_tracks(res->items[(size_t)i.i], nm->s, *cd);
                // every blocking resource of the agent (they hand over by their contribution keys:
                // LeChuck's in the opening); TOMI_BLOCKING_FULL=1: the first one only, at full weight
                static const bool first_only = getenv("TOMI_BLOCKING_FULL") != nullptr;
                if (blocking && first_only) continue;
                ChoreData::Track t;
                t.agent = nm->s;
                if (getenv("TOMI_BLOCKING_FLAG1_LOG")) plat_log(PLAT_LOG_INFO, "blocking of %s in %s:", nm->s.c_str(), key.c_str());   // debug
                if (blocking_track(res->items[(size_t)i.i], t.keys, &t.contribution)) { cd->tracks.push_back(std::move(t)); blocking = true; }
            }
        }
    return cd;
}

const ChoreData *World::chore_data(const std::string &chore) {
    std::string key = lower(chore);
    auto it = chore_data_.find(key);
    if (it != chore_data_.end()) return it->second.get();
    std::unique_ptr<ChoreData> cd;
    if (!ready_chore_data(key, cd)) {   // (made in the background already?)
        if (const std::shared_ptr<const MetaValue> pv = parsed_chore(res_, key))
            cd = make_chore_data(*pv, key, [this](const std::string &sub) { return chore_data(sub); });
        else
            plat_log(PLAT_LOG_WARN, "chore %s: cannot read", key.c_str());
        if (cd) chore_names_ahead(res_, *cd);
    }
    const ChoreData *raw = cd.get();
    chore_data_[key] = std::move(cd);
    return raw;
}

// The keyed properties of a playing chore at its time (before a track's first key: that key's value):
// "Active Camera" on a scene agent ("<chore>:<camera>") puts that camera on the chore's camera
// layer; "Field of View" / "Clip Plane - Near" / "- Far" of a camera and "Runtime: Visible" act at
// once; other keys are set on the agent's properties when their value changes.
// What a playing chore names, resolved once. The original does this work when a chore starts
// (Chore::CreateInstance / MergeAgentInstance build an instance per agent and register every
// animated value with its target); each frame it only evaluates. The port's plan holds the agents
// of the keyed-property and blocking tracks, the agents whose node a clip may move, and the nested
// chores; it is made again when agents or scenes come or go (World::agent_gen).
struct ChorePlan {
    uint64_t gen = 0;
    const ChoreData *data = nullptr;
    const Agent *owner = nullptr;
    struct Props {                       // per keyed-property track of a ChoreData
        std::vector<Agent *> agent;      // its agent (nullptr: none)
        std::vector<Scene *> scene;      // the scene named like its agent (without an agent, or the active camera)
        std::vector<size_t> at;          // held-value tracks: the key used last (where the search starts)
        std::map<size_t, MetaValue> between;   // tracks with PropTrack::comp: the value at the time
        std::vector<TexXform *> tex;     // per texture track and agent it is listed for: its entry in World::tex_xforms (never removed)
        bool sorted = true;              // (every track's keys in time order)
    };
    Props own;
    // a chore played inside this one, or inside one of those: each use of it, with keys, texture values or placement
    struct Nested {
        const ChoreAnims::Res *r;                     // the resource it is played by
        std::vector<std::pair<const ChoreAnims::Res *, const ChoreData *>> way;   // the resources before that and their chores
        const ChoreData *sub;
        std::string on;                               // whom its "default" stands for (lower case; empty: this chore's)
        InnerFor of;                                  // whom it counts for
        std::vector<char> track_on;                   // per blocking track of `sub`: it counts
        Props props;
    };
    std::vector<Nested> nested;
    struct Block { Agent *a; std::string lower; std::vector<size_t> tracks; };
    std::vector<Block> blocking;         // per agent (first appearance order): its blocking tracks
    const ChoreAnims *anims = nullptr;
    struct NodeAgent { const std::string *lower; Agent *a; };
    std::vector<NodeAgent> node_agents;  // agents a clip of the chore may move the node of (by_agent order)
    std::vector<NodeAgent> vis_agents;   // agents an animation of the chore keys "Runtime: Visible" for
    bool vis_checked = false;
};

ChorePlan &plan_of(World &w, const Controller &c);

// an inner chore's time at its end is its end, not its start again (as a clip's: clip_time, pose.cpp)
static float inner_time(float t, float length) {
    if (length <= 0) return t;
    return end_wraps() ? std::fmod(t, length) : t > length ? length : t;
}

// TOMI_NESTED_ONCE=1: each inner chore only once and only those played by this one directly, as before - the cannon's
// hit (fx_shothit_hit.chore, inside sk20_action_guybrushfirescannon.chore inside a line's) was never shown
static bool nested_once() {
    static const bool v = getenv("TOMI_NESTED_ONCE") != nullptr;
    return v;
}

// the time and weight of an inner chore at this one's time t; false: it does not play then. As its bone animations
// (chore_layers): outside its blocks too where its contribution keys stand above 0, and a time key of 1 is the
// resource's own length (the finale's sk20_action_guybrushswordatthroat.chore: 10 s, the chore now 7.8)
static bool nested_at(const ChorePlan::Nested &n, float t, float &time, float &weight) {
    weight = 1;
    auto step = [&](const ChoreAnims::Res &r, const ChoreData &inner) {
        bool inside = r.blocks.empty();
        for (const auto &b : r.blocks) if (t >= b.first && t <= b.second) inside = true;
        const float w = inside ? r.contribution.empty() ? 1.0f : sample(r.contribution, t, 1.0f) : resource_weight(r, t);
        if (!inside && w <= 0.001f) return false;
        weight *= w;
        if (!r.time.empty()) t = sample(r.time, t, 0.0f) * (keys_by_blocks() || r.length <= 0 ? inner.length : r.length);
        return true;
    };
    for (const auto &x : n.way) if (!step(*x.first, *x.second)) return false;
    if (!step(*n.r, *n.sub)) return false;
    time = t;
    return true;
}

// The controllers whose chores key anything, in their order: a dozen of a hundred. (Every idle and chore with keyed values
// went through all of them, for each of its values.) Made again each update and when one came or went.
static const std::vector<const Controller *> &keyed_controllers(World &w) {
    static const World *of = nullptr;
    static uint32_t at = 0, moves = 0;
    static std::vector<const Controller *> v;
    if (of == &w && at == w.updates && moves == w.controller_moves) return v;
    of = &w; at = w.updates; moves = w.controller_moves;
    v.clear();
    for (const auto &o : w.controllers()) if (o->data && !o->data->props.empty()) v.push_back(o.get());
    return v;
}

void apply_chore_props(World &w, const Controller &c) {
    ChorePlan &plan = plan_of(w, c);
    static const uint64_t kActive = crc64("Active Camera"), kFov = crc64("Field of View"),
                          kNear = crc64("Clip Plane - Near"), kFar = crc64("Clip Plane - Far"),
                          kVisible = crc64("Runtime: Visible");
    // (AnimationMixer for keyed values: a property keyed by a higher-priority playing controller
    // is left to it.) Each chore's keyed (key, agent) pairs as a sorted list, made once - the check
    // was a walk over a higher controller's every track, for each track of a chore or idle.
    int top = c.priority;
    const std::vector<const Controller *> &keyed = keyed_controllers(w);
    for (const Controller *o : keyed)
        if (o->playing && o->priority > top) top = o->priority;
    auto owned = [](const ChoreData &d, uint64_t h) {
        if (d.prop_hashes.size() != d.props.size()) {
            d.prop_hashes.clear();
            for (const auto &ot : d.props) d.prop_hashes.push_back(ot.key ^ (ot.agent_crc * 0x9E3779B97F4A7C15ull));
            std::sort(d.prop_hashes.begin(), d.prop_hashes.end());
        }
        return std::binary_search(d.prop_hashes.begin(), d.prop_hashes.end(), h);
    };
    auto outranked = [&](const ChoreData::PropTrack &t) {
        if (top <= c.priority) return false;
        const uint64_t h = t.key ^ (t.agent_crc * 0x9E3779B97F4A7C15ull);
        for (const Controller *o : keyed) {
            if (o == &c || !o->playing || o->priority <= c.priority) continue;
            if (o->fade.on && o->fade.stop) continue;
            if (owned(*o->data, h)) return true;   // (owned while it plays)
        }
        return false;
    };
    // texture transforms keyed by a chore (own or nested) at its time
    static const InnerFor everybody;
    // (on: an inner chore's "default"; of: whom it counts for)
    auto apply_tex = [&](const ChoreData &data, ChorePlan::Props &pp, float time, const std::string &on, const InnerFor &of) {
        size_t slot = 0;
        for (const auto &t : data.tex) {
            if (static const char *tw = getenv("TOMI_TEX_WHO"); tw && t.texture.find(tw) != std::string::npos) {   // debug: who keys it
                static std::set<std::string> seen;
                if (seen.insert(c.chore + "/" + t.texture + "/" + std::to_string(t.type)).second)
                {
                    std::string ag;
                    for (const auto &a : t.agents) ag += " " + a;
                    plat_log(PLAT_LOG_INFO, "tex %s type %x keyed by %s (nested data %s) for agents:%s", t.texture.c_str(), t.type,
                             c.chore.c_str(), &data == c.data ? "no" : "yes", ag.c_str());
                }
            }
            // per agent (RenderObject_Mesh::AddAnimatedTextureValue: the value belongs to the mesh of the
            // chore agent the texture resource is listed under): the opening's and the lightning
            // storm's nested rain chores both key fx_rain.d3dtx for fx_sphererain1 only, and the real
            // game draws the six rain spheres with six different texture matrices (oracle
            // tracedeckrain.txt); keyed by texture alone, the storm's (2.0 x 0.6, -32.8 deg) was put on
            // all six. "<agent>|<texture>"; a resource listed under no agent: by texture alone.
            // TOMI_TEX_BY_NAME=1: by texture alone, as before.
            static const bool by_name = getenv("TOMI_TEX_BY_NAME") != nullptr;
            static const std::vector<std::string> no_agent{std::string()};
            const auto &owners = !by_name && !t.agents.empty() ? t.agents : no_agent;
            for (const std::string &listed : owners) {
            // "default": the agent playing the chore (an idle's owner - obj_skyDomeStars' rotate idle
            // keys its stars' 13 x 7 tiling this way); none: by texture alone
            if (slot == pp.tex.size()) {
                const std::string owner = listed == "default" ? (!on.empty() ? on : c.owner ? lower(c.owner->name) : std::string()) : listed;
                pp.tex.push_back(!listed.empty() && !of.has(listed) ? nullptr : &w.tex_xforms[owner.empty() ? t.texture : owner + "|" + t.texture]);
            }
            TexXform *const xp = pp.tex[slot++];
            if (!xp) continue;
            TexXform &x = *xp;
            if (!t.names.empty()) {   // stepped: the last key at or before the time (the first before it)
                const std::string *nm = &t.names.front().second;
                for (const auto &k : t.names) if (k.first <= time) nm = &k.second;
                x.replace = *nm == t.texture ? std::string() : *nm;
                continue;
            }
            float v = sample(t.keys, time);
            if (static const char *tw = getenv("TOMI_TEX_WHO"); tw && getenv("TOMI_TEX_WHO_T") && t.texture.find(tw) != std::string::npos)
                plat_log(PLAT_LOG_INFO, "tex %s type %x: %s time %.3f (controller %.3f, wall %.3f) value %.3f", t.texture.c_str(), t.type,
                         c.chore.c_str(), time, c.time, w.idle_clock, v);
            switch (t.type) {
            case 0x11: x.xlate[0] = v; break;
            case 0x12: x.xlate[1] = v; break;
            case 0x13: x.scale[0] = v; break;
            case 0x14: x.scale[1] = v; break;
            case 0x15: x.rotate = v; break;
            case 0x16: x.alpha = v; break;
            case 0x18: x.shear[0] = v; break;
            case 0x19: x.shear[1] = v; break;
            case 0x1a: x.shear_origin[0] = v; break;
            case 0x1b: x.shear_origin[1] = v; break;
            case 0x1c: x.rotate_origin[0] = v; break;
            case 0x1d: x.rotate_origin[1] = v; break;
            case 0x1e: x.scale_origin[0] = v; break;
            case 0x1f: x.scale_origin[1] = v; break;
            }
            }
        }
    };
    // the chore's own keyed properties, then (below) those of the chores nested in it
    static const char *hide_trace = getenv("TOMI_HIDE_TRACE");   // debug
    // Nested chores' float keys of the same property are mixed as the animation mixer layers
    // values: by the resource's priority, the higher first taking its contribution of what is left
    // (the end cut-scene's lights: night (priority 1), dawn (2) and day (3) chores fading in over
    // each other - at 89 s dawn's 0.37 over night's 0.63; written one after another, each value x
    // its own contribution, the dawn's 0.37 x value was all that stayed: the sky and Guybrush's
    // flight lit warm and dark where the real game is still night). One chore alone: value x its
    // contribution, as before. TOMI_NESTED_LAST=1: the old way (the last one written).
    struct NestedMix { Agent *a; uint64_t key; int prio; size_t order; float w, v[4]; int n; const MetaValue *like, *held; };
    static thread_local std::vector<NestedMix> mixes;
    mixes.clear();
    // the chore's own keyed (agent, property) pairs: its resources' priority (100000) outranks
    // the nested chores' - the end cut-scene keys light_ShipADirectional's intensity to 0 itself,
    // and the real light stays 0 while the night / dawn / day chores key it (oracle demoendlights.txt)
    static thread_local std::vector<std::pair<Agent *, uint64_t>> own_keyed;
    own_keyed.clear();
    static const bool nested_last = getenv("TOMI_NESTED_LAST") != nullptr;
    int mix_prio = 0;
    auto apply_tracks = [&](const ChoreData &data, ChorePlan::Props &pp, float time, bool nested, float weight, const std::string &on, const InnerFor &of) {
    apply_tex(data, pp, time, on, of);
    for (size_t ti = 0; ti < data.props.size(); ti++) {
        const auto &t = data.props[ti];
        // before a track's first key it does nothing - except the active camera, which holds its
        // first key's value from the chore's start (the opening's first shot is cam_cutsceneChore,
        // keyed only at 36.66 s; KeyframedValue sampling before the first key gives that key)
        // The real game (oracle glow.txt) holds the opening's light_ShipAGlowLeChuck at intensity 0
        // until its keys ramp it to 1 at ~98 s - the first key's value from the chore's start, for
        // every keyed property (TOMI_PROPS_FROM_FIRST_KEY=1: the old way, from the first key on).
        static const bool from_first_key = getenv("TOMI_PROPS_FROM_FIRST_KEY") != nullptr;
        if (from_first_key && time < t.first() && t.key != kActive) continue;
        if (!nested && c.priority < 1000 && outranked(t)) continue;
        Agent *a = pp.agent[ti];
        Scene *scene_of = pp.scene[ti];
        if (!a && scene_of) a = scene_of->scene_agent;
        if (!a) continue;
        // the value: a float sampled (nested: x the resource's contribution), else the key held
        float fv = 0;
        const MetaValue *sv = nullptr;
        if (t.is_float) {
            fv = sample(t.fkeys, time) * weight;
        } else {
            if (t.keys.empty()) continue;
            size_t k = pp.sorted ? pp.at[ti] : 0;
            if (k >= t.keys.size() || (k > 0 && t.keys[k].first > time)) k = 0;
            while (k + 1 < t.keys.size() && t.keys[k + 1].first <= time) k++;
            pp.at[ti] = k;
            sv = &t.keys[k].second;
            if (!t.comp.empty()) {
                MetaValue &b = pp.between[ti];
                if (b.items.size() != t.comp.size()) b = *sv;
                for (size_t q = 0; q < t.comp.size() && q < b.items.size(); q++) b.items[q].f = sample(t.comp[q], time);
                sv = &b;
            }
        }
        if (t.key == kActive) {
            if (!scene_of) scene_of = a->scene;
            static const std::string none;
            const std::string &name = sv ? sv->s : none;
            size_t colon = name.rfind(':');
            Agent *ca = w.find_agent(colon == std::string::npos ? name : name.substr(colon + 1));
            if (scene_of && ca && ca->camera) scene_of->chore_cameras.push_back(ca->camera.get());
            continue;
        }
        if (a->camera && t.is_float) {
            if (t.key == kFov) {
                if (static const bool fl = getenv("TOMI_FOV_LOG") != nullptr; fl && a->camera->fov != fv)   // debug: who keys a camera's view
                    plat_log(PLAT_LOG_INFO, "fov %s: %.2f -> %.2f by %s (time %.2f / %.2f, playing %d)", a->name.c_str(), a->camera->fov, fv,
                             c.chore.c_str(), c.time, c.length, (int)c.playing);
                a->camera->fov = fv;
                continue;
            }
            if (t.key == kNear) { a->camera->near_clip = fv; continue; }
            if (t.key == kFar) { a->camera->far_clip = fv; continue; }
        }
        if (!nested) own_keyed.push_back({a, t.key});
        if (nested && !nested_last && t.key != kVisible && (t.is_float || (t.is_color && !t.keys.empty()))) {   // (mixed below)
            NestedMix m{a, t.key, mix_prio, mixes.size(), weight, {0, 0, 0, 0}, 1, nullptr, nullptr};
            if (t.is_float) {
                m.v[0] = sample(t.fkeys, time);
            } else if (t.comp.size() == 4) {   // a colour: its numbers sampled (above)
                for (int q = 0; q < 4; q++) m.v[q] = (float)sv->items[(size_t)q].f;
                m.n = 4;
                m.like = m.held = sv;
            } else {   // a colour: linear between its keys (held before the first, after the last)
                static const char *const ch[4] = {"r", "g", "b", "a"};
                size_t k = 0;
                while (k + 1 < t.keys.size() && t.keys[k + 1].first <= time) k++;
                const auto &k0 = t.keys[k];
                const auto *k1 = k + 1 < t.keys.size() && time > k0.first ? &t.keys[k + 1] : nullptr;
                const float u = k1 && k1->first > k0.first ? (time - k0.first) / (k1->first - k0.first) : 0.0f;
                for (int q = 0; q < 4; q++) {
                    const MetaValue *c0 = k0.second.member(ch[q]), *c1 = k1 ? k1->second.member(ch[q]) : nullptr;
                    const float v0 = c0 ? (float)c0->f : 0.0f, v1 = c1 ? (float)c1->f : v0;
                    m.v[q] = v0 + (v1 - v0) * u;
                }
                m.n = 4;
                m.like = &k0.second;
                m.held = &k0.second;   // (the old way's value: the key at or before the time)
            }
            mixes.push_back(m);
            continue;
        }
        if (t.key == kVisible) {
            const int64_t iv = sv ? sv->i : 0;
            static std::string last_vis;
            if (hide_trace && a->name == hide_trace && last_vis != c.chore + std::to_string(iv)) {   // debug
                last_vis = c.chore + std::to_string(iv);
                plat_log(PLAT_LOG_INFO, "visible key %s -> %d by %s at %.2f s%s", a->name.c_str(), (int)iv, c.chore.c_str(), time, nested ? " (nested)" : "");
            }
            if (a->hidden != (iv == 0)) set_agent_hidden(a, iv == 0);
            continue;
        }
        const PropertySet::Key *cur = a->props->find(t.key, w.props());
        if (cur && (sv ? same_value(cur->value, *sv) : same_float(cur->value, fv))) continue;   // (unchanged: nothing written)
        MetaValue fval;
        if (!sv) {
            fval.kind = MetaValue::Float;
            fval.type = "float";
            fval.f = fv;
            sv = &fval;
        }
        const MetaValue &v = *sv;
        MetaValue nv = cur ? cur->value : v;
        nv.i = v.i; nv.f = v.f; nv.s = v.s;
        if (!cur) nv = v;
        else if (!v.items.empty() || !v.names.empty()) { nv.items = v.items; nv.names = v.names; }
        a->props->set(t.key, nv);
    }
    };
    static const bool nested_log = getenv("TOMI_NESTED_LOG") != nullptr;   // debug
    if (nested_log) {   // debug: keyed properties whose values name chores
        static std::set<std::string> seen1;
        for (const auto &t : c.data->props)
            for (const auto &k : t.keys)
                if (k.second.s.find(".chore") != std::string::npos && seen1.insert(c.chore + t.agent + k.second.s).second)
                    plat_log(PLAT_LOG_INFO, "chore-valued key in %s: agent %s key %016llx at %.2f = '%s'", c.chore.c_str(), t.agent.c_str(),
                             (unsigned long long)t.key, k.first, k.second.s.c_str());
    }
    apply_tracks(*c.data, plan.own, c.time, false, 1.0f, std::string(), everybody);
    // Nested chores' keyed properties (the opening nests fx_lightningstorm.chore /
    // fx_lightning_flash.chore, which flash light_lightningShips / light_lightningCloud1 - the real
    // game: 0 most of the time, short flashes up to 6.3; the port had them at their scene values 1
    // and 7 all along, lighting the whole scene as one long lightning strike). Inside a nested
    // resource's block, at the time the animation mixer uses for it (its "time" keys x the
    // nested chore's length, else the parent's time).
    static const bool no_nested = getenv("TOMI_NO_NESTED_PROPS") != nullptr;
    if (no_nested) return;
    for (auto &n : plan.nested) {
        const ChoreAnims::Res &r = *n.r;
        // its float keys weighted by the resource's contribution, from 0 (the real game:
        // light_lightningShips 0.57 / 1.29 while fx_lightning_flash's single key is 3)
        float st, wgt;
        if (!nested_at(n, c.time, st, wgt)) continue;
        const ChoreData *sub = n.sub;
        static const std::string nobody;
        const std::string &on = default_lost() ? nobody : n.on;
        if (sub->props.empty()) {   // texture transforms only
            apply_tex(*sub, n.props, inner_time(st, sub->length), on, n.of);
            continue;
        }
        if (nested_log) {   // debug: the nested chores whose properties apply, and when
            static std::set<std::string> seen;
            if (seen.insert(c.chore + "|" + r.anm).second) {
                std::string bl;
                for (const auto &b : r.blocks) bl += " [" + std::to_string(b.first) + ", " + std::to_string(b.second) + "]";
                plat_log(PLAT_LOG_INFO, "nested props %s in %s: %zu tracks, length %.2f, %zu time keys, blocks%s", r.anm.c_str(),
                         c.chore.c_str(), sub->props.size(), sub->length, r.time.size(), bl.c_str());
            }
        }
        mix_prio = r.priority;
        for (const auto &x : n.way) mix_prio += x.first->priority;
        apply_tracks(*sub, n.props, st, true, wgt, on, n.of);
    }
    if (mixes.empty()) return;
    std::sort(mixes.begin(), mixes.end(), [](const NestedMix &x, const NestedMix &y) {
        if (x.a != y.a) return x.a < y.a;
        if (x.key != y.key) return x.key < y.key;
        if (x.prio != y.prio) return x.prio > y.prio;
        return x.order < y.order;
    });
    for (size_t i = 0; i < mixes.size();) {
        size_t j = i;
        float left = 1, sum[4] = {0, 0, 0, 0};
        bool layered = false;   // (values of different priorities: else each written as before)
        for (; j < mixes.size() && mixes[j].a == mixes[i].a && mixes[j].key == mixes[i].key; j++) {
            if (mixes[j].prio != mixes[i].prio) layered = true;
            // (the contribution counts twice - squared: the real game's lights at 89 / 95 s give the dawn
            // chore 0.099 / 0.743 of the blend where its contribution is 0.315 / 0.862, oracle
            // demoendlights.txt; TOMI_MIX_LINEAR=1: once)
            static const bool lin = getenv("TOMI_MIX_LINEAR") != nullptr;
            const float c1 = std::min(std::max(mixes[j].w, 0.0f), 1.0f);
            const float w = (lin ? c1 : c1 * c1) * left;
            for (int q = 0; q < mixes[j].n; q++) sum[q] += mixes[j].v[q] * w;
            left -= w;
        }
        if (!layered) {   // one priority: the old way, in order - a float x its contribution, a colour held at its key
            for (size_t k = i; k < j; k++) {
                const NestedMix &o = mixes[k];
                const PropertySet::Key *cur = o.a->props->find(o.key, w.props());
                if (o.n == 1) {
                    const float fv = o.v[0] * o.w;
                    if (cur && same_float(cur->value, fv)) continue;
                    MetaValue nv;
                    if (cur) nv = cur->value;
                    else { nv.kind = MetaValue::Float; nv.type = "float"; }
                    nv.i = 0; nv.s.clear();
                    nv.f = fv;
                    o.a->props->set(o.key, nv);
                } else if (o.held) {
                    if (cur && same_value(cur->value, *o.held)) continue;
                    MetaValue nv = cur ? cur->value : *o.held;
                    nv.i = o.held->i; nv.f = o.held->f; nv.s = o.held->s;
                    if (cur && (!o.held->items.empty() || !o.held->names.empty())) { nv.items = o.held->items; nv.names = o.held->names; }
                    o.a->props->set(o.key, nv);
                }
            }
            i = j;
            continue;
        }
        const NestedMix &m = mixes[i];
        Agent *a = m.a;
        if (std::find(own_keyed.begin(), own_keyed.end(), std::make_pair(a, m.key)) != own_keyed.end()) { i = j; continue; }
        if (static const bool ml = getenv("TOMI_MIX_LOG") != nullptr; ml) {   // debug: each mixed property once
            static std::set<std::string> seen;
            const std::string k = c.chore + "|" + a->name + "|" + std::to_string(m.key) + "|" + std::to_string(j - i);
            if (seen.insert(k).second)
                plat_log(PLAT_LOG_INFO, "nested mix %s: %s key %016llx, %zu values (%s), at %.2f -> %.3f", c.chore.c_str(), a->name.c_str(),
                         (unsigned long long)m.key, j - i, m.n == 4 ? "colour" : "float", c.time, sum[0]);
        }
        i = j;
        const PropertySet::Key *cur = a->props->find(m.key, w.props());
        if (m.n == 1) {
            if (cur && same_float(cur->value, sum[0])) continue;
            MetaValue nv;
            if (cur) nv = cur->value;
            else { nv.kind = MetaValue::Float; nv.type = "float"; }
            nv.i = 0; nv.s.clear();
            nv.f = sum[0];
            a->props->set(m.key, nv);
        } else {
            MetaValue nv = cur && !cur->value.names.empty() ? cur->value : *m.like;
            static const char *const ch[4] = {"r", "g", "b", "a"};
            bool changed = !cur;
            for (int q = 0; q < 4; q++)
                for (size_t k = 0; k < nv.names.size() && k < nv.items.size(); k++)
                    if (nv.names[k] == ch[q]) {
                        if (std::fabs(nv.items[k].f - sum[q]) > 1e-6) changed = true;
                        nv.items[k].f = sum[q];
                    }
            if (changed) a->props->set(m.key, nv);
        }
    }
}

// Whether any clip of an agent's resources in a chore (nested chores' too, to the depth
// chore_layers goes) has a node track or a constant node value - else its layers are never built
// for the node pass. Kept on the ChoreAnims.
bool may_move_node(ResourceSystem &res, const ChoreAnims &ca, const std::string &agent, int depth = 0) {
    auto it = ca.node_may.find(agent);
    if (it != ca.node_may.end()) return it->second != 0;
    bool may = false;
    auto mine = ca.by_agent.find(agent);
    if (mine != ca.by_agent.end())
        for (size_t ri : mine->second) {
            const ChoreAnims::Res &r = ca.res[ri];
            if (r.anm.size() >= 6 && r.anm.compare(r.anm.size() - 6, 6, ".chore") == 0) {
                const ChoreAnims *sub = depth < 4 ? load_chore_anims(res, r.anm) : nullptr;
                if (sub && (may_move_node(res, *sub, agent, depth + 1) || (plays_default(r, *sub) && may_move_node(res, *sub, "default", depth + 1)))) may = true;
            } else if (const AnimClip *cl = load_clip(res, r.anm); cl && (cl->has_node || cl->has_node_const)) {
                may = true;
            }
            if (may) break;
        }
    ca.node_may[agent] = may ? 1 : 0;
    return may;
}

// A playing chore puts its agents where its blocking tracks say (at the controller's time).
namespace {
// (on: whom an inner chore's "default" stands for, if not for c's owner)
void resolve_props(World &w, const Controller &c, const ChoreData &d, ChorePlan::Props &p, Agent *on = nullptr, const InnerFor *of = nullptr) {
    static const uint64_t kActive = crc64("Active Camera");
    const size_t n = d.props.size();
    p.agent.assign(n, nullptr);
    p.scene.assign(n, nullptr);
    p.at.assign(n, 0);
    p.sorted = true;
    for (size_t i = 0; i < n; i++) {
        const auto &t = d.props[i];
        if (of && !of->has(t.agent_lower)) continue;   // (an inner chore's, for somebody it does not count for)
        Agent *a = t.agent_lower == "default" && (on || c.owner) ? (on ? on : c.owner) : w.find_agent(t.agent_crc);
        Scene *scene_of = nullptr;
        if (!a || t.key == kActive)
            for (const auto &s : w.scenes())
                if (s->name_lower() == t.agent_lower) scene_of = s.get();
        // A camera cut addressed to a scene that is not open: the chore was made in another place than the one it plays in
        // (its mChoreSceneFile). Chapter 1's cs_sailAway plays at the dock and names adv_ocean_act3.scene, so the dock's own
        // camera stayed on and Winslow, up in the crow's nest and then at the wheel, was never seen. The cut belongs to the scene
        // its camera stands in. TOMI_LOST_CAMERA_CUTS=1: dropped, as before.
        static const bool dropped = getenv("TOMI_LOST_CAMERA_CUTS") != nullptr;
        if (t.key == kActive && !a && !scene_of && t.agent_lower.size() > 6 && t.agent_lower.compare(t.agent_lower.size() - 6, 6, ".scene") == 0) {
            for (const auto &k : t.keys) {
                const size_t colon = k.second.s.rfind(':');
                Agent *cam = w.find_agent(colon == std::string::npos ? k.second.s : k.second.s.substr(colon + 1));
                if (!cam || !cam->camera || !cam->scene) continue;
                static std::set<std::string> said;
                if (said.insert(c.chore + t.agent_lower).second)
                    plat_log(PLAT_LOG_INFO, "camera cuts of %s are for %s, which is not open: %s", c.chore.c_str(), t.agent_lower.c_str(),
                             dropped ? "dropped" : ("for " + cam->scene->name_lower()).c_str());
                if (!dropped) scene_of = cam->scene;
                break;
            }
        }
        p.agent[i] = a;
        p.scene[i] = scene_of;
        for (size_t k = 1; k < t.keys.size(); k++)
            if (t.keys[k].first < t.keys[k - 1].first) p.sorted = false;
    }
}
}  // namespace

ChorePlan &plan_of(World &w, const Controller &cc) {
    Controller &c = const_cast<Controller &>(cc);
    if (c.plan && c.plan->gen == w.agent_gen() && c.plan->data == c.data && c.plan->owner == c.owner) return *c.plan;
    auto p = std::make_shared<ChorePlan>();
    p->gen = w.agent_gen();
    p->data = c.data;
    p->owner = c.owner;
    if (c.data) {
        resolve_props(w, c, *c.data, p->own);
        const auto &tr = c.data->tracks;
        for (size_t i = 0; i < tr.size(); i++) {
            bool first = true;
            for (size_t j = 0; j < i; j++) if (tr[j].agent == tr[i].agent) { first = false; break; }
            if (!first) continue;
            ChorePlan::Block b;
            b.a = chore_agent(w, c, tr[i].agent);
            b.lower = lower(tr[i].agent);
            for (size_t j = i; j < tr.size(); j++) if (tr[j].agent == tr[i].agent) b.tracks.push_back(j);
            p->blocking.push_back(std::move(b));
        }
    }
    p->anims = load_chore_anims(w.resources(), c.chore);
    if (p->anims) {
        const ChoreAnims &ca = *p->anims;
        for (const auto &kv : ca.by_agent)
            if (may_move_node(w.resources(), ca, kv.first)) p->node_agents.push_back({&kv.first, chore_agent(w, c, kv.first)});
        std::vector<std::pair<const ChoreAnims::Res *, const ChoreData *>> way;
        std::function<void(const ChoreAnims &, const std::string &, const InnerFor &)> inner = [&](const ChoreAnims &from, const std::string &on, const InnerFor &of) {
            std::set<std::string> names;   // (nested_once: each chore's first resource)
            std::set<int> uses;            // (one entry per agent that lists the resource: once)
            for (const auto &r : from.res) {
                if (r.anm.size() < 6 || r.anm.compare(r.anm.size() - 6, 6, ".chore") != 0) continue;
                if (nested_once() ? !names.insert(r.anm).second : !uses.insert(r.index).second) continue;
                const ChoreData *sub = w.chore_data(r.anm);
                if (!sub) continue;
                // its "default": the agent that lists it here (a nested chore's "default" is not this chore's owner)
                const ChoreAnims *sa = load_chore_anims(w.resources(), r.anm);
                std::string who = r.agent == "default" ? on : r.agent;
                if (sa)
                    for (const auto &q : from.res)
                        if (q.index == r.index && q.agent != "default" && sa->names("default") && !sa->names(q.agent)) { who = q.agent; break; }
                const InnerFor whom = inner_for(from, r.index, sa, of, !on.empty() ? on : &from == &ca && c.owner ? lower(c.owner->name) : std::string());
                if (!sub->props.empty() || !sub->tex.empty() || !sub->tracks.empty()) {
                    ChorePlan::Nested nd;
                    nd.r = &r;
                    nd.way = way;
                    nd.sub = sub;
                    if (!default_lost()) nd.on = who;
                    nd.of = whom;
                    for (const auto &t : sub->tracks) nd.track_on.push_back(whom.has(lower(t.agent)));
                    resolve_props(w, c, *sub, nd.props, nd.on.empty() ? nullptr : w.find_agent(nd.on), &nd.of);
                    if (default_lost()) nd.on = r.agent;
                    p->nested.push_back(std::move(nd));
                }
                if (nested_once() || !sa || way.size() >= 3) continue;
                way.push_back({&r, sub});
                inner(*sa, who, whom);
                way.pop_back();
            }
        };
        inner(ca, std::string(), InnerFor());
    }
    c.plan = p;
    return *p;
}

// an agent's "Render Axis Scale"
void set_size(World &w, Agent *a, const Vec3 &size) {
    static const uint64_t kScale = crc64("Render Axis Scale");
    if (!a->props) return;
    const PropertySet::Key *cur = a->props->find(kScale, w.props());
    const bool has = cur && cur->value.items.size() >= 3;
    const float is[3] = {size.x, size.y, size.z};
    bool same = has;
    for (int q = 0; q < 3 && same; q++) same = cur->value.items[(size_t)q].f == (double)is[q];
    if (same) return;
    MetaValue nv;
    if (has) nv = cur->value;
    else {
        nv.kind = MetaValue::Object;
        nv.type = "Vector3";
        for (const char *n : {"x", "y", "z"}) {
            nv.names.push_back(n);
            nv.items.emplace_back();
            nv.items.back().kind = MetaValue::Float;
            nv.items.back().type = "float";
        }
    }
    for (int q = 0; q < 3; q++) nv.items[(size_t)q].f = is[q];
    a->props->set(kScale, nv);
}

void apply_chore(World &w, const Controller &ctl) {
    // (TOMI_NESTED_WINDOWS only:) nested chores' attachments made when the time enters their
    // window, undone when it leaves - not what the original does (see chore_activation)
    static const bool windows = getenv("TOMI_NESTED_WINDOWS") != nullptr;
    if (ctl.data && windows) {
        Controller &c = const_cast<Controller &>(ctl);
        const auto &atts = ctl.data->attachments;
        if (c.nested_on.size() != atts.size()) c.nested_on.assign(atts.size(), 0);
        for (size_t k = 0; k < atts.size(); k++) {
            const auto &at = atts[k];
            if (at.t1 < 0) continue;
            bool inside = ctl.playing && ctl.time >= at.t0 && ctl.time <= at.t1;
            if (inside == (c.nested_on[k] != 0)) continue;
            Agent *a = w.find_agent(at.agent);
            Agent *to = inside ? w.find_agent(at.to) : nullptr;
            if (!a || (inside && !to)) continue;
            c.nested_on[k] = inside;
            if (getenv("TOMI_CHORE_LOG"))
                plat_log(PLAT_LOG_INFO, "attach %s -> %s%s%s %s at %.2f s of %s", at.agent.c_str(), at.to.c_str(),
                         at.node.empty() ? "" : " node ", at.node.c_str(), inside ? "on" : "off", ctl.time, ctl.chore.c_str());
            if (inside) {
                c.nested_prev.resize(atts.size());
                c.nested_prev[k] = {a->parent, a->attach_node};   // put back when it leaves
                attach(a, to, at.keep_world);
                if (!at.keep_world) { a->local = at.at; a->node_held = false; trace_pos(a, "nested attach", ctl.chore); }
                a->attach_node = at.node.empty() ? 0 : crc64(at.node);
            } else if (!at.leave) {
                Agent *back = k < c.nested_prev.size() ? c.nested_prev[k].first : nullptr;
                attach(a, back, true);
                a->attach_node = k < c.nested_prev.size() ? c.nested_prev[k].second : 0;
            }
        }
    }

    {
        const Controller *c = &ctl;
        if (!c->data) return;
        // the blocking tracks, by agent: each at its contribution (empty: 1); together they make the
        // node's local transform, the agent's own placement filling what they leave (below 1) - the
        // opening's fx_rain_parent fades out by 40.44 s (from then the storm idle's nested
        // fx_sphererainidle places it, below); LeChuck hands over between his blocking resources
        static const bool full = getenv("TOMI_BLOCKING_FULL") != nullptr;
        ChorePlan &plan = plan_of(w, *c);
        const auto &tr = c->data->tracks;
        std::vector<const std::string *> faded;   // agents whose blocking is faded out now (lower case)
        struct Pending { Agent *a; Vec3 pos; Quat rot; float total; };
        std::vector<Pending> pending;   // the blocking of each agent, applied after the node pass
        for (const auto &b : plan.blocking) {
            Agent *a = b.a;
            if (!a || a->navcam) continue;           // nav cameras place themselves
            Vec3 pos{0, 0, 0};
            Quat rot{0, 0, 0, 0};
            float total = 0;
            auto add = [&](const Transform &x, float wt) {
                Quat q = x.rot;
                if (total > 0 && rot.x * q.x + rot.y * q.y + rot.z * q.z + rot.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                pos = pos + x.trans * wt;
                rot = {rot.x + q.x * wt, rot.y + q.y * wt, rot.z + q.z * wt, rot.w + q.w * wt};
                total += wt;
            };
            for (size_t j : b.tracks) {
                float wt = tr[j].contribution.empty() || full ? 1.0f : sample(tr[j].contribution, c->time, 1.0f);
                if (wt > 0.001f) add(sample(tr[j].keys, c->time), wt);
                if (full) break;
            }
            if (total <= 0.001f) { faded.push_back(&b.lower); continue; }   // all faded out: see the node pass
            pending.push_back({a, pos, rot, total});
        }
        // Nested chores' blocking, inside the nested resource's blocks, at the nested chore's time
        // (its "time" keys x its length, looped), weighted by the resource's contribution. The deck's
        // storm idle (fx_lightningstorm.chore on light_lightningShips) nests the 2 s loop
        // fx_sphererainidle.chore over its whole length, which holds fx_rain_parent at (0.110, 0.054,
        // 0) / 91.6 deg yaw under the camera with a slight sway: the real game's rain parent is there
        // every frame (oracle rainlocal.txt: set to 0 by a script, back the next frame), so the
        // camera-held rain cylinder sits ~0.12 m off the eye and its faded lower rings cover the lower
        // view. Without it the port's rain was ~3 x too strong on the deck. An agent the chore's own
        // blocking places keeps that. TOMI_NO_NESTED_BLOCKING=1: off.
        static const bool no_nested_blocking = getenv("TOMI_NO_NESTED_BLOCKING") != nullptr;
        // Several inner chores placing one agent, or one that places what this chore's own blocking leaves of it (below 1),
        // are mixed as everything else: by their resources' priorities, the highest first, each taking its share of what is
        // left. The sea moves so in chapter 2: "WorldMover" (the sky, the sea, the other ships and some cameras hang on it) is
        // at rest by an inner chore of priority 1 and rocked by one of priority 10 that counts 0.033 in close-ups, 0.113 in
        // middle shots, 0.487 in long ones and 1 in a storm (adv_shipguybrushdeckprologue_worldmovercu / med / long /
        // extreme.chore). The port took the first and left the others out: the sword fight's ship stood still, and before
        // McGillicutty's ship, where the rocking is the chore's own at 0.113, the rest was filled with the place it had one
        // frame before, which made it the whole of it: Guybrush went out of his own close-ups by 0.7 m. An inner chore's
        // contribution counts twice here as well (squared, see apply_chore_props): the original's fight, filmed: the wheel
        // sways 25 x 20 points in a picture of 800, here 27 x 19 so, and 56 x 40 with it once.
        // TOMI_NESTED_PLACE_FIRST=1: as before
        static const bool first_only = getenv("TOMI_NESTED_PLACE_FIRST") != nullptr;
        static const bool once = first_only || getenv("TOMI_MIX_LINEAR") != nullptr;
        struct Inner { Agent *a; int priority; float weight; Transform x; };
        static std::vector<Inner> inner;
        inner.clear();
        if (!no_nested_blocking)
            for (const auto &n : plan.nested) {
                const ChoreData *sub = n.sub;
                if (sub->tracks.empty()) continue;
                float st, wgt;
                if (!nested_at(n, c->time, st, wgt)) continue;
                if (wgt <= 0.001f) continue;
                st = inner_time(st, sub->length);
                for (size_t ti = 0; ti < sub->tracks.size(); ti++) {
                    const auto &t = sub->tracks[ti];
                    if (ti < n.track_on.size() && !n.track_on[ti]) continue;   // (for somebody it does not count for)
                    // a nested chore's "default" is the agent that lists it in this chore (the
                    // resource's agent), not this chore's owner: the beach's paper idle
                    // (paperidle_beach.chore, played by obj_paper_parent) nests fx_paperFlap.chore
                    // under obj_paper2, whose "default blocking" blows the paper across the beach -
                    // the port moved obj_paper_parent with it and the paper stayed put, popping in and
                    // out (oracle paperbeach.txt). TOMI_NESTED_DEFAULT_OWNER=1: the owner, as before.
                    static const bool default_owner = getenv("TOMI_NESTED_DEFAULT_OWNER") != nullptr;
                    const bool is_default = t.agent.size() == 7 && lower(t.agent) == "default";
                    Agent *a = !default_owner && is_default && !n.on.empty() && n.on != "default"
                                   ? chore_agent(w, *c, n.on) : chore_agent(w, *c, t.agent);
                    if (!a || a->navcam) continue;
                    bool own = false;
                    for (const auto &p : pending) if (p.a == a && (first_only || p.total >= 0.999f)) { own = true; break; }
                    if (own) continue;
                    const float tw = (once ? wgt : wgt * wgt) * (t.contribution.empty() ? 1.0f : sample(t.contribution, st, 1.0f));
                    if (tw <= 0.001f) continue;
                    const Transform x = sample(t.keys, st);
                    if (static const bool nl = getenv("TOMI_NESTED_LOG") != nullptr; nl) {   // debug
                        static std::set<std::string> seen;
                        if (seen.insert(c->chore + "|" + n.r->anm + "|" + a->name).second)
                            plat_log(PLAT_LOG_INFO, "nested blocking %s in %s places %s at %.2f s (weight %.2f)", n.r->anm.c_str(),
                                     c->chore.c_str(), a->name.c_str(), c->time, tw);
                    }
                    if (first_only) pending.push_back({a, x.trans * tw, {x.rot.x * tw, x.rot.y * tw, x.rot.z * tw, x.rot.w * tw}, tw});
                    else inner.push_back({a, n.way.empty() ? n.r->priority : n.way.front().first->priority, tw, x});
                    for (size_t k = 0; k < faded.size(); k++)   // (placed after all: not left to the node pass)
                        if (*faded[k] == lower(a->name)) { faded.erase(faded.begin() + (long)k); break; }
                }
            }
        if (!inner.empty()) {
            std::stable_sort(inner.begin(), inner.end(), [](const Inner &x, const Inner &y) { return x.a != y.a ? std::less<Agent *>()(x.a, y.a) : x.priority > y.priority; });
            for (size_t i = 0; i < inner.size();) {
                Agent *a = inner[i].a;
                size_t at = 0;
                while (at < pending.size() && pending[at].a != a) at++;
                if (at == pending.size()) pending.push_back({a, {0, 0, 0}, {0, 0, 0, 0}, 0});
                Pending &p = pending[at];
                while (i < inner.size() && inner[i].a == a) {   // those of one priority together
                    size_t j = i;
                    float sum = 0;
                    for (; j < inner.size() && inner[j].a == a && inner[j].priority == inner[i].priority; j++) sum += inner[j].weight;
                    const float left = std::max(0.0f, 1.0f - p.total), scale = left / std::max(1.0f, sum);
                    for (; i < j; i++) {
                        const float wt = inner[i].weight * scale;
                        if (wt <= 0) continue;
                        Quat q = inner[i].x.rot;
                        if (p.total > 0 && p.rot.x * q.x + p.rot.y * q.y + p.rot.z * q.z + p.rot.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                        p.pos = p.pos + inner[i].x.trans * wt;
                        p.rot = {p.rot.x + q.x * wt, p.rot.y + q.y * wt, p.rot.z + q.z * wt, p.rot.w + q.w * wt};
                        p.total += wt;
                    }
                }
            }
        }
        // the blocking goes on after the node pass: what its contribution leaves below 1 is filled by
        // the node's own placement, a node animation's included (the real game, end of the opening:
        // obj_shipPirateB's blocking contribution rises 0 -> 1 over 116.70 - 118.22 s and its
        // watermovementviolent rocking fades out with it, 0.88 / 0.63 of it left at 116.88 / 117.21 s;
        // Guybrush is let go from the ship at its end, so his height on the deck follows from this)
        static const bool node_over = getenv("TOMI_NODE_OVER") != nullptr;   // (the old order)
        auto apply_blocking = [&] {
            for (auto &p : pending) {
                Agent *a = p.a;
                Vec3 pos = p.pos;
                Quat rot = p.rot;
                float total = p.total;
                if (total < 0.999f) {
                    Quat q = a->local.rot;
                    if (rot.x * q.x + rot.y * q.y + rot.z * q.z + rot.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                    float wt = 1.0f - total;
                    pos = pos + a->local.trans * wt;
                    rot = {rot.x + q.x * wt, rot.y + q.y * wt, rot.z + q.z * wt, rot.w + q.w * wt};
                    total = 1.0f;
                }
                Transform x;
                x.trans = pos * (1.0f / total);
                x.rot = normalized(rot);
                a->local = x; a->node_held = false;                   // the node's local transform (relative to its parent)
                trace_pos(a, "blocking", c->chore);
                w.blocked_poses.push_back({crc64(a->name), a, x, p.pos, p.rot, p.total});
            }
        };
        if (node_over) apply_blocking();
        // animations that move an agent's own node (a keyed flag-0x4000000 value, no bone): the
        // opening's obj_shipPirate_waterMovement.anm rocks the ships, and with them everyone and
        // every camera attached (the real game: LeChuck's height 0.76 - 1.43, the cameras bob)
        static const bool node_log = getenv("TOMI_NODE_LOG") != nullptr;
        if (node_log && plan.anims)
            for (const auto &kv : plan.anims->by_agent) {
                const ChoreAnims *ca = plan.anims;
                {   // debug: which resources of the chore name a node animation
                    static std::set<std::string> seen;
                    for (size_t ri : kv.second) {
                        const auto &r = ca->res[ri];
                        if (r.anm.find("watermovement") == std::string::npos) continue;
                        const AnimClip *cl = load_clip(w.resources(), r.anm);
                        std::string k = c->chore + "|" + kv.first + "|" + r.anm;
                        if (seen.insert(k).second) {
                            for (const auto &tk : r.time) plat_log(PLAT_LOG_INFO, "  time key %.3f -> %.4f (tangent %d)", tk.time, tk.value, tk.tangent);
                            for (const auto &b : r.blocks) plat_log(PLAT_LOG_INFO, "  block %.3f - %.3f", b.first, b.second);
                            for (const auto &tk : r.contribution) plat_log(PLAT_LOG_INFO, "  contribution key %.3f -> %.4f (tangent %d)", tk.time, tk.value, tk.tangent);
                            for (const auto &bt : c->data->tracks)
                                if (lower(bt.agent) == kv.first)
                                    for (const auto &tk : bt.contribution) plat_log(PLAT_LOG_INFO, "  blocking contribution key %.3f -> %.4f (tangent %d)", tk.time, tk.value, tk.tangent);
                            if (cl) plat_log(PLAT_LOG_INFO, "  clip length %.3f", cl->length);
                            plat_log(PLAT_LOG_INFO, "node anim %s on '%s' in %s: clip %s, node track %d, %zu blocks", r.anm.c_str(),
                                     kv.first.c_str(), c->chore.c_str(), cl ? "ok" : "missing", cl && cl->has_node, r.blocks.size());
                        }
                    }
                }
            }
        if (const ChoreAnims *ca = plan.anims)
            for (const auto &na : plan.node_agents) {
                if (!na.a) continue;   // not in this location (the finale's map on the deck: a spyglass for Winslow that act 3's ship
                                       // does not have; the log line below read its name and the game crashed)
                const std::string &agent_lower = *na.lower;
                std::vector<AnimLayer> layers;
                chore_layers(w.resources(), *ca, agent_lower, c->time, c->contribution > 0 ? c->contribution : 1.0f, 0, layers, c->looping || c->priority <= -1000000);
                // The place an animation has for the whole agent (absoluteNode), keyed or one for all its length, counts whenever the
                // animation does, under the agent's blocking (below) - unless its resource says that the agent stays where it is
                // (Res::stay). The port took the ones that hold one place only where a blocking had faded out, for attached agents
                // and in idles (each found on its own, against the real game: LeChuck in the opening, the pirate ship's rope, Winslow
                // at the wheel). Everywhere else the camera or the person was left behind: chapter 1's plank, clothes line, taking of
                // the ship, De Singe's lab (20 shots of cam_cutscene), chapter 2's hug at the stairs, Elaine under the statue, the
                // ways of the sword fight. The mark tells these from the borrowed ones: the finale's Winslow uses a gesture made at
                // the docks, 23 m away, De Singe on his balcony one from the lab, the fighters' exchanges are made at the origin.
                // TOMI_NODE_CONST_OLD=1: the rules of before
                static const bool old_rules = getenv("TOMI_NODE_CONST_OLD") != nullptr;
                bool free = !old_rules;
                if (old_rules) {
                    for (const std::string *f : faded) if (*f == agent_lower) free = true;
                    // (or one the chore attaches, not keeping its world place, and no blocking places. TOMI_NO_ATTACHED_NODE=1: off)
                    static const bool no_attached_node = getenv("TOMI_NO_ATTACHED_NODE") != nullptr;
                    if (!free && !no_attached_node) {
                        bool placed = false;
                        for (const auto &p : pending) if (p.a == na.a) placed = true;
                        if (!placed)
                            for (const auto &at : c->data->attachments)
                                if (!at.keep_world && lower(at.to) != "nothing" && lower(at.agent) == agent_lower) free = true;
                    }
                    // (or an idle chore (Controller::owner) with no blocking of its own for the agent. TOMI_NO_IDLE_NODE=1: off)
                    static const bool no_idle_node = getenv("TOMI_NO_IDLE_NODE") != nullptr;
                    if (!free && !no_idle_node && c->owner && c->anim_rank != -1 && c->data) {
                        bool blocked = false;
                        for (const auto &bt : c->data->tracks) if (lower(bt.agent) == agent_lower) blocked = true;
                        if (!blocked) free = true;
                    }
                }
                const AnimLayer *best = nullptr;
                for (const auto &l : layers)
                    if (l.clip && (old_rules || !l.stay) && (l.clip->has_node || (free && l.clip->has_node_const)) && l.weight >= 0.5f &&
                        (!best || l.priority >= best->priority)) best = &l;
                if (static const bool place_log = getenv("TOMI_PLACE_LOG") != nullptr; place_log && best && !best->clip->has_node && na.a) {   // debug
                    float cover = 0;
                    for (const auto &p : pending) if (p.a == na.a) cover = p.total;
                    const Vec3 d = best->clip->node_const.trans, o = na.a->local.trans;
                    const float dist = std::sqrt((d.x - o.x) * (d.x - o.x) + (d.y - o.y) * (d.y - o.y) + (d.z - o.z) * (d.z - o.z));
                    static std::set<std::string> told;
                    if (dist > 0.02f && cover < 0.999f && told.insert(na.a->name + c->chore).second)
                        plat_log(PLAT_LOG_INFO, "placed: %s by %s in %s: %.2f %.2f %.2f, from %.2f %.2f %.2f (%.2f m, weight %.2f, covered %.2f, rank %d)", na.a->name.c_str(),
                                 best->clip->name.c_str(), c->chore.c_str(), d.x, d.y, d.z, o.x, o.y, o.z, dist, best->weight, cover, c->anim_rank);
                }
                if (!best) continue;
                Agent *a = na.a;
                if (!a || a->navcam) continue;
                a->local = best->clip->has_node ? sample_track(best->clip->node, best->time) : best->clip->node_const;
                a->node_by = c;
                a->node_held = false;
                trace_pos(a, best->clip->has_node ? "node anim" : "node const", c->chore);
                static const char *node_weights = getenv("TOMI_NODE_WEIGHTS");   // debug
                if (node_weights && lower(a->name) == lower(node_weights)) {
                    static int cnt = 0;
                    if (cnt++ % 60 == 0 || getenv("TOMI_NODE_ALL"))
                        for (const auto &l : layers)
                            plat_log(PLAT_LOG_INFO, "node layer %s t %.2f w %.3f pri %d node %d const %d contrib %.2f %s", c->chore.c_str(), l.time, l.weight,
                                     l.priority, l.clip && l.clip->has_node, l.clip && l.clip->has_node_const, c->contribution, &l == best ? "BEST" : "");
                }
            }
        if (!node_over) apply_blocking();
        // "Runtime: Visible" (and a camera's "Field of View") keyed by the animations the agent plays (AnimClip::bools / floats): the sword
        // shows when sk20_guybrushholdsword_reveal's obj_swordEnchanted animation turns it on 0.33 s
        // in, and hides with the put-away; the port kept it hidden and it was seen to vanish at the
        // grog barrel. The highest-priority animation in play with such a track decides, at its time.
        // TOMI_NO_ANIM_VISIBLE=1: off.
        static const bool no_anim_vis = getenv("TOMI_NO_ANIM_VISIBLE") != nullptr;
        if (!no_anim_vis && plan.anims) {
            static const uint64_t kVis = crc64("Runtime: Visible");
            static const uint64_t kFovA = crc64("Field of View");   // (a camera's, keyed by its animation)
            static const uint64_t kScale = crc64("Render Axis Scale");
            if (!plan.vis_checked) {
                plan.vis_checked = true;
                std::function<bool(const ChoreAnims &, const std::string &, int)> has_vis =
                    [&](const ChoreAnims &ca, const std::string &agent, int depth) -> bool {
                    auto it = ca.by_agent.find(agent);
                    if (it == ca.by_agent.end() || depth > 4) return false;
                    for (size_t ri : it->second) {
                        const std::string &n = ca.res[ri].anm;
                        if (n.size() > 6 && n.compare(n.size() - 6, 6, ".chore") == 0) {
                            if (const ChoreAnims *sub = load_chore_anims(w.resources(), n);
                                sub && (has_vis(*sub, agent, depth + 1) || (plays_default(ca.res[ri], *sub) && has_vis(*sub, "default", depth + 1)))) return true;
                        } else if (const AnimClip *cl = load_clip(w.resources(), n)) {
                            for (const auto &b : cl->bools) if (b.name == kVis || (b.flags >> 24) == 0x17) return true;
                            for (const auto &f : cl->floats) if (f.name == kFovA) return true;
                            for (const auto &s : cl->vecs) if (s.name == kScale) return true;
                        }
                    }
                    return false;
                };
                for (const auto &kv : plan.anims->by_agent)
                    if (!kv.first.empty() && has_vis(*plan.anims, kv.first, 0)) plan.vis_agents.push_back({&kv.first, chore_agent(w, *c, kv.first)});
            }
            static std::vector<AnimLayer> vl;
            for (const auto &va : plan.vis_agents) {
                Agent *a = va.a;
                if (!a) continue;
                vl.clear();
                chore_layers(w.resources(), *plan.anims, *va.lower, c->time, 1.0f, 0, vl, c->looping || c->priority <= -1000000);
                const AnimLayer *top = nullptr;
                int val = -1;
                for (const auto &l : vl) {
                    if (!l.clip || l.weight <= 0.001f) continue;
                    const int v = l.clip->bool_at(kVis, l.time);
                    if (v < 0) continue;
                    if (!top || l.priority >= top->priority) { top = &l; val = v; }
                }
                if (val >= 0 && a->hidden != (val == 0)) set_agent_hidden(a, val == 0);
                // a texture's visibility (value kind 0x17, named by the texture: the seagull's open and
                // folded wings, sk37_seagull_wings / _wingsfolded.d3dtx, one shown at a time) - the
                // highest-priority animation keying it decides; the renderer leaves out the parts drawn
                // with a hidden one (Agent::hidden_textures)
                static const bool no_tex_vis = getenv("TOMI_NO_TEX_VISIBLE") != nullptr;   // (off: as before)
                if (!no_tex_vis) {
                    static std::vector<std::pair<uint64_t, std::pair<int, int>>> tv;   // texture -> (priority, value)
                    tv.clear();
                    for (const auto &l : vl) {
                        if (!l.clip || l.weight <= 0.001f) continue;
                        for (const auto &b : l.clip->bools) {
                            if ((b.flags >> 24) != 0x17) continue;
                            const int v = l.clip->bool_at(b.name, l.time);
                            if (v < 0) continue;
                            bool found = false;
                            for (auto &e : tv)
                                if (e.first == b.name) { found = true; if (l.priority >= e.second.first) e.second = {l.priority, v}; }
                            if (!found) tv.push_back({b.name, {l.priority, v}});
                        }
                    }
                    if (!tv.empty()) {
                        std::vector<uint64_t> hid;
                        for (const auto &e : tv) if (e.second.second == 0) hid.push_back(e.first);
                        std::sort(hid.begin(), hid.end());
                        if (hid != a->hidden_textures) a->hidden_textures = std::move(hid);
                    }
                }
                if (a->camera) {   // the camera's field of view from its animation (highest priority first)
                    const AnimLayer *ftop = nullptr;
                    float fov = 0;
                    for (const auto &l : vl) {
                        float v;
                        if (!l.clip || l.weight <= 0.001f || !l.clip->float_at(kFovA, l.time, v)) continue;
                        if (!ftop || l.priority >= ftop->priority) { ftop = &l; fov = v; }
                    }
                    if (ftop) a->camera->fov = fov;
                }
                // its size: what Guybrush takes out of his coat grows from nothing (the shovel, the bottle breaker, the
                // sword, the weather vane) and shrinks away again, the bomb swells before it blows, the machine's tool
                // is small in the hand (40 animations); the port showed them at full size all along. The size stays
                // when the animation is over, until the thing is hidden (World::advance). TOMI_NO_ANIM_SCALE=1: as before.
                static const bool no_scale = getenv("TOMI_NO_ANIM_SCALE") != nullptr;
                if (!no_scale) {
                    const AnimLayer *stop = nullptr;
                    Vec3 size{1, 1, 1};
                    for (const auto &l : vl) {
                        Vec3 v;
                        if (!l.clip || l.weight <= 0.001f || !l.clip->vec_at(kScale, l.time, v)) continue;
                        if (!stop || l.priority >= stop->priority) { stop = &l; size = v; }
                    }
                    if (stop && a->props) {
                        if (!a->sized) {
                            a->sized = true;
                            a->own_size = Vec3{1, 1, 1};
                            if (const PropertySet::Key *cur = a->props->find(kScale, w.props()); cur && cur->value.items.size() >= 3)
                                a->own_size = Vec3{(float)cur->value.items[0].f, (float)cur->value.items[1].f, (float)cur->value.items[2].f};
                        }
                        a->sized_at = w.updates;
                        set_size(w, a, size);
                    }
                }
            }
        }
        // a controller fading out to stop (a style idle being replaced) no longer keys properties:
        // the old mood's "Phoneme Table" would fight the new one's
        if (!(c->fade.on && c->fade.stop)) { ProfileScope p("chore props"); apply_chore_props(w, *c); }
    }
}

// Agents' idle chores ("Walk Animation - Idle" naming a chore): the walk animator plays each as a
// looping chore under every other one, on the agent's own idle clock, restarted at 0 when the idle
// changes (Agent::idle_chore / idle_time). Its keyed properties apply (the opening switches
// light_lightningShips' idle to fx_lightningstorm.chore at 40.44 s: the storm flashes the lightning
// lights) and so do its blocking and node animations - LeChuckDemon's idle after the opening,
// adv_demo_lechuckvoodoomonkeysfaceguybrush, places him, obj_shipPirateA_blocking and the nav
// cameras; MonkeyC's adv_demo_monkeysinhold walks MonkeyA - C about the deck.
// TOMI_IDLE_GAME_CLOCK=1: the old shared clock (World::idle_clock); TOMI_IDLE_PROPS_ONLY=1: keys only.
// The walk animator plays up to three idles of an agent at once: "Walk Animation - Idle" (apply_idles below), over it
// "Walk Animation - Idle Face" and over that "Walk Animation - Eyes" (module_walk_animator.prop has the three). The port
// knew the first alone. What was missing: act 3's Guybrush altogether - on his ship his first idle only names the second
// (_setguybrushfaceidle.chore keys "Idle Face" to sk20_idle_guybrush_crazyhand2.chore, in which he wrestles with his own
// hand), so he stood there with his arms straight out, the T-pose, whenever no scene moved him; his poxed hand's twitching
// from the beach on (sk20_idle_guybrushpoxhandawakelong.chore); LeChuck's glowing beard (sk14_lechuckdemon_beard.chore
// pulses its texture and two lights - the real game's light_leChuckBeard runs through that chore's very colours, oracle
// lightval.txt); Jacques's clouded eyes, the stone machine's shut ones, the ocean's drifting waves, the underwear on the
// clothesline. An idle starts at a random point and speed, as the first does.
// How they rank is the port's reading of the data: the second beside the first and a walk chore, by their resources'
// priorities (its body has 0 where the walks' have 1), the third over the walk, under every chore. TOMI_NO_SIDE_IDLES=1:
// as before.
static void side_idles(World &w, Agent *a) {
    static const bool off = getenv("TOMI_NO_SIDE_IDLES") != nullptr;
    if (off) return;
    static const std::string none;
    for (int i = 0; i < 2; i++) {
        Agent::SideIdle &s = a->side[i];
        const std::string *file = &none;
        // (an AnimOrChore: mhAnim, mhChore - by place, for every agent every frame)
        if (const PropertySet::Key *k = a->side_key[i]; k && k->value.items.size() == 2) file = &k->value.items[k->value.items[1].s.empty() ? 0 : 1].s;
        if (file->empty() && s.file.empty()) continue;
        Controller *c = s.controller ? w.find_controller(s.controller) : nullptr;
        if (*file != s.file) {
            if (c) c->playing = false;
            s.file = *file;
            s.controller = 0;
            c = file->empty() ? nullptr : w.play_idle(*file, a);
            if (!c) continue;
            s.controller = c->id;
            c->priority = i == 0 ? -1000000 : -999999;   // (its keyed properties: under every chore's)
            c->anim_rank = i == 0 ? -3 : -5;
            if (i == 0) c->contribution = 1 - a->walk_over_face;
            static const uint64_t kRange = crc64("Idle Scale Range");
            if (const PropertySet::Key *rk = a->props ? a->props->find(kRange, w.props()) : nullptr)
                if (const MetaValue *mn = rk->value.member("min"), *mx = rk->value.member("max"); mn && mx && mn->f != mx->f) {
                    static unsigned int dice = 1;   // (its own: the first idles' draws stay as they were)
                    auto draw = [&] { dice = dice * 214013u + 2531011u; return ((dice >> 16) & 0x7fff) / 32767.0f; };
                    c->speed = (float)mn->f + (float)(mx->f - mn->f) * draw();
                    c->time = c->length * draw();
                }
            if (static const bool il = getenv("TOMI_IDLE_LOG") != nullptr; il)   // debug
                plat_log(PLAT_LOG_INFO, "idle %s: %s %s at %.2f of %.2f s, speed %.3f", a->name.c_str(), i == 0 ? "second" : "third", file->c_str(),
                         c->time, c->length, c->speed);
        }
        if (c && c->paused != a->hidden) {   // (as the first idle: stopped while hidden, then from its start)
            c->paused = a->hidden;
            if (!a->hidden) c->time = 0;
        }
    }
}

void apply_idles(World &w, float dt) {
    static const bool off = getenv("TOMI_NO_IDLE_PROPS") != nullptr;
    static const bool game_clock = getenv("TOMI_IDLE_GAME_CLOCK") != nullptr;
    static const bool props_only = getenv("TOMI_IDLE_PROPS_ONLY") != nullptr;
    static const bool no_hide_stop = getenv("TOMI_IDLE_NO_HIDE_STOP") != nullptr;   // (hidden agents' idles run on)
    static const uint64_t kIdle = crc64("Walk Animation - Idle"), kFace = crc64("Walk Animation - Idle Face"),
                          kEyes = crc64("Walk Animation - Eyes");
    // (every agent, every frame: the chore name and data are cached on the agent and looked up
    // again only when the key's name changes; map entries are made only for agents with an idle -
    // the opening's 347 agents were each given one and had it erased again every frame)
    static std::vector<const Agent *> seen;
    seen.clear();
    static const std::string none;
    for (const auto &sp : w.scenes())
        for (const auto &ap : sp->agents) {
            Agent *a = ap.get();
            const std::string *chore_p = &none;
            const ChoreData *d = nullptr;
            const PropertySet::Key *k = nullptr;
            if (a->props) {
                if (!a->idle_mark.same(a->props, w.props())) {
                    a->idle_key = a->props->find(kIdle, w.props());
                    a->side_key[0] = a->props->find(kFace, w.props());
                    a->side_key[1] = a->props->find(kEyes, w.props());
                }
                k = a->idle_key;
                // (before the first idle keys anything below: a walk that names no second idle has the last word on the frame before)
                if (a->side_key[0] || a->side_key[1] || a->side[0].controller || a->side[1].controller) side_idles(w, a);
            }
            if (k)
                    if (const MetaValue *mc = k->value.items.size() == 2 ? &k->value.items[1] : k->value.member("mhChore"); mc && !mc->s.empty()) {   // (mhAnim, mhChore)
                        if (mc->s != a->idle_src) {
                            a->idle_src = mc->s;
                            a->idle_src_lower = lower(mc->s);
                            a->idle_src_data = w.chore_data(mc->s);
                        }
                        chore_p = &a->idle_src_lower;
                        d = a->idle_src_data;
                    }
            const std::string &chore = *chore_p;
            // (the map is looked in only for agents that ever had an idle controller)
            auto found = a->idle_slot ? w.idle_controllers.find(a) : w.idle_controllers.end();
            std::unique_ptr<Controller> *sp_slot = found != w.idle_controllers.end() ? &found->second : nullptr;
            Controller *slot = sp_slot ? sp_slot->get() : nullptr;
            if (slot && slot->chore == chore) a->idle_time = slot->time;   // (a script may have set it: ControllerSetTime)
            if (chore != a->idle_chore || (slot && slot->data != d)) {
                // a new idle: the old one's attachments end, the new one starts at 0
                if (slot && slot->activated) chore_activation(w, *slot, false);
                if (slot) {
                    if (!a->hidden) w.ended_idles.push_back({a->name, slot->chore, a->made, slot->time});
                    slot->playing = false; w.retired_idles.push_back(std::move(*sp_slot)); slot = nullptr;
                }
                if (static const bool cl = getenv("TOMI_IDLE_CHANGES") != nullptr; cl)   // debug
                    plat_log(PLAT_LOG_INFO, "idle of %s: %s -> %s", a->name.c_str(), a->idle_chore.c_str(), chore.c_str());
                a->idle_chore = chore;
                a->idle_time = 0;
                // WalkAnimator::SetIdleAnimation 0x27333c: the new idle's controller plays at a random
                // speed within the agent's "Idle Scale Range" (min = max: 1) - the real game's grate idle
                // ran at 0.90 of the clock (range 0.85-1.15 for the monkeys, Guybrush, Elaine; LeChuck 1,
                // oracle idlescale.txt). Hidden and shown again it keeps its speed (the same controller).
                // TOMI_IDLE_SPEED_ONE=1: always 1.
                a->idle_speed = 1;
                static const bool speed_one = getenv("TOMI_IDLE_SPEED_ONE") != nullptr;
                static const uint64_t kRange = crc64("Idle Scale Range");
                if (!speed_one && a->props)
                    if (const PropertySet::Key *rk = a->props->find(kRange, w.props()))
                        if (const MetaValue *mn = rk->value.member("min"), *mx = rk->value.member("max"); mn && mx && mn->f != mx->f)
                        {
                            // (its own generator - the C runtime's formula, seed 1 - not std::rand: the
                            // scripts reseed that from the clock, so runs differed and frame A/B tests broke)
                            static unsigned int idle_rand = 1;
                            idle_rand = idle_rand * 214013u + 2531011u;
                            const double r = ((idle_rand >> 16) & 0x7fff) / 32767.0;
                            a->idle_speed = (float)(mn->f + (mx->f - mn->f) * r);
                            // ... and starts at a random point of it (SetIdleAnimation's second rand():
                            // SetTime(length x rand / RAND_MAX)): the real lightning storm (light_
                            // lightningShips' idle from ~40.4 s, 65.5 s long) stood at 23.0 s at 45 s of
                            // the opening, the grate idle at 29.4 s at 20 s (oracle lightningidle.txt,
                            // monkeyshown.txt). TOMI_IDLE_START_ZERO=1: from 0, as before.
                            static const bool start_zero = getenv("TOMI_IDLE_START_ZERO") != nullptr;
                            idle_rand = idle_rand * 214013u + 2531011u;
                            const double r2 = ((idle_rand >> 16) & 0x7fff) / 32767.0;
                            if (!start_zero && d && d->length > 0) a->idle_time = (float)(d->length * r2);
                        }
                // "Idle Force Start" (-1: where the above put it): the second it starts at. Winslow's idle goes on from the end of
                // his scene instead of anywhere (env_shipguybrushdeck_cs_winslowvolunteers_e1_20.chore: 0), and the burning
                // monkeys' three fires start 0.1 s apart and together (climbanchorchain: 0, 0.1, 0.2). TOMI_NO_FORCE_START=1: as before
                static const bool no_force = getenv("TOMI_NO_FORCE_START") != nullptr;
                static const uint64_t kForce = crc64("Idle Force Start");
                if (!no_force && a->props && d && d->length > 0)
                    if (const PropertySet::Key *fk = a->props->find(kForce, w.props()); fk && fk->value.f >= 0) a->idle_time = std::fmin((float)fk->value.f, d->length);
            } else if (a->hidden && !no_hide_stop) {
                // WalkAnimator::SetHidden 0x27152c: hiding stops the idle's controller, showing plays
                // it again from the start (the opening shows the voodoo glow balls one by one, so
                // each pulses in its own phase)
                a->idle_stopped = true;
                a->idle_time = 0;
            } else if (a->idle_stopped) {
                a->idle_stopped = false;
                a->idle_time = 0;
            } else {
                a->idle_time += dt * a->idle_speed;
            }
            if (static const char *il = getenv("TOMI_IDLE_LOG"); il && lower(a->name) == lower(il))   // debug
                plat_log(PLAT_LOG_INFO, "idle %s: %s t=%.3f speed %.3f%s%s (game clock %.3f)", a->name.c_str(), chore.c_str(), a->idle_time,
                         a->idle_speed, a->hidden ? " hidden" : "", d ? "" : " (no data)", w.idle_clock);
            if (!d || d->length <= 0) continue;
            seen.push_back(a);
            if (a->hidden && !no_hide_stop) continue;   // (stopped: nothing applied)
            if (a->idle_time >= d->length) a->idle_time = std::fmod(a->idle_time, d->length);
            if (off) continue;
            if (!slot) {
                if (!sp_slot) sp_slot = &w.idle_controllers[a];
                a->idle_slot = true;
                *sp_slot = std::make_unique<Controller>();
                slot = sp_slot->get();
                static int ids = 0;
                slot->id = --ids;   // (its own: the sound system's channels go by it)
                slot->data = d;
                slot->chore = chore;
                slot->length = d->length;
                slot->priority = -1000000;
                slot->looping = true;
                slot->playing = true;
                slot->owner = a;
            }
            Controller &c = *slot;
            c.time = game_clock ? std::fmod(w.idle_clock, d->length) : a->idle_time;
            if (props_only) { apply_chore_props(w, c); continue; }
            if (!c.activated) chore_activation(w, c, true);   // its attachments (the voodoo glow balls on the swirl)
            { ProfileScope pa("idle apply"); apply_chore(w, c); }
        }
    // agents gone (or without an idle): their idle controllers end
    std::sort(seen.begin(), seen.end());
    for (auto it = w.idle_controllers.begin(); it != w.idle_controllers.end();) {
        if (std::binary_search(seen.begin(), seen.end(), it->first)) { ++it; continue; }
        if (it->second && it->second->activated) chore_activation(w, *it->second, false);
        if (it->second) {
            if (!it->first->hidden) w.ended_idles.push_back({it->first->name, it->second->chore, it->first->made, it->second->time});
            it->second->playing = false; w.retired_idles.push_back(std::move(it->second));
        }
        it = w.idle_controllers.erase(it);
    }
}

// uv' = m x uv + o: scaled about the scale origin, sheared about the shear origin, rotated (degrees)
// about the rotate origin, then translated (T3EffectTexturesInterface::SetTextureMatrix 0x3faba8,
// the composition order as far as the iPad build shows)
void TexXform::matrix(float m[4], float o[2]) const {
    if (static const bool tl = getenv("TOMI_TEX_LOG") != nullptr; tl) {   // debug: the keyed values
        static int n = 0;
        if (n++ < 40)
            plat_log(PLAT_LOG_INFO, "texxform xlate %.3f %.3f scale %.3f %.3f (origin %.3f %.3f) shear %.3f %.3f (origin %.3f %.3f) rotate %.3f (origin %.3f %.3f) alpha %.3f",
                     xlate[0], xlate[1], scale[0], scale[1], scale_origin[0], scale_origin[1], shear[0], shear[1], shear_origin[0], shear_origin[1],
                     rotate, rotate_origin[0], rotate_origin[1], alpha);
    }
    // scale about its origin: u' = s (u - so) + so
    float a = scale[0], d = scale[1], b = 0, c = 0;               // [a c; b d]
    float tx = scale_origin[0] - scale[0] * scale_origin[0], ty = scale_origin[1] - scale[1] * scale_origin[1];
    // shear about its origin: u' = u + sh_u (v - sov), v' = v + sh_v (u - sou)
    {
        float na = a + shear[0] * b, nc = c + shear[0] * d, nb = b + shear[1] * a, nd = d + shear[1] * c;
        float ntx = tx + shear[0] * (ty - shear_origin[1]), nty = ty + shear[1] * (tx - shear_origin[0]);
        a = na; b = nb; c = nc; d = nd; tx = ntx; ty = nty;
    }
    // rotate about its origin
    {
        float r = rotate * 0.017453292f, cs = std::cos(r), sn = std::sin(r);
        float ox = rotate_origin[0], oy = rotate_origin[1];
        float na = cs * a - sn * b, nb = sn * a + cs * b, nc = cs * c - sn * d, nd = sn * c + cs * d;
        float px = tx - ox, py = ty - oy;
        float ntx = cs * px - sn * py + ox, nty = sn * px + cs * py + oy;
        a = na; b = nb; c = nc; d = nd; tx = ntx; ty = nty;
    }
    m[0] = a; m[1] = b; m[2] = c; m[3] = d;
    o[0] = tx + xlate[0];
    o[1] = ty + xlate[1];
}

// ---- navigation cameras ---------------------------------------------------------------------

namespace {

// the rotation whose +z is `fwd`, its +y as near world up as it can be (Node::LookAt)
Quat look_rotation(Vec3 fwd) {
    float l = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
    if (l < 1e-6f) return {0, 0, 0, 1};
    Vec3 z = fwd * (1 / l);
    Vec3 up{0, 1, 0};
    Vec3 x{up.y * z.z - up.z * z.y, up.z * z.x - up.x * z.z, up.x * z.y - up.y * z.x};   // up x z
    float xl = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
    if (xl < 1e-6f) x = {1, 0, 0}; else x = x * (1 / xl);
    Vec3 y{z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x};          // z x x
    // the matrix with columns x, y, z as a quaternion
    float m00 = x.x, m11 = y.y, m22 = z.z, tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0) {
        float s = std::sqrt(tr + 1) * 2;
        q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, s / 4};
    } else if (m00 > m11 && m00 > m22) {
        float s = std::sqrt(1 + m00 - m11 - m22) * 2;
        q = {s / 4, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
    } else if (m11 > m22) {
        float s = std::sqrt(1 + m11 - m00 - m22) * 2;
        q = {(y.x + x.y) / s, s / 4, (z.y + y.z) / s, (z.x - x.z) / s};
    } else {
        float s = std::sqrt(1 + m22 - m00 - m11) * 2;
        q = {(z.x + x.z) / s, (z.y + y.z) / s, s / 4, (x.y - y.x) / s};
    }
    return normalized(q);
}

const TransformKeys *nav_track(World &w, Agent *cam, float *length) {
    NavCam &n = *cam->navcam;
    if (n.track_chore != n.chore || !n.track_data) {   // (once per chore name)
        n.track_chore = n.chore;
        n.track = nullptr;
        n.track_data = n.chore.empty() ? nullptr : w.chore_data(n.chore);
        if (const ChoreData *cd = n.track_data) {
            n.track_length = cd->length;
            const std::string me = lower(cam->name);
            for (const auto &t : cd->tracks)
                if (lower(t.agent) == me) { n.track = &t.keys; break; }
            if (!n.track && !cd->tracks.empty()) n.track = &cd->tracks.front().keys;
        }
    }
    if (!n.track_data) return nullptr;
    *length = n.track_length;
    return static_cast<const TransformKeys *>(n.track);
}

}  // namespace

// NavCam::GetTrackTime 0x411594: the chore time at which the target is nearest the camera's view
// axis (sqrt(x^2 + y^2) in the camera frame; behind the camera: a 1e6 penalty), preferring times at
// which the camera sees it; searched in steps of 0.1 over [0, length], then 10x finer around the
// best time while the step is above 1e-4.
float nav_track_time(const Camera &cam, const TransformKeys &keys, float length, const Vec3 &target,
                     int vp_w, int vp_h) {
    float lo = 0, hi = length, step = 0.1f, best_any = 0;
    // the camera placed along the track sees the target at p (its frame): the frustum test on that
    // point directly, its tangents once (it was box_visible on a stand-in camera per step: eight
    // copies of the one point, the tangents again each time)
    float th, tv;
    frustum_tangents(cam, vp_w, vp_h, th, tv);
    while (true) {
        float best_in = -1, d_in = 9999999.0f, d_any = 9999999.0f;
        for (float t = lo; t < hi || (t == lo && hi == lo); t += step) {
            Transform x = sample(keys, t);
            Vec3 p = to_local(x, target);
            float pen = p.z > 0 ? 0 : -1000000.0f;
            float d = std::sqrt(p.x * p.x + p.y * p.y + pen * pen);
            if (d < d_any) { d_any = d; best_any = t; }
            // Camera::PointInFrustrum with the camera placed at x
            if (point_in_frustum(cam, p, th, tv) && d < d_in) { d_in = d; best_in = t; }
            if (hi == lo) break;
        }
        float centre = best_in >= 0 ? best_in : best_any;
        if (step <= 1e-4f) return centre;
        lo = centre - step;
        hi = centre + step;
        if (lo < 0) lo = 0;
        if (hi > length) hi = length;
        step *= 0.1f;
        best_any = centre;
    }
}

// NavCam::PeriodicCall 0x412bd4 (every nav cam, NavCam::UpdateNavCams 0x413068): a nav cam
// updates while its agent is its scene's view camera, or always with "NavCam - Always Active";
// otherwise its controller stops and, with "NavCam - Reset On Activate", it starts afresh when it
// updates again. The ship's cameras need the second case: the view camera is
// cam_nav_<place>_WobbleAnim (module_camera.prop), attached through obj_dummy_<camera> to the
// always-active nav cam cam_nav_<place>_WobblePosition that follows Guybrush along its chore.
// NavCam::Update 0x41189c, simplified: mode 1 stops; 2, 3, 7, 8 hold the camera at its animation
// time; 4, 5 and 6 follow the target's track time (6 at once; 4 / 5 the original moves only when the
// target nears the screen edges ("Trigger Horizontal / Vertical Percentage") - here it eases towards
// the track time with the dampen factor: approximate).
void update_navcams(World &w, const std::vector<std::unique_ptr<Scene>> &scenes, float dt) {
    static const bool dampen_zero_holds = getenv("TOMI_NAVCAM_DAMPEN0_HOLDS") != nullptr;
    for (auto &s : scenes) {
        Camera *view = s->view_camera();
        if (!view) continue;                   // PeriodicCall does nothing without a view camera
        for (auto &ap : s->agents) {
            Agent *a = ap.get();
            if (!a->navcam) continue;
            NavCam &n = *a->navcam;
            if (view->agent != a && !n.always_active) {
                if (n.reset_on_activate) n.started = false;
                continue;
            }
            // the frustum the track time prefers: the scene's view camera (NavCam::GetTrackTime 0x411594:
            // Agent::GetViewCamera), e.g. the deck's cam_nav_wobbleAnimation (30 degrees);
            // TOMI_NAVCAM_OWN_FRUSTUM=1: the nav cam's own camera, as before
            static const bool own_frustum = getenv("TOMI_NAVCAM_OWN_FRUSTUM") != nullptr;
            Camera *cam = own_frustum && a->camera ? a->camera.get() : view;
            float length = 0;
            const TransformKeys *keys = nav_track(w, a, &length);
            // the target's point (NavCam::Update 0x41189c): the target's look-at node (WalkAnimator::
            // SetLookAtNodePosition 0x27171c: "Look-at Target Node Position", Guybrush's LookHere (0,
            // 1.5, 0), on the agent's node), the target offset in that node's frame
            auto target_point = [&](Agent *t) {
                static const bool world_off = getenv("TOMI_NAVCAM_WORLD_OFFSET") != nullptr;   // (the offset added unturned)
                static const bool no_node = getenv("TOMI_NAVCAM_NO_NODE") != nullptr;          // (the feet)
                Transform tw = world_transform(t);
                if (!n.target_node.empty() && !no_node && t->props) {
                    static const uint64_t k_name = crc64("Look-at Target Node Name"), k_pos = crc64("Look-at Target Node Position");
                    const PropertySet::Key *nm = t->props->find(k_name, w.props());
                    const PropertySet::Key *np = t->props->find(k_pos, w.props());
                    if (nm && np && lower(nm->value.s) == lower(n.target_node) && np->value.items.size() >= 3)
                        tw.trans = tw.trans + rotate(tw.rot, Vec3{(float)np->value.items[0].f, (float)np->value.items[1].f,
                                                                  (float)np->value.items[2].f});
                }
                return world_off ? tw.trans + n.offset : tw.trans + rotate(tw.rot, n.offset);
            };
            // modes without an animation (NavCam::Update's second and third switches): 2 eLookAt - the
            // camera stays (at its "Home Position" if one is set) and turns to the target's point; 8
            // eDynamicConversationCamera - it stands "Dynamic Conversation Distance" from the target's
            // point towards the "Dynamic Conversation Reference Agent" and looks at the point. Both
            // ease there by the dampen (AnimBlendAccumulate / AnimBlend<Quaternion>). The dock's
            // cam_nav_dockFollow (mode 8, cam_nav_dock, 5 m) the scripts make the view after the talk
            // with Winslow: the port left it where it stood, Guybrush walking off screen (seen on the
            // Vita); the real camera (oracle dockfollow.txt) sits 5 m from his LookHere towards
            // cam_nav_dock, within ~5 cm of this rule. TOMI_NAVCAM_NO_PROCEDURAL=1: as before.
            static const bool no_procedural = getenv("TOMI_NAVCAM_NO_PROCEDURAL") != nullptr;
            if (!keys && (n.mode == 2 || n.mode == 8) && !no_procedural) {
                Agent *t = w.find_agent(n.target);
                if (!t) continue;
                const Vec3 tp = target_point(t);
                const Transform cur = world_transform(a);
                Vec3 pos = cur.trans;
                if (n.mode == 2 && (n.home.x != 0 || n.home.y != 0 || n.home.z != 0)) pos = n.home;
                if (n.mode == 8)
                    if (Agent *ref = n.dyn_ref.empty() ? nullptr : w.find_agent(n.dyn_ref)) {
                        Vec3 d = world_transform(ref).trans - tp;
                        float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                        if (l > 1e-5f) pos = tp + d * (n.dyn_distance / l);
                    }
                const Quat rot = look_rotation(tp - pos);
                Transform want{rot, pos};
                if (n.started) {   // eased by the dampen, at once when (re)started (a dampen of 0: at once)
                    float k = n.dampen > 0 && !dampen_zero_holds ? dt * n.dampen : 1;
                    if (k > 1) k = 1;
                    Quat q = rot;
                    if (q.x * cur.rot.x + q.y * cur.rot.y + q.z * cur.rot.z + q.w * cur.rot.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                    want.trans = cur.trans + (pos - cur.trans) * k;
                    want.rot = normalized({cur.rot.x + (q.x - cur.rot.x) * k, cur.rot.y + (q.y - cur.rot.y) * k,
                                           cur.rot.z + (q.z - cur.rot.z) * k, cur.rot.w + (q.w - cur.rot.w) * k});
                }
                n.started = true;
                // into the camera's parent frame
                a->local = a->parent ? Transform{normalized(conj(world_transform(a->parent).rot) * want.rot),
                                                 to_local(world_transform(a->parent), want.trans)}
                                     : want;
                a->node_held = false;
                if (static const char *nl = getenv("TOMI_NAVCAM_LOG"); nl && lower(a->name).find(lower(nl)) != std::string::npos) {   // debug
                    static int cnt = 0;
                    if (cnt++ % 60 == 0)
                        plat_log(PLAT_LOG_INFO, "navcam %s mode %d (no animation) at (%.3f %.3f %.3f) looking at (%.3f %.3f %.3f)", a->name.c_str(),
                                 n.mode, want.trans.x, want.trans.y, want.trans.z, tp.x, tp.y, tp.z);
                }
                continue;
            }
            if (static const char *nl = getenv("TOMI_NAVCAM_LOG"); nl && !keys && lower(a->name).find(lower(nl)) != std::string::npos) {   // debug
                static int cnt = 0;
                if (cnt++ % 60 == 0) plat_log(PLAT_LOG_INFO, "navcam %s mode %d: no animation, target %s", a->name.c_str(), n.mode, n.target.c_str());
            }
            if (!keys || n.mode == 1) continue;
            if (n.mode >= 4 && n.mode <= 6) {
                Agent *t = w.find_agent(n.target);
                if (t) {
                    // NavCam::Update 0x41189c: the target node's transform applied to the target offset
                    // (the offset turns with the agent); TOMI_NAVCAM_WORLD_OFFSET=1: added unturned
                    static const bool world_off = getenv("TOMI_NAVCAM_WORLD_OFFSET") != nullptr;
                    Transform tw = world_transform(t);
                    // "NavCam - Target Agent Node" (Agent::GetChildNode): the agent's look-at node, which
                    // WalkAnimator::SetLookAtNodePosition 0x27171c adds to its skeleton at "Look-at
                    // Target Node Position" (Guybrush's LookHere: (0, 1.5, 0)), attached to the agent's
                    // node; the target offset is then in that node's frame. TOMI_NAVCAM_NO_NODE=1: the feet
                    static const bool no_node = getenv("TOMI_NAVCAM_NO_NODE") != nullptr;
                    if (!n.target_node.empty() && !no_node && t->props) {
                        static const uint64_t k_name = crc64("Look-at Target Node Name"), k_pos = crc64("Look-at Target Node Position");
                        const PropertySet::Key *nm = t->props->find(k_name, w.props());
                        const PropertySet::Key *np = t->props->find(k_pos, w.props());
                        if (nm && np && lower(nm->value.s) == lower(n.target_node) && np->value.items.size() >= 3)
                            tw.trans = tw.trans + rotate(tw.rot, Vec3{(float)np->value.items[0].f, (float)np->value.items[1].f,
                                                                      (float)np->value.items[2].f});
                    }
                    Vec3 target = world_off ? tw.trans + n.offset : tw.trans + rotate(tw.rot, n.offset);
                    float tt = nav_track_time(*cam, *keys, length, target, w.viewport_w, w.viewport_h);
                    if (static const char *nl = getenv("TOMI_NAVCAM_TT"); nl && lower(a->name) == lower(nl)) {   // debug: the track time's inputs
                        static int cnt = 0;
                        if (cnt++ % 30 == 0) {
                            std::string sm;
                            for (float u = 0; u <= length + 1e-3f; u += length / 5) {
                                Vec3 p = to_local(sample(*keys, u), target);
                                char b2[96]; snprintf(b2, sizeof b2, " t%.1f:(%.2f %.2f %.2f)", u, p.x, p.y, p.z); sm += b2;
                            }
                            plat_log(PLAT_LOG_INFO, "navcam tt %s: view %s target (%.2f %.2f %.2f) -> %.3f;%s", a->name.c_str(), cam->agent ? cam->agent->name.c_str() : "?",
                                     target.x, target.y, target.z, tt, sm.c_str());
                        }
                    }
                    if (n.mode == 6 || !n.started) n.time = tt;
                    else {
                        // a dampen of 0 is no easing (NavCam::Update: the blend factor dt x dampen <= 0
                        // turns the blend off): cam_nav_dock (dampen 0), the reference of the dock's
                        // follow camera, moves at once in the real game (oracle dockfollow.txt); the
                        // port kept it frozen. TOMI_NAVCAM_DAMPEN0_HOLDS=1: frozen, as before.
                        float k = n.dampen > 0 && !dampen_zero_holds ? dt * n.dampen : (dampen_zero_holds ? 0 : 1);
                        if (k > 1) k = 1;
                        n.time += (tt - n.time) * k;
                    }
                    n.started = true;
                }
            }
            if (n.time < 0) n.time = 0;
            if (n.time > length) n.time = length;
            a->local = sample(*keys, n.time); a->node_held = false;
            static const char *navcam_log = getenv("TOMI_NAVCAM_LOG");
            if (const char *dbg = navcam_log; dbg && lower(a->name).find(lower(dbg)) != std::string::npos) {   // debug
                static int cnt = 0;
                if (cnt++ % 60 == 0)
                    plat_log(PLAT_LOG_INFO, "navcam %s mode %d chore %s time %.3f / %.3f at (%.3f %.3f %.3f) target %s", a->name.c_str(), n.mode,
                             n.chore.c_str(), n.time, length, a->local.trans.x, a->local.trans.y, a->local.trans.z, n.target.c_str());
            }
        }
    }
}

// setup (Agent::SetupNewAgents): agents under module_nav_cam.prop get a NavCam
void World::setup_navcam(Agent *a) {
    if (!a->props->has_parent("module_nav_cam.prop", props_)) return;
    a->navcam = std::make_unique<NavCam>();
    NavCam &n = *a->navcam;
    auto key = [&](const char *k) { return a->props->find(crc64(k), props_); };
    if (auto *k = key("NavCam - Mode")) if (const MetaValue *m = k->value.member("mVal")) n.mode = (int)m->i;
    if (auto *k = key("NavCam - Target Agent")) n.target = k->value.s;
    if (auto *k = key("NavCam - Target Agent Node")) n.target_node = k->value.s;
    if (auto *k = key("NavCam - Target Offset"))
        if (k->value.items.size() >= 3) n.offset = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
    if (auto *k = key("NavCam - Dampen")) n.dampen = (float)k->value.f;
    if (auto *k = key("NavCam - Always Active")) n.always_active = k->value.i != 0;
    if (auto *k = key("NavCam - Reset On Activate")) n.reset_on_activate = k->value.i != 0;
    if (auto *k = key("NavCam - Animation Time")) n.time = (float)k->value.f;
    if (auto *k = key("NavCam - Animation"))
        if (const MetaValue *c = k->value.member("mhChore")) n.chore = c->s;
    if (auto *k = key("NavCam - Dynamic Conversation Reference Agent")) n.dyn_ref = k->value.s;
    if (auto *k = key("NavCam - Dynamic Conversation Distance")) n.dyn_distance = (float)k->value.f;
    if (auto *k = key("NavCam - Home Position"))
        if (k->value.items.size() >= 3) n.home = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
}

}  // namespace tt
