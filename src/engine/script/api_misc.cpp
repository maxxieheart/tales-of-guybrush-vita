// Script API: collections LuaMisc and LuaFile, the first functions the boot scripts need
// (iPad GameEngine/LuaMisc.cpp, LuaFile.cpp).
#include <cmath>
#include <string>

#include "resource.h"
#include "script_manager.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "platform.h"
#include "script/script_value.h"
#include "props/property_set.h"
#include "scene/world.h"

#include <cstdlib>
#include <utility>

namespace tt {

bool user_file_exists(const std::string &name);   // api_saveload.cpp

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

// luaPrint 0x383150: Print(...) -> the console
int Print(lua_State *L) {
    std::string msg;
    for (int i = 1; i <= lua_gettop(L); i++) {
        const char *s = lua_tostring(L, i);
        msg += s ? s : luaL_typename(L, i);
    }
    plat_log(PLAT_LOG_INFO, "Print: %s", msg.c_str());
    lua_settop(L, 0);
    return 0;
}

// luaIsToolBuild 0x382028: false
int IsToolBuild(lua_State *L) {
    lua_settop(L, 0);
    lua_pushboolean(L, 0);
    return 1;
}

// luaGameMode 0x3817fc: does nothing in the shipped game
int GameMode(lua_State *L) { return 0; }

// luaLoadScript 0x38372c: LoadScript(name) -> ScriptManager::Load: the next update restarts the
// Lua state and runs the file.
// DoString: runs a piece of Lua. The PC build's menu buttons keep their action as a string
// ("Game_New();", button.lua Button:OnPress -> DoString); the iPad scripts never call it. Run as
// its own script thread (ScriptManager::Execute), so an action that waits does not stall the caller.
int DoString(lua_State *L) {
    const char *code = lua_tostring(L, 1);
    std::string c = code ? code : "";
    lua_settop(L, 0);
    if (!c.empty()) sm(L).execute(c);
    return 0;
}

// RenderForce_16_by_9_AspectRatio(on): the PC build's _project.lua calls it with true on PC - the
// picture becomes 16:9 inside the window, letterboxed (the real game: 1024 x 576 between black
// bars in 1024 x 768, tests/oracle/shots.txt), with the vertical field of view kept and the
// horizontal one wider. The logical viewport follows (text places, picking, screen positions).
int RenderForce_16_by_9_AspectRatio(lua_State *L) {
    bool on = lua_gettop(L) < 1 || lua_toboolean(L, 1);
    lua_settop(L, 0);
    World &w = sm(L).world();
    w.viewport_w = 1024;
    w.viewport_h = on ? 576 : 768;
    plat_log(PLAT_LOG_INFO, "picture %s (logical viewport %d x %d)", on ? "16:9" : "4:3", w.viewport_w, w.viewport_h);
    return 0;
}

// MathRotateAroundAxis(vector, axis, degrees): the vector turned about the axis (Rodrigues).
// directcontrol.lua turns the walker's forward vector with it every frame (DirectControl_UpdateDPad):
// without it the walk code stopped on a nil vector - Guybrush could not be moved on PC data.
int MathRotateAroundAxis(lua_State *L) {
    Vec3 v, k;
    bool ok = pop_vec3(L, 1, v) && pop_vec3(L, 2, k);
    float deg = (float)lua_tonumber(L, 3);
    lua_settop(L, 0);
    if (!ok) { lua_pushnil(L); return 1; }
    float len = std::sqrt(k.x * k.x + k.y * k.y + k.z * k.z);
    if (len < 1e-8f) { push_vec3(L, v); return 1; }
    k = {k.x / len, k.y / len, k.z / len};
    float r = deg * 0.017453292f, c = std::cos(r), sn = std::sin(r);
    Vec3 kxv{k.y * v.z - k.z * v.y, k.z * v.x - k.x * v.z, k.x * v.y - k.y * v.x};
    float kd = k.x * v.x + k.y * v.y + k.z * v.z;
    push_vec3(L, {v.x * c + kxv.x * sn + k.x * kd * (1 - c), v.y * c + kxv.y * sn + k.y * kd * (1 - c),
                  v.z * c + kxv.z * sn + k.z * kd * (1 - c)});
    return 1;
}

int LoadScript(lua_State *L) {
    const char *name = lua_tostring(L, 1);
    if (name) sm(L).request_load(name);
    lua_settop(L, 0);
    return 0;
}

// luaFileExists 0x37295c: the resource, or a script under its .lua / .lenc name, or a file of
// the user folder (save games: api_saveload.cpp)
int FileExists(lua_State *L) {
    const char *name = lua_tostring(L, 1);
    bool found = false;
    if (name) {
        std::string n = name;
        found = sm(L).resources().exists(n);
        // Port choice: the iPad's store front-end (cms_ui_main.lua, Telltale's online episode
        // browser) needs store data that no longer exists and has no use on the Vita. _boot.lua
        // runs it only when FileExists says it is there; otherwise it takes the path of the other
        // builds - Legal.lua, Episode_Boot, the episode's main menu. TOMI_STORE=1 keeps it.
        if (lower(n) == "cms_ui_main.lua" && !getenv("TOMI_STORE")) {
            lua_settop(L, 0);
            lua_pushboolean(L, 0);
            return 1;
        }
        size_t dot = n.rfind('.');
        std::string base = dot == std::string::npos ? n : n.substr(0, dot);
        if (!found) found = sm(L).resources().exists(base + ".lua") && dot != std::string::npos &&
                            lower(n.substr(dot)) == ".lua";
        if (!found) found = user_file_exists(n);
    }
    lua_settop(L, 0);
    lua_pushboolean(L, found);
    return 1;
}

int GetFrameTime(lua_State *L) {
    lua_settop(L, 0);
    lua_pushnumber(L, sm(L).frame_time());
    return 1;
}

// luaGetAverageFrameTime: the frame time averaged (here: this frame's - the port's frames are
// already steady). Missing, selectiondimmer.lua:60 (the hotspots shown while F4 / the Vita's L is
// held) failed on its nil and showed nothing (on the Vita).
int GetAverageFrameTime(lua_State *L) {
    lua_settop(L, 0);
    lua_pushnumber(L, sm(L).frame_time());
    return 1;
}

// The iPad build answers these with constants (luaIsEngineIPhone 0x... pushes true etc.)
int push_true(lua_State *L) { lua_settop(L, 0); lua_pushboolean(L, 1); return 1; }
int push_false(lua_State *L) { lua_settop(L, 0); lua_pushboolean(L, 0); return 1; }
int no_op(lua_State *L) { lua_settop(L, 0); return 0; }

// The selection dim (selectiondimmer.lua, while the hotspot key - F4, the Vita's L - is held). The
// iPad's are empty; the PC's keep the amount (0x68a8e0 -> 0x46b710: the global 0x90f4ec) and a flag
// on the agent's render object (0x68b350), and the renderer then draws fx_dimselection: the picture
// darkened to 0.2 but where the selectable agents are (render/glow.h).
int RenderSetSelectDimAmountAE(lua_State *L) {
    float v = (float)lua_tonumber(L, 1);
    lua_settop(L, 0);
    sm(L).world().select_dim = v;
    return 0;
}

int RenderSetAgentSelectableAE(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    bool on = lua_toboolean(L, 2) != 0;
    lua_settop(L, 0);
    if (a) a->select_ae = on;
    return 0;
}
// iPad answers by default; the PC build's (IsEnginePC true) when comparing with the PC oracle
int IsEngineIPhone(lua_State *L) { lua_settop(L, 0); lua_pushboolean(L, !sm(L).pc_platform); return 1; }
int IsEnginePC(lua_State *L) { lua_settop(L, 0); lua_pushboolean(L, sm(L).pc_platform); return 1; }
// luaRenderGetDisplayResolutions: a table of the display's modes (PC settings menu; the PC oracle
// returns a table); no display list here yet: an empty one
int RenderGetDisplayResolutions(lua_State *L) { lua_settop(L, 0); lua_newtable(L); return 1; }
// luaRenderGetQualityLevels: the render quality levels (PC settings menu, _project.lua when the
// preferences hold no "Render Quality" yet); none here yet: an empty table
int RenderGetQualityLevels(lua_State *L) { lua_settop(L, 0); lua_newtable(L); return 1; }

// CursorSet(props or a .prop name): the cursor's look - "Cursor Texture", "Cursor Color", "Cursor
// Offset X / Y", "Cursor Size" (pixels). The port draws no pointer of its own (the PC: the system's;
// the Vita: touch), but an inventory item held to use or combine (Inventory_SetCursor: the item's
// texture) is shown only as the cursor - without it the item vanished when picked (seen on the
// Vita). Kept in World::cursor_*; Renderer::draw_cursor draws it while it is an item's.
int CursorSet(lua_State *L) {
    World &w = sm(L).world();
    PropertySet *p = props_arg(L, 1);
    const bool named = lua_type(L, 1) == LUA_TSTRING;   // (cursor_on / cursor_off: the pointer)
    lua_settop(L, 0);
    w.cursor_tex.clear();
    w.cursor_rgba[0] = w.cursor_rgba[1] = w.cursor_rgba[2] = w.cursor_rgba[3] = 1;
    w.cursor_off[0] = w.cursor_off[1] = 0;
    w.cursor_size = 0;
    if (!p || named) return 0;
    if (const PropertySet::Key *k = p->find(crc64("Cursor Texture"), w.props())) w.cursor_tex = k->value.s;
    if (const PropertySet::Key *k = p->find(crc64("Cursor Color"), w.props())) {
        const char *m[4] = {"r", "g", "b", "a"};
        for (int i = 0; i < 4; i++) if (const MetaValue *c = k->value.member(m[i])) w.cursor_rgba[i] = (float)c->f;
    }
    if (const PropertySet::Key *k = p->find(crc64("Cursor Offset X"), w.props())) w.cursor_off[0] = (float)k->value.f;
    if (const PropertySet::Key *k = p->find(crc64("Cursor Offset Y"), w.props())) w.cursor_off[1] = (float)k->value.f;
    if (const PropertySet::Key *k = p->find(crc64("Cursor Size"), w.props())) w.cursor_size = (float)k->value.f;
    if (getenv("TOMI_CURSOR_LOG"))
        plat_log(PLAT_LOG_INFO, "CursorSet %s: texture '%s' colour %.2f %.2f %.2f %.2f offset %.0f %.0f size %.0f", p->name.c_str(),
                 w.cursor_tex.c_str(), w.cursor_rgba[0], w.cursor_rgba[1], w.cursor_rgba[2], w.cursor_rgba[3], w.cursor_off[0], w.cursor_off[1], w.cursor_size);
    return 0;
}

// CursorHide(true) as a scene that plays by itself begins, (false) after it: a held item goes with it (it stood in the
// picture where it was used, all through the talk)
int CursorHide(lua_State *L) {
    World &w = sm(L).world();
    w.cursor_hidden = lua_toboolean(L, 1) != 0;
    if (getenv("TOMI_CURSOR_LOG")) plat_log(PLAT_LOG_INFO, "CursorHide %d", w.cursor_hidden);
    lua_settop(L, 0);
    return 0;
}
int CursorHidden(lua_State *L) { lua_settop(L, 0); lua_pushboolean(L, sm(L).world().cursor_hidden); return 1; }

// luaPlatformGetLaunchURL: the URL the app was opened with; none
int PlatformGetLaunchURL(lua_State *L) { lua_settop(L, 0); lua_pushstring(L, ""); return 1; }

// luaLocalizationGetEnabled(language): true when the language's folder exists; English only so far
int LocalizationGetEnabled(lua_State *L) {
    const char *lang = lua_tostring(L, 1);
    bool on = lang && lower(lang) == "english";
    lua_settop(L, 0);
    lua_pushboolean(L, on);
    return 1;
}

// luaGetTotalTime: seconds since start (the engine's frame clock)
int GetTotalTime(lua_State *L) { lua_settop(L, 0); lua_pushnumber(L, sm(L).total_time()); return 1; }

// luaFileGetHomeDirectory: the user folder's name; the port keeps user files under the save root
int FileGetHomeDirectory(lua_State *L) { lua_settop(L, 0); lua_pushstring(L, ""); return 1; }

// luaSymbolToString: the name when known
int SymbolToString(lua_State *L) {
    uint64_t crc;
    std::string name;
    bool ok = symbol_arg(L, 1, crc, &name);
    lua_settop(L, 0);
    if (!ok) { lua_pushnil(L); return 1; }
    if (name.empty()) name = "Symbol<" + std::to_string(crc) + ">";
    lua_pushstring(L, name.c_str());
    return 1;
}

// luaRandomInt(lo, hi), luaRandomFloat(lo, hi): the engine's Random (Random.cpp) - here rand()
// for now (to be replaced by the original generator for the oracle comparisons)
int RandomInt(lua_State *L) {
    int lo = (int)(float)lua_tonumber(L, 1), hi = (int)(float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (hi < lo) std::swap(lo, hi);
    lua_pushinteger(L, lo + rand() % (hi - lo + 1));
    return 1;
}
// RandomFloat: lo + (hi - lo) * (rand() / RAND_MAX) (iPad 0x382778, PC 0x6a7660: rand() / 32767.0
// stored as a float first); rand is tomi_rand when set (MSVC's, for the PC oracle: api_log.h)
int RandomFloat(lua_State *L) {
    float lo = (float)lua_tonumber(L, 1), hi = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    int r = tomi_rand ? tomi_rand() : rand();
    float f = (float)((double)r / (double)(tomi_rand ? tomi_rand_max : RAND_MAX));
    lua_pushnumber(L, lo + (hi - lo) * f);
    return 1;
}

// ResourceSetLoadingCall(code): the engine runs the code while resources load (the original's
// _system.lua: "System_Loading()", the loading screen, during its requires; "" ends it). It runs on a
// Lua thread of its own (made here, kept in the registry), not the one that is loading.
static std::string g_loading_code;
static int g_loading_thread = LUA_NOREF;
static lua_State *g_loading_L = nullptr;
static bool g_in_loading_call = false;
int ResourceSetLoadingCall(lua_State *L) {
    g_loading_code = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    if (!g_loading_code.empty() && g_loading_thread == LUA_NOREF) {
        g_loading_L = lua_newthread(L);
        g_loading_thread = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_settop(L, 0);
    return 0;
}
// RenderFullscreenTexture(texture, show): the picture over the whole screen, shown at once
int RenderFullscreenTexture(lua_State *L) {
    if (lua_isstring(L, 1) && g_fullscreen_texture) g_fullscreen_texture(lua_tostring(L, 1));
    lua_settop(L, 0);
    return 0;
}
bool loading_call_set() { return !g_loading_code.empty(); }
void loading_call_tick_impl() {
    static uint64_t last = 0;
    if (g_loading_code.empty() || !g_loading_L || g_in_loading_call) return;
    const uint64_t now = plat_ticks_us();
    if (last && now - last < 100000) return;   // (at most every 0.1 s)
    last = now;
    static int runs = 0;
    if (runs++ == 0) plat_log(PLAT_LOG_INFO, "loading call: %s (while resources load)", g_loading_code.c_str());
    g_in_loading_call = true;
    if (luaL_loadstring(g_loading_L, g_loading_code.c_str()) == 0) {
        if (lua_pcall(g_loading_L, 0, 0, 0) != 0) {
            plat_log(PLAT_LOG_WARN, "loading call: %s", lua_tostring(g_loading_L, -1));
            lua_pop(g_loading_L, 1);
        }
    } else lua_pop(g_loading_L, 1);
    g_in_loading_call = false;
}

// luaTypeName(value) 0x3853c4: the Lua type name ("nil", "number", "string", "table" ...); for a
// script object its engine class name ("Agent", "Handle<Scene>", "Handle<PropertySet>" ...)
int TypeName(lua_State *L) {
    std::string t = luaL_typename(L, 1);
    if (ScriptObj *o = sm(L).object_at(L, 1)) {
        switch (o->kind) {
        case ScriptObj::AgentObj: t = "Agent"; break;
        case ScriptObj::SceneObj: t = "Handle<Scene>"; break;
        case ScriptObj::PropsObj: t = "Handle<PropertySet>"; break;
        case ScriptObj::SymbolObj: t = "Symbol"; break;
        case ScriptObj::ControllerObj: t = "PlaybackController"; break;
        case ScriptObj::ContainerObj: t = "ContainerInterface"; break;
        case ScriptObj::ResourceObj: {
            size_t dot = o->name.rfind('.');
            std::string ext = dot == std::string::npos ? "" : o->name.substr(dot + 1);
            static const char *const kExt[][2] = {{"chore", "Chore"}, {"anm", "Animation"}, {"d3dtx", "T3Texture"},
                {"d3dmesh", "D3DMesh"}, {"skl", "Skeleton"}, {"dlg", "DialogResource"}, {"dlog", "Dlg"},
                {"wbox", "WalkBoxes"}, {"font", "Font"}, {"imap", "InputMapper"}, {"scene", "Scene"}, {"prop", "PropertySet"}};
            t = "Handle<?>";
            for (auto &e : kExt) if (ext == e[0]) t = std::string("Handle<") + e[1] + ">";
            break;
        }
        }
    }
    lua_settop(L, 0);
    lua_pushstring(L, t.c_str());
    return 1;
}

// String::SetExtention / FileName helpers (luaFileStripExtention, luaFileSetExtention,
// luaFileGetFileName)
std::string strip_ext(const std::string &n) {
    size_t dot = n.rfind('.'), slash = n.find_last_of("/:");
    size_t bs = n.rfind('\\');
    if (bs != std::string::npos && (slash == std::string::npos || bs > slash)) slash = bs;
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return n;
    return n.substr(0, dot);
}
int FileStripExtention(lua_State *L) {
    std::string n = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    lua_settop(L, 0);
    lua_pushstring(L, strip_ext(n).c_str());
    return 1;
}
int FileSetExtention(lua_State *L) {
    std::string n = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    std::string e = lua_tostring(L, 2) ? lua_tostring(L, 2) : "";
    lua_settop(L, 0);
    if (!e.empty() && e[0] == '.') e = e.substr(1);
    lua_pushstring(L, (strip_ext(n) + (e.empty() ? "" : "." + e)).c_str());
    return 1;
}
int FileGetFileName(lua_State *L) {
    std::string n = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    lua_settop(L, 0);
    size_t slash = n.find_last_of("/:");
    size_t bs = n.rfind('\\');
    if (bs != std::string::npos && (slash == std::string::npos || bs > slash)) slash = bs;
    lua_pushstring(L, slash == std::string::npos ? n.c_str() : n.substr(slash + 1).c_str());
    return 1;
}

// luaResourceGetName(object): the resource's file name
int ResourceGetName(lua_State *L) {
    ScriptObj *o = sm(L).object_at(L, 1);
    std::string n;
    if (o && o->kind == ScriptObj::ResourceObj) n = o->name;
    else if (o && o->kind == ScriptObj::PropsObj && o->ptr) n = static_cast<PropertySet *>(o->ptr)->name;
    else if (o && o->kind == ScriptObj::SceneObj && o->ptr) n = static_cast<Scene *>(o->ptr)->name;
    lua_settop(L, 0);
    if (o) lua_pushstring(L, n.c_str());
    else lua_pushnil(L);
    return 1;
}

// luaEngineQuit: the game ends - Game_Quit (game.lua) after the menu's Quit -> Yes, the music
// and ambience faded and the overlay faded out. The game program stops at its next frame (the PC
// window closes; the Vita goes back to the home screen); the test programs carry on.
int EngineQuit(lua_State *L) {
    lua_settop(L, 0);
    sm(L).quit_requested = true;
    plat_log(PLAT_LOG_INFO, "EngineQuit: the game ends");
    return 0;
}

// HttpGetAndWait / HttpParseJson (the iPad store page): the port is offline - nil, as the
// original returns when the request fails
int push_nil(lua_State *L) { lua_settop(L, 0); lua_pushnil(L); return 1; }

}  // namespace

const ApiFunction kApiMisc[] = {
    {"IsRegistered", push_true},             // luaIsRegistered: true (the full game)
    {"TypeName", TypeName},
    {"RenderDelay", no_op},
    {"RolloverResetStatus", no_op},
    {"RenderSetSelectDimAmountAE", RenderSetSelectDimAmountAE},
    {"RenderUseLightsRadiusForDistances", no_op},   // (_project.lua: true, the renderer's default - Renderer::light_radius_distances_)
    {"RenderSetAgentSelectableAE", RenderSetAgentSelectableAE},
    {"CameraSettle", no_op},
    {"FileStripExtention", FileStripExtention},
    {"FileSetExtention", FileSetExtention},
    {"FileGetFileName", FileGetFileName},
    {"ResourceGetName", ResourceGetName},
    {"EngineQuit", EngineQuit},
    {"HttpGetAndWait", push_nil},
    {"HttpParseJson", push_nil},
    {"CursorSet", CursorSet},
    {"IsEngineIPhone", IsEngineIPhone},
    {"IsEnginePC", IsEnginePC},
    {"RenderGetDisplayResolutions", RenderGetDisplayResolutions},
    {"RenderGetQualityLevels", RenderGetQualityLevels},
    {"IsEngineWii", push_false},
    {"IsEnginePS3", push_false},
    {"IsEngineXbox360", push_false},
    {"IsRunningFromMaya", push_false},
    {"IsRunningFromCommandLine", push_false},
    {"IsEditorMode", push_false},
    {"CursorHide", CursorHide},
    {"CursorHidden", CursorHidden},
    {"PlatformGetLaunchURL", PlatformGetLaunchURL},
    {"LocalizationGetEnabled", LocalizationGetEnabled},
    {"GetTotalTime", GetTotalTime},
    {"FileGetHomeDirectory", FileGetHomeDirectory},
    {"SymbolToString", SymbolToString},
    {"RandomInt", RandomInt},
    {"RandomFloat", RandomFloat},
    {"ResourceSetLoadingCall", ResourceSetLoadingCall},
    {"RenderFullscreenTexture", RenderFullscreenTexture},
    {"Print", Print},
    {"IsToolBuild", IsToolBuild},
    {"GameMode", GameMode},
    {"LoadScript", LoadScript},
    {"DoString", DoString},
    {"MathRotateAroundAxis", MathRotateAroundAxis},
    {"RenderForce_16_by_9_AspectRatio", RenderForce_16_by_9_AspectRatio},
    {"FileExists", FileExists},
    {"GetFrameTime", GetFrameTime},
    {"GetAverageFrameTime", GetAverageFrameTime},
    {nullptr, nullptr},
};

std::function<void(const std::string &)> g_fullscreen_texture;
void loading_call_tick() { loading_call_tick_impl(); }
bool loading_call_active() { return loading_call_set(); }

}  // namespace tt
