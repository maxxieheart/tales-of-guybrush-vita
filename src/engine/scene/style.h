// Style idles (iPad GameEngine/Style.cpp, StyleGuide.cpp, ActingPaletteClass.cpp).
//
// An agent's "Style Guide" property names a style guide (<name>.style): its palette classes are
// the moods (Default, Angry, Stern, Worried, ...), each with palette groups whose mIdle is the
// mood's idle (a chore or animation; e.g. sk03_idle_elainetiedupangry.chore), plus optional
// transition-in / transition-out chores. The agent's "Style Idle" property names the mood
// (Style::StyleIdleChanged 0x26ab88): ActingPaletteClass::AgentTransitionPaletteClass finds the
// palette class by name (or one of its alternate names) and the agent's idle moves to that
// class's default group: the old idle fades out, the transition plays, the new idle loops. The
// mood idle chores also key the agent's "Phoneme Table", so lip sync takes the mood's mouths.
// "Style Idles On" false switches the style idle off.
//
// Port: a periodic pass over the agents (after the chores advanced), the idle played as a looping
// controller; transitions and fades simplified (linear contribution over kFade seconds).
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace tt {

class ResourceSystem;
class ScriptManager;

// (any thread) the files of these moods of a style guide: their idles and the ways into them (lower case; added to `files`)
void style_files(ResourceSystem &res, const std::string &guide, const std::set<std::string> &moods, std::vector<std::string> &files);
// the first words of the talks <place>_guybrush_<person>.dlg are read in the background (dialog/dialog.h first_words)
void read_talks_of(ResourceSystem &res, const std::string &place);

class StyleSystem {
public:
    void update(ScriptManager &sm, float dt);
    void reset() { agents_.clear(); }

    struct State {
        std::string guide, idle;       // the property values the current idle was chosen for
        int controller = 0;            // the looping mood idle
        int transition = 0;            // the transition chore playing (if any)
        int fading = 0;                // the previous idle, fading out
        float quiet = 0;               // seconds without one: a chore just left the agent in a pose of its own
        uint32_t ahead = 0;            // at this loading of a location (g_anim_epoch) its moods were read ahead
        std::string ahead_guide;       // ... those of this guide
    };
    const std::map<std::string, State> &states() const { return agents_; }

private:
    std::map<std::string, State> agents_;            // by lower-case agent name
    std::map<std::string, uint32_t> talks_ahead_;    // per scene, at which loading its talks' first words were read ahead
};

StyleSystem &style_system(ScriptManager &sm);

}  // namespace tt
