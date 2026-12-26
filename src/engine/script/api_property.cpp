// Script API: property sets and resources (iPad LuaPropertySet.cpp, LuaResource.cpp).
// Addresses: out/survey/lua_api.tsv.
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "platform.h"
#include "props/property_set.h"
#include "save/save_load.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }
PropCache &cache(lua_State *L) { return sm(L).world().props(); }

// luaLoad 0x394aa8: Load(name) -> the resource's object (nil if there is none); a script
// object is returned as it is. Property sets are the only resources loaded so far.
int Load(lua_State *L) {
    if (lua_istable(L, 1) && sm(L).object_at(L, 1)) {
        lua_settop(L, 1);
        return 1;
    }
    if (!lua_isstring(L, 1)) { lua_settop(L, 0); lua_pushnil(L); return 1; }
    std::string name = lua_tostring(L, 1);
    lua_settop(L, 0);
    size_t dot = name.rfind('.');
    std::string ext = dot == std::string::npos ? "" : lower(name.substr(dot));
    if (ext == ".prop") {
        if (PropertySet *ps = cache(L).get(name)) { sm(L).push_props(L, ps); return 1; }
        plat_log(PLAT_LOG_DEBUG, "Load: %s not found", name.c_str());
        lua_pushnil(L);
        return 1;
    }
    if (sm(L).resources().exists(name)) { sm(L).push_resource(L, name); return 1; }
    lua_pushnil(L);
    return 1;
}

// luaCreate 0x394ffc: Create(path [, ...]) -> a new, empty property set of that name (the
// original places it in the user or home folder; here it lives in the cache until saved)
int Create(lua_State *L) {
    const char *path = lua_tostring(L, 1);
    lua_settop(L, 0);
    if (!path) { lua_pushnil(L); return 1; }
    std::string p = path;
    size_t slash = p.find_last_of("\\/");
    std::string file = slash == std::string::npos ? p : p.substr(slash + 1);
    PropertySet *ps = cache(L).create(file);
    ps->origin = PropertySet::Kept;     // a file of the user's own: not dropped by a new game
    sm(L).push_props(L, ps);
    return 1;
}

// luaSave 0x393aa4: Save(object or name) -> true. The user's files (Create) are not written to
// disk yet: they stay in memory (PropertySet::Kept) for the whole run. A save game keeps the
// game's own sets (save/save_load.h), so `dirty` stays as it is here.
int Save(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    lua_settop(L, 0);
    // the preferences (the settings menu's Exit): kept in the save folder (save/save_load.h);
    // other sets: not written to disk yet
    if (ps && ps == sm(L).world().preferences()) {
        lua_pushboolean(L, save_preferences(sm(L)));
        return 1;
    }
    sm(L).note_stub("<Save: not written to disk yet>");
    lua_pushboolean(L, ps != nullptr);
    return 1;
}

// luaPropertyGet 0x38f8d4: PropertyGet(props, key) -> value or nil
int PropertyGet(lua_State *L) {
    uint64_t crc;
    bool ok = symbol_arg(L, 2, crc);
    PropertySet *ps = props_arg(L, 1);
    lua_settop(L, 0);
    const PropertySet *owner = nullptr;
    const PropertySet::Key *k = ok && ps ? ps->find(crc, cache(L), &owner) : nullptr;
    if (k) push_key(L, const_cast<PropertySet *>(owner), *k);
    else lua_pushnil(L);
    return 1;
}

// SetPropertyValue (0x3b2d50): to the key's type (found here or in a parent); the value goes
// into this set. A missing key takes its type from the value.
void set_key(lua_State *L, PropertySet *ps, uint64_t crc, const std::string &name, int vidx) {
    const PropertySet::Key *k = ps->find(crc, cache(L));
    MetaValue v = k ? k->value : default_value(infer_type(L, vidx));
    if (v.type.empty() || !to_value(L, vidx, v)) return;
    ps->set(crc, v);
    PropertySet::Key *lk = ps->find_local(crc);
    if (lk && lk->name.empty()) lk->name = name;
}

// luaPropertySet 0x38eb8c: PropertySet(props, key, value)
int PropertySet_(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    std::string name;
    if (ps && symbol_arg(L, 2, crc, &name)) set_key(L, ps, crc, name, 3);
    lua_settop(L, 0);
    return 0;
}

// luaPropertyCreate 0x38d914: PropertyCreate(props, key, typeName [, value])
int PropertyCreate(lua_State *L) {
    int n = lua_gettop(L);
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    std::string name;
    const char *type = lua_tostring(L, 3);
    if (ps && type && symbol_arg(L, 2, crc, &name)) {
        if (!meta_type(type) && std::string(type) != "String") {
            plat_log(PLAT_LOG_WARN, "PropertyCreate: unknown type %s", type);
        } else {
            PropertySet::Key &k = ps->create(crc, type);
            if (k.name.empty()) k.name = name;
            if (n > 3) { MetaValue v = k.value; if (to_value(L, 4, v)) k.value = v; }
        }
    }
    lua_settop(L, 0);
    return 0;
}

