// ScriptManager: the Lua state, script threads and the script API.
// Follows the iPad build's ScriptManager (GameEngine/ScriptManager.cpp):
//   Initialize 0x3b6c50   new state, standard libraries, print/_ALERT/error, the 48 API collections
//   Update     0x3b7d0c   a pending LoadScript restarts the state; then sleeping threads whose time
//                         is up and ready threads are resumed
//   CreateThread 0x33be0 (+Part1 0x339ec, Part2 0x331b4)   a thread runs at once, until it yields
//   RunThread 0x3b2a80, WakeThread 0x3b63dc, DoLoad 0x3b5348, ttg_luaL_loadfile 0x3b5bac
// A thread is a Lua coroutine; states as in the original's ScriptObject (+0x1c):
//   2 sleeping (timer or a wait handler), 3 ready (runs next Update), 4 dead.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct lua_State;

namespace tt {

class ResourceSystem;
class World;
class Scene;
class PropertySet;
struct Agent;
struct Controller;

// The Lua side of an engine object (the original's ScriptObject, ScriptObject.cpp): one table
// per object, created on first use and kept (registry reference); table["__ScriptObject"] holds a
// userdata pointing here. Agent tables also carry mProps (the agent's property set object);
// property-set tables have the PropertySet metatable (__index / __newindex read and write keys),
// Symbol tables a metatable with __eq (a Symbol equals a string of the same CRC).
struct ScriptObj {
    enum Kind { AgentObj, SceneObj, PropsObj, SymbolObj, ResourceObj, ControllerObj, ContainerObj } kind;
    void *ptr = nullptr;      // Agent* / Scene* / PropertySet*; nullptr once the object is gone
    uint64_t crc = 0;         // Symbol
    std::string name;         // Resource (file name)
    int ref = -1;
};

struct ScriptThread {
    enum State { Sleeping = 2, Ready = 3, Dead = 4 };
    int ref = -1;                 // registry reference to the coroutine
    lua_State *co = nullptr;
    State state = Ready;
    float sleep = 0;              // seconds left when sleeping on a timer
    bool timed = false;
    // a wait condition (chore finished, dialog done ...): checked every Update while sleeping;
    // returns true when the thread may go on
    std::function<bool()> wait;
    int id = 0;
    unsigned long born = 0;       // the update it was created in (ScriptManager::updates_)
    const char *label = "?";   // where its function is defined (TOMI_SCRIPT_PROFILE)
};

class ScriptManager {
public:
    ScriptManager(ResourceSystem &res, World &world) : res_(res), world_(world) {}
    ~ScriptManager();

    void initialize();                       // (re)creates the Lua state
    void shutdown();
    // Loads and runs a script file now (DoLoad); false on a load or run error.
    bool do_load(const std::string &name);
    // Engine start-up, once, after the first initialize(): DoLoad of the preferences' "Project
    // Script" (_project.lua: dialog and text behaviour, preferences) before the boot script
    // (PC 0x51e780 -> DoLoad 0x514dc0; the oracle log shows it at frame 0 only).
    void run_project_script();
    // LoadScript (ScriptManager::Load 0x3ae788): remembered, done by the next update() after a
    // fresh initialize(). `from_save` (smLoadFileFromLoadGame) is what that state's global
    // `loaded` says: true when a save game restarts the script (SaveLoadManager::Update).
    void request_load(const std::string &name, bool from_save = false) {
        pending_load_ = name;
        load_from_save_ = from_save;
    }
    // ScriptManager::sMostRecentFile: the last file DoLoad ran (or ScriptManagerSetCurrentScriptName
    // gave). A save game records it, and loading one runs it again.
    const std::string &most_recent_file() const { return most_recent_file_; }
    void set_most_recent_file(const std::string &name) { most_recent_file_ = name; }
    // New games and loaded games go through the save system (save/save_load.h): NewGame /
    // LoadGame requests are handled at the next update, before a pending script load.
    void update(float dt);

    lua_State *state() const { return L_; }
    ResourceSystem &resources() { return res_; }
    // the scripts read since the last call, with their text (the PC's, kept for the program's run): what they start is read
    // ahead when their place opens (scene/style.cpp)
    struct ScriptText { std::string name; const std::vector<uint8_t> *text; };
    void script_read(const std::string &name, const std::vector<uint8_t> *text) { if (read_.size() < 500) read_.push_back({name, text}); }
    std::vector<ScriptText> scripts_read() { std::vector<ScriptText> r; r.swap(read_); return r; }
    World &world() { return world_; }

    // script objects
    void push_agent(lua_State *L, Agent *a);
    void push_scene(lua_State *L, Scene *s);
    void push_props(lua_State *L, PropertySet *p);
    void push_symbol(lua_State *L, uint64_t crc);
    void push_resource(lua_State *L, const std::string &name);
    void push_controller(lua_State *L, Controller *c);
    void push_container(lua_State *L, PropertySet *owner, uint64_t key);
    ScriptObj *object_at(lua_State *L, int idx);   // nullptr if not a script object
    void forget_scene(Scene *s);                  // its agents' objects stop resolving
    void forget_controllers(const std::vector<const void *> &gone);   // (World::drop_finished)
    // Symbol names seen (for printing); Symbols themselves are CRC64s
    void note_symbol_name(uint64_t crc, const std::string &name);
    const std::string *symbol_name(uint64_t crc) const;

