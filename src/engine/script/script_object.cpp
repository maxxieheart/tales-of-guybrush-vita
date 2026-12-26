// Script objects and engine -> script calls (ScriptManager members).
// iPad: ScriptObject::AllocTable 0x34f1c, PushTable 0x350a0, ScriptManager::GetScriptObject 0x3b03a0,
// PropertySetIndex 0x3b3cf8 / PropertySetNewIndex 0x3b4dec, SymbolEqual 0x3b1428.
#include <cstdio>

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
#include "save/save_load.h"

namespace tt {

namespace {

const char kObjKey[] = "__ScriptObject";

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

// props.Key: the value of the key (here or in a parent), nil if none
int props_index(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    if (!ps || !symbol_arg(L, 2, crc)) { lua_pushnil(L); return 1; }
    const PropertySet *owner = nullptr;
    const PropertySet::Key *k = ps->find(crc, sm(L).world().props(), &owner);
    if (k) push_key(L, const_cast<PropertySet *>(owner), *k);
    else lua_pushnil(L);
    return 1;
}

// props.Key = value: converted to the key's type; a new key takes its type from the value
int props_newindex(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    std::string name;
    if (!ps || !symbol_arg(L, 2, crc, &name)) return 0;
    const PropertySet::Key *k = ps->find(crc, sm(L).world().props());
    MetaValue v = k ? k->value : default_value(infer_type(L, 3));
    if (v.type.empty()) return 0;
    if (to_value(L, 3, v)) {
        ps->set(crc, v);
        if (PropertySet::Key *lk = ps->find_local(crc)) if (lk->name.empty()) lk->name = name;
    }
    return 0;
}

// Symbol == Symbol or string: same CRC64 (a table on the left with __eq is asked even when the
// right side is a string: lvm.c luaV_equalval)
int symbol_eq(lua_State *L) {
    uint64_t a, b;
    bool ok = symbol_arg(L, 1, a) && symbol_arg(L, 2, b) && a == b;
    lua_pushboolean(L, ok);
    return 1;
}

int symbol_tostring(lua_State *L) {
    uint64_t crc;
    if (!symbol_arg(L, 1, crc)) { lua_pushstring(L, "?"); return 1; }
    const std::string *n = sm(L).symbol_name(crc);
    if (n) lua_pushstring(L, n->c_str());
    else lua_pushfstring(L, "Symbol<%s>", std::to_string(crc).c_str());
    return 1;
}

}  // namespace

ScriptObj *ScriptManager::object(ScriptObj::Kind k, void *ptr, uint64_t crc, const std::string &name) {
    char key[64];
    if (k == ScriptObj::ResourceObj) {
        std::string s = "r:" + lower(name);
        auto &slot = objects_[s];
        if (!slot) { slot = std::make_unique<ScriptObj>(); slot->kind = k; slot->name = lower(name); }
        return slot.get();
    }
    if (k == ScriptObj::SymbolObj) snprintf(key, sizeof key, "s:%016llx", (unsigned long long)crc);
    else snprintf(key, sizeof key, "%d:%p", (int)k, ptr);
    auto &slot = objects_[key];
    if (!slot) { slot = std::make_unique<ScriptObj>(); slot->kind = k; slot->ptr = ptr; slot->crc = crc; }
    return slot.get();
}

void ScriptManager::push_object(lua_State *L, ScriptObj *o) {
    if (o->ref == -1) {
        lua_State *M = L_;
        lua_createtable(M, 0, 2);
        auto **ud = static_cast<ScriptObj **>(lua_newuserdata(M, sizeof(ScriptObj *)));
        *ud = o;
        lua_setfield(M, -2, kObjKey);
        if (o->kind == ScriptObj::AgentObj) {
            // AllocTable: an agent's table holds its property set object as mProps
            push_props(M, static_cast<Agent *>(o->ptr)->props);
            lua_setfield(M, -2, "mProps");
        } else if (o->kind == ScriptObj::PropsObj) {
            lua_rawgeti(M, LUA_REGISTRYINDEX, props_meta_);
            lua_setmetatable(M, -2);
        } else if (o->kind == ScriptObj::SymbolObj) {
            lua_rawgeti(M, LUA_REGISTRYINDEX, symbol_meta_);
            lua_setmetatable(M, -2);
        }
        o->ref = luaL_ref(M, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, o->ref);
}

void ScriptManager::push_agent(lua_State *L, Agent *a) {
    if (!a) { lua_pushnil(L); return; }
    push_object(L, object(ScriptObj::AgentObj, a, 0, ""));
}
void ScriptManager::push_scene(lua_State *L, Scene *s) {
    if (!s) { lua_pushnil(L); return; }
    push_object(L, object(ScriptObj::SceneObj, s, 0, ""));
}
void ScriptManager::push_props(lua_State *L, PropertySet *p) {
    if (!p) { lua_pushnil(L); return; }
    push_object(L, object(ScriptObj::PropsObj, p, 0, ""));
}
void ScriptManager::push_symbol(lua_State *L, uint64_t crc) {
    push_object(L, object(ScriptObj::SymbolObj, nullptr, crc, ""));
}
void ScriptManager::push_resource(lua_State *L, const std::string &name) {
    push_object(L, object(ScriptObj::ResourceObj, nullptr, 0, name));
}

void ScriptManager::push_controller(lua_State *L, Controller *c) {
    if (!c) { lua_pushnil(L); return; }
    push_object(L, object(ScriptObj::ControllerObj, c, 0, ""));
}

void ScriptManager::push_container(lua_State *L, PropertySet *owner, uint64_t key) {
    char k[80];
    snprintf(k, sizeof k, "c:%p:%016llx", (void *)owner, (unsigned long long)key);
    auto &slot = objects_[k];
    if (!slot) { slot = std::make_unique<ScriptObj>(); slot->kind = ScriptObj::ContainerObj; slot->ptr = owner; slot->crc = key; }
    push_object(L, slot.get());
}

ScriptObj *ScriptManager::object_at(lua_State *L, int idx) {
    if (!lua_istable(L, idx)) return nullptr;
    if (idx < 0 && idx > LUA_REGISTRYINDEX) idx = lua_gettop(L) + idx + 1;
    lua_pushstring(L, kObjKey);
    lua_rawget(L, idx);
    ScriptObj *o = nullptr;
    if (lua_isuserdata(L, -1)) o = *static_cast<ScriptObj **>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return o;
}

// Its agents' (and its own) objects stop resolving, and leave the table: it goes by address, and the next agent made
// where one of these was got the dead object - no script could reach it. Opening the island's map again after closing
// it did that every few times: its effects' scripts stopped with errors, and then no click on the map did anything any
// more (the game was stuck; the examine view and every other view that opens and closes had the same chance).
// TOMI_KEEP_DEAD_OBJECTS=1: as before.
void ScriptManager::forget_scene(Scene *s) {
    static const bool keep = getenv("TOMI_KEEP_DEAD_OBJECTS") != nullptr;
    for (auto it = objects_.begin(); it != objects_.end();) {
        ScriptObj *o = it->second.get();
        const bool gone = (o->kind == ScriptObj::SceneObj && o->ptr == s) ||
                          (o->kind == ScriptObj::AgentObj && o->ptr && static_cast<Agent *>(o->ptr)->scene == s);
        if (!gone) { ++it; continue; }
        o->ptr = nullptr;
        if (keep) { ++it; continue; }
        forgotten_.push_back(std::move(it->second));   // (Lua may still hold it)
        it = objects_.erase(it);
    }
    // ControllerSetScene: the scene's controllers stop with it (PlaybackController::SetScene)
    for (auto it = controller_scenes.begin(); it != controller_scenes.end();) {
        if (it->second != s) { ++it; continue; }
        if (Controller *c = world_.find_controller(it->first)) c->playing = false;
        it = controller_scenes.erase(it);
    }
}

// The removed controllers' objects stop resolving (controller_arg gives nullptr: the calls do
// nothing, as for a stopped one); their slots are moved out of the table - a new controller may
// get the same address - and kept, since Lua may still hold them
void ScriptManager::forget_controllers(const std::vector<const void *> &gone) {
    for (const void *p : gone) {
        char key[64];
        snprintf(key, sizeof key, "%d:%p", (int)ScriptObj::ControllerObj, p);
        auto it = objects_.find(key);
        if (it == objects_.end()) continue;
        it->second->ptr = nullptr;
        forgotten_.push_back(std::move(it->second));
        objects_.erase(it);
    }
}

void ScriptManager::note_symbol_name(uint64_t crc, const std::string &name) {
    if (symbol_names_.size() < 200000) symbol_names_.emplace(crc, name);
}
const std::string *ScriptManager::symbol_name(uint64_t crc) const {
    auto it = symbol_names_.find(crc);
    return it == symbol_names_.end() ? nullptr : &it->second;
}

// called by initialize(): the metatables of property-set and Symbol objects
void create_object_metatables(lua_State *L, int &props_meta, int &symbol_meta) {
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, props_index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, props_newindex);
    lua_setfield(L, -2, "__newindex");
    props_meta = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, symbol_eq);
    lua_setfield(L, -2, "__eq");
    lua_pushcfunction(L, symbol_tostring);
    lua_setfield(L, -2, "__tostring");
    symbol_meta = luaL_ref(L, LUA_REGISTRYINDEX);
}

