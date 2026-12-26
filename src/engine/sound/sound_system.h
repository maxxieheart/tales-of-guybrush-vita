// Sound output (iPad GameEngine/Sound.cpp, SoundData.cpp, SoundSystem.cpp - FMOD there).
//
// Every sound is bound to a playback controller (Sound::SetController 0xe3d6c): it plays while
// the controller plays, at the controller's time, with the controller's contribution as its
// volume, in the channel group the controller's flags name (0x2000 voice, 0x10000 music,
// 0x80000 ambient, otherwise effects) - Sound::Parameterize 0xe4824 / ConfigureChannel 0xe3814.
// Its position is moved back to the controller's time when they drift more than 0.65 s. The
// sources:
//   - SoundPlay (LuaHelperPlaySound 0x3a2dbc): a controller of the sound's length;
//   - a chore's sound resources, and those of the chores played inside it (SoundData::MetaOperation_AddToChoreInst 0xe7920: "x.wav" /
//     "x.mid" handles, the iPad's "x.aud") over their time blocks; the resource's control
//     animation gives, at the chore's time, "time" (the position as a fraction of the sound -
//     a sawtooth for looping ambience), "contribution" (the volume), "pan" and "pitch"
//     (Sound::Parameterize reads the last two through SoundData::sPan / sPitch);
//   - the voice of a spoken line (subtitle.h: "<id>.vox"), as the voice group.
// Sound files: .aud = AudioData (mFilename, mLength), a WAVE format block, then an Ogg Vorbis
// stream (SoundDataAudImpl::Open 0xe61f8: FMOD plays it, looping when longer than 0.5 s - the
// controller ends it); .vox = Speex (voice.h).
//
// The mix (44.1 kHz stereo 16-bit) is pulled by the platform's audio output (plat_audio_open)
// or by a test (render). Group volumes (SoundSystem::Update 0x278840): the user's "Volume X" x
// the project's "Audio Mix X" (prefs_audio) x the scene's "Scene Audio: X" (SceneInstData:
// Scene::SetSceneGroup_* keep the last value that is not negative), for the master and the
// group. The reverb of the place: reverb.h.
//
// No 3D: nothing outside FMOD calls set3DAttributes / set3DListenerAttributes in the iPad
// build; sounds are placed by the chores' pan curves only.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "anim/keyframed.h"
#include "sound/reverb.h"

namespace tt {

class ScriptManager;
struct ChoreAnims;
struct Controller;
struct MetaValue;

class SoundSystem {
public:
    static const int kRate = 44100;
    SoundSystem();
    ~SoundSystem();

    // the game thread, once a frame (Sound::UpdateSounds): sounds follow their controllers;
    // new chore controllers and voice lines get their sounds
    void update(ScriptManager &sm);
    // SoundPlay: the sound's controller (nullptr without such a sound)
    Controller *play(const std::string &name, ScriptManager &sm);
    void set_pitch(int controller, float pitch);   // SoundSetPitch (Sound +0x14)
    void reset();                                  // a new game: every sound stops

    // the audio thread: mix `frames` stereo frames
    void render(int16_t *out, int frames);
    // the length of a sound file in seconds (0: none / unreadable)
    float length(const std::string &name, ScriptManager &sm);

    struct Source;     // a decoder (sound_system.cpp)
    struct Channel;
    struct Curve {                     // KeyframedValue<float>: (time, value, interpolate to next)
        struct Key { float t, v; bool lerp; };
        std::vector<Key> keys;
        bool empty() const { return keys.empty(); }
        float at(float t, float dflt) const;
    };
    // a chore played inside another (as ChorePlan::Nested, by value): where in the outer one's time, and how much it counts
    struct InnerUse {
        std::vector<std::pair<float, float>> blocks;
        FloatKeys time, contribution;
        float length = 0, inner_length = 0;
        bool pose = false;
    };
    struct ChoreSound {
        std::string file;
        std::vector<InnerUse> way;     // (a sound of an inner chore: the way to it, the outermost first)
        std::vector<std::string> agents;   // who lists it in its chore (lower case)
        // the time and the volume in its own chore at the playing one's time t; false: that chore does not play then
        bool inner_at(float &t, float &volume) const;
        std::vector<std::pair<float, float>> blocks;
        bool loop = false;
        bool music = false;            // resource flag 4: only on the score's cues (inferred from the data)
        Curve time, contribution, pan, pitch;
        // what the time keys play of the sound (`length` s long) in the block from - to: until when it is heard, and whether
        // it goes round there (the keys go back to its start)
        void plan(float from, float to, float length, float &end, bool &rounds) const;
    };
    // out of a parsed chore file; anims: the same chore's (null: none of the chores in it); inner: the same of a chore played in it
    static std::vector<ChoreSound> make_chore_sounds(const MetaValue &chore, const ChoreAnims *anims,
                                                     const std::function<std::vector<ChoreSound>(const std::string &)> &inner);
private:
    const std::vector<ChoreSound> &chore_sounds(const std::string &chore, ScriptManager &sm);
    std::shared_ptr<std::string> file(const std::string &name, ScriptManager &sm, bool voice);   // .aud bytes
    Channel *start(const std::string &file, int controller, int key, ScriptManager &sm);
    float group_volume(uint32_t flags, ScriptManager &sm);
    void scene_audio(ScriptManager &sm);

    // GameEngine::mSceneReverb / mSceneReverbScale / mSceneMaster ... (set from the scenes)
    struct SceneAudio {
        int reverb = 0;
        float reverb_scale = 1, master = 1, voice = 1, sfx = 1, music = 1, ambient = 1;
    } scene_;
    std::unique_ptr<Reverb> reverb_;

    std::mutex mutex_;
    // (shared: the mixer holds the ones it mixes while it works without the lock)
    std::vector<std::shared_ptr<Channel>> channels_;
    std::map<std::string, std::vector<ChoreSound>> chores_;
    // the files' bytes, for the next time one is heard (null: not there): keep_file
    struct KeptFile { std::shared_ptr<std::string> bytes; uint64_t used = 0; };
    std::map<std::string, KeptFile> files_;
    uint64_t file_uses_ = 0;
    void keep_file(const std::string &name, std::shared_ptr<std::string> bytes);
    void take_loaded();            // the files read on the background thread: their channels begin
    std::map<std::string, float> lengths_;
    std::map<int, bool> seen_controllers_;
    std::map<int, float> pitch_;
};

// The sound system of a script manager (sound_system.cpp)
SoundSystem &sound_system(ScriptManager &sm);

}  // namespace tt
