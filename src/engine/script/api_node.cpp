// Script API: positions, rotations, attachments, cameras, screen positions (iPad LuaAgent.cpp,
// LuaCamera.cpp, LuaScene.cpp). Positions are tables {x, y, z}; rotations Euler angles in degrees
// (Quaternion::SetEuler / GetEuler with x, y, z as in math/vec.h).
#include <cstdio>
#include <cstring>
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

// an agent's selection box ("Extents Min / Max", in its own frame); also used by triggers.cpp
bool agent_box(World &w, Agent *a, Vec3 &mn, Vec3 &mx) {
    static const uint64_t kMin = crc64("Extents Min"), kMax = crc64("Extents Max");   // (hashed once: asked for hundreds of times a frame)
    const PropertySet::Key *kmn = a->props->find(kMin, w.props());
    const PropertySet::Key *kmx = a->props->find(kMax, w.props());
    if (!kmn || !kmx || kmn->value.items.size() < 3 || kmx->value.items.size() < 3) return false;
    mn = {(float)kmn->value.items[0].f, (float)kmn->value.items[1].f, (float)kmn->value.items[2].f};
    mx = {(float)kmx->value.items[0].f, (float)kmx->value.items[1].f, (float)kmx->value.items[2].f};
    return true;
}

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

Vec3 euler_deg(const Quat &q) {
    Vec3 e = to_euler(q);
    return {e.x * kRadToDeg, e.y * kRadToDeg, e.z * kRadToDeg};
}
Quat from_euler_deg(const Vec3 &e) { return from_euler(e.x * kDegToRad, e.y * kDegToRad, e.z * kDegToRad); }

// a position argument: a table, or an agent (its world position)
bool pos_arg(lua_State *L, int idx, Vec3 &v) {
    if (Agent *a = agent_arg(L, idx)) { v = world_transform(a).trans; return true; }
    return pop_vec3(L, idx, v);
}

// AgentGetPos: relative to the parent; AgentGetWorldPos: world
int AgentGetPos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, a->local.trans);
    return 1;
}
int AgentGetWorldPos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, world_transform_on_bone(a).trans);
    return 1;
}
int AgentSetPos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 v;
    bool ok = pos_arg(L, 2, v);
    lua_settop(L, 0);
    if (a && ok) a->local.trans = v;
    if (a && ok) sm(L).world().script_moved.push_back(a);   // (World::blocked_poses)
    return 0;
}
int AgentSetWorldPos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 v;
    bool ok = pos_arg(L, 2, v);
    lua_settop(L, 0);
    if (a && ok) set_world_position(a, v);
    if (a && ok) sm(L).world().script_moved.push_back(a);   // (World::blocked_poses)
    return 0;
}

// luaAgentGetRot / AgentSetRot (0x345584): Euler degrees, relative to the parent. (The original
// takes an optional skeleton node name as the last argument: not handled yet.)
int AgentGetRot(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, euler_deg(a->local.rot));
    return 1;
}
int AgentSetRot(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 e;
    bool ok = pop_vec3(L, 2, e);
    lua_settop(L, 0);
    if (a && ok) a->local.rot = from_euler_deg(e);
    if (a && ok) sm(L).world().script_moved.push_back(a);   // (World::blocked_poses)
    return 0;
}
int AgentGetWorldRot(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, euler_deg(world_transform_on_bone(a).rot));
    return 1;
}
int AgentSetWorldRot(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 e;
    bool ok = pop_vec3(L, 2, e);
    lua_settop(L, 0);
    if (static const char *fw = getenv("TOMI_FORCE_WORLDROT"); fw && a) {   // debug: <agent>:x,y,z replaces the value
        const char *c = strchr(fw, ':');
        if (c && a->name == std::string(fw, c)) sscanf(c + 1, "%f,%f,%f", &e.x, &e.y, &e.z);
    }
    if (a && ok) set_world_rotation(a, from_euler_deg(e));
    if (a && ok) sm(L).world().script_moved.push_back(a);   // (World::blocked_poses)
    return 0;
}

// luaAgentGetForwardVec 0x342694 / luaAgentGetRightVec 0x342480 (agent, world = false):
// Vector3::Forward (0, 0, 1) / Vector3::Right (-1, 0, 0) (set by the static initializer at
// 0x3b6a0..0x3b710: Up (0, 1, 0), Right (-1, 0, 0), Left (1, 0, 0), Forward (0, 0, 1)) rotated by
// the node's local rotation, or by its world rotation when the second argument is true.
void push_dir(lua_State *L, Vec3 dir) {
    Agent *a = agent_arg(L, 1);
    bool global = lua_gettop(L) == 2 && lua_toboolean(L, 2);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return; }
    push_vec3(L, rotate(global ? world_transform(a).rot : a->local.rot, dir));
}
int AgentGetForwardVec(lua_State *L) { push_dir(L, {0, 0, 1}); return 1; }
int AgentGetRightVec(lua_State *L) { push_dir(L, {-1, 0, 0}); return 1; }
// luaVectorProject(a, b) 0x380308: a projected onto b, b (a.b / b.b)
int VectorProject(lua_State *L) {
    Vec3 a, b;
    pop_vec3(L, 1, a);
    pop_vec3(L, 2, b);
    lua_settop(L, 0);
    float s = (a.x * b.x + a.y * b.y + a.z * b.z) / (b.x * b.x + b.y * b.y + b.z * b.z);
    push_vec3(L, b * s);
    return 1;
}

