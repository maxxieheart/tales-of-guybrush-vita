// Script callbacks on property keys and on camera changes (iPad luaPropertyAddKeyCallback
// 0x390988, luaPropertyAddMultiKeyCallback 0x38fa2c, the Remove pair 0x3914a8 / 0x390e04,
// LUAPropertyKeyCallback::Call 0x373828, luaSceneAddOnCameraChangeCallback 0x39b9fc,
// Scene::DoCameraChangeCallback 0x324954).
//
// A key callback is a Lua function (or a global function's name, when given as a string), added
// once per (set, key, function). After the key changes in that set or in a parent it inherits the
// key from, PropertySet::UpdatePropertyChanges (several points of GameEngine::Loop) calls it as
// f(key Symbol, current value) in a new script thread; callbacks that change keys again are
// processed in further passes (at most 10, as ProcessModifications).
#include <cstdlib>
#include <set>
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "platform.h"
#include "resource.h"
#include "props/property_set.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }
PropCache &cache(lua_State *L) { return sm(L).world().props(); }

// the function argument: a global function's name, or a function (kept as a registry ref of the
// main state). Returns false if it is neither.
struct FnArg { std::string name; bool is_fn = false; };
bool fn_arg(lua_State *L, int idx, FnArg &f) {
    if (lua_type(L, idx) == LUA_TSTRING) { f.name = lua_tostring(L, idx); return true; }
    f.is_fn = lua_isfunction(L, idx);
    return f.is_fn;
}

// is `cb` the same function as the argument (LUAPropertyKeyCallback::Equals)
bool same_fn(lua_State *L, const PropKeyCallback &cb, int idx, const FnArg &f) {
    if (!f.is_fn) return cb.ref == LUA_NOREF && cb.fn == f.name;
    if (cb.ref == LUA_NOREF) return false;
    lua_rawgeti(L, LUA_REGISTRYINDEX, cb.ref);
    bool eq = lua_rawequal(L, -1, idx) != 0;
    lua_pop(L, 1);
    return eq;
}

void add(lua_State *L, PropertySet *ps, uint64_t crc, int fidx, const FnArg &f) {
    auto &cbs = cache(L).callbacks();
    for (const auto &cb : cbs)
        if (cb.set == ps->name && cb.crc == crc && same_fn(L, cb, fidx, f)) return;   // HasCallback
    PropKeyCallback cb;
    cb.set = ps->name;
    cb.crc = crc;
    cb.ref = LUA_NOREF;
    if (f.is_fn) {
        lua_pushvalue(L, fidx);
        cb.ref = luaL_ref(L, LUA_REGISTRYINDEX);   // the registry is shared by all threads
    } else {
        cb.fn = f.name;
    }
    plat_log(PLAT_LOG_DEBUG, "key callback added on %s (%016llx)", cb.set.c_str(), (unsigned long long)crc);
    cbs.push_back(cb);
}

void remove(lua_State *L, PropertySet *ps, uint64_t crc, int fidx, const FnArg &f) {
    auto &cbs = cache(L).callbacks();
    for (size_t i = 0; i < cbs.size(); i++)
        if (cbs[i].set == ps->name && cbs[i].crc == crc && same_fn(L, cbs[i], fidx, f)) {
            if (cbs[i].ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, cbs[i].ref);
            cbs.erase(cbs.begin() + i);
            return;
        }
}

// PropertySet::GetKeys(set, include parents)
void keys_of(PropCache &c, PropertySet *ps, bool parents, std::set<uint64_t> &out, int depth = 0) {
    if (!ps || depth > 32) return;
    for (const auto &k : ps->keys()) out.insert(k.crc);
    if (parents)
        for (const auto &p : ps->parents) keys_of(c, c.get(p), true, out, depth + 1);
}

// PropertyAddKeyCallback(props, key, function or function name)
int PropertyAddKeyCallback(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    FnArg f;
    if (ps && symbol_arg(L, 2, crc) && fn_arg(L, 3, f)) add(L, ps, crc, 3, f);
    lua_settop(L, 0);
    return 0;
}

int PropertyRemoveKeyCallback(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    uint64_t crc;
    FnArg f;
    if (ps && symbol_arg(L, 2, crc) && fn_arg(L, 3, f)) remove(L, ps, crc, 3, f);
    lua_settop(L, 0);
    return 0;
}

// PropertyAddMultiKeyCallback(props, keys from (a set, or nil: props), function, include parents
// = true): the callback on every key of the key set
template <bool kAdd> int multi(lua_State *L) {
    int n = lua_gettop(L);
    PropertySet *ps = props_arg(L, 1);
    PropertySet *from = lua_isnil(L, 2) ? nullptr : props_arg(L, 2);
    FnArg f;
    bool parents = n < 4 || lua_toboolean(L, 4);
    if (ps && fn_arg(L, 3, f)) {
        std::set<uint64_t> keys;
        keys_of(cache(L), from ? from : ps, parents, keys);
        for (uint64_t k : keys) {
            if (kAdd) add(L, ps, k, 3, f);
            else remove(L, ps, k, 3, f);
        }
    }
    lua_settop(L, 0);
    return 0;
}

