// Script API: agents and scenes (iPad LuaAgent.cpp, LuaScene.cpp, LuaEngine.cpp).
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

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

Scene *scene_arg(lua_State *L, int idx) {
    if (lua_isstring(L, idx)) {
        std::string n = lua_tostring(L, idx);
        if (lower(n).find(".scene") == std::string::npos) n += ".scene";
        return sm(L).world().find_scene(n);
    }
    if (ScriptObj *o = sm(L).object_at(L, idx)) {
        if (o->kind == ScriptObj::SceneObj) return static_cast<Scene *>(o->ptr);
        if (o->kind == ScriptObj::AgentObj && o->ptr) return static_cast<Agent *>(o->ptr)->scene;
    }
    return nullptr;
}

// luaAgentFind 0x344954: AgentFind(name) -> agent or nil
int AgentFind(lua_State *L) {
    const char *name = lua_tostring(L, 1);
    lua_settop(L, 0);
    Agent *a = name ? sm(L).world().find_agent(std::string(name)) : nullptr;
    sm(L).push_agent(L, a);
    return 1;
}

int AgentExists(lua_State *L) {
    const char *name = lua_tostring(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, name && sm(L).world().find_agent(std::string(name)) != nullptr);
    return 1;
}

// luaAgentGetName 0x342318
int AgentGetName(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a) lua_pushstring(L, a->name.c_str());
    else lua_pushnil(L);
    return 1;
}

// luaAgentGetProperties 0x34ddf0
int AgentGetProperties(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a) sm(L).push_props(L, a->props);
    else lua_pushnil(L);
    return 1;
}

// luaAgentSetProperty 0x34b998: AgentSetProperty(agent, key, value)
int AgentSetProperty(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    uint64_t crc;
    std::string name;
    if (a && symbol_arg(L, 2, crc, &name)) {
        const PropertySet::Key *k = a->props->find(crc, sm(L).world().props());
        MetaValue v = k ? k->value : default_value(infer_type(L, 3));
        if (!v.type.empty() && to_value(L, 3, v)) {
            a->props->set(crc, v);
            if (PropertySet::Key *lk = a->props->find_local(crc)) if (lk->name.empty()) lk->name = name;
        }
    }
    lua_settop(L, 0);
    return 0;
}

int AgentGetProperty(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    uint64_t crc;
    bool ok = symbol_arg(L, 2, crc);
    lua_settop(L, 0);
    const PropertySet *owner = nullptr;
    const PropertySet::Key *k = a && ok ? a->props->find(crc, sm(L).world().props(), &owner) : nullptr;
    if (k) push_key(L, const_cast<PropertySet *>(owner), *k);
    else lua_pushnil(L);
    return 1;
}

// luaAgentHide 0x34e118: AgentHide(agent, hide [, children])
// luaAgentHide(agent, hide, children = false) 0x34e118: Agent::SetHidden; with the third argument
// Agent::HideChildren 0x31c1ec too (down the node tree). Agent::SetVisibile 0x31c078 writes the
// run-time "Runtime: Visible" key, and for the scene's own agent hides the scene (Scene::SetHidden).
void hide_children(Agent *a, bool hide, int depth = 0) {
    if (depth > 64) return;
    for (Agent *c : a->children) {
        set_agent_hidden(c, hide);
        hide_children(c, hide, depth + 1);
    }
}

int AgentHide(lua_State *L) {
    int n = lua_gettop(L);
    Agent *a = agent_arg(L, 1);
    bool hide = lua_toboolean(L, 2);
    bool children = n >= 3 && lua_toboolean(L, 3);
    lua_settop(L, 0);
    if (a) {
        set_agent_hidden(a, hide);
        if (children) hide_children(a, hide);
    }
    return 0;
}

int AgentIsHidden(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, a && a->hidden);
    return 1;
}

// luaAgentSetSelectable 0x346a98: writes the agent's "Game Selectable" (selection.cpp)
int AgentSetSelectable(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    bool on = lua_toboolean(L, 2);
    lua_settop(L, 0);
    if (a) set_game_selectable(a, on);
    return 0;
}

int AgentGetScene(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    sm(L).push_scene(L, a ? a->scene : nullptr);
    return 1;
}

// luaEngineAddOnAgentSetupCallback 0x3719e8: a function called with every new agent
int EngineAddOnAgentSetupCallback(lua_State *L) {
    if (lua_isfunction(L, 1)) sm(L).add_agent_setup_callback(L, 1);
    lua_settop(L, 0);
    return 0;
}

