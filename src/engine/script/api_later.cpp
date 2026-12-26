// Script API functions that only chapters 2 - 5 call (the PC scripts of each chapter, surveyed
// 2026-12-21: the wiki, What-is-ported). Rules from the iPad build's functions (addresses:
// out/survey/lua_api.tsv), rewritten in our own words.
//
//   AgentCollide                        ch. 2 map.lua, ch. 5 episode.lua
//   AgentGetWalkAnimatorIdleController  ch. 3 / 5 finale.lua
//   ShaderHideTexture                   ch. 4 episode.lua
//   DialogJumpToBranch                  ch. 5 crossroadsswordfight.lua
//   PropertyImportKeyValues             ch. 5 episode.lua
//
// TOMI_NO_API_LATER=1 leaves them unregistered (stubs answering nil).
#include <set>
#include <string>

#include "dialog/dialog_manager.h"
#include "meta/meta.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "script_manager.h"
#include "script_value.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace tt {

bool agents_overlap(World &w, Agent *a, Agent *b);   // scene/triggers.cpp

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

// luaAgentCollide 0x3450ac: AgentCollide(agent, agent) -> whether their boxes overlap
int AgentCollide(lua_State *L) {
    Agent *a = agent_arg(L, 1), *b = agent_arg(L, 2);
    lua_settop(L, 0);
    lua_pushboolean(L, agents_overlap(sm(L).world(), a, b));
    return 1;
}

// luaAgentGetWalkAnimatorIdleController 0x3858a8: the controller of the idle the agent's walk
// animator plays (World::idle_controllers), nil if it has none
int AgentGetWalkAnimatorIdleController(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    Controller *c = nullptr;
    if (a) {
        auto &ic = sm(L).world().idle_controllers;
        auto it = ic.find(a);
        if (it != ic.end()) c = it->second.get();
    }
    sm(L).push_controller(L, c);
    return 1;
}

// texture arguments: a file name (".d3dtx" added) or a resource object, lower case
std::string texture_arg(lua_State *L, int idx) {
    std::string n;
    if (lua_type(L, idx) == LUA_TSTRING) n = lua_tostring(L, idx);
    else if (ScriptObj *o = sm(L).object_at(L, idx); o && o->kind == ScriptObj::ResourceObj) n = o->name;
    if (!n.empty() && lower(n).find(".d3dtx") == std::string::npos) n += ".d3dtx";
    return lower(n);
}

// luaShaderHideTexture 0x3a0220: ShaderHideTexture(agent, texture, hide): the parts of the agent's
// mesh that use the texture are hidden (true) or shown again (false). The original marks the
// mesh's texture slot; here an override to no texture, which the renderer does not draw
// (renderer.cpp pick_tex: "overridden with nothing"). Showing again leaves a ShaderOverrideTexture
// of the same texture in place.
int ShaderHideTexture(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    std::string tex = texture_arg(L, 2);
    bool hide = lua_toboolean(L, 3) != 0;
    lua_settop(L, 0);
    if (!a || tex.empty()) return 0;
    if (hide) {
        a->texture_overrides[tex] = "";
    } else {
        auto it = a->texture_overrides.find(tex);
        if (it != a->texture_overrides.end() && it->second.empty()) a->texture_overrides.erase(it);
    }
    return 0;
}

// luaDialogJumpToBranch 0x361c5c: DialogJumpToBranch(id or nil, branch) -> true when the dialog's
// active branch will go on to `branch` once its item ends
int DialogJumpToBranch(lua_State *L) {
    int id = lua_type(L, 1) == LUA_TNIL || lua_type(L, 1) == LUA_TNONE ? -1 : (int)(float)lua_tonumber(L, 1);
    const char *b = lua_tostring(L, 2);
    std::string branch = b ? b : "";
    lua_settop(L, 0);
    lua_pushboolean(L, dialog_system(sm(L)).jump_to_branch(id, branch));
    return 1;
}

// PropertySet::ImportKeysValuesAndParents 0x15748 (dst, src, keys of the parents too, add the
// parents, only keys `filter` has): src's own keys are copied into dst; then for each of src's
// parents its keys (the same way, recursively) and the parent itself joins dst's parents, unless
// it is one already or carries flag 0x10000. With a filter only the filter set is added as parent.
void import_keys(PropCache &cache, PropertySet *dst, const PropertySet *src, bool parent_keys,
                 bool add_parents, const PropertySet *filter, std::set<const PropertySet *> &seen) {
    if (!dst || !src || !seen.insert(src).second) return;
    if (!(src->flags & 0x10000)) {
        for (const PropertySet::Key &k : src->keys()) {
            if (k.value.type.empty()) continue;
            if (filter && !filter->find(k.crc, cache)) continue;
            dst->set(k.crc, k.value);
            PropertySet::Key *lk = dst->find_local(k.crc);
            if (lk && lk->name.empty()) lk->name = k.name;
        }
    }
    if (!parent_keys && !add_parents) return;
    const std::vector<std::string> parents = src->parents;
    for (const std::string &pn : parents) {
        PropertySet *p = cache.get(pn);
        if (parent_keys && p) import_keys(cache, dst, p, true, add_parents, filter, seen);
        if (add_parents && p != dst) {
            bool there = false;
            for (const auto &q : dst->parents) there = there || q == pn;
            if (there || (filter && p != filter)) continue;
            if (p && (p->flags & 0x10000)) continue;
            dst->parents.push_back(pn);
            dst->dirty = true;
            PropertySet::structure_changed();
        }
    }
}

// luaPropertyImportKeyValues 0x3917b8: PropertyImportKeyValues(dst, src [, filter]) - src's keys
// and parents (theirs too) into dst (ch. 5: Guybrush's set takes ghost_on / ghost_off.prop)
int PropertyImportKeyValues(lua_State *L) {
    int n = lua_gettop(L);
    PropertySet *dst = props_arg(L, 1), *src = props_arg(L, 2);
    PropertySet *filter = n > 2 ? props_arg(L, 3) : nullptr;
    lua_settop(L, 0);
    if (dst && src && dst != src) {
        std::set<const PropertySet *> seen;
        import_keys(sm(L).world().props(), dst, src, true, true, filter, seen);
    }
    return 0;
}

}  // namespace

const ApiFunction kApiLater[] = {
    {"AgentCollide", AgentCollide},
    {"AgentGetWalkAnimatorIdleController", AgentGetWalkAnimatorIdleController},
    {"ShaderHideTexture", ShaderHideTexture},
    {"DialogJumpToBranch", DialogJumpToBranch},
    {"PropertyImportKeyValues", PropertyImportKeyValues},
    {nullptr, nullptr},
};

}  // namespace tt