// luaAgentRotateToLocal(agent, v) 0x34e870: v rotated by the inverse of the agent's world rotation
int AgentRotateToLocal(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 v;
    pop_vec3(L, 2, v);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, unrotate(world_transform(a).rot, v));
    return 1;
}

// luaAgentRotateToWorld(agent, v): v rotated by the agent's world rotation (the inverse of
// AgentRotateToLocal)
int AgentRotateToWorld(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 v;
    pop_vec3(L, 2, v);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, rotate(world_transform(a).rot, v));
    return 1;
}

// texture arguments: a file name (".d3dtx" added) or a resource object; "" if none
std::string texture_arg(lua_State *L, int idx) {
    std::string n;
    if (lua_type(L, idx) == LUA_TSTRING) n = lua_tostring(L, idx);
    else if (ScriptObj *o = sm(L).object_at(L, idx); o && o->kind == ScriptObj::ResourceObj) n = o->name;
    if (!n.empty() && lower(n).find(".d3dtx") == std::string::npos) n += ".d3dtx";
    return lower(n);
}

// luaShaderOverrideTexture(agent, texture, new texture): the agent's meshes draw `new` wherever
// they use `texture` (RenderObject_Mesh texture slots whose name matches, +0xd4)
int ShaderOverrideTexture(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    std::string from = texture_arg(L, 2), to = texture_arg(L, 3);
    lua_settop(L, 0);
    if (a && !from.empty() && !to.empty()) a->texture_overrides[from] = to;
    plat_log(PLAT_LOG_DEBUG, "ShaderOverrideTexture %s: %s -> %s", a ? a->name.c_str() : "?", from.c_str(), to.c_str());
    return 0;
}

// luaShaderOverrideAllTextures(agent, texture): every texture of the agent's meshes; returns
// {index = original texture name} (empty here: the meshes live in the renderer - approximate)
int ShaderOverrideAllTextures(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    std::string to = texture_arg(L, 2);
    lua_settop(L, 0);
    if (a && !to.empty()) { a->texture_override_all = to; a->texture_overrides.clear(); }
    plat_log(PLAT_LOG_DEBUG, "ShaderOverrideAllTextures %s: %s", a ? a->name.c_str() : "?", to.c_str());
    lua_createtable(L, 0, 0);
    return 1;
}

int AgentGetUpVec(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    push_vec3(L, rotate(world_transform(a).rot, {0, 1, 0}));
    return 1;
}

// luaAgentGetAnglesTo(agent, target [, offset]) 0x34f9f4: the target in the agent's frame
// (its world position + offset, its world rotation) as Polar -> yaw, pitch in degrees
int AgentGetAnglesTo(lua_State *L) {
    int n = lua_gettop(L);
    Agent *a = agent_arg(L, 1);
    Vec3 target, offset;
    pos_arg(L, 2, target);
    if (n > 2) pop_vec3(L, 3, offset);
    lua_settop(L, 0);
    if (!a) { lua_pushnumber(L, 0); lua_pushnumber(L, 0); return 2; }
    Transform t = world_transform(a);
    t.trans = t.trans + offset;
    Polar p = to_polar(to_local(t, target));
    lua_pushnumber(L, p.theta * kRadToDeg);
    lua_pushnumber(L, p.phi * kRadToDeg);
    return 2;
}

