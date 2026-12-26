// The reverb of the place (FMOD's system reverb as the iPad build sets it).
//
// SoundSystem::Update 0x278840 copies SoundReverbPreset::msPresets[GameEngine::mSceneReverb]
// into FMOD::System::setReverbProperties. The table (27 x 0x80 bytes, built by a static
// initialiser at 0x3a34c) is FMOD Ex's preset list, read out of the instructions
// (tools/survey/reverb_presets.py): 0 OFF, 1 GENERIC ... 23 UNDERWATER, 24 DRUGGED, 25 DIZZY,
// 26 PSYCHOTIC. A scene picks one with "Scene Audio Reverb" (Scene::SetSceneReverb 0x32177c:
// negatives are ignored, the global starts at 0 = OFF); each channel sends to it at
// "Scene Audio Reverb Scale" (Sound::ConfigureChannel 0xe3814: Room = (1 - scale) x -10000 mB),
// music and ambience not at all.
//
// The reverberator is not FMOD's (its I3DL2 model is not ported): a small one of the usual kind
// set from the same numbers (room, high-frequency loss, decay, early reflections, late reverb,
// their delays, diffusion), so a place's echo has the right strength, start, length and colour,
// not the same waveform. Adapted from the earlier port's src/platform/sound_echo.h.
#pragma once

#include <cstdint>

namespace tt {

struct ReverbPreset {      // the I3DL2 part of FMOD_REVERB_PROPERTIES
    int room, room_hf;     // mB
    float decay, decay_hf_ratio;
    int reflections;       // mB
    float reflections_delay;
    int reverb;            // mB
    float reverb_delay, diffusion, density, hf_reference;
};
extern const ReverbPreset kReverbPresets[27];

class Reverb {
public:
    explicit Reverb(int rate);
    // the preset (an index into kReverbPresets; out of range = OFF)
    void set(int preset);
    int preset() const { return preset_; }
    // n frames (even) at the output rate: `in` the mono send, added to the stereo `out`
    void run(const float *in, float *out, int n);

private:
    static const int kPre = 8192, kLine = 2048, kLines = 8;
    int rate_, half_;
    int preset_ = -1;
    bool on_ = false;
    int awake_ = 0, quiet_ = 0;
    float in_a_ = 0, early_ = 0, late_ = 0;
    int tap_l_[4] = {}, tap_r_[4] = {}, late_at_ = 1;
    float ap_ = 0, g_[kLines] = {}, a_[kLines] = {};
    float in_z_ = 0, early_now_ = 0, late_now_ = 0;
    float pre_[kPre] = {}, ap1_[256] = {}, ap2_[512] = {};
    float line_[kLine][kLines] = {};
    float lp_[kLines] = {};
    uint32_t at_ = 0;
    float last_in_ = 0, last_l_ = 0, last_r_ = 0;
    int frames(float seconds, int most) const;
    void clear();
};

}  // namespace tt
