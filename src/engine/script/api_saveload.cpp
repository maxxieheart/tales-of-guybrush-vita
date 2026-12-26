// Script API: collection LuaSaveLoad and the save-folder parts of LuaFile / LuaMisc
// (iPad GameEngine/LuaSaveLoad.cpp, LuaFile.cpp). The work is in save/save_load.h.
//
// Files: the scripts name the save folder with FileGetUserDirectory() (and their own property
// files with FileGetHomeDirectory()); both are "" in the port, so a save game is a plain file
// name in the platform's save folder (plat_save_*).
#include <cctype>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "save/save_load.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

std::string arg_string(lua_State *L, int idx) {
    const char *s = lua_tostring(L, idx);
    return s ? s : "";
}

// String::FileName: what follows the last folder separator
std::string file_part(const std::string &n) {
    size_t slash = n.find_last_of("/\\:");
    return slash == std::string::npos ? n : n.substr(slash + 1);
}

// luaSaveGame 0x3982d0: SaveGame(name [, bool]) -> the file name written, or nil.
// The name's file part with the extension ".save" (FileSysBase::GoHome first: the user folder).
int SaveGame(lua_State *L) {
    std::string name = arg_string(L, 1);
    lua_settop(L, 0);
    std::string file = SaveLoadManager::save_file_name(name);
    if (!file.empty() && save_load(sm(L)).save(sm(L), file)) lua_pushstring(L, file.c_str());
    else lua_pushnil(L);
    return 1;
}

// luaLoadGame 0x398198: LoadGame(name) -> SaveLoadManager::Load (done at the next frame).
// (It also asks for at least 3 frames of RenderDelay: no renderer yet.)
int LoadGame(lua_State *L) {
    std::string name = arg_string(L, 1);
    lua_settop(L, 0);
    if (!name.empty()) save_load(sm(L)).request(file_part(name));
    return 0;
}

// luaNewGame 0x39867c: NewGame(name) -> SaveLoadManager::NewGame: the same request as LoadGame
// (a .lua starts that script, anything else is a save game)
int NewGame(lua_State *L) {
    std::string name = arg_string(L, 1);
    lua_settop(L, 0);
    if (!name.empty()) save_load(sm(L)).request(name);
    return 0;
}

// luaPropertyDontSaveInSaveGames 0x38dbe8: the set's flag 0x200 (and 0x100 cleared)
int PropertyDontSaveInSaveGames(lua_State *L) {
    PropertySet *ps = props_arg(L, 1);
    lua_settop(L, 0);
    if (ps) ps->dont_save = true;
    return 0;
}

// luaAgentRestore 0x348ec8: AgentRestore(agent [, flags]) -> Scene::RestoreAgentToInitial
// (flags default 0xfffffff: 1 place and attachment, 2 visibility)
int AgentRestore(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    uint32_t flags = lua_gettop(L) >= 2 ? (uint32_t)(int64_t)lua_tonumber(L, 2) : 0xfffffffu;
    lua_settop(L, 0);
    SaveLoadManager::restore_to_initial(sm(L), a, flags);
    return 0;
}

// luaGameSetSaveDataGameName 0x383948: the game's name for the platform's save data
// (GameEngine::SetSaveDataGameName); the port's save folder is fixed by the platform layer
std::string g_save_data_name;
int GameSetSaveDataGameName(lua_State *L) {
    g_save_data_name = arg_string(L, 1);
    lua_settop(L, 0);
    return 0;
}

// luaScriptManagerGetCurrentScriptName / SetCurrentScriptName: ScriptManager::sMostRecentFile
int ScriptManagerGetCurrentScriptName(lua_State *L) {
    lua_settop(L, 0);
    lua_pushstring(L, sm(L).most_recent_file().c_str());
    return 1;
}
int ScriptManagerSetCurrentScriptName(lua_State *L) {
    std::string n = arg_string(L, 1);
    lua_settop(L, 0);
    sm(L).set_most_recent_file(n);
    return 0;
}

// luaFileGetUserDirectory: the user folder (the save games); "" = the platform's save folder
int FileGetUserDirectory(lua_State *L) { lua_settop(L, 0); lua_pushstring(L, ""); return 1; }

// a file mask as FileSysBase::FindFirst takes it: '*' any run of characters, '?' one; no case
bool mask_match(const char *m, const char *s) {
    for (; *m; m++, s++) {
        if (*m == '*') {
            for (const char *t = s;; t++) {
                if (mask_match(m + 1, t)) return true;
                if (!*t) return false;
            }
        }
        if (!*s) return false;
        if (*m != '?' && tolower((unsigned char)*m) != tolower((unsigned char)*s)) return false;
    }
    return !*s;
}

// luaFileFindFirst(mask, folder) / luaFileFindNext(mask): the files of a folder that match,
// one at a time (nil at the end). The user folder only (save games); elsewhere none.
std::vector<std::string> g_found;
size_t g_found_next = 0;
int FileFindFirst(lua_State *L) {
    std::string mask = file_part(arg_string(L, 1)), dir = arg_string(L, 2);
    lua_settop(L, 0);
    g_found.clear();
    g_found_next = 0;
    if (dir.empty()) {
        struct Ctx { const std::string *mask; std::vector<std::string> *out; } ctx{&mask, &g_found};
        plat_save_list([](const char *name, void *u) {
            auto *c = static_cast<Ctx *>(u);
            if (mask_match(c->mask->c_str(), name)) c->out->push_back(name);
        }, &ctx);
    } else {
        sm(L).note_stub("<FileFindFirst outside the user folder>");
    }
    if (g_found_next < g_found.size()) lua_pushstring(L, g_found[g_found_next++].c_str());
    else lua_pushnil(L);
    return 1;
}
int FileFindNext(lua_State *L) {
    lua_settop(L, 0);
    if (g_found_next < g_found.size()) lua_pushstring(L, g_found[g_found_next++].c_str());
    else lua_pushnil(L);
    return 1;
}

// luaFileDelete(name): a file of the user folder
int FileDelete(lua_State *L) {
    std::string n = file_part(arg_string(L, 1));
    lua_settop(L, 0);
    bool ok = !n.empty() && plat_save_delete(n.c_str()) == 0;
    lua_pushboolean(L, ok);
    return 1;
}

// luaFileMakeReadOnly / luaFileMakeWriteable: the save folder has no read-only files
int no_op(lua_State *L) { lua_settop(L, 0); return 0; }

}  // namespace

// A file in the user folder (FileExists, api_misc.cpp): a plain name the save folder has
bool user_file_exists(const std::string &name) {
    std::string n = file_part(name);
    return !n.empty() && plat_save_exists(n.c_str());
}

const ApiFunction kApiSaveLoad[] = {
    {"SaveGame", SaveGame},
    {"LoadGame", LoadGame},
    {"NewGame", NewGame},
    {"PropertyDontSaveInSaveGames", PropertyDontSaveInSaveGames},
    {"AgentRestore", AgentRestore},
    {"GameSetSaveDataGameName", GameSetSaveDataGameName},
    {"ScriptManagerGetCurrentScriptName", ScriptManagerGetCurrentScriptName},
    {"ScriptManagerSetCurrentScriptName", ScriptManagerSetCurrentScriptName},
    {"FileGetUserDirectory", FileGetUserDirectory},
    {"FileFindFirst", FileFindFirst},
    {"FileFindNext", FileFindNext},
    {"FileDelete", FileDelete},
    {"FileMakeReadOnly", no_op},
    {"FileMakeWriteable", no_op},
    {nullptr, nullptr},
};

}  // namespace tt
