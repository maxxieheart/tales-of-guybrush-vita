// Trigger boxes (iPad Trigger.cpp): agents under module_trigger.prop. Each frame
// (Trigger::UpdateTriggers 0x26ea80 -> Update 0x26e7e0 -> ProcessAgent 0x26e5cc) every enabled
// trigger tests the selectable agents of its scene (or only "Trigger Target Name", when set): a
// visible agent whose box ("Extents Min/Max" in its own frame) overlaps the trigger's box
// (IsOverlapping 0x117818, oriented boxes) enters; one that no longer overlaps (or is hidden) exits.
// Trigger::OnEnterExit 0x26e128 then calls the Lua function "Trigger Entered / Exited Callback":
// with no target name as f(entering agent, trigger), else f(trigger, nil). With no callback set it
// calls "<agent name>Entered" / "...Exited" with no arguments if such a function exists (order of
// the concatenation not checked; no Ch. 1 script defines one).
#include <cstdlib>
#include <unordered_map>
#include <cmath>

#include "profile.h"
#include "props/property_set.h"
#include "script/script_manager.h"
#include "scene/agent_pick.h"
#include "scene/world.h"

namespace tt {

bool agent_box(World &w, Agent *a, Vec3 &mn, Vec3 &mx);   // api_node.cpp

namespace {

struct OBox { Vec3 c, ax[3]; float h[3]; };

OBox make_box(const Transform &t, const Vec3 &mn, const Vec3 &mx) {
    OBox b;
    b.c = rotate(t.rot, (mn + mx) * 0.5f) + t.trans;
    b.ax[0] = rotate(t.rot, {1, 0, 0});
    b.ax[1] = rotate(t.rot, {0, 1, 0});
    b.ax[2] = rotate(t.rot, {0, 0, 1});
    b.h[0] = std::fabs(mx.x - mn.x) * 0.5f;
    b.h[1] = std::fabs(mx.y - mn.y) * 0.5f;
    b.h[2] = std::fabs(mx.z - mn.z) * 0.5f;
    return b;
}

float dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3 &a, const Vec3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

float radius(const OBox &b, const Vec3 &axis) {
    return b.h[0] * std::fabs(dot(b.ax[0], axis)) + b.h[1] * std::fabs(dot(b.ax[1], axis)) + b.h[2] * std::fabs(dot(b.ax[2], axis));
}

// separating-axis test over the 15 axes of two oriented boxes
bool overlapping(const OBox &a, const OBox &b) {
    Vec3 d = b.c - a.c;
    auto separated = [&](const Vec3 &axis) {
        if (dot(axis, axis) < 1e-10f) return false;
        return std::fabs(dot(d, axis)) > radius(a, axis) + radius(b, axis);
    };
    for (int i = 0; i < 3; i++) if (separated(a.ax[i]) || separated(b.ax[i])) return false;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) if (separated(cross(a.ax[i], b.ax[j]))) return false;
    return true;
}

bool prop_bool(World &w, Agent *a, uint64_t k, bool dflt) {
    const PropertySet::Key *x = a->props->find(k, w.props());
    return x ? x->value.i != 0 : dflt;
}
std::string prop_str(World &w, Agent *a, uint64_t k) {
    const PropertySet::Key *x = a->props->find(k, w.props());
    return x ? x->value.s : std::string();
}

bool erase(std::vector<std::string> &v, const std::string &s) {
    for (size_t i = 0; i < v.size(); i++) if (v[i] == s) { v.erase(v.begin() + i); return true; }
    return false;
}

// Where a trigger and what it tests are: what hangs on a bone at that bone. In chapter 4 two small triggers on
// Guybrush's feet count his steps over the club's rug (ten of them charge him): left at his own place they never
// lifted off it, no step was counted and the chapter could not be finished. TOMI_NO_BONE_TRIGGERS=1: as before.
Transform box_place(const Agent *a) {
    static const bool off = getenv("TOMI_NO_BONE_TRIGGERS") != nullptr;
    return off ? world_transform(a) : world_transform_on_bone(a);
}

struct Event { std::string fn; std::string a, b; };

}  // namespace

// luaAgentCollide 0x3450ac: both agents' boxes ("Extents Min / Max", the Selectable's), each at its
// world transform, through IsOverlapping 0x117818 - visibility is not tested (chapters 2 and 5)
bool agents_overlap(World &w, Agent *a, Agent *b) {
    Vec3 amn, amx, bmn, bmx;
    if (!a || !b || !agent_box(w, a, amn, amx) || !agent_box(w, b, bmn, bmx)) return false;
    return overlapping(make_box(box_place(a), amn, amx), make_box(box_place(b), bmn, bmx));
}

