#include "script_value.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

void push_floats(lua_State *L, const MetaValue &v, const char *const *names, int n) {
    lua_createtable(L, 0, n);
    for (int i = 0; i < n; i++) {
        double f = 0;
        if (v.kind == MetaValue::List && i < (int)v.items.size()) f = v.items[i].f;
        else if (v.kind == MetaValue::Object) {
            if (const MetaValue *m = v.member(names[i])) f = m->f;
        }
        lua_pushnumber(L, (lua_Number)f);
        lua_setfield(L, -2, names[i]);
    }
}

bool get_floats(lua_State *L, int idx, const char *const *names, int n, float *out) {
    if (!lua_istable(L, idx)) return false;
    for (int i = 0; i < n; i++) {
        lua_getfield(L, idx, names[i]);
        out[i] = (float)lua_tonumber(L, -1);
        lua_pop(L, 1);
    }
    return true;
}

const char *const kXYZW[] = {"x", "y", "z", "w"};
const char *const kRGBA[] = {"r", "g", "b", "a"};

bool is_int_type(const std::string &t) {
    return t == "int" || t == "long" || t == "unsigned_int" || t == "unsigned_long" || t == "short" ||
           t == "unsigned_short" || t == "char" || t == "unsigned_char" || t == "unsigned_long_long" ||
           t == "__int64" || t == "long_long" || t == "SoundReverbPreset";
}

}  // namespace

void push_value(lua_State *L, const MetaValue &v) {
    const std::string &t = v.type;
    if (t == "float" || t == "double") { lua_pushnumber(L, (lua_Number)v.f); return; }
    if (t == "bool") { lua_pushboolean(L, v.i != 0); return; }
    if (t == "String") { lua_pushlstring(L, v.s.data(), v.s.size()); return; }
    if (t == "Symbol") { sm(L).push_symbol(L, v.sym()); return; }
    if (t == "Vector3") { push_floats(L, v, kXYZW, 3); return; }
    if (t == "Vector2") { push_floats(L, v, kXYZW, 2); return; }
    if (t == "Color") { push_floats(L, v, kRGBA, 4); return; }
    if (t == "Quaternion") { push_floats(L, v, kXYZW, 4); return; }
    if (t == "TRange<float>") {                     // PushRangeFloat 0x3ad814: {min, max}
        lua_createtable(L, 0, 2);
        const MetaValue *mn = v.member("min"), *mx = v.member("max");
        lua_pushnumber(L, mn ? (lua_Number)mn->f : 0); lua_setfield(L, -2, "min");
        lua_pushnumber(L, mx ? (lua_Number)mx->f : 0); lua_setfield(L, -2, "max");
        return;
    }
    if (t == "AnimOrChore") {   // PushObject 0x3b15f4: the chore handle if set, else the animation's
        const MetaValue *c = v.member("mhChore"), *a = v.member("mhAnim");
        const std::string &name = c && !c->s.empty() ? c->s : a ? a->s : std::string();
        if (name.empty()) lua_pushnil(L);
        else sm(L).push_resource(L, name);
        return;
    }
    if (v.kind == MetaValue::Handle) {
        if (v.s.empty()) { lua_pushnil(L); return; }
        if (t == "Handle<PropertySet>") {
            PropertySet *ps = sm(L).world().props().get(v.s);
            if (ps) sm(L).push_props(L, ps);
            else lua_pushnil(L);
            return;
        }
        sm(L).push_resource(L, v.s);
        return;
    }
    if (is_int_type(t) || v.kind == MetaValue::Int) { lua_pushnumber(L, (lua_Number)v.i); return; }
    sm(L).note_stub(("<push value of type " + t + ">").c_str());
    lua_pushnil(L);
}

void push_key(lua_State *L, PropertySet *owner, const PropertySetKey &k) {
    const std::string &t = k.value.type;
    if (owner && (k.value.kind == MetaValue::List || k.value.kind == MetaValue::Pairs) &&
        (t.compare(0, 8, "DCArray<") == 0 || t.compare(0, 7, "DArray<") == 0 || t.compare(0, 5, "List<") == 0 ||
         t.compare(0, 4, "Set<") == 0 || t.compare(0, 4, "Map<") == 0)) {
        sm(L).push_container(L, owner, k.crc);
        return;
    }
    push_value(L, k.value);
}

std::string infer_type(lua_State *L, int idx) {
    switch (lua_type(L, idx)) {
    case LUA_TNUMBER: return "float";
    case LUA_TSTRING: return "String";
    case LUA_TBOOLEAN: return "bool";
    case LUA_TTABLE: {
        if (ScriptObj *o = sm(L).object_at(L, idx)) {
            if (o->kind == ScriptObj::PropsObj) return "Handle<PropertySet>";
            if (o->kind == ScriptObj::SymbolObj) return "Symbol";
            return "";
        }
        lua_getfield(L, idx, "z");
        bool v3 = lua_isnumber(L, -1);
        lua_pop(L, 1);
        return v3 ? "Vector3" : "";
    }
    }
    return "";
}

