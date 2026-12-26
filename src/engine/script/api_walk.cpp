// Script API: walking and walk boxes (iPad LuaPath.cpp, LuaWalkBoxes.cpp, LuaScene.cpp).
#include <cmath>
#include <cstdlib>
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

bool agent_box(World &w, Agent *a, Vec3 &mn, Vec3 &mx);   // api_node.cpp

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }
World &world(lua_State *L) { return sm(L).world(); }

Scene *scene_arg(lua_State *L, int idx) {
    if (lua_isstring(L, idx)) {
        std::string n = lua_tostring(L, idx);
        if (lower(n).find(".scene") == std::string::npos) n += ".scene";
        return world(L).find_scene(n);
    }
    if (ScriptObj *o = sm(L).object_at(L, idx)) {
        if (o->kind == ScriptObj::SceneObj) return static_cast<Scene *>(o->ptr);
        if (o->kind == ScriptObj::AgentObj && o->ptr) return static_cast<Agent *>(o->ptr)->scene;
    }
    return nullptr;
}

// a walk boxes argument: a file name or a resource object; default: the bottom scene's
WalkBoxes *walkboxes_arg(lua_State *L, int idx) {
    if (idx > 0 && lua_isstring(L, idx)) {
        std::string n = lua_tostring(L, idx);
        if (lower(n).find(".wbox") == std::string::npos) n += ".wbox";
        return world(L).walkboxes(n);
    }
    if (idx > 0)
        if (ScriptObj *o = sm(L).object_at(L, idx))
            if (o->kind == ScriptObj::ResourceObj) return world(L).walkboxes(o->name);
    Scene *b = world(L).bottom_scene();
    return b ? world(L).walkboxes(b->walkboxes) : nullptr;
}

bool target_arg(lua_State *L, int idx, Vec3 &v) {
    if (Agent *a = agent_arg(L, idx)) { v = world_transform(a).trans; return true; }
    return pop_vec3(L, idx, v);
}

// luaSceneSetWalkBoxes(scene, walkboxes): the scene's "Walk Boxes" - its property, so that a saved game has it: loaded in the
// bait shop of chapter 2, which has a floor of its own, Guybrush stood outside in the city at the first step, and as the game
// went on taking him for being inside, the raft was never to be had. TOMI_FLOOR_NOT_KEPT=1: as before
int SceneSetWalkBoxes(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    std::string n = lua_isstring(L, 2) ? lua_tostring(L, 2) : "";
    if (ScriptObj *o = sm(L).object_at(L, 2)) if (o->kind == ScriptObj::ResourceObj) n = o->name;
    lua_settop(L, 0);
    if (s) {
        if (!n.empty() && lower(n).find(".wbox") == std::string::npos) n += ".wbox";
        s->walkboxes = n;
        static const bool not_kept = getenv("TOMI_FLOOR_NOT_KEPT") != nullptr;
        if (s->scene_agent && s->scene_agent->props && !not_kept) {
            static const uint64_t kFloor = crc64("Walk Boxes");
            const PropertySet::Key *k = s->scene_agent->props->find(kFloor, world(L).props());
            MetaValue v;
            if (k) v = k->value;
            else { v.kind = MetaValue::Handle; v.type = "Handle<WalkBoxes>"; }
            v.s = n;
            s->scene_agent->props->set(kFloor, v);
            if (PropertySet::Key *own = s->scene_agent->props->find_local(kFloor)) if (own->name.empty()) own->name = "Walk Boxes";
        }
    }
    return 0;
}

// luaPathAgentTo(agent, position or agent) -> the path mover's controller (nil: no path)
int PathAgentTo(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 goal;
    bool ok = target_arg(L, 2, goal);
    lua_settop(L, 0);
    Controller *c = a && ok ? world(L).path_agent_to(a, goal) : nullptr;
    sm(L).push_controller(L, c);
    return 1;
}