// luaPropertyExists 0x38ef6c: PropertyExists(props, key [, searchParents = true])
int PropertyExists(lua_State *L) {
    int n = lua_gettop(L);
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    bool ok = symbol_arg(L, 2, crc);
    bool parents = n < 3 || lua_toboolean(L, 3);
    lua_settop(L, 0);
    bool found = ok && ps && (parents ? ps->find(crc, cache(L)) != nullptr : ps->find_local(crc) != nullptr);
    lua_pushboolean(L, found);
    return 1;
}

// luaPropertyRemove 0x390264
int PropertyRemove(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    if (ps && symbol_arg(L, 2, crc)) ps->remove(crc);
    lua_settop(L, 0);
    return 0;
}

// luaPropertyClearKeys 0x38e28c
int PropertyClearKeys(lua_State *L) {
    if (PropertySet *ps = props_arg(L, 1)) ps->clear_keys();
    lua_settop(L, 0);
    return 0;
}

// luaPropertyMakeLocal 0x38e68c: copies a key found in a parent into the set itself.
// Returns true unless the set is missing or the key is local already (GetPropertySetKeyIsRetrievedFrom
// != the set: also true for a key found nowhere; the PC oracle log shows true).
int PropertyMakeLocal(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    bool r = false;
    if (ps && symbol_arg(L, 2, crc) && !ps->find_local(crc)) {
        r = true;
        if (const PropertySet::Key *k = ps->find(crc, cache(L))) {
            PropertySet::Key copy = *k;
            ps->set(crc, copy.value);
            ps->find_local(crc)->name = copy.name;
        }
    }
    lua_settop(L, 0);
    lua_pushboolean(L, r);
    return 1;
}

// luaPropertyHasGlobal 0x38f11c: PropertyHasGlobal(props, parent [, recursive = true])
int PropertyHasGlobal(lua_State *L) {
    int n = lua_gettop(L);
    PropertySet *ps = props_arg(L, 1);
    PropertySet *parent = props_arg(L, 2);
    bool recursive = n < 3 || lua_toboolean(L, 3);
    lua_settop(L, 0);
    bool has = false;
    if (ps && parent) {
        if (recursive) has = ps->has_parent(parent->name, cache(L));
        else for (auto &p : ps->parents) has = has || p == parent->name;
    }
    lua_pushboolean(L, has);
    return 1;
}

// luaPropertyAddGlobal 0x38f724: PropertyAddGlobal(props, parent)
int PropertyAddGlobal(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    PropertySet *parent = props_arg(L, 2);
    lua_settop(L, 0);
    if (ps && parent && ps != parent) {
        bool there = false;
        for (auto &p : ps->parents) there = there || p == parent->name;
        if (!there) { ps->parents.push_back(parent->name); ps->dirty = true; }
    PropertySet::structure_changed();
    }
    return 0;
}

int PropertyRemoveGlobal(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    PropertySet *parent = props_arg(L, 2);
    lua_settop(L, 0);
    if (ps && parent)
        for (size_t i = 0; i < ps->parents.size(); i++)
            if (ps->parents[i] == parent->name) { ps->parents.erase(i); PropertySet::structure_changed(); break; }
    return 0;
}

// luaGetPreferences 0x384ce0
int GetPreferences(lua_State *L) {
    lua_settop(L, 0);
    sm(L).push_props(L, sm(L).world().preferences());
    return 1;
}

// luaIsScriptObject 0x381c50
int IsScriptObject(lua_State *L) {
    bool is = sm(L).object_at(L, 1) != nullptr;
    lua_settop(L, 0);
    lua_pushboolean(L, is);
    return 1;
}

}  // namespace

const ApiFunction kApiProperty[] = {
    {"Load", Load},
    {"PreLoad", Load},            // luaPreLoad: as Load (the resource is read on first use)
    {"Create", Create},
    {"Save", Save},
    {"PropertyGet", PropertyGet},
    {"PropertySet", PropertySet_},
    {"PropertyCreate", PropertyCreate},
    {"PropertyExists", PropertyExists},
    {"PropertyRemove", PropertyRemove},
    {"PropertyClearKeys", PropertyClearKeys},
    {"PropertyMakeLocal", PropertyMakeLocal},
    {"PropertyHasGlobal", PropertyHasGlobal},
    {"PropertyAddGlobal", PropertyAddGlobal},
    {"PropertyRemoveGlobal", PropertyRemoveGlobal},
    {"IsScriptObject", IsScriptObject},
    {"GetPreferences", GetPreferences},
    {nullptr, nullptr},
};

}  // namespace tt
