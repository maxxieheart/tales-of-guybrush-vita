// What ended animations leave on their agents' bones (anim/mixer.h, HeldPose): World::hold_ended, once at the end of each
// update, before the picture is made.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "anim/mixer.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"

namespace tt {

namespace {

const std::string kDefault = "default";

bool ends_with(const std::string &s, const char *e) {
    const size_t n = strlen(e);
    return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}

const SkeletonData *skeleton_of(World &w, const Agent &a) {
    static const uint64_t kFile = crc64("Skeleton File");
    const PropertySet::Key *k = a.props ? a.props->find(kFile, w.props()) : nullptr;
    return k && !k->value.s.empty() ? load_skeleton(w.resources(), k->value.s) : nullptr;
}

// an animation that has ended, at its last moment: a chore's part for an agent (under its own name or as "default") or a bare one
struct Ended {
    std::string name;   // (for the log)
    const ChoreAnims *chore = nullptr;
    const AnimClip *clip = nullptr;
    bool as_default = false;
    float time = 0, count = 1;
    int rank = 0, base = 0;
    bool looping = false;
};

void take_away(std::vector<char> &from, const BoneSet &what) {
    for (size_t i = 0; what && i < from.size() && i < what->size(); i++) if ((*what)[i]) from[i] = 0;
}

bool any(const std::vector<char> &v) { return !v.empty() && memchr(v.data(), 1, v.size()) != nullptr; }

// `bones` without those that something still plays on: the agent's idle first (it has most of a character's)
void without_live(World &w, const Agent &a, const std::string &name, const SkeletonData &skel, std::vector<char> &bones) {
    if (!a.idle_chore.empty())
        if (const ChoreAnims *ca = load_chore_anims(w.resources(), a.idle_chore)) {
            take_away(bones, chore_bones(skel, *ca, name));
            take_away(bones, chore_bones(skel, *ca, kDefault));
        }
    if (!any(bones)) return;
    for (const auto &c : w.controllers()) {
        if (!c->playing || c->chore.empty()) continue;
        if (ends_with(c->chore, ".anm")) {
            if (c->agent == name) if (const AnimClip *clip = load_clip(w.resources(), c->chore)) take_away(bones, clip_bones(skel, *clip));
            continue;
        }
        if (!ends_with(c->chore, ".chore")) continue;
        const ChoreAnims *ca = load_chore_anims(w.resources(), c->chore);
        if (!ca) continue;
        const bool on = c->on == name && !default_lost();
        if (ca->by_agent.count(name)) take_away(bones, chore_bones(skel, *ca, name));
        if (on && ca->by_agent.count(kDefault)) take_away(bones, chore_bones(skel, *ca, kDefault));
    }
}

void say(const Agent &a, const std::vector<Ended> &gone, const HeldPose *h, const std::vector<char> &bones) {   // debug, TOMI_HELD_LOG=1
    std::string what;
    char s[48];
    for (const Ended &e : gone) {
        snprintf(s, sizeof s, " at %.2f (%.2f)", e.time, e.count);
        what += (what.empty() ? "" : ", ") + e.name + s;
    }
    int n = 0, of = 0;
    float turn = 0, away = 0;
    for (size_t i = 0; i < bones.size(); i++) {
        of += bones[i] != 0;
        if (!h || !h->on[i] || !bones[i]) continue;
        n++;
        const SkeletonData::Bone &b = h->skel->bones[i];
        const Quat &q = h->local[i].rot, &r = b.local_rot;
        const float d = std::fabs(q.x * r.x + q.y * r.y + q.z * r.z + q.w * r.w);
        const Vec3 t = h->local[i].trans - b.local_pos;
        turn = std::max(turn, 2 * std::acos(d > 1 ? 1 : d) * 57.29578f);
        away = std::max(away, std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z));
    }
    plat_log(PLAT_LOG_INFO, "held %s: %d of %d bones, up to %.1f degrees and %.3f away from their rest, after %s", a.name.c_str(), n, of, turn, away, what.c_str());
}

// Bones that something plays on again need no place any more: whatever moves them now leaves its own behind when it ends. One
// agent now and then, so that the drawing does not have to find out for each of them in every picture.
void look_again(World &w) {
    if (w.held_agents.empty() || w.updates % 10) return;
    const size_t i = ++w.held_look % w.held_agents.size();
    Agent *a = w.find_agent(w.held_agents[i].first);
    if (a && a->made != w.held_agents[i].second) a = nullptr;
    if (a && a->held_pose) {
        std::vector<char> on = a->held_pose->on;
        without_live(w, *a, lower(a->name), *a->held_pose->skel, on);
        if (on == a->held_pose->on) return;
        if (any(on)) {
            auto h = std::make_shared<HeldPose>(*a->held_pose);
            h->on = std::move(on);
            a->held_pose = std::move(h);
            return;
        }
        a->held_pose = nullptr;
    }
    w.held_agents.erase(w.held_agents.begin() + (long)i);
}

}  // namespace