// luaPathAgentToAndWait: as PathAgentTo, the thread sleeps until the agent arrives
int PathAgentToAndWait(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 goal;
    bool ok = target_arg(L, 2, goal);
    lua_settop(L, 0);
    Controller *c = a && ok ? world(L).path_agent_to(a, goal) : nullptr;
    if (!c) return 0;
    World *w = &world(L);
    int id = c->id;
    sm(L).wait_current([w, id] { Controller *k = w->find_controller(id); return !k || !k->playing; });
    return sm(L).yield(L);
}

int PathAgentIsPathing(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, a && a->mover.active);
    return 1;
}

int PathAgentStop(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a) world(L).stop_pathing(a);
    return 0;
}

int PathAgentGetSpeedScale(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, a ? a->mover.speed_scale : 1);
    return 1;
}
// AgentGetForwardAnimVelocity: the forward speed of the agent's walk animation (m/s), without the
// "Walk Speed Scale" (directcontrol.lua multiplies by PathAgentGetSpeedScale itself) - the PC's
// direct control walks the agent by it each frame
int AgentGetForwardAnimVelocity(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    float v = 0;
    if (a && a->props) {
        World &w = sm(L).world();
        v = w.agent_walk_speed(a);
        if (const PropertySet::Key *k = a->props->find(crc64("Walk Speed Scale"), w.props()); k && k->value.f > 0)
            v /= (float)k->value.f;
    }
    lua_pushnumber(L, v);
    return 1;
}
int PathAgentSetSpeedScale(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    float s = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (a) a->mover.speed_scale = s;
    return 0;
}

int PathAgentGetPathDistanceRemaining(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, a && a->mover.active ? a->mover.length - a->mover.along : 0);
    return 1;
}

// luaPathAgentGetWalkBoxes(agent) -> the walk boxes object of the agent (or its scene)
int PathAgentGetWalkBoxes(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    WalkBoxes *wb = world(L).walkboxes_for(a);
    if (wb) sm(L).push_resource(L, wb->name);
    else lua_pushnil(L);
    return 1;
}

// luaPathAgentFacePos(agent, position) / FaceAgent: turn to face it (Node::LookAt; yaw only here)
int face(lua_State *L, Agent *a, const Vec3 &p) {
    Vec3 d = p - world_transform(a).trans;
    // a NaN target (the mouse walk's first frame normalises a zero offset, 0/0) leaves the agent
    // as it is; the original keeps facing there too (its triggers do not all fire)
    if (!std::isfinite(d.x) || !std::isfinite(d.z)) return 0;
    if (d.x != 0 || d.z != 0) set_world_rotation(a, from_euler(0, std::atan2(d.x, d.z), 0));
    return 0;
}
int PathAgentFacePos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 p;
    bool ok = target_arg(L, 2, p);
    lua_settop(L, 0);
    if (a && ok) face(L, a, p);
    return 0;
}

// luaPathAgentGetUsePosition(agent, target) 0x387fb0: where the agent stands to use the target:
// target position + direction scaled to (agent's "Walk Radius" + target's "Walk Radius")
// (Vector3::Normalized(len) 0x8e27c). The direction is the target's "Use Direction" turned by its
// world rotation when it has PathTo data, else its forward vector (Node::Forward); radii of agents
// without PathTo data count 0 (the constant at 0x388324).
int PathAgentGetUsePosition(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Agent *t = agent_arg(L, 2);
    lua_settop(L, 0);
    Vec3 out;
    if (a && t) {
        World &w = world(L);
        Transform tt = world_transform(t);
        Vec3 dir{0, 0, 1};
        if (w.agent_has_path_to(t))
            if (const PropertySet::Key *k = t->props->find(crc64("Use Direction"), w.props()); k && k->value.items.size() >= 3)
                dir = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
        Vec3 f = rotate(tt.rot, dir);
        float l = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        if (l > 0) f = f * ((w.agent_walk_radius(a) + w.agent_walk_radius(t)) / l);
        out = tt.trans + f;
    }
    push_vec3(L, out);
    return 1;
}