    // engine -> script calls
    void execute(const std::string &code);                    // ScriptManager::Execute: as a thread
    void call_if_exists(const char *fn, Scene *arg);          // EngineOnSceneOpenFinished ...
    void process_property_callbacks();   // PropertySet::UpdatePropertyChanges (api_propcb.cpp)
    void camera_changed(Scene *s);         // Scene::DoCameraChangeCallback
    void check_camera_changes();           // ... also when a chore changed the view camera
    void drop_property_callbacks();
    void call_if_exists(const std::string &fn, Agent *a, Agent *b);   // trigger callbacks (b may be null)
    void add_agent_setup_callback(lua_State *L, int idx);     // EngineAddOnAgentSetupCallback
    void setup_new_agents(const std::vector<Agent *> &agents);
    float frame_time() const { return frame_dt_; }
    float total_time() const { return total_time_; }
    unsigned long frame_number() const { return updates_; }   // update() calls so far
    // the platform the scripts are told they run on: iPad (default) or, for comparisons with the
    // PC oracle on PC data (docs/verification.md), PC
    bool pc_platform = false;
    // EngineQuit (the PC game's Quit -> Yes, after its fade-out): the program ends at its next frame
    // (set by the update, read by the main loop - app/game_main.cpp)
    std::atomic<bool> quit_requested{false};

    // threads
    ScriptThread *current_thread() const { return current_; }
    ScriptThread *thread_from(lua_State *L, int idx);   // the handle a script holds
    void push_thread(lua_State *L, ScriptThread *t);
    // ThreadStart(func, args...) on the stack from `func_idx`: creates and runs the thread.
    ScriptThread *create_thread(lua_State *L, int func_idx);
    void sleep_current(float seconds);
    void wait_current(std::function<bool()> until);
    int yield(lua_State *L);                 // from a C function: return ScriptManager::yield(L)
    void kill(ScriptThread *t) { if (t) t->state = ScriptThread::Dead; }
    void wake_all() {
        for (auto &t : threads_)
            if (t->state == ScriptThread::Sleeping) { t->state = ScriptThread::Ready; t->timed = false; t->wait = nullptr; }
    }
    size_t live_threads() const;
    // one line per live thread: id, state, where it stopped (debugging / tests)
    std::vector<std::string> describe_threads() const;

    // ControllerSetScene: controllers (by id) that stop when their scene closes (forget_scene)
    std::map<int, const Scene *> controller_scenes;

    // API functions that are not ported yet: call counts (name -> calls)
    const std::map<std::string, int> &stub_calls() const { return stub_calls_; }
    void note_stub(const char *name);
    int errors() const { return errors_; }
    void report_error(lua_State *L, const char *where);   // pops the message

    static ScriptManager *of(lua_State *L);   // the manager that owns L

private:
    void run_thread(ScriptThread *t, int nargs);
    void cleanup_threads();
    void register_api();
    void run_system_script();

    ScriptObj *object(ScriptObj::Kind k, void *ptr, uint64_t crc, const std::string &name);
    void push_object(lua_State *L, ScriptObj *o);

    ResourceSystem &res_;
    std::vector<ScriptText> read_;
    World &world_;
    lua_State *L_ = nullptr;
    std::map<std::string, std::unique_ptr<ScriptObj>> objects_;   // by kind + identity
    std::vector<std::unique_ptr<ScriptObj>> forgotten_;           // removed controllers' (forget_controllers)
    std::map<uint64_t, std::string> symbol_names_;
    std::vector<int> agent_setup_refs_;
    int props_meta_ = -1, symbol_meta_ = -1;
    std::vector<std::unique_ptr<ScriptThread>> threads_;
    ScriptThread *current_ = nullptr;
    int next_id_ = 1;
    float frame_dt_ = 0, total_time_ = 0;
    unsigned long updates_ = 0;   // update() calls so far (ScriptThread::born)
    std::string pending_load_, most_recent_file_;
    bool load_from_save_ = false;
    std::map<std::string, int> stub_calls_;
    int errors_ = 0;
};

// The API: every name the iPad build registers. Implemented functions are listed in api_*.cpp
// tables; the rest are stubs that count their calls (ScriptManager::stub_calls).
struct ApiFunction { const char *name; int (*fn)(lua_State *); };
extern const ApiFunction kApiThread[], kApiMisc[], kApiProperty[], kApiAgent[], kApiScene[], kApiChore[], kApiContainer[], kApiDialog[], kApiNode[], kApiWalk[], kApiSound[], kApiPropCallback[], kApiInput[], kApiSaveLoad[], kApiText[], kApiExtra[], kApiLater[];

// the loading screen's script side (api_misc.cpp): RenderFullscreenTexture draws through this, and
// loading_call_tick runs ResourceSetLoadingCall's code (at most every 0.1 s) - called at resource loads
extern std::function<void(const std::string &)> g_fullscreen_texture;
void loading_call_tick();
bool loading_call_active();   // ResourceSetLoadingCall's code is set

}  // namespace tt
