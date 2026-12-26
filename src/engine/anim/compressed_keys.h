// Telltale's bit-packed animation keys (iPad build), decoded into plain keys.
//
// CompressedTransformKeys, CompressedVector3Keys2 and CompressedPhonemeKeys values hold two
// buffers (read by meta_anim.cpp as the members "mKeys" and "mTimeKeys"): the keys and the key
// times, both little-endian bit streams of per-block quantised samples.
// Layout: docs/formats.md 2.2; Python twin: tools/formats/animkeys.py.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tt {

struct TransformKey {
    float time;
    float rot[4];        // quaternion x, y, z, w (normalised)
    float pos[3];
    uint8_t mode;        // interpolation of the segment (2 bits; Ch. 1: 1 almost everywhere)
};

struct Vector3Key {
    float time;
    float v[3];
    uint8_t mode;
};

struct PhonemeKeyValue {
    float time;
    int phoneme;         // index into kPhonemeNames
    float fade_in, hold, fade_out, contribution;
};

// CompressedPhonemeKeys::smDefaultPhonemes (0x5f4724): AA EE I O U MM FV TH LL NN SH Default Neutral
extern const char *const kPhonemeNames[13];

// CompressedTimeKeys (0x1fd3dc): the n key times. false if the buffer is too short.
bool decode_time_keys(const uint8_t *data, size_t size, int n, std::vector<float> &out,
                      size_t *bits_used = nullptr);

// CompressedTransformKeys (ReadBlock 0x1fd870, ComputeValue 0x1fdd88). false if a buffer is too
// short; bits_used (optional) = bits read from the key buffer and from the time buffer.
bool decode_transform_keys(const std::string &keys, const std::string &times,
                           std::vector<TransformKey> &out, size_t bits_used[2] = nullptr);

// CompressedVector3Keys2 (ReadBlock 0x1fefa4, ComputeValue 0x1ff2ec): the transform scheme with
// three components, starting at Vector3::Zero.
bool decode_vector3_keys(const std::string &keys, const std::string &times, std::vector<Vector3Key> &out,
                         size_t bits_used[2] = nullptr);

// CompressedPhonemeKeys (ReadBlock 0x1fbb28, ComputeValue 0x1fbc34, DecompressSample 0x1fb7b0):
// absolute keys (not deltas). false also when a phoneme index is out of the table.
bool decode_phoneme_keys(const std::string &keys, const std::string &times, std::vector<PhonemeKeyValue> &out,
                         size_t bits_used[2] = nullptr);

}  // namespace tt
