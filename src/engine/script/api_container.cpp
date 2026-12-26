// Script API: containers (iPad LuaContainer.cpp). A DCArray / List / Set / Map value in a
// property set reaches Lua as a container object (PushObject: classes with flag 0x100 ->
// ContainerInterface); the object refers to (property set, key), so changes land in the
// property. Indexes are 0-based (core_easycontainer.lua converts from Lua's 1-based); map
// containers take keys. ContainerInsertElement(c, value [, key]).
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

// "Map<String,String,less<String>>" -> {"String", "String", ...}
std::vector<std::string> targs(const std::string &t) {
    std::vector<std::string> out;
    size_t lt = t.find('<');
    if (lt == std::string::npos) return out;
    int depth = 0;
    std::string cur;
    for (size_t i = lt + 1; i + 1 < t.size(); i++) {
        char c = t[i];
        if (c == '<') depth++;
        if (c == '>') depth--;
        if (c == ',' && depth == 0) { out.push_back(cur); cur.clear(); continue; }
        if (c == ' ' && cur.empty()) continue;
        cur += c;
    }
    out.push_back(cur);
    return out;
}

MetaValue *container_arg(lua_State *L, int idx, PropertySet **owner = nullptr) {
    ScriptObj *o = sm(L).object_at(L, idx);
    if (!o || o->kind != ScriptObj::ContainerObj || !o->ptr) return nullptr;
    auto *ps = static_cast<PropertySet *>(o->ptr);
    PropertySet::Key *k = ps->find_local(o->crc);
    if (!k) {                               // found in a parent: becomes local on first use
        const PropertySet::Key *pk = ps->find(o->crc, sm(L).world().props());
        if (!pk) return nullptr;
        ps->set(o->crc, pk->value);
        k = ps->find_local(o->crc);
    }
    if (owner) *owner = ps;
    ps->touch();   // (the caller may change the container: the drawing's copy takes it at the next sync)
    return &k->value;
}

bool is_map(const MetaValue &c) { return c.kind == MetaValue::Pairs; }
size_t count(const MetaValue &c) { return is_map(c) ? c.items.size() / 2 : c.items.size(); }

// the element (map: the value) at a Lua index (number) or key
MetaValue *element(lua_State *L, MetaValue &c, int idx, size_t *pos = nullptr) {
    if (is_map(c)) {
        std::vector<std::string> a = targs(c.type);
        if (lua_type(L, idx) == LUA_TNUMBER) {
            size_t i = (size_t)lua_tonumber(L, idx);
            if (i >= count(c)) return nullptr;
            if (pos) *pos = i;
            return &c.items[2 * i + 1];
        }
        MetaValue key;
        key.type = a.empty() ? "String" : a[0];
        if (!to_value(L, idx, key)) return nullptr;
        for (size_t i = 0; i < count(c); i++) {
            const MetaValue &k = c.items[2 * i];
            bool same = key.kind == MetaValue::Str || key.kind == MetaValue::Handle ? k.s == key.s : k.i == key.i;
            if (same) { if (pos) *pos = i; return &c.items[2 * i + 1]; }
        }
        return nullptr;
    }
    if (!lua_isnumber(L, idx)) return nullptr;
    size_t i = (size_t)lua_tonumber(L, idx);
    if (i >= c.items.size()) return nullptr;
    if (pos) *pos = i;
    return &c.items[i];
}

int ContainerGetNumElements(lua_State *L) {
    MetaValue *c = container_arg(L, 1);
    lua_settop(L, 0);
    lua_pushinteger(L, c ? (lua_Integer)count(*c) : 0);
    return 1;
}

int ContainerGetElement(lua_State *L) {
    MetaValue *c = container_arg(L, 1);
    MetaValue *e = c ? element(L, *c, 2) : nullptr;
    if (e) { MetaValue copy = *e; lua_settop(L, 0); push_value(L, copy); }
    else { lua_settop(L, 0); lua_pushnil(L); }
    return 1;
}

int ContainerInsertElement(lua_State *L) {
    int n = lua_gettop(L);
    PropertySet *ps = nullptr;
    MetaValue *c = container_arg(L, 1, &ps);
    if (c) {
        std::vector<std::string> a = targs(c->type);
        if (is_map(*c) && n >= 3 && a.size() >= 2) {
            if (MetaValue *e = element(L, *c, 3)) {
                MetaValue v = *e;
                if (to_value(L, 2, v)) *e = v;
            } else {
                MetaValue k, v;
                k.type = a[0];
                v = default_value(a[1]);
                k = default_value(a[0]);
                if (to_value(L, 3, k) && to_value(L, 2, v)) { c->items.push_back(k); c->items.push_back(v); }
            }
        } else if (!is_map(*c) && !a.empty()) {
            MetaValue v = default_value(a[0]);
            if (to_value(L, 2, v)) {
                if (n >= 3 && lua_isnumber(L, 3)) {
                    size_t at = (size_t)lua_tonumber(L, 3);
                    if (at > c->items.size()) at = c->items.size();
                    c->items.insert(c->items.begin() + at, v);
                } else {
                    c->items.push_back(v);
                }
            }
        }
        if (ps) ps->dirty = true;
    }
    lua_settop(L, 0);
    return 0;
}

int ContainerSetElement(lua_State *L) {
    PropertySet *ps = nullptr;
    MetaValue *c = container_arg(L, 1, &ps);
    if (MetaValue *e = c ? element(L, *c, 2) : nullptr) {
        MetaValue v = *e;
        if (to_value(L, 3, v)) { *e = v; if (ps) ps->dirty = true; }
    }
    lua_settop(L, 0);
    return 0;
}

int ContainerRemoveElement(lua_State *L) {
    PropertySet *ps = nullptr;
    MetaValue *c = container_arg(L, 1, &ps);
    size_t pos;
    if (c && element(L, *c, 2, &pos)) {
        if (is_map(*c)) c->items.erase(c->items.begin() + 2 * pos, c->items.begin() + 2 * pos + 2);
        else c->items.erase(c->items.begin() + pos);
        if (ps) ps->dirty = true;
    }
    lua_settop(L, 0);
    return 0;
}

int ContainerClear(lua_State *L) {
    PropertySet *ps = nullptr;
    MetaValue *c = container_arg(L, 1, &ps);
    if (c) { c->items.clear(); if (ps) ps->dirty = true; }
    lua_settop(L, 0);
    return 0;
}

}  // namespace

const ApiFunction kApiContainer[] = {
    {"ContainerGetNumElements", ContainerGetNumElements},
    {"ContainerGetElement", ContainerGetElement},
    {"ContainerInsertElement", ContainerInsertElement},
    {"ContainerSetElement", ContainerSetElement},
    {"ContainerRemoveElement", ContainerRemoveElement},
    {"ContainerClear", ContainerClear},
    {nullptr, nullptr},
};

}  // namespace tt
