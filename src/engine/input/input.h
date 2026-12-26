// Input maps and events (iPad InputMapper.cpp, Cursor, GameWindow::GetAgentAtScreenPos).
//
// An input map (.imap: mName, mMappedEvents {mInputCode, mEvent, mScriptFunction}) maps input
// codes to Lua functions. Raw events - from the platform (mouse, keys, touch, pad) or from
// InputMapperQueueEvent - wait in a queue; once a frame (InputMapper::ProcessEvents, GameEngine::
// Loop) each goes to every active map, in activation order. A mapping with the event's code and
// type calls its function as f(event) in a new script thread ("<AGENT>" in the name becomes the
// event agent's name, spaces as underscores), or, when the map has handler tables
// (InputMapperAddHandler), handler[function](handler, event) for each. The event table:
// {code, type, x, y, controller, agent, agentName}.
//
// Codes: Windows virtual keys (13 Enter, 27 Esc, 37-40 arrows, 'A'...), 768 / 769 / 770 mouse
// left / right / middle, 772 double click, 784 mouse move, 800 roll over a selectable agent
// (type 0 on, 1 off), 801 / 802 wheel, 512+ pad buttons, 1024 left stick, 1304 two-finger touch.
// Types: 0 begin (press), 1 end (release).
#pragma once

#include <memory>
#include <set>
#include <map>
#include <cmath>
#include <string>
#include <vector>

namespace tt {

class ScriptManager;
struct Agent;

class InputSystem {
public:
    enum Code {
        kMouseLeft = 768, kMouseRight = 769, kMouseMiddle = 770, kMouseDouble = 772,
        kMouseMove = 784, kRoll = 800, kWheelUp = 801, kWheelDown = 802,
    };
    enum Type { kBegin = 0, kEnd = 1 };

    struct Mapping { int code, type; std::string fn; int controller = -1; };
    struct Map {
        std::string name;                  // resource name, lower case
        std::vector<Mapping> events;
        std::vector<int> handlers;         // Lua registry refs of handler tables
        bool active = false;
    };
    struct Event {
        int code, type;
        float x, y;                         // the cursor, relative to the screen (0..1)
        std::string agent;                  // agent name, or ""
        int controller = 0;
    };

    // the map of an .imap resource (loaded on first use); nullptr if there is none
    Map *map(const std::string &name, ScriptManager &sm);
    void set_active(Map *m, bool on, ScriptManager &sm);   // InputMapper::SetActive
    void deactivate_all(ScriptManager &sm);
    std::vector<std::string> active_names() const;

    // InputMapper::QueueEvent; x / y < 0: the cursor position
    // x, y NaN (the default): the cursor's position. (Not a negative value: the left stick's event
    // 1024 carries its direction, -1 .. 1 - with "negative = the cursor" left and down became the
    // cursor's (positive) position, and Guybrush walked one way only on the Vita.)
    void queue(int code, int type, float x = NAN, float y = NAN, const std::string &agent = "", int controller = 0);
    // a mouse button / tap from the platform (GameWindow_PlayMode::OnMouseDown / Up 0x334f30 /
    // 0x334d84): the cursor moves there and the event carries the game-selectable agent under it
    void pointer(int code, int type, float x, float y, ScriptManager &sm);
    // a key from the platform (GameWindow_PlayMode::OnKeyDown / Up): at the cursor, with the
    // game-selectable agent under it (Enter picks the highlighted dialog choice this way)
    void key(int code, int type, ScriptManager &sm);
    void process(ScriptManager &sm);        // InputMapper::ProcessEvents

    // the cursor (Cursor::SetPosition / GetPositionRelative), relative to the screen
    void set_cursor(float x, float y) { cx_ = x; cy_ = y; }
    float cursor_x() const { return cx_; }
    float cursor_y() const { return cy_; }
    const std::string &hover() const { return hover_; }   // the agent under the cursor ("" none)
    // held buttons and keys (the input device's state; set by the begin / end events queued)
    bool held(int code) const { return held_.count(code) != 0; }

    // a new Lua state: all maps inactive, no handler refs, events dropped (the maps are kept)
    void reset();

private:
    std::map<std::string, std::unique_ptr<Map>> maps_;
    std::vector<Map *> pending_, active_;  // newly activated (get a roll-on first), active
    std::vector<Event> queue_;
    float cx_ = 0.5f, cy_ = 0.5f;
    float pick_x_ = -1, pick_y_ = -1;   // where the hover was last picked
    int pick_age_ = 0;                  // frames since (re-picked every few frames anyway: things move)
    std::string hover_;
    bool use_roll_ = false;                // some loaded map has roll events
    std::set<int> held_;
};

InputSystem &input_system(ScriptManager &sm);

// selection.cpp: picking selectable agents through a viewport point (0..1, y down)
class World;
Agent *agent_at_viewport(World &w, float vx, float vy, bool game_only);
bool agent_beneath_viewport(World &w, Agent *a, float vx, float vy);

}  // namespace tt
