// Script API: collection LuaSound and the controller functions that concern sound (iPad
// GameEngine/LuaSound.cpp, LuaPlaybackController.cpp). The mixer: src/engine/sound/sound_system.h.
#include <cstdlib>
#include <string>

#include "resource.h"
#include "scene/world.h"
#include "script_manager.h"
#include "sound/sound_system.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

Controller *controller_arg(lua_State *L, int idx) {
    if (ScriptObj *o = sm(L).object_at(L, idx))
        if (o->kind == ScriptObj::ControllerObj) return static_cast<Controller *>(o->ptr);
    return nullptr;
}

// GetResourceHandle<SoundData>: a resource object or a name
std::string sound_arg(lua_State *L, int idx) {
    if (ScriptObj *o = sm(L).object_at(L, idx)) return o->kind == ScriptObj::ResourceObj ? o->name : "";
    return lua_tostring(L, idx) ? lua_tostring(L, idx) : "";
}

// LuaHelperPlaySound 0x3a2dbc: the second argument is the controller's contribution (1 without it), and a
// third one, not 0, a fade-in in seconds (PlaybackController::FadeIn 0x336f14 instead of Play; the default
// 0.0 at 0x3a31ec). Both were ignored here: the jungle's FlotsamJungleDay_JungleSFX - SoundPlay(sound, the
// volume by the door's distance, 3) - played each screen's direction sounds once at full volume as it opened,
// far doors too. TOMI_SOUNDPLAY_FULL=1: as before.
struct PlayArgs { float volume = 1, fade = 0; };

PlayArgs play_args(lua_State *L) {
    static const bool full = getenv("TOMI_SOUNDPLAY_FULL") != nullptr;
    PlayArgs a;
    const int n = lua_gettop(L);
    if (full) return a;
    if (n >= 2) a.volume = (float)lua_tonumber(L, 2);
    if (n >= 3) a.fade = (float)lua_tonumber(L, 3);
    return a;
}

void apply_play_args(Controller *c, const PlayArgs &a) {
    c->script_sound = true;   // (it ends at the next location change unless it drifts: World::end_script_sounds)
    c->contribution = a.volume;
    if (a.fade > 0) c->fade_to(a.fade, 0, a.volume, false, 0);
}

// luaSoundPlay(sound [, volume [, fade-in]]) 0x3a34a0 (LuaHelperPlaySound 0x3a2dbc): a playing controller of
// the sound's length with the sound bound to it; nil if there is no such sound
int SoundPlay(lua_State *L) {
    std::string n = sound_arg(L, 1);
    const PlayArgs a = play_args(L);
    lua_settop(L, 0);
    Controller *c = n.empty() ? nullptr : sound_system(sm(L)).play(n, sm(L));
    if (c) apply_play_args(c, a);
    if (c) sm(L).push_controller(L, c);
    else lua_pushnil(L);
    return 1;
}

// luaSoundPlayAndWait(sound [, volume [, fade-in]]) 0x3a3218: the same, the thread sleeps until it ends
int SoundPlayAndWait(lua_State *L) {
    std::string n = sound_arg(L, 1);
    const PlayArgs a = play_args(L);
    lua_settop(L, 0);
    Controller *c = n.empty() ? nullptr : sound_system(sm(L)).play(n, sm(L));
    if (!c) return 0;
    apply_play_args(c, a);
    sm(L).push_controller(L, c);
    World *w = &sm(L).world();
    int id = c->id;
    sm(L).wait_current([w, id] { Controller *k = w->find_controller(id); return !k || !k->playing; });
    return sm(L).yield(L);
}

// luaSoundSetPitch(controller, pitch) 0x3a2d3c: the frequency factor of its sound
int SoundSetPitch(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float p = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) sound_system(sm(L)).set_pitch(c->id, p);
    return 0;
}

// luaControllerSetMusic / SetAmbient / SetVoice(controller, on) 0x38c728 / 0x38c6b0 / 0x38c7a0:
// the controller flag that puts its sound in that channel group
template <uint32_t F>
int ControllerSetSoundFlag(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    bool on = lua_toboolean(L, 2);
    lua_settop(L, 0);
    if (c) c->sound_flags = on ? (c->sound_flags | F) : (c->sound_flags & ~F);
    // music and ambience: their sounds loop (SoundDataAudImpl::Open: loop count -1 above 0.5 s), and
    // so does their controller - it ended after the file's length, the sound stopped with it, and
    // the scripts (Sound_PlayMusic) still took the music for playing: the deck's free play had no
    // music after the opening. TOMI_MUSIC_ONCE=1: as before
    static const bool once = getenv("TOMI_MUSIC_ONCE") != nullptr;
    if (c && on && !once && (F == 0x10000 || F == 0x80000) && c->length > 0.5f) c->looping = true;
    return 0;
}

// luaControllerSetVolume(controller, volume) 0x38cb88: its contribution
int ControllerSetVolume(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float v = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (c) c->contribution = v;
    return 0;
}

// luaControllerStop(controller) 0x38d040: PlaybackController::Stop
int ControllerStop(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    lua_settop(L, 0);
    if (c) c->playing = false;
    return 0;
}

// luaControllerFadeIn(controller, time) 0x38cfd0: PlaybackController::FadeIn 0x336f14 - from 0 to
// its contribution, and play
int ControllerFadeIn(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float t = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (!c) return 0;
    if (t > 0) c->fade_to(t, 0, c->contribution, false, 0);
    c->playing = true;
    c->paused = false;
    return 0;
}

// luaControllerFadeOut(controller, time) 0x38cf60: PlaybackController::FadeOut 0x336dac - to 0,
// then stopped; at once without a time or contribution
int ControllerFadeOut(lua_State *L) {
    Controller *c = controller_arg(L, 1);
    float t = (float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    if (!c) return 0;
    if (c->contribution > 0 && t > 0) {
        c->fade_to(t, c->contribution, 0, false, 0);
        c->fade.stop = true;
    } else {
        c->playing = false;
    }
    return 0;
}

}  // namespace

const ApiFunction kApiSound[] = {
    {"SoundPlay", SoundPlay},
    {"SoundPlayAndWait", SoundPlayAndWait},
    {"SoundSetPitch", SoundSetPitch},
    {"ControllerSetMusic", ControllerSetSoundFlag<0x10000>},
    {"ControllerSetAmbient", ControllerSetSoundFlag<0x80000>},
    {"ControllerSetVoice", ControllerSetSoundFlag<0x2000>},
    {"ControllerSetVolume", ControllerSetVolume},
    {"ControllerStop", ControllerStop},
    {"ControllerFadeIn", ControllerFadeIn},
    {"ControllerFadeOut", ControllerFadeOut},
    {nullptr, nullptr},
};

}  // namespace tt