// SceneAddOnCameraChangeCallback(scene, function name)
int SceneAddOnCameraChangeCallback(lua_State *L) {
    Scene *s = nullptr;
    if (lua_isstring(L, 1)) {
        std::string n = lua_tostring(L, 1);
        if (lower(n).find(".scene") == std::string::npos) n += ".scene";
        s = sm(L).world().find_scene(n);
    } else if (ScriptObj *o = sm(L).object_at(L, 1)) {
        if (o->kind == ScriptObj::SceneObj) s = static_cast<Scene *>(o->ptr);
        else if (o->kind == ScriptObj::AgentObj && o->ptr) s = static_cast<Agent *>(o->ptr)->scene;
    }
    const char *fn = lua_tostring(L, 2);
    if (s && fn) s->camera_callbacks.push_back(fn);
    lua_settop(L, 0);
    return 0;
}

}  // namespace

// PropertySet::UpdatePropertyChanges: the pending key callbacks, each in a new script thread
void ScriptManager::process_property_callbacks() {
    if (!L_) return;
    PropCache &c = world_.props();
    for (int pass = 0; pass < 10 && c.pending(); pass++) {
        c.clear_pending_flag();
        std::vector<PropKeyCallback> due;
        for (auto &cb : c.callbacks())
            if (cb.pending) { cb.pending = false; due.push_back(cb); }
        for (const auto &cb : due) {
            PropertySet *ps = c.get(cb.set);
            if (!ps) continue;
            if (cb.ref != LUA_NOREF) lua_rawgeti(L_, LUA_REGISTRYINDEX, cb.ref);
            else lua_getglobal(L_, cb.fn.c_str());
            if (!lua_isfunction(L_, -1)) { lua_pop(L_, 1); continue; }
            int f = lua_gettop(L_);
            plat_log(PLAT_LOG_DEBUG, "key callback %s on %s (%016llx)", cb.ref != LUA_NOREF ? "function" : cb.fn.c_str(),
                     cb.set.c_str(), (unsigned long long)cb.crc);
            // the key as its name when known (registered by name): the scripts compare it with
            // strings - sound.lua's Sound_OnPropertyChanged `key == "Sound - Pause Music"` never
            // held with a Symbol object, so the music paused before the opening stayed paused
            // when the opening's end set the key false (the deck had no music; the real game
            // resumes it then - oracle deckmusic.txt). TOMI_CALLBACK_KEY_SYMBOL=1: as before
            static const bool key_symbol = getenv("TOMI_CALLBACK_KEY_SYMBOL") != nullptr;
            if (const std::string *kn = key_symbol ? nullptr : symbol_name(cb.crc)) lua_pushstring(L_, kn->c_str());
            else push_symbol(L_, cb.crc);
            const PropertySet *owner = nullptr;
            const PropertySet::Key *k = ps->find(cb.crc, c, &owner);   // PushPropertyValue
            if (k) push_key(L_, const_cast<PropertySet *>(owner), *k);
            else lua_pushnil(L_);
            create_thread(L_, f);
            lua_settop(L_, 0);
        }
    }
}

// Scene::DoCameraChangeCallback, after CameraLayer Push / Pop / Set: every registered function
// (by global name) with the view camera's agent name, not in a script thread (ExecuteNoThread)
void ScriptManager::camera_changed(Scene *s) {
    if (!L_ || !s || s->camera_callbacks.empty()) return;
    Camera *cam = s->view_camera();
    if (!cam || !cam->agent) return;
    s->callback_camera = cam->agent->name;
    std::vector<std::string> fns = s->camera_callbacks;   // a callback may add more
    for (const auto &fn : fns) {
        if (fn.empty()) continue;
        int top = lua_gettop(L_);
        lua_getglobal(L_, fn.c_str());
        plat_log(PLAT_LOG_DEBUG, "camera change callback %s(%s)", fn.c_str(), cam->agent->name.c_str());
        lua_pushstring(L_, cam->agent->name.c_str());
        if (lua_pcall(L_, 1, 0, 0) != 0) report_error(L_, ("camera change callback " + fn).c_str());
        lua_settop(L_, top);
    }
}

// The view camera changed some other way than the script camera functions - a chore's "Active
// Camera" keys (the opening's cam_cutsceneChore): the original's camera layer calls the scene's
// callbacks then too. Without it the prologue never moved its rain (fx_rain_parent, attached to the
// camera by Prologue_OnCameraChange) to the cutscene camera.
void ScriptManager::check_camera_changes() {
    for (const auto &sp : world_.scenes()) {
        Scene *s = sp.get();
        if (s->camera_callbacks.empty()) continue;
        Camera *cam = s->view_camera();
        if (cam && cam->agent && cam->agent->name != s->callback_camera) camera_changed(s);
    }
}

// the key callbacks hold registry refs of this Lua state: dropped with it
void ScriptManager::drop_property_callbacks() {
    world_.props().callbacks().clear();
    world_.props().clear_pending_flag();
}

extern const ApiFunction kApiPropCallback[] = {
    {"PropertyAddKeyCallback", PropertyAddKeyCallback},
    {"PropertyRemoveKeyCallback", PropertyRemoveKeyCallback},
    {"PropertyAddMultiKeyCallback", multi<true>},
    {"PropertyRemoveMultiKeyCallback", multi<false>},
    {"SceneAddOnCameraChangeCallback", SceneAddOnCameraChangeCallback},
    {nullptr, nullptr},
};

}  // namespace tt
