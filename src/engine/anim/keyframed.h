// KeyframedValue<T> sampling (iPad KeyframedValue<float>::ComputeValue 0x432190,
// KeyframedValue<Transform>::ComputeValue).
//
// Samples are (time, tangent mode, value). Before the first key or with one key: the first value;
// after the last key: the last value. Between key i and i+1, by the tangent modes:
//   left mode 1                -> hold the left value ("stepped")
//   both modes 2               -> linear
//   otherwise Catmull-Rom (CatmullRomCurve<T>) from p0, left, right, p3 with
//     p0 = left mode 4 ("flat"): right; mode 3 ("smooth"): key i-1 (or left); else 2 left - right
//     p3 = right mode 4: left;          mode 3: key i+2 (or right);  else 2 right - left
//   at u = (t - t_i) / (t_i+1 - t_i).
// Transforms interpolate the rotation's four components and the translation, then normalise the
// rotation. A key with mbInterpolateToNextKey false holds its value.
#pragma once

#include <vector>

#include "math/vec.h"
#include "meta/meta.h"

namespace tt {

template <class T> struct KeySample {
    float time;
    int tangent;
    bool interpolate;
    T value;
};

using FloatKeys = std::vector<KeySample<float>>;
using TransformKeys = std::vector<KeySample<Transform>>;

float sample(const FloatKeys &k, float t, float dflt = 0);
Transform sample(const TransformKeys &k, float t);

// from a KeyframedValue<float> / KeyframedValue<Transform> MetaValue (its mSamples)
bool load_keys(const MetaValue &v, FloatKeys &out);
bool load_keys(const MetaValue &v, TransformKeys &out);

}  // namespace tt
