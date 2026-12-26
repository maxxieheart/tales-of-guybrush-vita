// Save games, new games and loading (iPad GameEngine/SaveLoadManager.cpp).
//
// What the original saves (SaveLoadManager::Save 0x33a6b0, a meta stream of class SaveGame):
//   - the script to run again: ScriptManager::sMostRecentFile, the file the last DoLoad ran (the
//     chapter script NewGame started, e.g. "Prologue.lua");
//   - an AgentInfo per agent of Agent::msAgentList that its scene's file describes (not "Scene:
//     Transient"): name, local position and rotation, and the agent (and node) it is attached to;
//   - every property set changed at run time (agents' run-time sets, the game logic, changed
//     .prop files), except those marked PropertyDontSaveInSaveGames.
// The Lua state itself is not saved: the game keeps its progress in properties.
//
// Loading (LoadGame -> SaveLoadManager::Load 0x338eb0 records the name; Update 0x339d1c does it
// at the start of the next frame, before ScriptManager::Update): the dialogs, every scene, the
// Lua state, the run-time property sets and every controller go, the cache is flushed; the
// saved property sets are put back; then ScriptManager::Load(script, true) runs the script again
// in a fresh state whose global `loaded` is true. As its scenes open, Agent::SetupNewAgents ends
// with RestoreAgents (0x338ed0): each saved agent, once, gets its place and attachment back.
// NewGame(name) is the same request: a .lua name starts that script after the same clean-up.
//
// The port writes its own format (not the iPad's .save meta stream) through the platform's
// save folder (platform.h plat_save_*); docs/script-system.md describes it. It also keeps the
// dialog items' state and the rules made inactive, which the original holds in property sets,
// and each saved agent's hidden / selectable flags ("Runtime: Visible" in the original).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "dialog/dialog_manager.h"
#include "math/vec.h"
#include "props/property_set.h"

namespace tt {

class ScriptManager;

// SaveGame (the class the original serializes) in the port's own terms
struct SaveGameData {
    std::string script;                       // the script to run again
    struct AgentInfo {                        // SaveGame::AgentInfo (0x34 bytes in the original)
        std::string name;
        Vec3 pos;                             // the node's local position and rotation
        Quat rot;
        bool attached = false;
        std::string parent;                   // the agent it is attached to
        uint64_t node = 0;                    // ... and which bone of it (mAttachedToNode; Agent::attach_node, 0: none)
        bool has_node = false;                // (false: a save made before 2026-12-23, without the bones)
        bool hidden = false, selectable = true;
        bool restored = false;                // +0x30: RestoreAgents did it
    };
    std::vector<AgentInfo> agents;
    struct Props {                            // a property set to put back
        std::string name;
        PropertySet::Origin origin = PropertySet::Runtime;
        int version = 1;
        uint32_t flags = 0;
        std::vector<std::string> parents;
        std::vector<PropertySetKey> keys;
        std::vector<uint8_t> bytes;           // all of it as the file has it
    };
    std::vector<Props> props;
    std::vector<DialogSystem::SavedItem> dialog_items;
    std::map<std::string, bool> inactive_rules;

    // sets: the property sets, written already (then not `props`)
    std::vector<uint8_t> write(const std::vector<const std::vector<uint8_t> *> *sets = nullptr) const;
    bool read(const uint8_t *data, size_t size, std::string *error);
};

class SaveLoadManager {
public:
    // SaveGame: writes `file` (a plain name, e.g. "101_auto.save") to the save folder; false if
    // it could not be written
    bool save(ScriptManager &sm, const std::string &file);
    // NewGame / LoadGame: done by the next update(). A ".lua" name starts that script as a new
    // game; anything else is a save game (".save" added when missing).
    void request(const std::string &name) { pending_ = name; }
    bool pending() const { return !pending_.empty(); }
    // SaveLoadManager::Update: carries out a request (called by ScriptManager::update before a
    // pending script load). A save game that cannot be read changes nothing (the original has
    // already torn everything down by then).
    void update(ScriptManager &sm);
    // RestoreAgents: saved agents that exist now and are not restored yet
    void restore_agents(ScriptManager &sm);

    // Scene::RestoreAgentToInitial (0x323e54), for AgentRestore: flag 1 = the scene's start
    // position, rotation and attachment; flag 2 = its start visibility
    static void restore_to_initial(ScriptManager &sm, struct Agent *a, uint32_t flags);

    // the save game file name the original gives a name: its file part, extension ".save"
    static std::string save_file_name(const std::string &name);

private:
    void tear_down(ScriptManager &sm);         // the clean-up before a new or loaded game
    // Each update a few of the property sets that a save would hold are written (PropertySet::keep_written): a save then writes only what
    // changed since. All of them in the frame that saves were 21 million instructions, and as many more bytes copied, after
    // arriving at a place (~0.15 s on the Vita, more later in the chapter). TOMI_SAVE_ANEW=1: as before
    void prepare(ScriptManager &sm);
    std::string prepared_;                     // the set it came to last
    uint32_t prepared_for_ = 0;                // (World::opened) after a scene opened it writes more, for some updates: every agent's set
    int hurry_ = 0;                            // changed then, and at the docks the game saves by itself 35 updates after the arrival

    std::string pending_;
    std::vector<SaveGameData::AgentInfo> agents_;   // SaveLoadManager::sLoadGame's agent list
};

// The save system of a script manager
SaveLoadManager &save_load(ScriptManager &sm);

// The user's preferences (GameEngine's prefs.prop: volumes, subtitles, hints ... - the keys the
// game set on the preferences, over the prefs_*.prop defaults). Save(GetPreferences()) writes them
// to the save folder as "prefs.prop" (the port's own format, as the save games); the game program
// reads them back at start-up, before the project script. The test programs do not.
bool save_preferences(ScriptManager &sm);
void load_preferences(ScriptManager &sm);

}  // namespace tt
