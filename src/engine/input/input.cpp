#include <cmath>
#include "input/input.h"

#include <cstring>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "meta/meta.h"
#include "platform.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"

namespace tt {

InputSystem &input_system(ScriptManager &sm) {
    static std::map<ScriptManager *, InputSystem> systems;
    return systems[&sm];
}

InputSystem::Map *InputSystem::map(const std::string &name, ScriptManager &sm) {
    std::string key = lower(name);
    if (key.find('.') == std::string::npos) key += ".imap";
    auto it = maps_.find(key);
    if (it != maps_.end()) return it->second.get();
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (!sm.resources().load(key, buf) || !r.parse(buf.data(), buf.size(), "InputMapper", v)) {
        plat_log(PLAT_LOG_WARN, "input map %s: cannot read", key.c_str());
        return nullptr;
    }
    auto m = std::make_unique<Map>();
    m->name = key;
    if (const MetaValue *ev = v.member("mMappedEvents"))
        for (const auto &e : ev->items) {
            const MetaValue *c = e.member("mInputCode"), *t = e.member("mEvent"), *f = e.member("mScriptFunction");
            const MetaValue *o = e.member("mControllerIndexOverride");
            if (!c || !t || !f) continue;
            m->events.push_back({(int)c->i, (int)t->i, f->s, o ? (int)o->i : -1});
        }
    // the port's extra: the hotspot key (F4, the Vita's L) on the island's map too. game.imap has it
    // (Game_OnButtonDimmerPress / Release), but the map switches game.imap off and map.imap has no
    // entry for it, so the key did nothing there (2026-12-24). The port's dimmer hook
    // (port_menu.cpp) then names the places one can go to. Added here, once, when the map is read:
    // the maps stay for the whole run, and the scripts run again at every location change.
    // TOMI_NO_MAP_LABELS=1: as before.
    static const bool no_map_labels = getenv("TOMI_NO_MAP_LABELS") != nullptr;
    if (key == "map.imap" && !no_map_labels) {
        bool has = false;
        for (const auto &e : m->events) has = has || e.code == 115;
        if (!has) {
            m->events.push_back({115, 0, "Game_OnButtonDimmerPress", -1});
            m->events.push_back({115, 1, "Game_OnButtonDimmerRelease", -1});
        }
    }
    if (getenv("TOMI_IMAP_LOG"))   // debug: the map's events
        for (const auto &e : m->events) plat_log(PLAT_LOG_INFO, "imap %s: code %d event %d -> %s", key.c_str(), e.code, e.type, e.fn.c_str());
    Map *raw = m.get();
    maps_[key] = std::move(m);
    return raw;
}

void InputSystem::set_active(Map *m, bool on, ScriptManager &sm) {
    if (!m || m->active == on) return;
    m->active = on;
    auto drop = [&](std::vector<Map *> &v) {
        for (size_t i = 0; i < v.size(); i++) if (v[i] == m) { v.erase(v.begin() + i); return; }
    };
    drop(pending_);
    drop(active_);
    if (on) {
        pending_.push_back(m);
    } else {
        if (lua_State *L = sm.state())
            for (int ref : m->handlers) luaL_unref(L, LUA_REGISTRYINDEX, ref);
        m->handlers.clear();
    }
}

void InputSystem::deactivate_all(ScriptManager &sm) {
    std::vector<Map *> all = active_;
    all.insert(all.end(), pending_.begin(), pending_.end());
    for (Map *m : all) set_active(m, false, sm);
}

std::vector<std::string> InputSystem::active_names() const {
    std::vector<std::string> out;
    for (Map *m : active_) out.push_back(m->name);
    for (Map *m : pending_) out.push_back(m->name);
    return out;
}

void InputSystem::queue(int code, int type, float x, float y, const std::string &agent, int controller) {
    if (std::isnan(x) || std::isnan(y)) { x = cx_; y = cy_; }
    if (code < kMouseDouble || code == kMouseLeft || code == kMouseRight || code == kMouseMiddle) {
        if (type == kBegin) held_.insert(code);   // buttons and keys (not moves, rolls, wheel)
        else held_.erase(code);
    }
    queue_.push_back({code, type, x, y, agent, controller});
}

void InputSystem::pointer(int code, int type, float x, float y, ScriptManager &sm) {
    set_cursor(x, y);
    Agent *a = agent_at_viewport(sm.world(), x, y, true);   // GameWindow::GetAgentAtScreenPos
    queue(code, type, x, y, a ? a->name : "");
}

void InputSystem::key(int code, int type, ScriptManager &sm) {
    Agent *a = agent_at_viewport(sm.world(), cx_, cy_, true);
    queue(code, type, cx_, cy_, a ? a->name : "");
}

void InputSystem::reset() {
    for (auto &m : maps_) { m.second->active = false; m.second->handlers.clear(); }
    pending_.clear();
    active_.clear();
    queue_.clear();
    hover_.clear();
    held_.clear();
}

namespace {

void push_event(lua_State *L, ScriptManager &sm, const InputSystem::Event &e) {
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, e.code); lua_setfield(L, -2, "code");
    lua_pushinteger(L, e.type); lua_setfield(L, -2, "type");
    lua_pushnumber(L, e.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, e.y); lua_setfield(L, -2, "y");
    lua_pushinteger(L, e.controller); lua_setfield(L, -2, "controller");
    Agent *a = e.agent.empty() ? nullptr : sm.world().find_agent(e.agent);
    if (a) sm.push_agent(L, a);
    else lua_pushnil(L);
    lua_setfield(L, -2, "agent");
    lua_pushstring(L, a ? a->name.c_str() : "");
    lua_setfield(L, -2, "agentName");
}

// InputMapper::ProcessEvent: the mappings of this map that match the event
void process_event(InputSystem::Map &m, const InputSystem::Event &e, ScriptManager &sm) {
    lua_State *L = sm.state();
    for (const auto &mp : m.events) {
        if (mp.code != e.code || mp.type != e.type) continue;
        std::string fn = mp.fn;
        size_t at = fn.find("<AGENT>");
        if (at != std::string::npos && !e.agent.empty()) {
            std::string a = e.agent;
            for (char &c : a) if (c == ' ') c = '_';   // String::SpacesToUnderscores (of the name)
            fn.replace(at, 7, a);
            for (char &c : fn) if (c == ' ') c = '_';
        }
        if (m.handlers.empty()) {
            lua_getglobal(L, fn.c_str());                  // ScriptManager::ReferenceFunction
            if (!lua_isfunction(L, -1)) { lua_settop(L, 0); continue; }
            int f = lua_gettop(L);
            plat_log(PLAT_LOG_DEBUG, "input %d/%d -> %s (%s) agent '%s'", e.code, e.type, fn.c_str(), m.name.c_str(), e.agent.c_str());
            push_event(L, sm, e);
            sm.create_thread(L, f);                        // ScriptManager::Execute
            lua_settop(L, 0);
        } else {
            std::vector<int> handlers = m.handlers;        // PushInputEventToHandler
            for (int ref : handlers) {
                lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
                int h = lua_gettop(L);
                lua_getfield(L, h, fn.c_str());
                if (!lua_isfunction(L, -1)) { lua_settop(L, 0); continue; }
                int f = lua_gettop(L);
                lua_pushvalue(L, h);
                push_event(L, sm, e);
                sm.create_thread(L, f);
                lua_settop(L, 0);
            }
        }
    }
}

}  // namespace

