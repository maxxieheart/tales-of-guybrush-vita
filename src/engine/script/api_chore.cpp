// Script API: chores and playback controllers (iPad LuaChore.cpp, LuaPlaybackController.cpp).
// For now a controller is a clock: it runs for the chore's mLength (from the .chore header) at its
// speed; the animation itself comes with the animation system (Phase 2). Scripts that wait on a
// chore (ChorePlayAndWait 0x35dfc4: PlaybackController::Play, SleepThread until it ends) therefore
// go on at the right time.
#include <cstdint>
#include <cstdlib>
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

Controller *controller_arg(lua_State *L, int idx) {
    if (ScriptObj *o = sm(L).object_at(L, idx))
        if (o->kind == ScriptObj::ControllerObj) return static_cast<Controller *>(o->ptr);
    return nullptr;
}

std::string chore_name(lua_State *L, int idx) {
    if (lua_isstring(L, idx)) {
        std::string n = lua_tostring(L, idx);
        if (lower(n).find(".chore") == std::string::npos) n += ".chore";
        return n;
    }
    if (ScriptObj *o = sm(L).object_at(L, idx))
        if (o->kind == ScriptObj::ResourceObj) return o->name;
    return "";
}

// ChorePlay(chore [, priority [, from, to]...]) -> controller (luaChorePlay): after the priority
// come pairs of agent names - the chore's agent `from` played on `to` (a Map<String, String> the
// chore instance gets). The port takes the "default" one (Controller::owner): the menus' buttons
// play ui_menu_text_select.chore with "default" -> the button, which keys its Non-Proportional
// Text Scale - the highlight. Other pairs are noted, not applied. The priority (a number) is the
// controller's (PlaybackController priority: of chores keying the same property the higher one
// wins, chore_play.cpp; and Controller::script_priority for the pose); without one the port's default stays.
void chore_remap(lua_State *L, Controller *c) {
    if (!c) return;
    const int top = lua_gettop(L);
    if (top >= 2 && lua_type(L, 2) == LUA_TNUMBER) c->script_priority((int)lua_tonumber(L, 2));
    for (int i = 3; i + 1 <= top; i += 2) {
        const char *from = lua_tostring(L, i);
        std::string to = lua_type(L, i + 1) == LUA_TSTRING ? lua_tostring(L, i + 1) : "";
        if (to.empty() && lua_istable(L, i + 1))
            if (Agent *a = agent_arg(L, i + 1)) to = a->name;
        if (!from || to.empty()) continue;
        if (lower(from) == "default") {
            if (Agent *a = sm(L).world().find_agent(to)) c->play_on(a);
        } else {
            sm(L).note_stub("<ChorePlay: agent remap other than \"default\">");
        }
    }
}

int ChorePlay(lua_State *L) {
    std::string name = chore_name(L, 1);
    Controller *c = name.empty() ? nullptr : sm(L).world().play_chore(name);
    chore_remap(L, c);
    lua_settop(L, 0);
    sm(L).push_controller(L, c);
    return 1;
}

int ChorePlayAndWait(lua_State *L) {
    std::string name = chore_name(L, 1);
    Controller *c = name.empty() ? nullptr : sm(L).world().play_chore(name);
    chore_remap(L, c);
    lua_settop(L, 0);
    if (!c) return 0;
    World *w = &sm(L).world();
    int id = c->id;
    sm(L).wait_current([w, id] { Controller *k = w->find_controller(id); return !k || !k->playing; });
    return sm(L).yield(L);
}

// luaControllerWait(controller): the thread waits until the controller has stopped playing
int ControllerWait(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    if (!c || !c->playing) return 0;
    World *w = &sm(L).world();
    int id = c->id;
    sm(L).wait_current([w, id] { Controller *k = w->find_controller(id); return !k || !k->playing; });
    return sm(L).yield(L);
}

// luaControllerGetContribution(controller): PlaybackController +0x1c
int ControllerGetContribution(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, c ? c->contribution : 0);
    return 1;
}

int ChoreGetLength(lua_State *L) {
    std::string name = chore_name(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, name.empty() ? 0 : sm(L).world().chore_length(name));
    return 1;
}

int ControllerGetLength(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, c ? c->length : 0);
    return 1;
}

// luaControllerGetTime 0x38ca3c: seconds into the controller (the real PC game: 116.53 of the
// opening's last chore, 117.93 s long; scripts subtract it from ControllerGetLength)
int ControllerGetTime(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    lua_pushnumber(L, c ? c->time : 0);
    return 1;
}

// luaControllerSetTime 0x38c9c4: PlaybackController::SetTime(float) 0x336fb8, in seconds
int ControllerSetTime(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float t = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->time = t;
    return 0;
}

// luaControllerSetTimePercent(controller, t) 0x38c958: PlaybackController::SetTimePercent 0x3370ec, 0..1
int ControllerSetTimePercent(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float t = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->time = t * c->length;
    return 0;
}

int ControllerIsPlaying(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    lua_pushboolean(L, c && c->playing);
    return 1;
}

int ControllerKill(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    if (c) c->playing = false;
    return 0;
}

int ControllerPause(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    if (c) c->paused = true;
    return 0;
}

