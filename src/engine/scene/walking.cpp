// Walking: walk boxes per scene / agent and the path mover (iPad PathMover.cpp, luaPathAgentTo).
// The original moves a walking agent at the speed of its walk animation (WalkAnimator,
// PathMover::PeriodicCall 0xc4aa8); the speed is World::agent_walk_speed (the walk animation)
// (approximate), and the agent faces along the path (Quaternion::SetDirection, yaw only).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "anim/pose.h"
#include "platform.h"
#include "resource.h"
#include "scene/world.h"

namespace tt {

WalkBoxes *World::walkboxes(const std::string &name) {
    if (name.empty()) return nullptr;
    std::string key = lower(name);
    auto it = walkboxes_.find(key);
    if (it != walkboxes_.end()) return it->second.get();
    auto wb = std::make_unique<WalkBoxes>();
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (!res_.load(key, buf) || !r.parse(buf.data(), buf.size(), "WalkBoxes", v) || !wb->load(v)) {
        plat_log(PLAT_LOG_WARN, "walk boxes %s: cannot read", key.c_str());
        wb.reset();
    }
    WalkBoxes *raw = wb.get();
    walkboxes_[key] = std::move(wb);
    return raw;
}

WalkBoxes *World::walkboxes_for(Agent *a) {
    if (!a) return nullptr;
    const PropertySet::Key *k = a->props->find(crc64("Walk Animator - Walk Boxes"), props_);
    if (k && k->value.kind == MetaValue::Handle && !k->value.s.empty()) return walkboxes(k->value.s);
    return a->scene ? walkboxes(a->scene->walkboxes) : nullptr;
}

// WalkAnimator::GetCurrentWalkVelocity 0x270c64: the computed value of the forward walk
// animation's "relativeNode" (found by SetForwardAnimation 0x274228, Animation::FindAnimatedValue)
// - in Ch. 1 a SingleValue<Transform> whose translation is the walk velocity, e.g. (0, 0, 1.6) in
// sk20_move_guybrushwalk.anm - times "Walk Speed Scale" (WalkAnimator::SetWalkSpeedScale). A walk
// chore: its first animation with one.
namespace {

// an animation's "relativeNode" speed, or -1. Read with the clip (its stride: anim/pose.cpp), whichever way the file
// keeps it: Guybrush's walk and run on Flotsam, sk20_move_guybrushwalk.anm (1.6 m/s) and sk20_move_guybrushrun.anm
// (3.2), hold it as keys, not as the single value looked for here, and he went at the 1.2 m/s for want of one - both
// walking and running, his feet sliding under him - and so in act 3. TOMI_WALK_SPEED_SINGLE=1: as before.
float relative_node_speed(ResourceSystem &res, const std::string &anm) {
    static const bool single = getenv("TOMI_WALK_SPEED_SINGLE") != nullptr;
    if (!single) {
        const AnimClip *c = load_clip(res, anm);
        if (!c || !c->has_stride) return -1;
        return std::sqrt(c->stride.x * c->stride.x + c->stride.y * c->stride.y + c->stride.z * c->stride.z);
    }
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (!res.load(anm, buf) || !r.parse(buf.data(), buf.size(), "Animation", v)) return -1;
    const MetaValue *vals = v.member("mValues");
    if (!vals) return -1;
    for (const auto &x : vals->items) {
        const MetaValue *nm = x.member("mName");
        if (!nm || (uint64_t)nm->i != crc64("relativeNode")) continue;
        const MetaValue *t = x.member("mValue") ? x.member("mValue") : &x;
        const MetaValue *tr = t->member("mTrans");
        if (!tr || tr->items.size() < 3) return -1;
        float vx = (float)tr->items[0].f, vy = (float)tr->items[1].f, vz = (float)tr->items[2].f;
        return std::sqrt(vx * vx + vy * vy + vz * vz);
    }
    return -1;
}

bool ends_with(const std::string &s, const char *e) {
    size_t n = strlen(e);
    return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}

}  // namespace

float World::agent_walk_speed(Agent *a) {
    float scale = 1;
    if (const PropertySet::Key *k = a->props->find(crc64("Walk Speed Scale"), props_)) scale = (float)k->value.f;
    std::string anm, chore;
    if (const PropertySet::Key *k = a->props->find(crc64("Walk Animation - Forward"), props_)) {
        if (const MetaValue *h = k->value.member("mhAnim")) anm = lower(h->s);
        if (const MetaValue *h = k->value.member("mhChore")) chore = lower(h->s);
    }
    std::string key = anm.empty() ? chore : anm;
    if (key.empty()) return walk_speed * scale;
    auto it = anim_speeds_.find(key);
    if (it == anim_speeds_.end()) {
        float sp = -1;
        if (!anm.empty()) {
            sp = relative_node_speed(res_, anm);
        } else {
            // a chore (AnimOrChore): the first of its animations that has one
            std::vector<uint8_t> buf;
            MetaReader r;
            MetaValue v;
            if (res_.load(chore, buf) && r.parse(buf.data(), buf.size(), "Chore", v))
                if (const MetaValue *rs = v.member("mResources"))
                    for (const auto &x : rs->items) {
                        const MetaValue *h = x.member("mhObject");
                        if (!h || !ends_with(lower(h->s), ".anm")) continue;
                        if ((sp = relative_node_speed(res_, lower(h->s))) > 0) break;
                    }
        }
        if (sp < 0) plat_log(PLAT_LOG_WARN, "walk animation %s: no relativeNode speed", key.c_str());
        it = anim_speeds_.emplace(key, sp).first;
    }
    return (it->second > 0 ? it->second : walk_speed) * scale;
}

// PathTo object data (iPad PathTo.cpp): agents under module_path_to.prop (PathTo::OnSetupAgent
// 0xe1de0) get one, fed by property callbacks (PathTo::SetAgent 0xe1c74): "Enable Pathing" (+4),
// "Distance Traveled" (+8), "Max Path Length" (+0xc), "Walk Radius" (+0x10, SetRadius 0xe1fc4),
// "Use Direction" (+0x14). The radius is NOT used by path finding: PathMover::PathToPos 0xc4dd0
// calls WalkBoxes::FindPath with radius 0 (mov r3,#0 at 0xc5050). Only PathAgentGetUsePosition
// reads it (see api_walk.cpp).
bool World::agent_has_path_to(Agent *a) { return a && a->props->has_parent("module_path_to.prop", props_); }

float World::agent_walk_radius(Agent *a) {
    if (!agent_has_path_to(a)) return 0;
    const PropertySet::Key *k = a->props->find(crc64("Walk Radius"), props_);
    return k ? (float)k->value.f : 0;
}

Controller *World::path_agent_to(Agent *a, const Vec3 &goal) {
    WalkBoxes *wb = walkboxes_for(a);
    if (!wb) return nullptr;
    stop_pathing(a);
    // PathToPos: no path while the agent's PathTo has "Enable Pathing" off
    if (agent_has_path_to(a))
        if (const PropertySet::Key *k = a->props->find(crc64("Enable Pathing"), props_); k && k->value.i == 0) return nullptr;
    std::vector<Vec3> path = wb->find_path(world_transform(a).trans, goal, 0);
    if (getenv("TOMI_PATH_LOG")) {
        std::string pts;
        char b[64];
        for (const Vec3 &v : path) { snprintf(b, sizeof b, " (%.3f %.3f %.3f)", v.x, v.y, v.z); pts += b; }
        plat_log(PLAT_LOG_INFO, "path %s to (%.3f %.3f %.3f):%s", a->name.c_str(), goal.x, goal.y, goal.z, pts.c_str());
    }
    if (path.size() < 2) return nullptr;
    Agent::Mover &m = a->mover;
    m.path = path;
    m.along = 0;
    m.length = 0;
    for (size_t i = 1; i < path.size(); i++) {
        Vec3 d = path[i] - path[i - 1];
        m.length += std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    }
    m.active = true;
    auto c = std::make_unique<Controller>();
    c->id = next_controller_++;
    c->chore = lower(a->name) + " - path mover controller";
    c->length = m.length;           // the controller's own clock is not used: it stops on arrival
    c->time = 0;
    c->speed = 0;
    m.controller = c->id;
    controllers_.push_back(std::move(c));
    controller_moves++;
    return controllers_.back().get();
}

void World::stop_pathing(Agent *a) {
    Agent::Mover &m = a->mover;
    if (Controller *c = find_controller(m.controller)) c->playing = false;
    m.active = false;
    m.path.clear();
}

// Quaternion::Slerp: from a towards b by t (the shorter way)
static Quat slerp(Quat a, const Quat &b, float t) {
    float c = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (c < 0) { a = {-a.x, -a.y, -a.z, -a.w}; c = -c; }
    float ka = 1 - t, kb = t;
    if (c < 0.9995f) {
        const float th = std::acos(c), sn = std::sin(th);
        ka = std::sin((1 - t) * th) / sn;
        kb = std::sin(t * th) / sn;
    }
    return normalized(Quat{a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb});
}

// called from advance(): every walking agent moves along its path
void advance_walkers(World &w, const std::vector<std::unique_ptr<Scene>> &scenes, float dt) {
    for (auto &s : scenes)
        for (auto &up : s->agents) {
            Agent *a = up.get();
            Agent::Mover &m = a->mover;
            if (!m.active) continue;
            m.along += w.agent_walk_speed(a) * m.speed_scale * dt;
            if (m.along >= m.length) m.along = m.length;
            // the point at distance `along` and the direction there (WalkPath::GetPosition)
            float left = m.along;
            Vec3 pos = m.path.back(), dir{0, 0, 1};
            for (size_t i = 1; i < m.path.size(); i++) {
                Vec3 d = m.path[i] - m.path[i - 1];
                float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                if (l <= 0) continue;
                dir = d * (1 / l);
                if (left <= l) { pos = m.path[i - 1] + dir * left; break; }
                left -= l;
            }
            set_world_position(a, pos);
            // PathMover::ComputeCurrentPosAndQuat 0xc43e4: the agent turns towards the path's
            // direction (its position 0.01 m ahead minus here) by Quaternion::Slerp with
            // min(1, "Turn Dampen" x the frame time) each frame (12.5 when the agent has no walk
            // animator) - the real Guybrush's heading error drops to a quarter every 0.1 s at
            // ~60 fps (oracle walkstairs.txt); the port turned at once at every corner.
            // TOMI_WALK_TURN_AT_ONCE=1: as before.
            if (dir.x != 0 || dir.z != 0) {
                const Quat want = from_euler(0, std::atan2(dir.x, dir.z), 0);
                static const bool at_once = getenv("TOMI_WALK_TURN_AT_ONCE") != nullptr;
                float k = 1;
                if (!at_once) {
                    float damp = 12.5f;
                    static const uint64_t kDampen = crc64("Turn Dampen");
                    if (a->props)
                        if (const PropertySet::Key *tk = a->props->find(kDampen, w.props())) damp = (float)tk->value.f;
                    k = std::min(1.0f, damp * dt);
                }
                set_world_rotation(a, k >= 1 ? want : slerp(world_transform(a).rot, want, k));
            }
            if (m.along >= m.length) w.stop_pathing(a);
        }
}

}  // namespace tt
