// Script API functions the PC game's chapter 1 scripts call on paths that run, ported after a
// survey of every call site (the wiki, Script-API; RECON 2026-12-17). Addresses: the iPad
// build (out/survey/lua_api.tsv).
//
//   GetTextFileContents        credits.lua (the credits text)
//   ControllerSetContribution  sound.lua (ambience volume by distance)
//   ControllerSetScene         credits.lua (the credits music ends with its scene)
//   ContainerGetElementName    utilities.lua ContainerReplace (trigger.lua uses it)
//   ChoreGetAgents             camera.lua Camera_OnChange
//   PropertyIsLocal            inventory.lua
//   PropertyGetValuePropertySet fxcontainer.lua FXContainer_Init
//   SceneGetAgentSceneProps    game.lua Game_SetSceneDialog
//   AgentGetSceneProperties    finale.lua
//   MeshGetDiffuseTexture      agent.lua AgentOverrideTexture (button.lua)
//   ShaderSetLightGroup        fxcontainer.lua, inventory.lua
//   GarbageCollect             trigger.lua
//
// TOMI_NO_API_EXTRA=1 leaves them unregistered (the stubs answer nil, as before).
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "meta/meta.h"
#include "props/property_set.h"
#include "render/mesh.h"
#include "resource.h"
#include "scene/world.h"
#include "script_manager.h"
#include "script_value.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

Controller *controller_arg(lua_State *L, int idx) {
    if (ScriptObj *o = sm(L).object_at(L, idx))
        if (o->kind == ScriptObj::ControllerObj) return static_cast<Controller *>(o->ptr);
    return nullptr;
}

// GetResourceHandle<T>: a resource object or a file name
std::string resource_arg(lua_State *L, int idx, const char *ext) {
    std::string n;
    if (ScriptObj *o = sm(L).object_at(L, idx)) {
        if (o->kind == ScriptObj::ResourceObj) n = o->name;
    } else if (lua_isstring(L, idx)) {
        n = lua_tostring(L, idx);
    }
    if (!n.empty() && lower(n).find(ext) == std::string::npos) n += ext;
    return n;
}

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

// luaGetTextFileContents(name) 0x38476c: the whole text file, trailing line ends removed
// (String::Chomp); "" if there is no such file
int GetTextFileContents(lua_State *L) {
    std::string name = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    lua_settop(L, 0);
    std::string text;
    std::vector<uint8_t> buf;
    if (!name.empty() && sm(L).resources().exists(name) && sm(L).resources().load(name, buf)) {
        text.assign(buf.begin(), buf.end());
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    }
    lua_pushstring(L, text.c_str());
    return 1;
}

// luaControllerSetContribution(controller, value) 0x38c890: PlaybackController::SetContribution
int ControllerSetContribution(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float v = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->contribution = v;
    return 0;
}

// luaControllerSetScene(controller, scene) 0x38c35c: PlaybackController::SetScene - the controller
// belongs to the scene and stops when the scene closes (ScriptManager::forget_scene)
int ControllerSetScene(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    Scene *s = scene_arg(L, 2);
    lua_settop(L, 0);
    if (c && s) sm(L).controller_scenes[c->id] = s;
    return 0;
}