// luaWalkBoxesPosOnWalkBoxes(position, radius [, walkboxes]) -> the nearest point on the walk boxes
int WalkBoxesPosOnWalkBoxes(lua_State *L) {
    int n = lua_gettop(L);
    Vec3 p, out;
    pop_vec3(L, 1, p);
    float r = (float)lua_tonumber(L, 2);
    WalkBoxes *wb = walkboxes_arg(L, n >= 3 ? 3 : 0);
    lua_settop(L, 0);
    out = p;
    if (wb) wb->nearest_point(p, r, out);
    push_vec3(L, out);
    return 1;
}

int WalkBoxesEnableAll(lua_State *L) {
    WalkBoxes *wb = walkboxes_arg(L, 1);
    lua_settop(L, 0);
    if (wb) wb->enable_all();
    return 0;
}

// luaWalkBoxesDisableTri(walkboxes, tri [, disable = true])
int WalkBoxesDisableTri(lua_State *L) {
    int n = lua_gettop(L);
    WalkBoxes *wb = walkboxes_arg(L, 1);
    int t = (int)lua_tonumber(L, 2);
    bool off = n < 3 || lua_toboolean(L, 3);
    lua_settop(L, 0);
    if (wb) wb->disable_tri(t, off);
    return 0;
}

// BoundingBox::CollideWithTriangle: separating axes of an axis-aligned box (centre c, half sizes h)
// and a triangle - the box's 3 axes, the triangle's normal, and the 9 edge cross products
bool box_tri(const Vec3 &c, const Vec3 &h, Vec3 a, Vec3 b, Vec3 d) {
    a = a - c; b = b - c; d = d - c;
    const float hs[3] = {h.x, h.y, h.z};
    auto proj = [](const Vec3 &v, const Vec3 &ax) { return v.x * ax.x + v.y * ax.y + v.z * ax.z; };
    auto separated = [&](const Vec3 &ax) {
        float p0 = proj(a, ax), p1 = proj(b, ax), p2 = proj(d, ax);
        float r = hs[0] * std::fabs(ax.x) + hs[1] * std::fabs(ax.y) + hs[2] * std::fabs(ax.z);
        return std::fmin(p0, std::fmin(p1, p2)) > r || std::fmax(p0, std::fmax(p1, p2)) < -r;
    };
    const Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const Vec3 e[3] = {b - a, d - b, a - d};
    for (const Vec3 &u : axes) if (separated(u)) return false;
    Vec3 n{e[0].y * e[1].z - e[0].z * e[1].y, e[0].z * e[1].x - e[0].x * e[1].z, e[0].x * e[1].y - e[0].y * e[1].x};
    if (separated(n)) return false;
    for (const Vec3 &u : axes)
        for (const Vec3 &f : e) {
            Vec3 x{u.y * f.z - u.z * f.y, u.z * f.x - u.x * f.z, u.x * f.y - u.y * f.x};
            if (x.x * x.x + x.y * x.y + x.z * x.z > 1e-12f && separated(x)) return false;
        }
    return true;
}

