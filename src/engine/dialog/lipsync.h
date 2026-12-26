// Lip sync (iPad GameEngine/LipSync.cpp, PhonemeTable.cpp).
//
// A spoken line's animation "<id>.anm" holds one value, "Phoneme" (CompressedPhonemeKeys): a
// key per mouth shape (AA, EE, I, O, U, MM, FV, TH, LL, NN, SH, Default, Neutral) with its
// fade-in, hold, fade-out and target contribution. Played on the speaking agent it sets the
// agent's "Phoneme" property; agents whose properties inherit module_lipsync.prop have a LipSync
// that reacts (SetPhonemeKey 0xb2778): the phoneme's entry in the agent's "Phoneme Table"
// (.ptable: phoneme -> mouth animation) starts with the key's timings, on top of the others (its
// priority grows by 100 a key). Once a frame (TableEntry::UpdatePhonemes 0xb1048) each entry's
// contribution follows a Catmull-Rom curve: up over the fade-in, held, down over the fade-out;
// then it stops.
//
// Port: the mouth animations themselves are applied with the animation system (renderer);
// here each agent's active entries (animation, contribution, priority) are kept for it.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace tt {

class ScriptManager;
class ResourceSystem;
struct PhonemeKeyValue;

// a .ptable read ahead, with its mouth animations (the background thread's: scene/chore_ready.cpp); any other name: nothing
void warm_phoneme_table(ResourceSystem &res, const std::string &name);

class LipSyncSystem {
public:
    struct Entry {                      // LipSync::PhonemeEntry
        std::string phoneme;            // "AA"
        std::string animation;          // the table's mouth animation ("elaine_phoneme_aa.anm")
        float time = 0, fade_in = 0, hold = 0, fade_out = 0, target = 0;
        float contribution = 0;
        int priority = 0;
    };

    // The agent's "Phoneme" property got a key (LipSync::SetPhonemeKey); ignored for agents
    // without lip sync (module_lipsync.prop), with "Phoneme Enable" false or without a table.
    void phoneme_key(const std::string &agent, const PhonemeKeyValue &key, ScriptManager &sm);
    void update(float dt);              // LipSync::PeriodicCall for every agent
    const std::vector<Entry> *entries(const std::string &agent) const;
    void reset() { agents_.clear(); }
    // the playing mouth shapes of another (the drawing's copy, scene/world_mirror.h); the tables stay
    void copy_entries(const LipSyncSystem &from) { agents_ = from.agents_; }

private:
    struct AgentLipSync {
        std::vector<Entry> active;
        int next_priority = 11100;      // +0x30 (0x2b5c when no entry plays)
    };
    // .ptable: phoneme Symbol CRC -> mouth animation (PhonemeTable::mAnimations)
    const std::map<uint64_t, std::string> &table(const std::string &name, ScriptManager &sm);

    std::map<std::string, AgentLipSync> agents_;
    std::map<std::string, uint32_t> read_at_;   // a table's mouths were asked for at the location's loading (g_anim_epoch)
};

}  // namespace tt