// luaSceneOpen 0x3995cc: SceneOpen(scene [, function [, argument]]) - the script string is
// "function()" or "function(\"argument\")" (or "<scene name>()"), unless it has a '(' already.
int SceneOpen(lua_State *L) {
    int n = lua_gettop(L);
    std::string scene = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    size_t dot = scene.rfind('.');
    if (dot == std::string::npos || lower(scene.substr(dot)) != ".scene")
        scene = (dot == std::string::npos ? scene : scene.substr(0, dot)) + ".scene";
    std::string script;
    if (n < 2) {
        script = scene.substr(0, scene.rfind('.')) + "()";
    } else if (lua_isstring(L, 2)) {
        script = lua_tostring(L, 2);
        bool has_paren = script.find('(') != std::string::npos;
        if (n > 2 && lua_isstring(L, 3)) script += std::string("(\"") + lua_tostring(L, 3) + "\")";
        else if (!has_paren) script += "()";
    }
    lua_settop(L, 0);
    sm(L).world().request_open(scene, script);
    return 0;
}

int SceneAdd(lua_State *L) {
    int n = lua_gettop(L);
    std::string scene = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    if (lower(scene).find(".scene") == std::string::npos) scene += ".scene";
    std::string script;
    if (n >= 2 && lua_isstring(L, 2)) {
        script = lua_tostring(L, 2);
        if (script.find('(') == std::string::npos) script += "()";
    }
    lua_settop(L, 0);
    sm(L).world().request_add(scene, script);
    return 0;
}

int SceneRemove(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    if (s) sm(L).world().request_remove(s->name);
    return 0;
}

// luaSceneFind 0x399fb4
int SceneFind(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    sm(L).push_scene(L, s);
    return 1;
}

// luaSceneGetSceneAgent 0x39afb4
int SceneGetSceneAgent(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    sm(L).push_agent(L, s ? s->scene_agent : nullptr);
    return 1;
}

int SceneGetName(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    if (s) lua_pushstring(L, s->name.c_str());
    else lua_pushnil(L);
    return 1;
}

int SceneHide(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    bool hide = lua_toboolean(L, 2);
    lua_settop(L, 0);
    // The scene's own agent goes with it: in the real game SceneHide(ui_inventory) left its agent
    // hidden and its "Runtime: Visible" false (oracle invhidden.txt), and the inventory tab's
    // ui_inventory_rollreveal_on.chore keys that agent's "Runtime: Visible" true, which shows the
    // scene again (8339 there). With the agent left visible, the key changed nothing here and the
    // inventory scene stayed hidden for good: the open inventory was never drawn (on the
    // Vita the inventory did not work as intended). TOMI_SCENEHIDE_SCENE_ONLY=1: the old way.
    static const bool scene_only = getenv("TOMI_SCENEHIDE_SCENE_ONLY") != nullptr;
    if (s && s->scene_agent && !scene_only) set_agent_hidden(s->scene_agent, hide);   // (also sets s->hidden)
    if (s) s->hidden = hide;
    if (s && getenv("TOMI_SCENE_HIDE_LOG")) plat_log(PLAT_LOG_INFO, "SceneHide %s %d", s->name.c_str(), (int)hide);   // debug
    return 0;
}

int SceneIsHidden(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, s && s->hidden);
    return 1;
}

// luaSceneGetAgents: {1 = agent, 2 = agent, ...} (agents that exist)
int SceneGetAgents(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    lua_createtable(L, 0, 0);
    if (s) {
        int i = 1;
        for (auto &a : s->agents) {
            lua_pushinteger(L, i++);
            sm(L).push_agent(L, a.get());
            lua_settable(L, 1);
        }
    }
    return 1;
}

// luaSceneGetActiveSceneNames([worldNames]) -> {1 = name, ...} in opening order (Scene::GetName:
// the scene's mName)
int SceneGetActiveSceneNames(lua_State *L) {
    lua_settop(L, 0);
    lua_createtable(L, 0, 0);
    int i = 1;
    for (auto &sc : sm(L).world().scenes()) {
        lua_pushinteger(L, i++);
        lua_pushstring(L, sc->own_name.c_str());
        lua_settable(L, 1);
    }
    return 1;
}

