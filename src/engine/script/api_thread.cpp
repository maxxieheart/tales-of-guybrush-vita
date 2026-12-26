// Script API, collection LuaThread (iPad GameEngine/LuaThread.cpp).
#include "script_manager.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

// luaThreadStart 0x3aa4c4: ThreadStart(function, args...) -> thread (nil if not a function)
int ThreadStart(lua_State *L) {
    if (lua_type(L, 1) != LUA_TFUNCTION) {
        lua_settop(L, 0);
        return 0;
    }
    ScriptThread *t = sm(L).create_thread(L, 1);
    lua_settop(L, 0);
    sm(L).push_thread(L, t);
    return 1;
}

// luaYield 0x3a9e6c: the thread goes on next frame
int Yield(lua_State *L) { return sm(L).yield(L); }

// luaGetFrameNumber / luaEngineGetFrameNumber: the frames so far (here: ScriptManager::update
// calls; the oracle's scripts use it, the game's do not)
int GetFrameNumber(lua_State *L) {
    lua_settop(L, 0);
    lua_pushnumber(L, (lua_Number)sm(L).frame_number());
    return 1;
}

// luaSleep 0x3aa350: Sleep(seconds)
int Sleep(lua_State *L) {
    float s = (float)lua_tonumber(L, 1);
    sm(L).sleep_current(s);
    lua_settop(L, 0);
    return sm(L).yield(L);
}

// luaThreadKill 0x3aa784: ThreadKill(thread [, cleanUpNow])
int ThreadKill(lua_State *L) {
    if (ScriptThread *t = sm(L).thread_from(L, 1)) sm(L).kill(t);
    lua_settop(L, 0);
    return 0;
}

// luaThreadIsRunning 0x3aa6b8: true if any of the given threads is ready or sleeping
int ThreadIsRunning(lua_State *L) {
    int n = lua_gettop(L);
    bool running = false;
    for (int i = 1; i <= n; i++) {
        ScriptThread *t = sm(L).thread_from(L, i);
        if (t && (t->state == ScriptThread::Ready || t->state == ScriptThread::Sleeping)) running = true;
    }
    lua_settop(L, 0);
    lua_pushboolean(L, running);
    return 1;
}

int GetCurrentThread(lua_State *L) {
    lua_settop(L, 0);
    sm(L).push_thread(L, sm(L).current_thread());
    return 1;
}

int GetNumExecutingThreads(lua_State *L) {
    lua_settop(L, 0);
    lua_pushnumber(L, (lua_Number)sm(L).live_threads());
    return 1;
}

// ThreadWakeAll: every sleeping thread is ready again
int ThreadWakeAll(lua_State *L) {
    lua_settop(L, 0);
    sm(L).wake_all();
    return 0;
}

}  // namespace

const ApiFunction kApiThread[] = {
    {"ThreadWakeAll", ThreadWakeAll},
    {"ThreadStart", ThreadStart},
    {"Yield", Yield},
    {"Sleep", Sleep},
    {"GetFrameNumber", GetFrameNumber},
    {"EngineGetFrameNumber", GetFrameNumber},
    {"ThreadKill", ThreadKill},
    {"ThreadIsRunning", ThreadIsRunning},
    {"GetCurrentThread", GetCurrentThread},
    {"GetNumExecutingThreads", GetNumExecutingThreads},
    {nullptr, nullptr},
};

}  // namespace tt