// luaAgentAttach(child, parent [, keepWorldTransform]) 0x3466a8 -> Node::AttachTo; with no third
// argument the world transform is kept (gettop < 3 -> true)
int AgentAttach(lua_State *L) {
    int n = lua_gettop(L);
    Agent *a = agent_arg(L, 1);
    Agent *p = agent_arg(L, 2);
    bool keep = n < 3 || lua_toboolean(L, 3);
    lua_settop(L, 0);
    if (a) attach(a, p, keep);
    return 0;
}
// luaAgentAttachToNode 0x34581c (agent, parent, node, keep world = true): Node::AttachTo the
// parent's child node of that name (a bone of its skeleton). fxcontainer.lua puts effects on a
// character's bone this way (keep world false). The renderer places the agent at the bone's pose
// (Agent::attach_node, as the chores' mAttachToNode), the scripts see it where that bone stood in the
// last picture (world_transform_on_bone); with keep world, the world transform is kept
// relative to the parent agent, not to the bone (not measured).
int AgentAttachToNode(lua_State *L) {
    int n = lua_gettop(L);
    Agent *a = agent_arg(L, 1);
    Agent *p = agent_arg(L, 2);
    std::string node = lua_isstring(L, 3) ? lua_tostring(L, 3) : "";
    bool keep = n < 4 || lua_toboolean(L, 4);
    lua_settop(L, 0);
    if (a && p && !node.empty()) {
        attach(a, p, keep);
        a->attach_node = crc64(node);
    }
    return 0;
}
int AgentDetach(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a) attach(a, nullptr, true);
    return 0;
}
int AgentGetParent(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    sm(L).push_agent(L, a ? a->parent : nullptr);
    return 1;
}
// AgentGetParentNode: the parent's skeleton node the agent hangs on (a Symbol), nil when none
// (the real game: MonkeyA on LeChuckDemon's node through the opening, tests/oracle/monkey.txt)
int AgentGetParentNode(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a && a->parent && a->attach_node) sm(L).push_symbol(L, a->attach_node);
    else lua_pushnil(L);
    return 1;
}
// AgentGetAttachments: {1 = child, ...}
int AgentGetAttachments(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    lua_createtable(L, 0, 0);
    if (a)
        for (size_t i = 0; i < a->children.size(); i++) {
            lua_pushinteger(L, (lua_Integer)i + 1);
            sm(L).push_agent(L, a->children[i]);
            lua_settable(L, 1);
        }
    return 1;
}

// ---- cameras -------------------------------------------------------------------------------

Camera *camera_arg(lua_State *L, int idx) {
    Agent *a = agent_arg(L, idx);
    return a ? a->camera.get() : nullptr;
}

// luaSceneGetCamera / luaAgentGetCamera: the agent of the scene's view camera
int SceneGetCamera(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    Camera *c = s ? s->view_camera() : nullptr;
    sm(L).push_agent(L, c ? c->agent : nullptr);
    return 1;
}

// CameraPush (0x355384): on top of the camera's scene's list; CameraPop removes it;
// CameraActivate (Scene::SetViewCamera) makes it the scene's camera - here: moved to the top.
int CameraPush(lua_State *L) {
    Camera *c = camera_arg(L, 1);
    lua_settop(L, 0);
    if (c && c->agent->scene) {
        auto &v = c->agent->scene->cameras;
        v.insert(v.begin(), c);
        sm(L).camera_changed(c->agent->scene);
    }
    return 0;
}
int CameraPop(lua_State *L) {
    Camera *c = camera_arg(L, 1);
    lua_settop(L, 0);
    if (c && c->agent->scene) {
        auto &v = c->agent->scene->cameras;
        for (size_t i = 0; i < v.size(); i++) if (v[i] == c) { v.erase(v.begin() + i); break; }
        sm(L).camera_changed(c->agent->scene);
    }
    return 0;
}
int CameraActivate(lua_State *L) {
    Camera *c = camera_arg(L, 1);
    lua_settop(L, 0);
    if (c && c->agent->scene) {
        auto &v = c->agent->scene->cameras;
        for (size_t i = 0; i < v.size(); i++) if (v[i] == c) { v.erase(v.begin() + i); break; }
        v.insert(v.begin(), c);
        sm(L).camera_changed(c->agent->scene);
    }
    return 0;
}
int CameraGetFOV(lua_State *L) {
    Camera *c = camera_arg(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, c ? c->fov : 0);
    return 1;
}
int CameraSetFOV(lua_State *L) {
    Camera *c = camera_arg(L, 1);
    float f = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->fov = c->base_fov = f;   // (its own value from now on)
    return 0;
}

// luaCameraGetScreenPosFromWorldPos(camera, pos) -> {x, y, z} (Camera::WorldPosToViewportPos)
int CameraGetScreenPosFromWorldPos(lua_State *L) {
    Camera *c = camera_arg(L, 1);
    Vec3 p;
    pos_arg(L, 2, p);
    lua_settop(L, 0);
    if (!c) { lua_pushnil(L); return 1; }
    push_vec3(L, world_to_viewport(*c, p, world(L).viewport_w, world(L).viewport_h));
    return 1;
}

// luaAgentGetScreenPos(agent) 0x34c154: the agent's position through its scene's view camera;
// without a camera a fixed vector (taken as (0, 0, 0))
int AgentGetScreenPos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    Camera *c = a->scene ? a->scene->view_camera() : nullptr;
    if (!c) { push_vec3(L, {}); return 1; }
    push_vec3(L, world_to_viewport(*c, pick_transform(a).trans, world(L).viewport_w, world(L).viewport_h));
    return 1;
}