// InputMapper::ProcessEvents 0x215000: newly active maps first see a roll-on of the agent under
// the cursor; then the roll-off / roll-on of a changed agent under the cursor
// (GameWindow::GetAgentAtScreenPos, game-selectable only); then every queued event, map by map.
void InputSystem::process(ScriptManager &sm) {
    if (!sm.state()) { queue_.clear(); return; }
    World &w = sm.world();
    std::vector<Event> first;
    for (Map *m : pending_) {
        active_.push_back(m);
        if (!hover_.empty()) {
            Event e{kRoll, kBegin, cx_, cy_, hover_, 0};
            if (m->active) process_event(*m, e, sm);       // only to that map (QueueEvent's filter)
        }
    }
    pending_.clear();
    // the agent under the cursor (a ray against every selectable agent: costly) - again when the
    // cursor moved or events wait, else every 6th frame
    std::string now = hover_;
    if (cx_ != pick_x_ || cy_ != pick_y_ || !queue_.empty() || ++pick_age_ >= 6) {
        Agent *under = agent_at_viewport(w, cx_, cy_, true);
        now = under ? under->name : "";
        pick_x_ = cx_;
        pick_y_ = cy_;
        pick_age_ = 0;
    }
    if (now != hover_) {
        if (!hover_.empty() && w.find_agent(hover_)) first.push_back({kRoll, kEnd, cx_, cy_, hover_, 0});
        hover_ = now;
        if (!now.empty()) first.push_back({kRoll, kBegin, cx_, cy_, now, 0});
    }
    std::vector<Event> events = std::move(first);
    events.insert(events.end(), queue_.begin(), queue_.end());
    queue_.clear();
    for (const auto &e : events) {
        std::vector<Map *> maps = active_;                 // a callback may (de)activate maps
        for (Map *m : maps)
            if (m->active) process_event(*m, e, sm);
    }
}

}  // namespace tt
