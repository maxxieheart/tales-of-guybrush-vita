// Input maps, the cursor and picking (iPad luaInputMapper* 0x376abc..0x3781d8, luaCursor*
// 0x35dbe4..0x35f3f4, luaAgentAtScreenPos 0x344c44, luaAgentLocalToWorld 0x34b3d8,
// luaAgentGetSelectionScreenPos 0x34d43c). The input system itself: src/engine/input/.
#include <cmath>
#include <cstdlib>
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "input/input.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

bool agent_box(World &w, Agent *a, Vec3 &mn, Vec3 &mx);   // api_node.cpp
Vec3 viewport_to_dir(const Camera &c, float vx, float vy, int w, int h);   // scene/selection.cpp

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }
InputSystem &input(lua_State *L) { return input_system(sm(L)); }

// GetResourceHandle<InputMapper>: a file name or a resource object
InputSystem::Map *map_arg(lua_State *L, int idx) {
    std::string name;
    if (lua_type(L, idx) == LUA_TSTRING) name = lua_tostring(L, idx);
    else if (ScriptObj *o = sm(L).object_at(L, idx)) name = o->name;
    return name.empty() ? nullptr : input(L).map(name, sm(L));
}

// PopVector2: {x, y}
bool vec2_arg(lua_State *L, int idx, float &x, float &y) {
    if (!lua_istable(L, idx)) return false;
    lua_getfield(L, idx, "x"); x = (float)lua_tonumber(L, -1);
    lua_getfield(L, idx, "y"); y = (float)lua_tonumber(L, -1);
    lua_pop(L, 2);
    return true;
}

// InputMapperActivate(imap, on = true)
int InputMapperActivate(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    bool on = lua_gettop(L) < 2 || lua_toboolean(L, 2);
    lua_settop(L, 0);
    input(L).set_active(m, on, sm(L));
    return 0;
}

int InputMapperDeactivate(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    lua_settop(L, 0);
    input(L).set_active(m, false, sm(L));
    return 0;
}

int InputMapperDeactivateAll(lua_State *L) {
    lua_settop(L, 0);
    input(L).deactivate_all(sm(L));
    return 0;
}

int InputMapperIsActive(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, m && m->active);
    return 1;
}

// InputMapperAddEvent(imap, code, type, function name, controller override = -1)
int InputMapperAddEvent(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    int code = (int)lua_tonumber(L, 2), type = (int)lua_tonumber(L, 3);
    const char *fn = lua_tostring(L, 4);
    int ctl = lua_gettop(L) >= 5 ? (int)lua_tonumber(L, 5) : -1;
    lua_settop(L, 0);
    if (m && fn) m->events.push_back({code, type, fn, ctl});
    return 0;
}

// InputMapperDeleteEvent(imap, index): the mapping at that position (0 based)
int InputMapperDeleteEvent(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    int i = (int)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (m && i >= 0 && i < (int)m->events.size()) m->events.erase(m->events.begin() + i);
    return 0;
}

int InputMapperClear(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    lua_settop(L, 0);
    if (m) m->events.clear();
    return 0;
}

// InputMapperAddHandler(imap, table) / RemoveHandler(imap, table)
int InputMapperAddHandler(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    if (m && lua_istable(L, 2)) {
        lua_pushvalue(L, 2);
        m->handlers.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    }
    lua_settop(L, 0);
    return 0;
}

int InputMapperRemoveHandler(lua_State *L) {
    InputSystem::Map *m = map_arg(L, 1);
    if (m && lua_istable(L, 2))
        for (size_t i = 0; i < m->handlers.size(); i++) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, m->handlers[i]);
            bool same = lua_rawequal(L, -1, 2) != 0;
            lua_pop(L, 1);
            if (same) {
                luaL_unref(L, LUA_REGISTRYINDEX, m->handlers[i]);
                m->handlers.erase(m->handlers.begin() + i);
                break;
            }
        }
    lua_settop(L, 0);
    return 0;
}

// InputMapperQueueEvent(code, type, agent = nil, controller = 0): at the cursor; codes 1..1026
int InputMapperQueueEvent(lua_State *L) {
    int n = lua_gettop(L);
    int code = (int)lua_tonumber(L, 1), type = (int)lua_tonumber(L, 2);
    Agent *a = n >= 3 ? agent_arg(L, 3) : nullptr;
    int ctl = n >= 4 ? (int)lua_tointeger(L, 4) : 0;
    lua_settop(L, 0);
    if (code - 1u < 0x402u) input(L).queue(code, type, NAN, NAN, a ? a->name : "", ctl);
    return 0;
}