// luaSceneGetBottomScene: the first scene opened (Scene::GetBottomScene)
int SceneGetBottomScene(lua_State *L) {
    lua_settop(L, 0);
    sm(L).push_scene(L, sm(L).world().bottom_scene());
    return 1;
}

// luaSceneIsActive: Scene::IsActiveScene (0x3219a8) - the scene is open (in the active list)
int SceneIsActive(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, s != nullptr);
    return 1;
}

// luaAgentCreate(name, props [, position, rotation, scene, hidden, ...]) -> agent
// (Scene::CreateAgent; the scene defaults to the bottom scene; rotation as Euler degrees,
// Quaternion::SetEuler).
int AgentCreate(lua_State *L) {
    int n = lua_gettop(L);
    const char *name = lua_tostring(L, 1);
    PropertySet *props = props_arg(L, 2);
    Scene *s = n >= 5 ? scene_arg(L, 5) : nullptr;
    bool hidden = n >= 6 && lua_toboolean(L, 6);
    std::string nm = name ? name : "";
    Vec3 pos, euler;
    bool has_pos = pop_vec3(L, 3, pos), has_rot = pop_vec3(L, 4, euler);
    lua_settop(L, 0);
    if (!s) s = sm(L).world().bottom_scene();
    Agent *a = nm.empty() ? nullptr : sm(L).world().create_agent(s, nm, props);
    if (!a) {
        plat_log(PLAT_LOG_WARN, "ScriptError: Unable to create agent \"%s\"", nm.c_str());
        lua_pushnil(L);
        return 1;
    }
    a->hidden = hidden;
    // the sixth argument is the agent's start visibility (the real game: inventory.lua creates
    // ui_inventory_cursor with true; it reports "Scene: Start Visibility" false and stays hidden).
    // setup_agents makes "Runtime: Visible" from it - without the key the agent came out visible.
    if (a->props && n >= 6) {
        MetaValue b;
        b.kind = MetaValue::Bool;
        b.type = "bool";
        b.i = !hidden;
        a->props->set(crc64("Scene: Start Visibility"), b);
    }
    if (has_pos) a->local.trans = pos;
    if (has_rot) a->local.rot = from_euler(euler.x * kDegToRad, euler.y * kDegToRad, euler.z * kDegToRad);
    std::vector<Agent *> fresh = sm(L).world().take_new_agents();
    sm(L).world().setup_agents(fresh);
    sm(L).setup_new_agents(fresh);
    sm(L).push_agent(L, a);
    return 1;
}

// luaAgentHasProperty(agent, key) 0x34cb98: the key in the agent's properties or a parent
int AgentHasProperty(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    uint64_t crc;
    bool ok = symbol_arg(L, 2, crc);
    lua_settop(L, 0);
    lua_pushboolean(L, a && ok && a->props->find(crc, sm(L).world().props()) != nullptr);
    return 1;
}

}  // namespace

const ApiFunction kApiAgent[] = {
    {"AgentHasProperty", AgentHasProperty},
    {"AgentCreate", AgentCreate},
    {"AgentFind", AgentFind},
    {"AgentExists", AgentExists},
    {"AgentGetName", AgentGetName},
    {"AgentGetProperties", AgentGetProperties},
    {"AgentSetProperty", AgentSetProperty},
    {"AgentGetProperty", AgentGetProperty},
    {"AgentHide", AgentHide},
    {"AgentIsHidden", AgentIsHidden},
    {"AgentSetSelectable", AgentSetSelectable},
    {"AgentGetScene", AgentGetScene},
    {"EngineAddOnAgentSetupCallback", EngineAddOnAgentSetupCallback},
    {nullptr, nullptr},
};

const ApiFunction kApiScene[] = {
    {"SceneOpen", SceneOpen},
    {"SceneAdd", SceneAdd},
    {"SceneRemove", SceneRemove},
    {"SceneFind", SceneFind},
    {"SceneGetSceneAgent", SceneGetSceneAgent},
    {"SceneGetName", SceneGetName},
    {"SceneHide", SceneHide},
    {"SceneIsHidden", SceneIsHidden},
    {"SceneGetAgents", SceneGetAgents},
    {"SceneIsActive", SceneIsActive},
    {"SceneGetBottomScene", SceneGetBottomScene},
    {"SceneGetActiveSceneNames", SceneGetActiveSceneNames},
    {nullptr, nullptr},
};

}  // namespace tt