// luaContainerGetElementName(container, index) 0x35b480: the element's name - a map's key as
// text (a Symbol whose name is unknown: the Symbol itself, which ContainerInsertElement takes the
// same way), a list's index as text; "" when out of range
int ContainerGetElementName(lua_State *L) {
    ScriptObj *o = sm(L).object_at(L, 1);
    int i = (int)lua_tonumber(L, 2);
    MetaValue c;
    bool ok = false;
    if (o && o->kind == ScriptObj::ContainerObj && o->ptr) {
        auto *ps = static_cast<PropertySet *>(o->ptr);
        if (const PropertySet::Key *k = ps->find(o->crc, sm(L).world().props())) { c = k->value; ok = true; }
    }
    lua_settop(L, 0);
    if (!ok || i < 0) { lua_pushstring(L, ""); return 1; }
    if (c.kind == MetaValue::Pairs) {
        if ((size_t)i * 2 >= c.items.size()) { lua_pushstring(L, ""); return 1; }
        const MetaValue &k = c.items[2 * (size_t)i];
        if (k.kind == MetaValue::Sym) {
            if (const std::string *n = sm(L).symbol_name(k.sym())) lua_pushstring(L, n->c_str());
            else if (!k.s.empty()) lua_pushstring(L, k.s.c_str());
            else sm(L).push_symbol(L, k.sym());
        } else if (k.kind == MetaValue::Int) {
            lua_pushstring(L, std::to_string(k.i).c_str());
        } else if (k.kind == MetaValue::Float) {
            lua_pushnumber(L, k.f);
            lua_tostring(L, -1);
        } else {
            lua_pushstring(L, k.s.c_str());
        }
        return 1;
    }
    if ((size_t)i >= c.items.size()) { lua_pushstring(L, ""); return 1; }
    lua_pushstring(L, std::to_string(i).c_str());
    return 1;
}

// luaChoreGetAgents(chore) 0x35a3cc: Chore::GetAgentNames - a table {[0] = name, [1] = ...};
// nil if there is no such chore
int ChoreGetAgents(lua_State *L) {
    std::string name = resource_arg(L, 1, ".chore");
    lua_settop(L, 0);
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (name.empty() || !sm(L).resources().load(lower(name), buf) || !r.parse(buf.data(), buf.size(), "Chore", v)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 0);
    int t = lua_gettop(L), n = 0;
    if (const MetaValue *ags = v.member("mAgents"))
        for (const auto &ag : ags->items)
            if (const MetaValue *nm = ag.member("mAgentName")) {
                lua_pushinteger(L, n++);
                lua_pushstring(L, nm->s.c_str());
                lua_settable(L, t);
            }
    return 1;
}

// luaPropertyIsLocal(props, key) 0x3912d8: the key is found and comes from this set itself
// (PropertySet::GetPropertySetKeyIsRetrievedFrom == the set)
int PropertyIsLocal(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    bool ok = symbol_arg(L, 2, crc);
    lua_settop(L, 0);
    const PropertySet *owner = nullptr;
    bool local = ok && ps && ps->find(crc, sm(L).world().props(), &owner) && owner == ps;
    lua_pushboolean(L, local);
    return 1;
}

// luaPropertyGetValuePropertySet(props, key) 0x38f534: the set the key's value comes from (the
// set itself or the parent that has it); nil if the key is not there
int PropertyGetValuePropertySet(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    bool ok = symbol_arg(L, 2, crc);
    lua_settop(L, 0);
    const PropertySet *owner = nullptr;
    if (ok && ps && ps->find(crc, sm(L).world().props(), &owner) && owner)
        sm(L).push_props(L, const_cast<PropertySet *>(owner));
    else
        lua_pushnil(L);
    return 1;
}

// luaSceneGetAgentSceneProps(scene, agent or name) 0x39acf8: the agent's AgentInfo set from the
// scene file (Scene::FindAgentInfo -> GetAgentSceneProperties); nil if the scene has no such agent
int SceneGetAgentSceneProps(lua_State *L) {
    Scene *s = scene_arg(L, 1);
    std::string name;
    if (lua_isstring(L, 2)) name = lua_tostring(L, 2);
    else if (Agent *a = agent_arg(L, 2)) name = a->name;
    lua_settop(L, 0);
    PropertySet *found = nullptr;
    if (s && !name.empty()) {
        std::string want = lower(name);
        for (auto &a : s->agents)
            if (lower(a->name) == want) { found = a->scene_props; break; }
    }
    if (found) sm(L).push_props(L, found);
    else lua_pushnil(L);
    return 1;
}

// luaAgentGetSceneProperties(agent): Agent::GetSceneProperties - its AgentInfo set
int AgentGetSceneProperties(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a && a->scene_props) sm(L).push_props(L, a->scene_props);
    else lua_pushnil(L);
    return 1;
}