void World::hold_ended() {
    look_again(*this);
    static std::vector<const Controller *> gone;
    gone.clear();
    for (const auto &c : controllers_) {
        if (c->playing) { c->looked = Controller::kPlayed; continue; }
        if (c->looked == Controller::kOver) continue;
        // One that was started and stopped within this update has moved nobody - unless it was put at a moment and paused there:
        // that is done for the pose alone. The idols' wheels after loading a game saved next to one: there is no scene of
        // Guybrush coming in to wait for, and the script kills them at once. As if it had waited for a moment: with the fourth
        // idol the scene that put DeSinge into it is started just before, at its very end, and then the idol changes its idle;
        // both have the wheels too.
        if (c->looked == Controller::kNew) {
            c->looked = c->paused ? Controller::kLater : Controller::kOver;
            c->after = 10;
            continue;
        }
        if (c->looked == Controller::kLater && --c->after > 0) continue;
        c->looked = Controller::kOver;
        if (ends_with(c->chore, ".chore") || (ends_with(c->chore, ".anm") && !c->agent.empty())) gone.push_back(c.get());
    }
    if ((gone.empty() && ended_idles.empty()) || !poses_kept()) { ended_idles.clear(); return; }

    static const bool log = getenv("TOMI_HELD_LOG") != nullptr;   // debug
    std::map<Agent *, std::vector<Ended>> by;
    for (const EndedIdle &i : ended_idles) {   // (first: under everything)
        Agent *a = find_agent(i.agent);
        const ChoreAnims *ca = a && a->made == i.made && ends_with(i.chore, ".chore") ? load_chore_anims(res_, i.chore) : nullptr;
        if (!ca) continue;
        Ended e;
        if (log) e.name = i.chore;
        e.chore = ca;
        e.time = i.time;
        e.rank = -3;
        e.looping = true;
        for (const auto &kv : ca->by_agent) {   // (an idle can move others too: MonkeyC's has MonkeyA and MonkeyB)
            e.as_default = kv.first == kDefault;
            if (Agent *b = e.as_default ? a : kv.first.empty() ? nullptr : find_agent(kv.first)) by[b].push_back(e);
        }
    }
    ended_idles.clear();
    for (const Controller *c : gone) {
        Ended e;
        if (log) e.name = c->chore;
        e.time = c->time;
        e.count = c->contribution;
        e.rank = c->priority <= -1000000 ? -3 : c->anim_rank;
        e.base = c->mix_priority;
        e.looping = c->looping;
        if (ends_with(c->chore, ".anm")) {
            Agent *a = find_agent(c->agent);
            e.clip = a ? load_clip(res_, c->chore) : nullptr;
            if (e.clip) by[a].push_back(e);
            continue;
        }
        e.chore = load_chore_anims(res_, c->chore);
        if (!e.chore) continue;
        for (const auto &kv : e.chore->by_agent) {
            e.as_default = !c->on.empty() && kv.first == kDefault && !default_lost();
            const std::string &who = e.as_default ? c->on : kv.first;
            if (Agent *a = who.empty() ? nullptr : find_agent(who)) by[a].push_back(e);
        }
    }

    for (const auto &kv : by) {
        Agent &a = *kv.first;
        const SkeletonData *skel = skeleton_of(*this, a);
        if (!skel) continue;
        const std::string name = lower(a.name);
        // which bones they were for, without those that something still plays on
        std::vector<char> bones;
        bool whole = true;   // (all their animations have been read)
        auto look = [&] {
            bones.assign(skel->bones.size(), 0);
            for (const Ended &e : kv.second) {
                const BoneSet of = e.clip ? clip_bones(*skel, *e.clip) : chore_bones(*skel, *e.chore, e.as_default ? kDefault : name, &whole);
                for (size_t i = 0; i < bones.size() && i < of->size(); i++) if ((*of)[i]) bones[i] = 1;
            }
            without_live(*this, a, name, *skel, bones);
        };
        look();
        if (whole && !any(bones)) continue;   // (as a rule for people: their idle has them all)
        std::vector<AnimLayer> layers;
        int group = 0;
        for (const Ended &e : kv.second) {
            const size_t from = layers.size();
            if (e.clip) {
                const float t = e.clip->length > 0 && e.time > e.clip->length ? std::fmod(e.time, e.clip->length) : e.time;   // (as the drawing: Renderer::skin)
                if (e.count > 0.001f) layers.push_back({e.clip, t, e.count > 1 ? 1 : e.count, group, 0});
            } else {
                chore_layers(res_, *e.chore, e.as_default ? kDefault : name, e.time, e.count, group, layers, e.looping);
            }
            group++;
            for (size_t i = from; i < layers.size(); i++) { layers[i].rank = e.rank; layers[i].base = e.base; }
        }
        // (nobody had drawn them: what counts at the end has been read by now)
        if (!whole) { look(); if (!any(bones)) continue; }
        a.held_pose = hold_pose(*skel, a.held_pose.get(), bones, layers);
        const auto me = std::make_pair(crc64(a.name), a.made);
        if (a.held_pose && std::find(held_agents.begin(), held_agents.end(), me) == held_agents.end()) held_agents.push_back(me);
        if (log) say(a, kv.second, a.held_pose.get(), bones);
    }
}

}  // namespace tt