// ---- engine -> script ------------------------------------------------------------------------

// ScriptManager::Execute(String): the text as a chunk, run as a thread
void ScriptManager::execute(const std::string &code) {
    if (luaL_loadbuffer(L_, code.data(), code.size(), code.c_str()) != 0) {
        report_error(L_, ("Execute(" + code + ")").c_str());
        return;
    }
    create_thread(L_, lua_gettop(L_));
    lua_settop(L_, 0);
}

// CallFunction(name, scene): when the global exists, as a thread with the scene object
void ScriptManager::call_if_exists(const char *fn, Scene *arg) {
    lua_getglobal(L_, fn);
    if (!lua_isfunction(L_, -1)) { lua_pop(L_, 1); return; }
    int f = lua_gettop(L_);
    push_scene(L_, arg);
    create_thread(L_, f);
    lua_settop(L_, 0);
}

void ScriptManager::call_if_exists(const std::string &fn, Agent *a, Agent *b) {
    lua_getglobal(L_, fn.c_str());
    if (!lua_isfunction(L_, -1)) { lua_pop(L_, 1); return; }
    int f = lua_gettop(L_);
    if (a) push_agent(L_, a); else lua_pushnil(L_);
    if (b) push_agent(L_, b); else lua_pushnil(L_);
    create_thread(L_, f);
    lua_settop(L_, 0);
}

void ScriptManager::add_agent_setup_callback(lua_State *L, int idx) {
    lua_pushvalue(L, idx);
    lua_xmove(L, L_, 1);
    agent_setup_refs_.push_back(luaL_ref(L_, LUA_REGISTRYINDEX));
}

// Agent::SetupNewAgents: every setup callback with every new agent (not in a thread)
void ScriptManager::setup_new_agents(const std::vector<Agent *> &agents) {
    for (Agent *a : agents) {
        for (int ref : agent_setup_refs_) {
            lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
            push_agent(L_, a);
            if (lua_pcall(L_, 1, 0, 0) != 0) report_error(L_, ("agent setup callback for " + a->name).c_str());
        }
    }
    // the end of Agent::SetupNewAgents (0x31d2e0): agents of a loaded save game get their saved
    // place (SaveLoadManager::RestoreAgents)
    save_load(*this).restore_agents(*this);
}

}  // namespace tt
