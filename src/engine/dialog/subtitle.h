// Subtitles (iPad GameEngine/Subtitle.cpp, LanguageResource.cpp).
//
// A chore can hold language resources ("<id>.langres": a line of the game language database,
// with its speaker as the prefix). When the chore is instantiated each one gets a Subtitle
// (LanguageResource::MetaOperation_AddToChoreInst 0x3c09c8) bound to the resource's playback
// controller, and remembers the dialog instance that started the chore. Once a frame
// (Subtitle::PeriodicCall 0x33d8d8) a subtitle whose controller starts contributing calls the
// scripts' create callback (and, with resource flag 0x100, the begin-sequence callback when it
// is the first of its chore); when it stops, the destroy callback (and with 0x200 the
// end-sequence callback when the last chore's sequence ends). The scripts then ask for the
// text (SubtitleGetText), the speaking agent (SubtitleGetAgentName, through the actor-agent map
// _actors.aam) and attach the text to an agent (SubtitleBindDisplayAgent).
//
// The same resource brings the line's voice ("<id>.wav", stored as <id>.vox) and lip-sync
// animation ("<id>.anm", unless mbNoAnim) to the chore's agent that owns the resource
// (AddToChoreInst: not for resource flags 2 / 0x400 or line flag 0x10). The voice plays with
// the chore; the animation's phoneme keys drive the agent's lip sync (lipsync.h).
//
// Port: the port's chores are clocks, so a resource "contributes" while its chore plays inside
// one of the resource's time blocks (the original evaluates the resource's contribution curve,
// which in the data is 1 over the block). Text display on the agent comes with the renderer,
// voice output with the sound mixer (voices() says which line plays where).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "anim/compressed_keys.h"
#include "dialog/lipsync.h"

namespace tt {

class ScriptManager;
class DialogSystem;
struct MetaValue;

class SubtitleSystem {
public:
    enum Callback { Create, Destroy, BeginSequence, EndSequence, CallbackCount };
    void set_callback(Callback c, const std::string &fn) { callbacks_[c] = fn; }

    // Subtitle::PeriodicCall for every subtitle; new chore controllers get their subtitles
    void periodic(DialogSystem &d, ScriptManager &sm);
    void reset();

    LipSyncSystem lipsync;
    struct Voice {                     // a voice line playing (for the sound mixer)
        int lang_id = 0;               // the line
        int file = 0;                  // its recording, "<file>.vox": the line's own, or another's (mhVoiceData)
        std::string agent;             // who speaks
        float position = 0;            // seconds into the line
        float length = 0;              // VoiceData::mLength
    };
    std::vector<Voice> voices() const;

    struct Subtitle {
        int id = 0;
        int controller = 0;
        int lang_id = 0;
        uint32_t flags = 0;            // 1 begin sequence, 2 end sequence (resource flags 0x100 / 0x200)
        uint32_t res_flags = 0;        // the LanguageResource's mFlags (4 / 0x10: hidden)
        std::string chore;
        int dialog = -1;               // the dialog instance that played the chore
        float contribution = 0;        // last frame's
        std::vector<std::pair<float, float>> blocks;
        std::string display_agent;     // SubtitleBindDisplayAgent
        std::string agent;             // the chore agent that owns the resource (speaks the line)
        float voice_length = 0;        // 0: no voice
        int voice_file = 0;            // whose recording (Voice::file)
        bool voice_on = false;
        float local = 0;               // seconds into the line (chore time - block start)
        float block_len = 0;           // the length of the block it is in
        std::vector<PhonemeKeyValue> phonemes;   // the line's lip-sync keys
        size_t next_phoneme = 0;
    };
    Subtitle *find(int id);            // Subtitle::SubtitleByID 0x33ca1c
    // RenderObject_Text::GetPercentToDisplay (0x231a94) for a text agent bound to a playing subtitle
    // (SubtitleBindDisplayAgent): its time over its length less 0.75 s, 0..1 - the text's pages
    // follow it (ComputeCurPage); -1 if no subtitle shows on that agent
    float display_progress(const std::string &agent) const;
    // the playing subtitle shown on a text agent (SubtitleBindDisplayAgent), or null
    Subtitle *by_display_agent(const std::string &agent);

    std::string text(const Subtitle &s, DialogSystem &d, ScriptManager &sm);     // raw
    std::string prefix(const Subtitle &s, DialogSystem &d, ScriptManager &sm);
    // ActorAgentMapper::GameActorToAgent 0x27bfc8: the agent of an actor ("ELAINE" -> "Elaine")
    // from the map the preference "Actor to Agent Map" names; "" if it has none
    std::string actor_to_agent(const std::string &actor, ScriptManager &sm);

    struct Line {                      // a language resource of a chore
        int lang_id = 0;
        std::string agent;
        uint32_t flags = 0;
        std::vector<std::pair<float, float>> blocks;
    };
    // out of a parsed chore file (key: its lower-case name); chore_lines: those of a chore played inside it
    static std::vector<Line> make_chore_lines(const MetaValue &chore, const std::string &key,
                                              const std::function<std::vector<Line>(const std::string &)> &chore_lines);

private:
    const std::vector<Line> &chore_lines(const std::string &chore, ScriptManager &sm);
    bool hidden(const Subtitle &s, DialogSystem &d, ScriptManager &sm);   // GetSubtitlesHidden 0x33ce6c
    bool has_text(const Subtitle &s, DialogSystem &d, ScriptManager &sm); // HasText 0x33cb10
    void begin_sequence(Subtitle &s, DialogSystem &d, ScriptManager &sm); // 0x33d204
    void end_sequence(Subtitle &s, DialogSystem &d, ScriptManager &sm);   // 0x33d0d4
    void end_playback(Subtitle &s, DialogSystem &d, ScriptManager &sm);   // EndCurrentPlayback 0x33dd68
    void callback(Callback c, int id, ScriptManager &sm);
    float voice_length(int lang_id, ScriptManager &sm);                  // 0 if none
    const std::vector<PhonemeKeyValue> &phoneme_keys(int lang_id, ScriptManager &sm);

    std::string callbacks_[CallbackCount];
    std::vector<Subtitle> subs_;
    std::set<int> seen_controllers_;
public:
    size_t count_subtitles() const { return subs_.size(); }       // (DialogSystem::periodic's log)
    size_t count_seen() const { return seen_controllers_.size(); }
private:
    std::set<std::string> active_sequences_;   // msActiveSequenceDescriptions: chores
    std::map<std::string, std::vector<Line>> chores_;
    std::map<std::string, std::map<uint64_t, std::string>> actor_maps_;   // .aam: actor CRC -> agent
    std::map<int, float> voice_lengths_;
    std::map<int, std::vector<PhonemeKeyValue>> phoneme_keys_;
    int next_id_ = 1;
};

}  // namespace tt