int ControllerPlay(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    if (c) { c->paused = false; c->playing = true; }
    return 0;
}

int ControllerSetLooping(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    bool on = lua_toboolean(L, 2);
    lua_settop(L, 0);
    if (c) c->looping = on;
    return 0;
}

int ControllerSetSpeed(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float s = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->speed = s;
    return 0;
}

int ControllerSetLength(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float s = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->length = s;
    return 0;
}

// luaControllerFadeTo(controller, contribution, time [, pauseAtEnd]) 0x38ce9c:
// PlaybackController::FadeTo from the current contribution, linear
int ControllerFadeTo(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    // (controller, time, contribution [, pause]): the scripts' order - episode.lua fades the ambience
    // to a random level over RandomFloat(3, 10) s, sound.lua's music pause / resume (time, then
    // 0.01 or the music's volume). The port read them the other way round: the music, paused at
    // the opening's start, came back at a contribution of its fade time - 0 - and the deck's free
    // play had no music. TOMI_FADETO_OLD=1: as before
    static const bool old_order = getenv("TOMI_FADETO_OLD") != nullptr;
    float t = (float)lua_tonumber(L, 2), to = (float)lua_tonumber(L, 3);
    if (old_order) std::swap(t, to);
    bool pause = lua_gettop(L) >= 4 && lua_toboolean(L, 4);
    lua_settop(L, 0);
    if (c) c->fade_to(t, c->contribution, to, pause, 0);
    return 0;
}

// luaPlayAnimation(agent, animation [, priority]) -> controller (nil without the agent or file)
int PlayAnimation(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    std::string anm;
    if (lua_isstring(L, 2)) {
        anm = lua_tostring(L, 2);
        if (lower(anm).find(".anm") == std::string::npos) anm += ".anm";
    } else if (ScriptObj *o = sm(L).object_at(L, 2)) {
        if (o->kind == ScriptObj::ResourceObj) anm = o->name;
    }
    const int priority = lua_type(L, 3) == LUA_TNUMBER ? (int)lua_tonumber(L, 3) : 0;
    lua_settop(L, 0);
    if (!a || anm.empty() || !sm(L).resources().exists(anm)) { lua_pushnil(L); return 1; }
    Controller *c = sm(L).world().play_animation(anm);
    if (c) {
        c->agent = lower(a->name);
        c->script_priority(priority);
    }
    sm(L).push_controller(L, c);
    return 1;
}

// luaControllerFind(name) -> the playing controller of that chore / animation, or nil
int ControllerFind(lua_State *L) {
    std::string n = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    lua_settop(L, 0);
    sm(L).push_controller(L, n.empty() ? nullptr : sm(L).world().find_controller(n));
    return 1;
}

int ControllerSetName(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    const char *n = lua_tostring(L, 2);
    if (c && n) c->chore = lower(n);
    lua_settop(L, 0);
    return 0;
}

// luaControllerDisableTimeSync(controller, on) 0x38c818 / luaControllerDrift(controller, on) 0x38c540: a
// PlaybackController flag, on or off - 0x8000 (UpdatePlaybackControllers advances it by the unscaled time, and
// Sound::Parameterize never moves its sound back to the game's clock) / 0x40000 (it goes on when the location
// changes: World::end_script_sounds). Sound_PlayAndUpdate, Sound_PlayMusic and the ambience set them; both
// did nothing here before. TOMI_NO_CONTROLLER_FLAGS=1: as before.
template <uint32_t F>
int controller_flag(lua_State *L) {
    static const bool off = getenv("TOMI_NO_CONTROLLER_FLAGS") != nullptr;
    Controller *c = controller_arg(L, 1);
    const bool on = lua_toboolean(L, 2);   // (without it: off, as lua_toboolean says)
    lua_settop(L, 0);
    if (c && !off) c->sound_flags = on ? (c->sound_flags | F) : (c->sound_flags & ~F);
    return 0;
}

}  // namespace

const ApiFunction kApiChore[] = {
    {"ControllerSetTimePercent", ControllerSetTimePercent},
    {"ControllerWait", ControllerWait},
    {"ControllerGetContribution", ControllerGetContribution},
    {"ControllerSetName", ControllerSetName},
    {"ControllerDrift", controller_flag<0x40000>},
    {"ControllerDisableTimeSync", controller_flag<0x8000>},
    {"ControllerFind", ControllerFind},
    {"ControllerFadeTo", ControllerFadeTo},
    {"PlayAnimation", PlayAnimation},
    {"ChorePlay", ChorePlay},
    {"ChorePlayAndWait", ChorePlayAndWait},
    {"ChoreGetLength", ChoreGetLength},
    {"ControllerGetLength", ControllerGetLength},
    {"ControllerGetTime", ControllerGetTime},
    {"ControllerSetTime", ControllerSetTime},
    {"ControllerIsPlaying", ControllerIsPlaying},
    {"ControllerKill", ControllerKill},
    {"ControllerPause", ControllerPause},
    {"ControllerPlay", ControllerPlay},
    {"ControllerSetLooping", ControllerSetLooping},
    {"ControllerSetSpeed", ControllerSetSpeed},
    {"ControllerSetLength", ControllerSetLength},
    {nullptr, nullptr},
};

}  // namespace tt