// luaMeshGetDiffuseTexture(mesh) 0x380970: the mesh's (first) diffuse texture as a resource;
// nil if there is none
int MeshGetDiffuseTexture(lua_State *L) {
    std::string name = resource_arg(L, 1, ".d3dmesh");
    lua_settop(L, 0);
    MeshData m;
    if (!name.empty() && load_mesh(sm(L).resources(), lower(name), m))
        for (const auto &set : m.sets)
            if (!set.diffuse.empty()) { sm(L).push_resource(L, set.diffuse); return 1; }
    lua_pushnil(L);
    return 1;
}

// luaShaderSetLightGroup(agent, group [, in scene properties = true]) 0x3a1ea0: every texture of
// the agent's mesh maps to `group` in its "Render Lighting Groups" (kept entries stay), written to
// the agent's scene properties (or, with false, its own) - so its parts are lit by that group's
// lights (Renderer::set_lights)
int ShaderSetLightGroup(lua_State *L) {
    int n = lua_gettop(L);
    Agent *a = agent_arg(L, 1);
    uint64_t group;
    std::string group_name;
    bool ok = symbol_arg(L, 2, group, &group_name);
    bool scene = n < 3 || lua_toboolean(L, 3);
    lua_settop(L, 0);
    if (!a || !ok) return 0;
    PropCache &cache = sm(L).world().props();
    std::string mesh;
    if (const PropertySet::Key *k = a->props ? a->props->find(crc64("D3D Mesh"), cache) : nullptr) mesh = k->value.s;
    MeshData m;
    if (mesh.empty() || !load_mesh(sm(L).resources(), lower(mesh), m)) return 0;
    PropertySet *ps = scene && a->scene_props ? a->scene_props : a->props;
    if (!ps) return 0;
    const uint64_t key = crc64("Render Lighting Groups");
    MetaValue map;
    if (const PropertySet::Key *k = ps->find(key, cache); k && k->value.kind == MetaValue::Pairs) map = k->value;
    map.kind = MetaValue::Pairs;
    map.type = "Map<Symbol,Symbol,std::less<Symbol>>";
    std::set<std::string> textures;
    for (const auto &s : m.sets)
        for (const std::string *t : {&s.diffuse, &s.lightmap, &s.bump, &s.env})
            if (!t->empty()) textures.insert(lower(*t));
    for (const std::string &t : textures) {
        uint64_t tc = crc64(t);
        bool done = false;
        for (size_t i = 0; i + 1 < map.items.size(); i += 2)
            if ((uint64_t)map.items[i].i == tc) { map.items[i + 1].i = (int64_t)group; done = true; }
        if (done) continue;
        MetaValue k, v;
        k.kind = v.kind = MetaValue::Sym;
        k.type = v.type = "Symbol";
        k.i = (int64_t)tc;
        k.s = t;
        v.i = (int64_t)group;
        v.s = group_name;
        map.items.push_back(k);
        map.items.push_back(v);
    }
    ps->set(key, map);
    return 0;
}

// luaGarbageCollect 0x382870: ScriptManager::GarbageCollect - a full Lua collection
int GarbageCollect(lua_State *L) {
    lua_settop(L, 0);
    lua_gc(L, LUA_GCCOLLECT, 0);
    return 0;
}

}  // namespace

const ApiFunction kApiExtra[] = {
    {"GetTextFileContents", GetTextFileContents},
    {"ControllerSetContribution", ControllerSetContribution},
    {"ControllerSetScene", ControllerSetScene},
    {"ContainerGetElementName", ContainerGetElementName},
    {"ChoreGetAgents", ChoreGetAgents},
    {"PropertyIsLocal", PropertyIsLocal},
    {"PropertyGetValuePropertySet", PropertyGetValuePropertySet},
    {"SceneGetAgentSceneProps", SceneGetAgentSceneProps},
    {"AgentGetSceneProperties", AgentGetSceneProperties},
    {"MeshGetDiffuseTexture", MeshGetDiffuseTexture},
    {"ShaderSetLightGroup", ShaderSetLightGroup},
    {"GarbageCollect", GarbageCollect},
    {nullptr, nullptr},
};

}  // namespace tt