void update_triggers(World &w, ScriptManager &sm) {
    std::vector<Event> events;
    static const std::string kTrigger = "module_trigger.prop", kSelectable = "module_selectable.prop";
    for (const auto &s : w.scenes()) {
        // not in a scene's first frames (Scene::fresh): the real game opens a scene and runs its
        // start scripts in one go, so their placements come before any trigger test; the port's
        // SceneOpen takes a few frames, and the jungle's trigger_backarea saw Guybrush still at
        // (0, 0, 0) before cs_guybrushDiscoversMachine placed him - its cam_nav_backarea stayed after
        // the cutscene (pushed by the trigger and again by game.lua, popped once), where the real
        // game shows cam_nav. TOMI_TRIGGERS_AT_OPEN=1: tested from the first frame, as before.
        static const bool at_open = getenv("TOMI_TRIGGERS_AT_OPEN") != nullptr;
        if (!at_open && s->fresh > 0) continue;
        // the scene's triggers and the selectables they test - kept while no agent or scene came or
        // went, no property set's parents changed and each agent keeps its property set (made per
        // frame before: ~2 ms a frame on the Vita over the ~800 agents of the open scenes);
        // TOMI_TRIGGERS_EVERY_FRAME=1: as before
        static std::unordered_map<const Scene *, AgentPick> sorted;
        static const bool every = getenv("TOMI_TRIGGERS_EVERY_FRAME") != nullptr;
        AgentPick &c = sorted[s.get()];
        const uint64_t t_lists = profile_now_us();
        if (c.update(w, w.props(), *s, every, [&](Agent *a) {
                return a->props->has_parent(kTrigger, w.props()) ? 1 : a->props->has_parent(kSelectable, w.props()) ? 2 : 0;
            }))
            profile_add("trigger lists", profile_now_us() - t_lists);
        const std::vector<Agent *> &triggers = c.of[1], &selectables = c.of[2];
        static const uint64_t kEnabled = crc64("Trigger Enabled"), kTarget = crc64("Trigger Target Name"),
                              kEntered = crc64("Trigger Entered Callback"), kExited = crc64("Trigger Exited Callback");
        for (Agent *t : triggers) {
            if (!prop_bool(w, t, kEnabled, true)) continue;
            Vec3 tmn, tmx;
            if (!agent_box(w, t, tmn, tmx)) continue;
            OBox tb = make_box(box_place(t), tmn, tmx);
            std::string target = prop_str(w, t, kTarget);
            auto process = [&](Agent *a) {
                bool inside = false;
                for (auto &n : t->trigger_inside) if (n == a->name) inside = true;
                Vec3 mn, mx;
                bool over = !a->hidden && agent_box(w, a, mn, mx) && overlapping(tb, make_box(box_place(a), mn, mx));
                if (over == inside) return;
                if (over) t->trigger_inside.push_back(a->name);
                else erase(t->trigger_inside, a->name);
                std::string fn = prop_str(w, t, over ? kEntered : kExited);
                if (fn.empty()) events.push_back({a->name + (over ? "Entered" : "Exited"), "", ""});
                else if (target.empty()) events.push_back({fn, a->name, t->name});
                else events.push_back({fn, t->name, ""});
            };
            if (target.empty()) {
                for (Agent *a : selectables)
                    // other triggers are skipped here (approximate). The original tests every
                    // Selectable of the scene, triggers included (module_trigger.prop's parent is
                    // module_selectable.prop), skipping only hidden ones: Agent+0x3c in
                    // ProcessAgent is the hidden flag (Agent::SetVisibile 0x31c078). Camera
                    // triggers are not affected: trigger.prop names "Guybrush" as their target.
                    process(a);   // (selectables that are not triggers, as before)
            } else if (Agent *a = w.find_agent(target)) {
                if (a->scene == s.get()) process(a);
            }
        }
    }
    // callbacks after the pass: they may open scenes or create agents
    ProfileScope prof_cb("trigger callbacks");
    for (auto &e : events)
        sm.call_if_exists(e.fn, e.a.empty() ? nullptr : w.find_agent(e.a), e.b.empty() ? nullptr : w.find_agent(e.b));
}

}  // namespace tt
