#include "scene/footsteps.h"

#include <unordered_map>
#include <cmath>
#include <cstdlib>
#include <set>

#include "anim/pose.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/agent_pick.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "sound/sound_system.h"

namespace tt {

void apply_chore_props(World &w, const Controller &c);   // chore_play.cpp

FootstepSystem &footstep_system(ScriptManager &sm) {
    static std::map<ScriptManager *, FootstepSystem> systems;
    return systems[&sm];
}

namespace {

struct Props {
    const PropertySet *ps;
    PropCache &cache;
    const MetaValue *get(const char *name) const {
        const PropertySet::Key *k = ps->find(crc64(name), cache);
        return k ? &k->value : nullptr;
    }
    float f(const char *name, float d) const {
        const MetaValue *v = get(name);
        return v && v->kind == MetaValue::Float ? (float)v->f : d;
    }
    bool b(const char *name, bool d) const {
        const MetaValue *v = get(name);
        return v && (v->kind == MetaValue::Bool || v->kind == MetaValue::Int) ? v->i != 0 : d;
    }
    std::string handle(const char *name) const {
        const MetaValue *v = get(name);
        return v ? lower(v->s) : std::string();
    }
    std::vector<std::string> list(const char *name) const {
        std::vector<std::string> out;
        if (const MetaValue *v = get(name))
            for (const MetaValue &x : v->items) if (!x.s.empty()) out.push_back(x.s);
        return out;
    }
};

// "Walk Animation - Forward" (AnimOrChore): the animation, or a chore's first animation that has
// a "relativeNode" value (as World::agent_walk_speed follows it)
static std::map<std::string, const AnimClip *> g_forward_chores;   // (chore -> its stride clip)
void forward_flush(const std::set<const void *> *gone) {
    if (!gone) { g_forward_chores.clear(); return; }
    for (auto it = g_forward_chores.begin(); it != g_forward_chores.end();) it = gone->count(it->second) ? g_forward_chores.erase(it) : std::next(it);
}

const AnimClip *forward_clip(ResourceSystem &res, const MetaValue *fw) {
    if (!fw) return nullptr;
    const MetaValue *h = fw->member("mhAnim");
    if (h && !h->s.empty()) return load_clip(res, h->s);
    h = fw->member("mhChore");
    if (!h || h->s.empty()) return nullptr;
    auto &chores = g_forward_chores;
    std::string key = lower(h->s);
    auto it = chores.find(key);
    if (it != chores.end()) return it->second;
    const AnimClip *found = nullptr;
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (res.load(key, buf) && r.parse(buf.data(), buf.size(), "Chore", v))
        if (const MetaValue *rs = v.member("mResources"))
            for (const auto &x : rs->items) {
                const MetaValue *o = x.member("mhObject");
                std::string n = o ? lower(o->s) : std::string();
                if (n.size() < 4 || n.compare(n.size() - 4, 4, ".anm") != 0) continue;
                const AnimClip *c = load_clip(res, n);
                if (c && c->has_stride) { found = c; break; }
            }
    return chores[key] = found;
}

bool log_on() {
    static int on = -1;
    if (on < 0) on = getenv("TOMI_FOOTSTEPS_LOG") != nullptr;
    return on != 0;
}

}  // namespace

void footsteps_flush(const std::set<const void *> *gone) { forward_flush(gone); }   // (flush_anim_caches: the clips that went; null: any)

void FootstepSystem::update(ScriptManager &sm, float dt) {
    if (dt <= 0) return;
    World &w = sm.world();
    std::set<std::string> seen;
    std::vector<Transform> bones;
    static const uint64_t kSounds = crc64("Footsteps - Sound files");
    // the walk animator runs for every agent with a forward walk animation, footstep sounds or not
    // (WalkAnimator::Update is the agent's, FootSteps only listens to it): Nipperkin has none, and
    // walking off the dock in cs_nipperkinLeaves (moved by the chore's blocking) he slid with his
    // idle's legs (the nipperkin slid and did not walk). TOMI_WALK_ONLY_FOOTSTEPS=1: only the
    // agents with footstep sounds, as before.
    static const uint64_t kForward = crc64("Walk Animation - Forward");
    static const bool only_footsteps = getenv("TOMI_WALK_ONLY_FOOTSTEPS") != nullptr;
    // the agents with a "Footsteps - Sound files" key at all, per scene - kept while no agent or
    // scene came or went, no property set's parents changed and each agent keeps its property set
    // (every agent's key looked up each frame before); TOMI_FOOTSTEPS_EVERY_FRAME=1: as before
    static std::unordered_map<const Scene *, AgentPick> having;
    static const bool every = getenv("TOMI_FOOTSTEPS_EVERY_FRAME") != nullptr;
    for (const auto &s : w.scenes()) {
        if (s->hidden) continue;   // (hidden interface scenes: no walkers)
        AgentPick &hv = having[s.get()];
        hv.update(w, w.props(), *s, every, [&](Agent *a) {
            return a->props->find(kSounds, w.props()) || (!only_footsteps && a->props->find(kForward, w.props())) ? 1 : 0;
        });
        for (Agent *a : hv.of[1]) {
            if (!a->props) continue;
            // who stands still and has stopped walking keeps everything as it is (below: seven settings looked up for each,
            // every frame). TOMI_FOOTSTEPS_EVERY_FRAME=1: as before
            if (!every)
                if (auto it = agents_.find(a->name); it != agents_.end() && it->second.has_last && it->second.contribution <= 0 && it->second.time == 0) {
                    const Vec3 at = world_transform(a).trans, &last = it->second.last;
                    if (at.x == last.x && at.y == last.y && at.z == last.z) { seen.insert(a->name); continue; }
                }
            bool has_sounds;
            {   // cheap test first: most agents have no footstep sounds (no copy of the list)
                const PropertySet::Key *k = a->props->find(kSounds, w.props());
                has_sounds = k && !k->value.items.empty();
                if (!has_sounds && only_footsteps) continue;
            }
            Props p{a->props, w.props()};
            std::vector<std::string> sounds;
            if (has_sounds) sounds = p.list("Footsteps - Sound files");
            if (sounds.empty() && only_footsteps) continue;
            std::string skl = p.handle("Skeleton File");
            if (skl.empty()) continue;
            const AnimClip *clip = forward_clip(sm.resources(), p.get("Walk Animation - Forward"));
            if (static const char *wl = getenv("TOMI_WALKCLOCK_LOG"); wl && a->name == wl) {   // debug: the forward value's parts
                static std::string last;
                const MetaValue *fw = p.get("Walk Animation - Forward");
                const MetaValue *ma = fw ? fw->member("mhAnim") : nullptr, *mc = fw ? fw->member("mhChore") : nullptr;
                std::string now = std::string("anim '") + (ma ? ma->s : "-") + "' chore '" + (mc ? mc->s : "-") + "'";
                if (now != last) { last = now; plat_log(PLAT_LOG_INFO, "walk forward %s: %s", a->name.c_str(), now.c_str()); }
            }
            const SkeletonData *skel = load_skeleton(sm.resources(), skl);
            if (!clip || !skel || clip->length <= 0) continue;

            seen.insert(a->name);
            State &st = agents_[a->name];
            Transform wt = world_transform(a);
            // A walk that is a chore goes round over the chore's length, not its first animation's: act 3's Guybrush fights
            // with his hand for 6 - 11 s as he walks (_sk20_move_guybrush_setface.chore, sk20_move_guybrushwalkfighthand3.chore);
            // turned back at the walk's 1 s, only its beginning was ever seen. TOMI_WALK_CHORE_1S=1: as before.
            const ChoreData *walk_chore = nullptr;

            // WalkAnimator::Update: the displacement since the last frame in the agent's frame
            Vec3 d = st.has_last ? unrotate(wt.rot, wt.trans - st.last) * (1 / dt) : Vec3{};
            st.last = wt.trans;
            st.has_last = true;
            float speed = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            static const bool chore_1s = getenv("TOMI_WALK_CHORE_1S") != nullptr;
            if (speed > 1e-4f || st.contribution > 0)   // (he walks)
                if (const MetaValue *fw = chore_1s ? nullptr : p.get("Walk Animation - Forward")) {
                    const MetaValue *ma = fw->member("mhAnim"), *mc = fw->member("mhChore");
                    if (mc && !mc->s.empty() && (!ma || ma->s.empty())) walk_chore = w.chore_data(mc->s);
                }
            const float round = walk_chore && walk_chore->length > 0 ? walk_chore->length : clip->length;
            if (speed > 1e-4f && clip->has_stride && clip->stride.z != 0) {
                float in = p.f("Walk Animation - Fade In Time", 0.1f);
                st.contribution = (!p.b("Walk Animation - Blend Animations", true) || in <= 0)
                                      ? 1 : std::fmin(1.f, st.contribution + dt / in);
                float ratio = d.z / clip->stride.z;
                if (static const char *wl = getenv("TOMI_WALKCLOCK_LOG"); wl && a->name == wl)   // debug
                    plat_log(PLAT_LOG_INFO, "walkclock %s (%s): d %.3f %.3f %.3f speed %.3f stride %.3f time %.3f len %.3f contribution %.2f", a->name.c_str(), clip->name.c_str(),
                             d.x, d.y, d.z, speed, clip->stride.z, st.time, clip->length, st.contribution);
                if (p.b("Use Forward Scale Min Clamp", false) && ratio < p.f("Forward Scale Min Clamp", 1))
                    ratio = p.f("Forward Scale Min Clamp", 1);
                if (std::isfinite(ratio) && std::fabs(ratio) > 1e-3f) st.time = std::fmod(st.time + dt * ratio, round);
                if (st.time < 0) st.time += round;
            } else {
                float out = p.f("Walk Animation - Fade Out Time", 0.1f);
                st.contribution = out <= 0 ? 0 : std::fmax(0.f, st.contribution - dt / out);
                if (st.contribution <= 0) st.time = 0;
            }

            // ... and it keys its agent's properties once the walk is fully in: act 3's switches the second idle off that has
            // Guybrush wrestle with his hand where he stands ("Walk Animation - Idle Face", chore_play.cpp side_idles). Until
            // then that idle fades out as the walk fades in, and back as he stops: his arms would jump up to 1 m there.
            // TOMI_WALK_FACE_CUT=1: without that fade.
            if (walk_chore || a->walk_over_face > 0) {
                static const uint64_t kFace = crc64("Walk Animation - Idle Face");
                static const bool cut = getenv("TOMI_WALK_FACE_CUT") != nullptr;
                bool off = false;
                if (walk_chore && !cut)
                    for (const auto &t : walk_chore->props)
                        if (t.key == kFace && !t.keys.empty()) {
                            const MetaValue &v = t.keys.front().second;
                            const MetaValue *ma = v.member("mhAnim"), *mc = v.member("mhChore");
                            off = (!ma || ma->s.empty()) && (!mc || mc->s.empty());
                        }
                const float over = off ? st.contribution : 0;
                if (over > 0 || a->walk_over_face > 0) {
                    a->walk_over_face = over;
                    if (Controller *c = a->side[0].controller ? w.find_controller(a->side[0].controller) : nullptr) c->contribution = 1 - over;
                }
            }
            if (walk_chore && !walk_chore->props.empty() && st.contribution >= 0.999f) {
                if (!st.keys || st.keys->data != walk_chore || st.keys->owner != a) {
                    st.keys = std::make_shared<Controller>();
                    st.keys->data = walk_chore;
                    st.keys->length = walk_chore->length;
                    st.keys->priority = -999999;   // (over the idles' keys, under every chore's)
                    st.keys->looping = true;
                    st.keys->play_on(a);
                }
                st.keys->time = st.time;
                apply_chore_props(w, *st.keys);
            }

            if (static const bool wl = getenv("TOMI_WALK_STARTS") != nullptr; wl) {   // debug: who starts / stops walking
                static std::map<std::string, bool> on;
                bool now = st.contribution > 0;
                if (now != on[a->name])
                    plat_log(PLAT_LOG_INFO, "walk %s %s (speed %.3f, at %.2f %.2f %.2f)", a->name.c_str(), now ? "starts" : "stops", speed, wt.trans.x,
                             wt.trans.y, wt.trans.z);
                on[a->name] = now;
            }
            // FootStepMonitor::Update for each foot node (agents with footstep sounds)
            if (sounds.empty()) continue;
            if (p.b("Footsteps - Use Walk Animator", true) && st.contribution < 0.9f) continue;
            std::vector<std::string> nodes = p.list("Footsteps - Foot Nodes");
            st.down.resize(nodes.size(), false);
            float lo = p.f("Footsteps - Min Height", 0.05f), hi = p.f("Footsteps - Max Height", 0.075f);
            pose(*skel, *clip, st.time, bones);
            bool step = false;
            for (size_t i = 0; i < nodes.size(); i++) {
                int b = skel->index(crc64(nodes[i]));
                if (b < 0) continue;
                float h = bones[b].trans.y;
                if (!st.down[i]) {
                    if (h < lo) { st.down[i] = true; step = true; }
                } else if (h > hi) {
                    st.down[i] = false;
                }
            }
            if (!step) continue;
            // PlayFootStepSound: the next sound in order
            if (st.next >= sounds.size()) st.next = 0;
            const std::string &snd = sounds[st.next++];
            Controller *c = sound_system(sm).play(snd, sm);
            st.steps++;
            if (log_on())
                plat_log(PLAT_LOG_INFO, "footstep %s t=%.3f %s%s", a->name.c_str(), st.time, snd.c_str(),
                         c ? "" : " (no sound)");
            if (!c) continue;
            c->sound_flags |= 0x8000;
            c->contribution = p.f("Footsteps - Volume Adjust", 0.9f);
        }
    }
    for (auto it = agents_.begin(); it != agents_.end();)
        it = seen.count(it->first) ? std::next(it) : agents_.erase(it);
}

}  // namespace tt