// luaInputPCIsVKeyPressed(vk) 0x376a2c: WinVKeyToInputCode 0x41b4f8 (VK 1 / 2 / 4, the mouse
// buttons -> 768 / 769 / 770; keys keep their code), then whether the device holds it
int InputPCIsVKeyPressed(lua_State *L) {
    int vk = (int)lua_tonumber(L, 1);
    lua_settop(L, 0);
    int code = vk == 1 ? 768 : vk == 2 ? 769 : vk == 4 ? 770 : vk;
    lua_pushboolean(L, input(L).held(code));
    return 1;
}

// luaInputPCMouseButtonsAreSwapped 0x3769ac: false on the iPad
int InputPCMouseButtonsAreSwapped(lua_State *L) {
    lua_settop(L, 0);
    lua_pushboolean(L, 0);
    return 1;
}

int InputMapperGetActiveMapperNames(lua_State *L) {
    lua_settop(L, 0);
    lua_createtable(L, 0, 0);
    int i = 1;
    for (const auto &n : input(L).active_names()) {
        lua_pushstring(L, n.c_str());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

// luaAgentIsUnderCursor(agent) 0x3431dc -> GameWindow::IsAgentUnderCursor 0x335c24 ->
// IsAgentUnderDevicePos 0x3355b8: the agent's own Selectable beneath the cursor (not only the
// topmost one). ui.lua's tab thread slides the inventory tab out (ui_inventory_arrowExpand) when
// the cursor is over ui_main_inventoryTrigger at the right edge; unported, it returned nothing.
int AgentIsUnderCursor(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, a && agent_beneath_viewport(sm(L).world(), a, input(L).cursor_x(), input(L).cursor_y()));
    return 1;
}

// CursorGetPos(cursor = 0): {x, y, 0} relative to the screen
int CursorGetPos(lua_State *L) {
    lua_settop(L, 0);
    push_vec3(L, {input(L).cursor_x(), input(L).cursor_y(), 0});
    return 1;
}

// CursorSetPos({x, y}, cursor = 0)
int CursorSetPos(lua_State *L) {
    float x, y;
    if (vec2_arg(L, 1, x, y)) input(L).set_cursor(x, y);
    lua_settop(L, 0);
    return 0;
}

int CursorSetAtScreenCenter(lua_State *L) {
    lua_settop(L, 0);
    input(L).set_cursor(0.5f, 0.5f);
    return 0;
}

// CursorGetAgent(cursor = 0): the agent under the cursor (as last processed)
int CursorGetAgent(lua_State *L) {
    lua_settop(L, 0);
    Agent *a = input(L).hover().empty() ? nullptr : sm(L).world().find_agent(input(L).hover());
    if (a) sm(L).push_agent(L, a);
    else lua_pushnil(L);
    return 1;
}

int CursorIsEnabled(lua_State *L) {
    lua_settop(L, 0);
    lua_pushboolean(L, 1);
    return 1;
}

// AgentAtScreenPos({x, y}): the game-selectable agent there, or nil
int AgentAtScreenPos(lua_State *L) {
    float x = 0, y = 0;
    vec2_arg(L, 1, x, y);
    lua_settop(L, 0);
    Agent *a = agent_at_viewport(sm(L).world(), x, y, true);
    if (a) sm(L).push_agent(L, a);
    else lua_pushnil(L);
    return 1;
}

// AgentLocalToWorld(agent, {x, y, z}): the point in the agent's frame, in world space
int AgentLocalToWorld(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    Vec3 p;
    pop_vec3(L, 2, p);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    Transform t = world_transform(a);
    push_vec3(L, rotate(t.rot, p) + t.trans);
    return 1;
}

// AgentGetSelectionScreenPos(agent): the viewport position of its selection box's centre (of the
// agent's origin when it has no box); (0, 0, 0) without a camera
int AgentGetSelectionScreenPos(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (!a) { lua_pushnil(L); return 1; }
    World &w = sm(L).world();
    Camera *c = a->scene ? a->scene->view_camera() : nullptr;
    if (!c) { push_vec3(L, {}); return 1; }
    Transform t = pick_transform(a);
    Vec3 p = t.trans, mn, mx;
    if (a->props->has_parent("module_selectable.prop", w.props()) && agent_box(w, a, mn, mx))
        p = rotate(t.rot, (mn + mx) * 0.5f) + t.trans;
    push_vec3(L, world_to_viewport(*c, p, w.viewport_w, w.viewport_h));
    return 1;
}

// AgentGetSelectionCenter(agent, world = false): the centre of its selection box, in the agent's
// frame or (true) in world space; nil when it is not selectable
int AgentGetSelectionCenter(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    bool global = lua_gettop(L) == 2 && lua_toboolean(L, 2);
    lua_settop(L, 0);
    World &w = sm(L).world();
    Vec3 mn, mx;
    if (!a || !a->props->has_parent("module_selectable.prop", w.props()) || !agent_box(w, a, mn, mx)) {
        lua_pushnil(L);
        return 1;
    }
    Vec3 c = (mn + mx) * 0.5f;
    if (global) {
        Transform t = pick_transform(a);
        c = rotate(t.rot, c) + t.trans;
    }
    push_vec3(L, c);
    return 1;
}

// AgentGetPixelScale(agent) 0x348cf8 -> Camera::GetPixelScale(world pos) 0x8c5ec:
// tan(hfov / 2) * depth * 0.2 (hfov from Camera::GetAdjustedFOV: vfov * aspect; depth: the agent's
// z in the camera's frame); 1 without a view camera
int AgentGetPixelScale(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    Camera *c = a && a->scene ? a->scene->view_camera() : nullptr;
    if (!c) { lua_pushnumber(L, 1); return 1; }
    World &w = sm(L).world();
    Vec3 p = to_local(world_transform(c->agent), world_transform(a).trans);
    float vfov = c->fov / 1.3333333730697632f * kDegToRad;
    float hfov = vfov * ((float)w.viewport_w / (float)w.viewport_h);
    lua_pushnumber(L, std::tan(hfov * 0.5f) * p.z * 0.2f);
    return 1;
}

// luaAgentSetWorldPosFromScreenPos(agent, {x, y}, depth) 0x34b11c ->
// LuaHelperFunc_GetWorldPosFromScreenPos 0x341e00 -> Camera::ScreenPosToViewportPos 0x8b338: the
// point under the screen position (0..1) at a depth in front of the agent's scene camera
// ((w/2 - x) z / f, (h/2 - y) z / f, z) in the camera's frame. Without the depth: the agent's
// own depth from the camera (the original's default reads a camera value - approximate).
int AgentSetWorldPosFromScreenPos(lua_State *L) {
    int n = lua_gettop(L);
    Agent *a = agent_arg(L, 1);
    float x = 0, y = 0;
    vec2_arg(L, 2, x, y);
    float depth = n >= 3 ? (float)lua_tonumber(L, 3) : -1;
    lua_settop(L, 0);
    Camera *c = a && a->scene ? a->scene->view_camera() : nullptr;
    if (!c) return 0;
    World &w = sm(L).world();
    Transform ct = world_transform(c->agent);
    if (depth <= 0) depth = to_local(ct, world_transform(a).trans).z;
    if (depth <= 0) depth = c->near_clip > 0 ? c->near_clip : 1;
    Vec3 dir = viewport_to_dir(*c, x, y, w.viewport_w, w.viewport_h);   // camera z = 1
    set_world_position(a, ct.trans + dir * depth);
    return 0;
}

}  // namespace