bool to_value(lua_State *L, int idx, MetaValue &v) {
    const std::string &t = v.type;
    int lt = lua_type(L, idx);
    if (t == "float" || t == "double") {
        if (!lua_isnumber(L, idx)) return false;
        v.kind = MetaValue::Float;
        v.f = (float)lua_tonumber(L, idx);
        return true;
    }
    if (t == "bool") {
        if (lt != LUA_TBOOLEAN) return false;
        v.kind = MetaValue::Bool;
        v.i = lua_toboolean(L, idx);
        return true;
    }
    if (t == "String") {
        if (!lua_isstring(L, idx)) return false;
        v.kind = MetaValue::Str;
        size_t n;
        const char *s = lua_tolstring(L, idx, &n);
        v.s.assign(s, n);
        return true;
    }
    if (t == "Symbol") {
        uint64_t crc;
        if (!symbol_arg(L, idx, crc)) return false;
        v.kind = MetaValue::Sym;
        v.i = (int64_t)crc;
        return true;
    }
    if (t == "Vector3" || t == "Vector2" || t == "Quaternion" || t == "Color") {
        int n = t == "Vector2" ? 2 : t == "Vector3" ? 3 : 4;
        float f[4];
        if (!get_floats(L, idx, t == "Color" ? kRGBA : kXYZW, n, f)) return false;
        if (t == "Color") {
            v = default_value("Color");
            for (int i = 0; i < 4; i++) if (MetaValue *m = const_cast<MetaValue *>(v.member(kRGBA[i]))) m->f = f[i];
        } else {
            v = default_value(t);
            for (int i = 0; i < n; i++) v.items[i].f = f[i];
        }
        return true;
    }
    if (t == "AnimOrChore") {   // SetPropertyValue 0x3b2d50: SetAnimation / SetChore by the resource
        std::string name;
        if (lt == LUA_TNIL) name.clear();
        else if (lua_isstring(L, idx)) name = lua_tostring(L, idx);
        else if (ScriptObj *o = sm(L).object_at(L, idx); o && o->kind == ScriptObj::ResourceObj) name = o->name;
        else return false;
        v = default_value("AnimOrChore");
        MetaValue *a = const_cast<MetaValue *>(v.member("mhAnim")), *c = const_cast<MetaValue *>(v.member("mhChore"));
        if (!a || !c) return false;
        std::string low = lower(name);
        bool chore = low.size() > 6 && low.compare(low.size() - 6, 6, ".chore") == 0;
        (chore ? c : a)->s = name;
        return true;
    }
    if (v.kind == MetaValue::Handle || t.compare(0, 7, "Handle<") == 0) {
        v.kind = MetaValue::Handle;
        if (lt == LUA_TNIL) { v.s.clear(); return true; }
        if (lua_isstring(L, idx)) { v.s = lua_tostring(L, idx); return true; }
        if (ScriptObj *o = sm(L).object_at(L, idx)) {
            if (o->kind == ScriptObj::PropsObj && o->ptr) { v.s = static_cast<PropertySet *>(o->ptr)->name; return true; }
            if (o->kind == ScriptObj::ResourceObj) { v.s = o->name; return true; }
        }
        return false;
    }
    if (is_int_type(t) || v.kind == MetaValue::Int) {
        if (!lua_isnumber(L, idx)) return false;
        v.kind = MetaValue::Int;
        v.i = (int64_t)lua_tonumber(L, idx);
        return true;
    }
    sm(L).note_stub(("<set value of type " + t + ">").c_str());
    return false;
}

bool symbol_arg(lua_State *L, int idx, uint64_t &crc, std::string *name) {
    if (lua_type(L, idx) == LUA_TSTRING || lua_type(L, idx) == LUA_TNUMBER) {
        const char *s = lua_tostring(L, idx);
        crc = crc64(s);
        sm(L).note_symbol_name(crc, s);
        if (name) *name = s;
        return true;
    }
    if (ScriptObj *o = sm(L).object_at(L, idx)) {
        if (o->kind == ScriptObj::SymbolObj) {
            crc = o->crc;
            if (name) { const std::string *n = sm(L).symbol_name(crc); *name = n ? *n : ""; }
            return true;
        }
    }
    return false;
}

PropertySet *props_arg(lua_State *L, int idx) {
    if (lua_type(L, idx) == LUA_TSTRING) {
        // GetResourceHandle<PropertySet> (0x3503c4): the name with the extension set to .prop
        std::string n = lua_tostring(L, idx);
        size_t dot = n.rfind('.'), slash = n.find_last_of("\\/");
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) n.resize(dot);
        return sm(L).world().props().get(n + ".prop");
    }
    if (ScriptObj *o = sm(L).object_at(L, idx)) {
        if (o->kind == ScriptObj::PropsObj) return static_cast<PropertySet *>(o->ptr);
        if (o->kind == ScriptObj::AgentObj && o->ptr) return static_cast<Agent *>(o->ptr)->props;
        if (o->kind == ScriptObj::ResourceObj) return sm(L).world().props().get(o->name);
    }
    return nullptr;
}

Agent *agent_arg(lua_State *L, int idx) {
    if (lua_type(L, idx) == LUA_TSTRING) return sm(L).world().find_agent(std::string(lua_tostring(L, idx)));
    if (ScriptObj *o = sm(L).object_at(L, idx))
        if (o->kind == ScriptObj::AgentObj) return static_cast<Agent *>(o->ptr);
    return nullptr;
}

}  // namespace tt

namespace tt {

void push_vec3(lua_State *L, Vec3 v) {
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, v.z); lua_setfield(L, -2, "z");
}

bool pop_vec3(lua_State *L, int idx, Vec3 &v) {
    if (!lua_istable(L, idx)) return false;
    lua_getfield(L, idx, "x"); v.x = (float)lua_tonumber(L, -1);
    lua_getfield(L, idx, "y"); v.y = (float)lua_tonumber(L, -1);
    lua_getfield(L, idx, "z"); v.z = (float)lua_tonumber(L, -1);
    lua_pop(L, 3);
    return true;
}

}  // namespace tt
