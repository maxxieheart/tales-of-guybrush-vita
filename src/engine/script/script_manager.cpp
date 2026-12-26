#include <set>
#include "script_manager.h"
#include "api_log.h"
#include "lenc.h"
#include "port_menu.h"

#include <cstring>
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}
#include "platform.h"
#include "resource.h"
#include "scene/world.h"
#include "dialog/dialog_manager.h"
#include "sound/sound_system.h"
#include "input/input.h"
#include "scene/footsteps.h"
#include "scene/style.h"
#include "profile.h"
#include "props/property_set.h"
#include "save/save_load.h"

namespace tt { void update_triggers(World &w, ScriptManager &sm); }

namespace tt {

void create_object_metatables(lua_State *L, int &props_meta, int &symbol_meta);

namespace {

const char kManagerKey[] = "tomi.ScriptManager";

struct ApiName { const char *name, *collection; };
const ApiName kApiNames[] = {
#include "api_names.inc"
};

// ttg_luaL_loadfile (0x3b5bac): the file from the resource system; failing that the same name
// with the extension .lenc (Blowfish-encrypted scripts: PC data only; decrypted when lenc.h has
// been given the PC exe, for oracle comparisons).
// The chunk is named by the file name as given.
int load_hook(lua_State *L, const char *filename) {
    ScriptManager *sm = ScriptManager::of(L);
    std::vector<uint8_t> own;
    const std::vector<uint8_t> *text = &own;
    bool found = sm && sm->resources().load(filename, own);
    if (!found && sm && lenc::ready()) {
        // PC data (oracle comparisons, lenc.h): <name>.lenc, decrypted; the chunk keeps the name asked for.
        // Kept for the program's run (all 69 of them: 0.5 MB): the scripts begin anew with every change of place, and some
        // 40 files were read and decrypted each time, under the loading screen. TOMI_SCRIPTS_READ_AGAIN=1: as before
        static std::map<std::string, std::vector<uint8_t>> &kept = *new std::map<std::string, std::vector<uint8_t>>;
        static const bool again = getenv("TOMI_SCRIPTS_READ_AGAIN") != nullptr;
        std::string n = filename;
        size_t dot = n.find_last_of('.');
        n = lower((dot == std::string::npos ? n : n.substr(0, dot)) + ".lenc");
        auto it = again ? kept.end() : kept.find(n);
        if (it != kept.end()) {
            if (g_resource_load_tick) g_resource_load_tick();   // (as every load: the loading screen begins, and turns, with it)
            text = &it->second;
            found = true;
        } else if (sm->resources().load(n, own)) {
            lenc::decrypt(own.data(), own.size());
            found = true;
            if (!again) text = &(kept[n] = std::move(own));
        }
    }
    if (!found) {
        lua_pushfstring(L, "cannot read %s: File not found", filename);
        return LUA_ERRFILE;
    }
    if (text != &own) sm->script_read(lower(filename), text);
    const int r = luaL_loadbuffer(L, (const char *)text->data(), text->size(), filename);
    if (r == 0) port_menu_wrap(L, filename);   // (the port's Settings row: menusettings.lua only)
    return r;
}

// LuaAlert (0x3aeda4): _ALERT and also `error` - in the game error() reports and goes on.
int lua_alert(lua_State *L) {
    std::string msg;
    for (int i = 1; i <= lua_gettop(L); i++) {
        const char *s = lua_tostring(L, i);
        msg += s ? s : luaL_typename(L, i);
    }
    lua_Debug ar;
    std::string where;
    if (lua_getstack(L, 1, &ar) && lua_getinfo(L, "Sl", &ar))
        where = std::string(ar.short_src) + ":" + std::to_string(ar.currentline) + ": ";
    plat_log(PLAT_LOG_WARN, "ScriptError: %s%s", where.c_str(), msg.c_str());
    if (ScriptManager *sm = ScriptManager::of(L)) sm->note_stub("<error() calls>");
    return 0;
}

// LuaOutput (0x3b0d08): print
int lua_output(lua_State *L) {
    std::string msg;
    for (int i = 1; i <= lua_gettop(L); i++) {
        if (i > 1) msg += "\t";
        lua_getglobal(L, "tostring");
        lua_pushvalue(L, i);
        lua_call(L, 1, 1);
        const char *s = lua_tostring(L, -1);
        msg += s ? s : "?";
        lua_pop(L, 1);
    }
    plat_log(PLAT_LOG_INFO, "ScriptOutput: %s", msg.c_str());
    return 0;
}

int api_stub(lua_State *L) {
    const char *name = lua_tostring(L, lua_upvalueindex(1));
    if (ScriptManager *sm = ScriptManager::of(L)) sm->note_stub(name);
    return 0;
}

// The Lua glue the original runs at start-up (ScriptManager::Initialize, a few one-line Lua
// functions), written here directly.
int tt_set_error_on_global_creation(lua_State *L) {
    lua_pushboolean(L, 0);
    lua_setglobal(L, "_ttbCollectGlobals");
    return 0;
}
int tt_do_system_file(lua_State *L) {
    const char *f = luaL_checkstring(L, 1);
    lua_pushboolean(L, 1);
    lua_setglobal(L, "_ttbCollectGlobals");
    if (luaL_loadfile(L, f) != 0) return lua_error(L);
    lua_call(L, 0, LUA_MULTRET);
    return lua_gettop(L) - 1;
}

}  // namespace

ScriptManager *ScriptManager::of(lua_State *L) {
    lua_getfield(L, LUA_REGISTRYINDEX, kManagerKey);
    auto *sm = static_cast<ScriptManager *>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return sm;
}

ScriptManager::~ScriptManager() { shutdown(); }

void ScriptManager::shutdown() {
    if (!L_) return;
    // ScriptManager::Shutdown (iPad 0x3b66c0, PC 0x51a2f0): before anything is torn down the
    // engine runs "InputMapperDeactivateAll()" as a script thread (the PC oracle logs it before
    // every Lua restart)
    execute("InputMapperDeactivateAll()");
    threads_.clear();
    current_ = nullptr;
    objects_.clear();
    forgotten_.clear();
    agent_setup_refs_.clear();
    drop_property_callbacks();
    input_system(*this).reset();   // the maps' handler refs belong to this state
    lua_close(L_);
    L_ = nullptr;
}

void ScriptManager::initialize() {
    shutdown();
    tomi_loadfile_hook = load_hook;
    L_ = luaL_newstate();
    lua_pushlightuserdata(L_, this);
    lua_setfield(L_, LUA_REGISTRYINDEX, kManagerKey);
    luaL_openlibs(L_);
    lua_register(L_, "_ALERT", lua_alert);
    lua_register(L_, "print", lua_output);
    lua_register(L_, "error", lua_alert);
    register_api();
    create_object_metatables(L_, props_meta_, symbol_meta_);

    // ttCreateCoroutine / ttResumeCoroutine are coroutine.create / coroutine.resume
    lua_getglobal(L_, "coroutine");
    lua_getfield(L_, -1, "create");
    lua_setglobal(L_, "ttCreateCoroutine");
    lua_getfield(L_, -1, "resume");
    lua_setglobal(L_, "ttResumeCoroutine");
    lua_pop(L_, 1);
    lua_pushboolean(L_, 1);
    lua_setglobal(L_, "_ttbCollectGlobals");
    lua_register(L_, "ttSetErrorOnGlobalCreation", tt_set_error_on_global_creation);
    lua_register(L_, "ttDoSystemFile", tt_do_system_file);
    // engine flags the scripts read (ScriptManager::Initialize end): `loaded` is
    // smLoadFileFromLoadGame, which is cleared once it is read
    lua_pushboolean(L_, load_from_save_);
    lua_setglobal(L_, "loaded");
    load_from_save_ = false;
    lua_pushboolean(L_, 0);
    lua_setglobal(L_, "sceneOpenedFromTool");
    run_system_script();
}

// SetSystemScript (0x3aea84): the preferences' "LUA System File" (_system.lua) through
// ttDoSystemFile, when it exists
void ScriptManager::run_system_script() {
    PropertySet *prefs = world_.preferences();
    const PropertySet::Key *k = prefs->find(crc64("LUA System File"), world_.props());
    if (!k || k->value.s.empty()) return;
    std::string enc = k->value.s.substr(0, k->value.s.find_last_of('.')) + ".lenc";
    if (!res_.exists(k->value.s) && !(lenc::ready() && res_.exists(enc))) return;   // PC data: .lenc
    lua_getglobal(L_, "ttDoSystemFile");
    lua_pushstring(L_, k->value.s.c_str());
    if (lua_pcall(L_, 1, 0, 0) != 0) report_error(L_, ("system script " + k->value.s).c_str());
}

void ScriptManager::run_project_script() {
    PropertySet *prefs = world_.preferences();
    const PropertySet::Key *k = prefs->find(crc64("Project Script"), world_.props());
    if (!k || k->value.s.empty()) return;
    std::string enc = k->value.s.substr(0, k->value.s.find_last_of('.')) + ".lenc";
    if (!res_.exists(k->value.s) && !(lenc::ready() && res_.exists(enc))) return;
    do_load(k->value.s);
}

// TOMI_SCRIPT_PROFILE: an engine function called through a timer (upvalues: function, name)
static int timed_api(lua_State *L) {
    lua_CFunction fn = (lua_CFunction)lua_touserdata(L, lua_upvalueindex(1));
    const char *name = (const char *)lua_touserdata(L, lua_upvalueindex(2));
    uint64_t t0 = profile_now_us();
    int n = fn(L);
    profile_add(name, profile_now_us() - t0);
    return n;
}

void ScriptManager::register_api() {
    std::map<std::string, lua_CFunction> impl;
    for (const ApiFunction *t : {kApiThread, kApiMisc, kApiProperty, kApiAgent, kApiScene, kApiChore, kApiContainer, kApiDialog, kApiNode, kApiWalk, kApiSound, kApiPropCallback, kApiInput, kApiSaveLoad, kApiText})
        for (; t->name; t++) impl[t->name] = t->fn;
    // the functions ported after the call-site survey (api_extra.cpp); TOMI_NO_API_EXTRA=1: stubs
    if (!getenv("TOMI_NO_API_EXTRA"))
        for (const ApiFunction *t = kApiExtra; t->name; t++) impl[t->name] = t->fn;
    // the functions only chapters 2 - 5 call (api_later.cpp); TOMI_NO_API_LATER=1: stubs
    if (!getenv("TOMI_NO_API_LATER"))
        for (const ApiFunction *t = kApiLater; t->name; t++) impl[t->name] = t->fn;
    // TOMI_API_LOG: every function through the oracle-format logger (api_log.h)
    const bool logged = api_log::enabled();
    static bool reg_logged;
    for (const auto &a : kApiNames) {
        auto it = impl.find(a.name);
        if (logged) {
            if (!reg_logged) api_log::reg(a.name, it != impl.end());
            api_log::push(L_, a.name, it != impl.end() ? it->second : api_stub);
            lua_setglobal(L_, a.name);
        } else if (it != impl.end() && profile_scripts()) {
            lua_pushlightuserdata(L_, (void *)it->second);
            lua_pushlightuserdata(L_, (void *)profile_name(std::string("api:") + a.name));
            lua_pushcclosure(L_, timed_api, 2);
            lua_setglobal(L_, a.name);
        } else if (it != impl.end()) {
            lua_register(L_, a.name, it->second);
        } else {
            lua_pushstring(L_, a.name);
            lua_pushcclosure(L_, api_stub, 1);
            lua_setglobal(L_, a.name);
        }
    }
    if (logged) reg_logged = true;
}

void ScriptManager::note_stub(const char *name) {
    if (stub_calls_[name]++ == 0) plat_log(PLAT_LOG_DEBUG, "script API not ported yet: %s", name);
}

void ScriptManager::report_error(lua_State *L, const char *where) {
    const char *msg = lua_tostring(L, -1);
    plat_log(PLAT_LOG_ERROR, "%s: %s", where, msg ? msg : "(error object is not a string)");
    lua_pop(L, 1);
    errors_++;
}

// DoLoad (0x3b5348): load and run the file; then the global OnSetupAgent is remembered and
// ttSetErrorOnGlobalCreation() is called (also when loading failed).
bool ScriptManager::do_load(const std::string &name) {
    bool ok = false;
    most_recent_file_ = name;          // sMostRecentFile (0x3b570c)
    if (luaL_loadfile(L_, name.c_str()) != 0) {
        report_error(L_, ("ScriptManager::DoLoad( " + name + " ) Error").c_str());
    } else if (lua_pcall(L_, 0, LUA_MULTRET, 0) != 0) {
        report_error(L_, ("ScriptManager::DoLoad( " + name + " ) Error").c_str());
    } else {
        ok = true;
    }
    lua_settop(L_, 0);
    lua_getglobal(L_, "ttSetErrorOnGlobalCreation");
    if (lua_pcall(L_, 0, 0, 0) != 0) report_error(L_, "ttSetErrorOnGlobalCreation");
    return ok;
}

// ---- threads -------------------------------------------------------------------------------

ScriptThread *ScriptManager::create_thread(lua_State *L, int func_idx) {
    int nargs = lua_gettop(L) - func_idx;
    auto t = std::make_unique<ScriptThread>();
    t->id = next_id_++;
    t->born = updates_;
    if (profile_scripts()) {   // "lua:<file>:<line>" of the thread's function
        lua_Debug ar;
        lua_pushvalue(L, func_idx);
        if (lua_getinfo(L, ">S", &ar))
            t->label = profile_name(std::string("lua:") + ar.short_src + ":" + std::to_string(ar.linedefined));
    }
    lua_State *co = lua_newthread(L);
    t->co = co;
    t->ref = luaL_ref(L, LUA_REGISTRYINDEX);          // keeps the coroutine alive
    for (int i = 0; i <= nargs; i++) lua_pushvalue(L, func_idx + i);
    lua_xmove(L, co, nargs + 1);
    ScriptThread *raw = t.get();
    threads_.push_back(std::move(t));
    run_thread(raw, nargs);                            // CreateThreadPart2: runs at once
    return raw;
}

// RunThread (0x3b2a80): resume; a thread that does not yield is finished (state 4).
void ScriptManager::run_thread(ScriptThread *t, int nargs) {
    ScriptThread *prev = current_;
    current_ = t;
    t->state = ScriptThread::Ready;
    uint64_t rt0 = profile_scripts() ? profile_now_us() : 0;
    int r = lua_resume(t->co, nargs);
    if (rt0) profile_add(t->label, profile_now_us() - rt0);
    current_ = prev;
    if (r == LUA_YIELD) {
        lua_settop(t->co, 0);
    } else {
        if (r != 0) {
            std::string where = "script thread " + std::to_string(t->id);
            lua_Debug ar;
            for (int lv = 0; lv < 5 && lua_getstack(t->co, lv, &ar); lv++)
                if (lua_getinfo(t->co, "Sln", &ar))
                    where += std::string(lv ? " <- " : " (") + ar.short_src + ":" + std::to_string(ar.currentline) +
                             (ar.name ? std::string(" ") + ar.name : std::string());
            where += ")";
            report_error(t->co, where.c_str());
        }
        t->state = ScriptThread::Dead;
    }
}

int ScriptManager::yield(lua_State *L) {
    // Only a script thread can yield; called outside one (from the main chunk) it returns.
    if (!current_ || current_->co != L) return 0;
    return lua_yield(L, 0);
}

void ScriptManager::sleep_current(float seconds) {
    if (!current_) return;
    current_->state = ScriptThread::Sleeping;
    current_->timed = true;
    current_->sleep = seconds;
}

void ScriptManager::wait_current(std::function<bool()> until) {
    if (!current_) return;
    current_->state = ScriptThread::Sleeping;
    current_->timed = false;
    current_->wait = std::move(until);
}

// The handle a script holds is the thread's number, which is never used twice. It was the thread's address: an ended
// thread's memory goes to the next thread started, so a script that kept an old handle (ThreadKill of an effect or a
// timer that was over long ago) stopped some other, new thread - the game hung at places that worked the next time.
// TOMI_THREAD_BY_ADDRESS=1: as before.
static bool thread_by_address() {
    static const bool on = getenv("TOMI_THREAD_BY_ADDRESS") != nullptr;
    return on;
}

void ScriptManager::push_thread(lua_State *L, ScriptThread *t) {
    if (!t) { lua_pushnil(L); return; }
    lua_pushlightuserdata(L, thread_by_address() ? (void *)t : (void *)(uintptr_t)t->id);
}

ScriptThread *ScriptManager::thread_from(lua_State *L, int idx) {
    if (!lua_islightuserdata(L, idx)) return nullptr;
    void *p = lua_touserdata(L, idx);
    if (thread_by_address()) {
        for (auto &t : threads_) if (t.get() == p) return t.get();
        return nullptr;
    }
    for (auto &t : threads_) if ((uintptr_t)t->id == (uintptr_t)p) return t.get();
    return nullptr;
}

size_t ScriptManager::live_threads() const {
    size_t n = 0;
    for (auto &t : threads_) n += t->state != ScriptThread::Dead;
    return n;
}

std::vector<std::string> ScriptManager::describe_threads() const {
    std::vector<std::string> out;
    for (auto &t : threads_) {
        if (t->state == ScriptThread::Dead) continue;
        std::string line = "thread " + std::to_string(t->id) +
                           (t->state == ScriptThread::Sleeping ? (t->timed ? " sleeping (timer)" : " waiting") : " ready");
        lua_Debug ar;
        for (int lv = 0; lv < 3 && lua_getstack(t->co, lv, &ar); lv++)
            if (lua_getinfo(t->co, "Sl", &ar)) line += std::string(" <- ") + ar.short_src + ":" + std::to_string(ar.currentline);
        out.push_back(line);
    }
    return out;
}

void ScriptManager::cleanup_threads() {
    for (size_t i = 0; i < threads_.size();) {
        if (threads_[i]->state == ScriptThread::Dead && threads_[i].get() != current_) {
            luaL_unref(L_, LUA_REGISTRYINDEX, threads_[i]->ref);
            threads_.erase(threads_.begin() + i);
        } else {
            i++;
        }
    }
}

// Update (0x3b7d0c). Threads started during this update already ran once (CreateThread) and
// are left for the next one. (The original walks its live ScriptObject list; whether a thread
// created in the walk runs again in the same frame is to be checked against the oracle.)
void ScriptManager::update(float dt) {
    api_log::frame();
    ++updates_;
    frame_dt_ = dt;
    total_time_ += dt;
    // In the order of GameEngine::Loop (iPad 0x3364b8): PlaybackController::UpdatePlaybackControllers,
    // ..., Scene::UpdateScenes, Agent::SetupNewAgents, SaveLoadManager::Update (NewGame),
    // ScriptManager::Update (a pending LoadScript: Initialize + DoLoad, then the threads), ...,
    // Trigger::UpdateTriggers. So scenes requested earlier open (and their init functions run)
    // before a pending script restarts Lua - the PC oracle shows that order at start-up.
    if (L_) {
        { ProfileScope p("chores"); world_.advance(dt); }   // controllers
        {   // finished controllers go; the scripts' handles to them stop resolving
            const std::vector<const void *> gone = world_.drop_finished(dt);
            if (!gone.empty()) forget_controllers(gone);
        }
        { ProfileScope p("scenes"); world_.update(*this); }          // Scene::UpdateScenes: scene open / add / remove requests
        { ProfileScope p("prop callbacks"); process_property_callbacks(); }  // UpdatePropertyChanges (also after SetupNewAgents)
        check_camera_changes();   // a chore's "Active Camera" counts as a camera change too
    }
    save_load(*this).update(*this);    // SaveLoadManager::Update: NewGame / LoadGame requests
    if (!pending_load_.empty()) {
        std::string name = pending_load_;
        pending_load_.clear();
        world_.end_script_sounds();   // (ScriptManager::Shutdown: the scripts' sounds that do not drift go)
        initialize();
        do_load(name);
    }
    if (!L_) return;
    { ProfileScope p("input"); input_system(*this).process(*this); }     // InputMapper::ProcessEvents
    { ProfileScope p("dialog"); dialog_system(*this).periodic(*this); }   // DialogManager::PeriodicCall
    { ProfileScope p("sound"); sound_system(*this).update(*this); }      // Sound::UpdateSounds
    { ProfileScope p("footsteps"); footstep_system(*this).update(*this, dt); }   // WalkAnimator / FootSteps periodic calls
    { ProfileScope p("style"); style_system(*this).update(*this, dt); }      // Style::StyleIdleChanged (mood idles)
    ProfileScope prof_scripts("scripts");   // the threads and the rest of the frame
    size_t n = threads_.size();
    for (size_t i = 0; i < n && i < threads_.size(); i++) {
        ScriptThread *t = threads_[i].get();
        if (t->state == ScriptThread::Sleeping) {
            bool wake = false;
            if (t->timed) {
                t->sleep -= dt;
                if (t->sleep <= 0) { t->sleep = 0; t->timed = false; wake = true; }
            } else if (t->wait && [&] { ProfileScope pw("script waits"); return t->wait(); }()) {
                t->wait = nullptr;
                wake = true;
            }
            if (wake) run_thread(t, 0);                 // WakeThread (0x3b63dc)
        } else if (t->state == ScriptThread::Ready) {
            // a thread created earlier in this update (by the dialog system, a camera-change
            // callback...) ran once at its creation and goes on next update, as one created in
            // this loop does: examine.lua adds its scene, Yields and then needs it open - resumed in
            // the same update it found no scene (examine.lua:142, no recipe close-up).
            // TOMI_THREAD_SAME_UPDATE=1: as before.
            static const bool same_update = getenv("TOMI_THREAD_SAME_UPDATE") != nullptr;
            if (!same_update && t->born == updates_) continue;
            run_thread(t, 0);
        }
    }
    { ProfileScope p("thread cleanup"); cleanup_threads(); }
    // As if the scripts ran before the chores' placements (World::blocked_poses): an agent a script
    // moved this frame gets its chore blocking again over the script's value - in full where the
    // blocking's contribution is 1, else blended with what the script set. TOMI_SCRIPTS_WIN=1: the
    // scripts' writes stay, as before.
    static const bool scripts_win = getenv("TOMI_SCRIPTS_WIN") != nullptr;
    if (!scripts_win)
        for (const auto &bp : world_.blocked_poses) {
            if (world_.find_agent(bp.crc) != bp.a) continue;
            bool moved = false;   // only what a script's transform setter moved (not attachments, walking...)
            for (const Agent *m : world_.script_moved) if (m == bp.a) { moved = true; break; }
            if (!moved) continue;
            Agent *a = bp.a;
            const Transform &now = a->local;
            if (now.trans.x == bp.local.trans.x && now.trans.y == bp.local.trans.y && now.trans.z == bp.local.trans.z &&
                now.rot.x == bp.local.rot.x && now.rot.y == bp.local.rot.y && now.rot.z == bp.local.rot.z && now.rot.w == bp.local.rot.w)
                continue;   // untouched by the scripts
            if (static const bool rl = getenv("TOMI_REASSERT_LOG") != nullptr; rl) {   // debug
                static std::set<std::string> seen;
                if (seen.insert(a->name).second)
                    plat_log(PLAT_LOG_INFO, "reassert %s: blocking weight %.2f, script put %.2f %.2f %.2f (chore %.2f %.2f %.2f)", a->name.c_str(), bp.total,
                             now.trans.x, now.trans.y, now.trans.z, bp.local.trans.x, bp.local.trans.y, bp.local.trans.z);
            }
            Vec3 pos = bp.pos;
            Quat rot = bp.rot;
            float total = bp.total;
            if (total < 0.999f) {
                Quat q = now.rot;
                if (rot.x * q.x + rot.y * q.y + rot.z * q.z + rot.w * q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                const float wt = 1.0f - total;
                pos = pos + now.trans * wt;
                rot = {rot.x + q.x * wt, rot.y + q.y * wt, rot.z + q.z * wt, rot.w + q.w * wt};
                total = 1.0f;
            }
            a->local.trans = pos * (1.0f / total);
            a->local.rot = normalized(rot);
        }
    world_.blocked_poses.clear();
    world_.script_moved.clear();
    { ProfileScope p("triggers"); update_triggers(world_, *this); }   // Trigger::UpdateTriggers (after the scripts in GameEngine::Loop)
    { ProfileScope p("prop callbacks"); process_property_callbacks(); }     // UpdatePropertyChanges
    { ProfileScope p("held poses"); world_.hold_ended(); }                  // (what the animations ended by now leave behind)
}

}  // namespace tt