extern const ApiFunction kApiInput[] = {
    {"AgentSetWorldPosFromScreenPos", AgentSetWorldPosFromScreenPos},
    {"AgentGetSelectionCenter", AgentGetSelectionCenter},
    {"AgentGetPixelScale", AgentGetPixelScale},
    {"InputMapperActivate", InputMapperActivate},
    {"InputMapperDeactivate", InputMapperDeactivate},
    {"InputMapperDeactivateAll", InputMapperDeactivateAll},
    {"InputMapperIsActive", InputMapperIsActive},
    {"InputMapperAddEvent", InputMapperAddEvent},
    {"InputMapperDeleteEvent", InputMapperDeleteEvent},
    {"InputMapperClear", InputMapperClear},
    {"InputMapperAddHandler", InputMapperAddHandler},
    {"InputMapperRemoveHandler", InputMapperRemoveHandler},
    {"InputMapperQueueEvent", InputMapperQueueEvent},
    {"InputMapperGetActiveMapperNames", InputMapperGetActiveMapperNames},
    {"InputPCIsVKeyPressed", InputPCIsVKeyPressed},
    {"InputPCMouseButtonsAreSwapped", InputPCMouseButtonsAreSwapped},
    {"AgentIsUnderCursor", AgentIsUnderCursor},
    {"CursorGetPos", CursorGetPos},
    {"CursorSetPos", CursorSetPos},
    {"CursorSetAtScreenCenter", CursorSetAtScreenCenter},
    {"CursorGetAgent", CursorGetAgent},
    {"CursorIsEnabled", CursorIsEnabled},
    {"AgentAtScreenPos", AgentAtScreenPos},
    {"AgentLocalToWorld", AgentLocalToWorld},
    {"AgentGetSelectionScreenPos", AgentGetSelectionScreenPos},
    {nullptr, nullptr},
};

}  // namespace tt