// luaWalkBoxesDisable/EnableAreaAroundAgent(walkboxes, agent [, size or {x, y, z}]) 0x3abb90 /
// 0x3ab678: the agent's selectable box ("Extents Min / Max"), inflated by size (a number, every
// axis) or by the vector (default 0), in the agent's frame (its global transform); every walk-box
// triangle that touches it is disabled / enabled (WalkBoxes::SetTrisIntersectingEnabled 0x3109d0:
// the triangle taken into the agent's frame, BoundingBox::CollideWithTriangle). An agent without a
// box changes nothing. (The port took triangles with a corner within 0.5 m of the agent's origin -
// TOMI_WALK_AREA_RADIUS=1: as before.)
int area_around(lua_State *L, bool off) {
    WalkBoxes *wb = walkboxes_arg(L, 1);
    Agent *a = agent_arg(L, 2);
    Vec3 grow{0, 0, 0};
    float r = 0.5f;
    if (lua_gettop(L) >= 3) {
        if (lua_isnumber(L, 3)) { r = (float)lua_tonumber(L, 3); grow = Vec3{r, r, r}; }
        else pop_vec3(L, 3, grow);
    }
    lua_settop(L, 0);
    if (!wb || !a) return 0;
    static const bool old = getenv("TOMI_WALK_AREA_RADIUS") != nullptr;
    if (old) {
        Vec3 c = world_transform(a).trans;
        for (int t = 0; t < (int)wb->tris.size(); t++)
            for (int i = 0; i < 3; i++) {
                Vec3 d = wb->verts[wb->tris[t].v[i]] - c;
                if (d.x * d.x + d.z * d.z <= r * r) {
                    wb->disable_tri(t, off);
                    if (getenv("TOMI_WALK_AREA_LOG")) plat_log(PLAT_LOG_INFO, "walk area (radius) around %s: triangle %d", a->name.c_str(), t);
                    break;
                }
            }
        return 0;
    }
    Vec3 mn, mx;
    if (!agent_box(sm(L).world(), a, mn, mx)) return 0;
    Vec3 lo{std::fmin(mn.x, mx.x) - grow.x, std::fmin(mn.y, mx.y) - grow.y, std::fmin(mn.z, mx.z) - grow.z};
    Vec3 hi{std::fmax(mn.x, mx.x) + grow.x, std::fmax(mn.y, mx.y) + grow.y, std::fmax(mn.z, mx.z) + grow.z};
    Vec3 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f;
    Transform at = world_transform(a);
    int hit = 0;
    for (int t = 0; t < (int)wb->tris.size(); t++) {
        const auto &tr = wb->tris[t];
        if (box_tri(c, h, to_local(at, wb->verts[tr.v[0]]), to_local(at, wb->verts[tr.v[1]]), to_local(at, wb->verts[tr.v[2]]))) {
            wb->disable_tri(t, off);
            hit++;
        }
    }
    if (getenv("TOMI_WALK_AREA_LOG"))   // debug
        plat_log(PLAT_LOG_INFO, "walk area around %s: %d of %zu triangles %s", a->name.c_str(), hit, wb->tris.size(), off ? "off" : "on");
    return 0;
}
int WalkBoxesDisableAreaAroundAgent(lua_State *L) { return area_around(L, true); }
int WalkBoxesEnableAreaAroundAgent(lua_State *L) { return area_around(L, false); }

}  // namespace

const ApiFunction kApiWalk[] = {
    {"SceneSetWalkBoxes", SceneSetWalkBoxes},
    {"PathAgentTo", PathAgentTo},
    {"PathAgentToAndWait", PathAgentToAndWait},
    {"PathAgentIsPathing", PathAgentIsPathing},
    {"PathAgentStop", PathAgentStop},
    {"PathAgentGetSpeedScale", PathAgentGetSpeedScale},
    {"AgentGetForwardAnimVelocity", AgentGetForwardAnimVelocity},
    {"PathAgentSetSpeedScale", PathAgentSetSpeedScale},
    {"PathAgentGetPathDistanceRemaining", PathAgentGetPathDistanceRemaining},
    {"PathAgentGetWalkBoxes", PathAgentGetWalkBoxes},
    {"PathAgentFacePos", PathAgentFacePos},
    {"PathAgentFaceAgent", PathAgentFacePos},
    {"PathAgentGetUsePosition", PathAgentGetUsePosition},
    {"WalkBoxesPosOnWalkBoxes", WalkBoxesPosOnWalkBoxes},
    {"WalkBoxesEnableAll", WalkBoxesEnableAll},
    {"WalkBoxesDisableTri", WalkBoxesDisableTri},
    {"WalkBoxesDisableAreaAroundAgent", WalkBoxesDisableAreaAroundAgent},
    {"WalkBoxesEnableAreaAroundAgent", WalkBoxesEnableAreaAroundAgent},
    {nullptr, nullptr},
};

}  // namespace tt