// luaSceneGetSelectableAgentsInCamera(scene, camera) 0x39cb44: {1 = agent, ...} - the selectable
// objects (module_selectable.prop: "Game Selectable", "Extents Min/Max") of agents in that scene
// that are not hidden and whose box the camera sees
int SceneGetSelectableAgentsInCamera(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    Camera *c = camera_arg(L, 2);
    lua_settop(L, 0);
    lua_createtable(L, 0, 0);
    if (!s || !c) return 1;
    World &w = world(L);
    int i = 1;
    for (auto &up : s->agents) {
        Agent *a = up.get();
        if (a->hidden) continue;
        if (!a->props->has_parent("module_selectable.prop", w.props())) continue;
        if (!game_selectable(w, a)) continue;
        Vec3 mn, mx;
        if (!agent_box(w, a, mn, mx)) continue;
        if (!box_visible(*c, mn, mx, pick_transform(a), w.viewport_w, w.viewport_h)) continue;
        lua_pushinteger(L, i++);
        sm(L).push_agent(L, a);
        lua_settable(L, 1);
    }
    return 1;
}

// luaAgentIsOnScreen: the agent's box (or position) inside its scene's view camera
int AgentIsOnScreen(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    Camera *c = a && a->scene ? a->scene->view_camera() : nullptr;
    bool on = false;
    if (a && c) {
        World &w = world(L);
        Vec3 mn, mx;
        if (!agent_box(w, a, mn, mx)) { mn = {}; mx = {}; }
        on = box_visible(*c, mn, mx, pick_transform(a), w.viewport_w, w.viewport_h);
    }
    lua_pushboolean(L, on);
    return 1;
}

// GetViewportDimensions / DeviceToViewport: the logical viewport (iPad 1024 x 768)
int GetViewportDimensions(lua_State *L) {
    // luaGetViewportDimensions 0x382b9c: {x = width, y = height, z = 0} of the logical viewport
    lua_settop(L, 0);
    push_vec3(L, {(float)world(L).viewport_w, (float)world(L).viewport_h, 0});
    return 1;
}

// luaGetDeviceDimensions 0x382a78: the window's size the same way (swapped for portrait device
// orientations on the iPad); the port's screen is landscape: the viewport's size
int GetDeviceDimensions(lua_State *L) {
    lua_settop(L, 0);
    push_vec3(L, {(float)world(L).viewport_w, (float)world(L).viewport_h, 0});
    return 1;
}

}  // namespace

const ApiFunction kApiNode[] = {
    {"AgentGetPos", AgentGetPos},
    {"AgentGetWorldPos", AgentGetWorldPos},
    {"AgentSetPos", AgentSetPos},
    {"AgentSetWorldPos", AgentSetWorldPos},
    {"AgentGetRot", AgentGetRot},
    {"AgentSetRot", AgentSetRot},
    {"AgentGetWorldRot", AgentGetWorldRot},
    {"AgentSetWorldRot", AgentSetWorldRot},
    {"AgentGetForwardVec", AgentGetForwardVec},
    {"AgentGetRightVec", AgentGetRightVec},
    {"VectorProject", VectorProject},
    {"AgentRotateToLocal", AgentRotateToLocal},
    {"AgentRotateToWorld", AgentRotateToWorld},
    {"ShaderOverrideTexture", ShaderOverrideTexture},
    {"ShaderOverrideAllTextures", ShaderOverrideAllTextures},
    {"AgentGetUpVec", AgentGetUpVec},
    {"AgentGetAnglesTo", AgentGetAnglesTo},
    {"AgentAttach", AgentAttach},
    {"AgentAttachToNode", AgentAttachToNode},
    {"AgentDetach", AgentDetach},
    {"AgentGetParent", AgentGetParent},
    {"AgentGetParentNode", AgentGetParentNode},
    {"AgentGetAttachments", AgentGetAttachments},
    {"SceneGetCamera", SceneGetCamera},
    {"AgentGetCamera", SceneGetCamera},
    {"CameraPush", CameraPush},
    {"CameraPop", CameraPop},
    {"CameraActivate", CameraActivate},
    {"CameraGetFOV", CameraGetFOV},
    {"CameraSetFOV", CameraSetFOV},
    {"CameraGetScreenPosFromWorldPos", CameraGetScreenPosFromWorldPos},
    {"AgentGetScreenPos", AgentGetScreenPos},
    {"SceneGetSelectableAgentsInCamera", SceneGetSelectableAgentsInCamera},
    {"AgentIsOnScreen", AgentIsOnScreen},
    {"GetViewportDimensions", GetViewportDimensions},
    {"GetDeviceDimensions", GetDeviceDimensions},
    {nullptr, nullptr},
};

}  // namespace tt
