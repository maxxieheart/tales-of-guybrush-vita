#include "compressed_keys.h"

#include <cmath>
#include <cstring>

namespace tt {

namespace {

// CompressedTimeKeys::kMaxBounds 0x54acf4, CompressedTransformKeys::kMaxBounds 0x54ad10
const float kTimeBounds[7] = {0.1f, 1.0f / 6, 1.0f / 3, 0.5f, 2.0f / 3, 1.0f, 2.0f};
const float kTransformBounds[15] = {0.01f, 0.05f, 0.1f, 0.5f, 0.7f, 0.8f, 1.0f, 1.5f,
                                    2.0f,  3.0f,  4.0f, 5.5f, 7.0f, 8.5f, 10.0f};
// CompressedVector3Keys2::kMaxBounds 0x54ad4c
const float kVector3Bounds[15] = {0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.5f, 2.0f,
                                  2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f};

// A little-endian bit stream: bit 0 is the lowest bit of the first byte (BitBufferReadOffset).
struct Bits {
    const uint8_t *d;
    size_t n;            // bits
    size_t pos = 0;
    bool over = false;   // a read went past the end

    Bits(const uint8_t *data, size_t size) : d(data), n(size * 8) {}

    uint32_t at(size_t p, unsigned width) {
        if (width == 0) return 0;
        if (p + width > n) { over = true; return 0; }
        const size_t byte = p >> 3;
        if (width <= 25 && (byte + 4) * 8 <= n) {   // (nearly every read: four bytes at once)
            uint32_t v;
            memcpy(&v, d + byte, 4);
            return (v >> (p & 7)) & ((1u << width) - 1);
        }
        uint64_t v = 0;
        size_t first = p >> 3, last = (p + width - 1) >> 3;
        for (size_t k = first; k <= last; k++) v |= (uint64_t)d[k] << (8 * (k - first));
        v >>= p & 7;
        return (uint32_t)(width == 32 ? v : v & ((1ull << width) - 1));
    }
    uint32_t read(unsigned width) {
        uint32_t x = at(pos, width);
        pos += width;
        return x;
    }
    float read_float() {
        uint32_t u = read(32);
        float f;
        memcpy(&f, &u, 4);
        return f;
    }
};

// DecompressBounds 0x1f71d0: the top code is the maximum, 0 is 0, else value * max / mask.
float bound(uint32_t v, unsigned width, float maxb) {
    uint32_t mask = (1u << width) - 1;
    if (v == mask) return maxb;
    if (v == 0) return 0;
    float b = (float)v * maxb / (float)mask;
    return b < 0 ? 0 : b > maxb ? maxb : b;
}

// value / mask for the widths of nearly all samples (1 - 7 bits), divided once
struct Fractions {
    float f[8][128];
    Fractions() {
        for (unsigned w = 1; w < 8; w++)
            for (uint32_t v = 0; v < 128; v++) f[w][v] = (float)(v & ((1u << w) - 1)) / (float)((1u << w) - 1);
    }
};
const Fractions kFractions;

// CompressedTimeKeys::DecompressSample 0x1fd338 and the quaternion / vector versions (0x1fc1bc,
// 0x1fed48; always signed): no bits -> 0, else value / mask scaled to [0, b] or [-b, b].
float unpack(uint32_t v, unsigned width, float b, bool sign) {
    if (width == 0) return 0;
    uint32_t mask = (1u << width) - 1;
    float t = width < 8 ? kFractions.f[width][v & mask] : (float)(v & mask) / (float)mask;
    return sign ? t * (b + b) - b : t * b;
}

}  // namespace

// Header bits: 0-2 width of a block's sample size, 3-5 width - 1 of its key count, 6-9 width of
// its bound, 10-12 bound table index (7: a raw float). Blocks: 1 bit "samples change the step",
// sample size, key count, bound. Times start at -1/30 with a step of 1/30 (Initialize 0x1fd398).
bool decode_time_keys(const uint8_t *data, size_t size, int n, std::vector<float> &out, size_t *bits_used) {
    Bits b(data, size);
    unsigned w_bits = b.at(0, 3), w_count = b.at(3, 3) + 1, w_bound = b.at(6, 4), i_bound = b.at(10, 3);
    b.pos = 13;
    float cur = -1.0f / 30, step = 1.0f / 30, bnd = 0;
    unsigned bits = 0;
    uint32_t left = 1;
    bool sign = false;
    out.clear();
    out.reserve(n);
    for (int i = 0; i < n; i++) {
        if (--left == 0) {
            sign = b.read(1) != 0;
            bits = b.read(w_bits);
            left = b.read(w_count);
            if (bits) bnd = i_bound == 7 ? b.read_float() : bound(b.read(w_bound), w_bound, kTimeBounds[i_bound]);
        }
        float s = unpack(b.read(bits), bits, bnd, sign);
        step = sign ? step + s : s;
        cur += step;
        out.push_back(cur);
    }
    if (bits_used) *bits_used = b.pos;
    return !b.over;
}

namespace {

// The delta scheme shared by CompressedTransformKeys and CompressedVector3Keys2. Header fields at
// fixed bit offsets (Layout); blocks: 1 bit "samples change the step", the per-component sample
// sizes, the block's key count, the bound (when any size is not 0), the mode (2 bits, when the
// header says blocks carry one). Each key: samples in [-bound, bound]; step = samples (or
// step + samples); key = previous key + step. `fix` runs on each key (quaternion normalising).
struct Layout {
    int ncomp;
    unsigned widths_at, w_bound_at, i_bound_at, w_len_at, mode_at, block_modes_at, blocks_at;
    const float *bounds;     // kMaxBounds; index 15 = a raw float
};

// `put` gets each finished key.
template <class Fix, class Put>
bool delta_keys(const std::string &keys, const std::string &times, const Layout &L, const float *start,
                std::vector<float> &t, size_t bits_used[2], Fix fix, Put put) {
    Bits b((const uint8_t *)keys.data(), keys.size());
    int n = (int)b.at(0, 14);
    unsigned widths[7], bits[7] = {0, 0, 0, 0, 0, 0, 0};
    for (int c = 0; c < L.ncomp; c++) widths[c] = b.at(L.widths_at + 3 * c, 3);
    unsigned w_bound = b.at(L.w_bound_at, 4), i_bound = b.at(L.i_bound_at, 4), w_len = b.at(L.w_len_at, 3) + 1;
    unsigned mode = b.at(L.mode_at, 2);
    bool block_modes = b.at(L.block_modes_at, 1) != 0;
    b.pos = L.blocks_at;

    size_t time_bits = 0;
    bool ok = decode_time_keys((const uint8_t *)times.data(), times.size(), n, t, &time_bits);
    float key[7], step[7];
    for (int c = 0; c < L.ncomp; c++) { key[c] = start[c]; step[c] = 0; }
    uint32_t blen = 1, count = 0;
    bool second = false;
    float bnd = 0;
    t.resize(n);
    for (int i = 0; i < n; i++) {
        if (++count >= blen) {                       // ReadBlock
            second = b.read(1) != 0;
            bool any = false;
            for (int c = 0; c < L.ncomp; c++) any |= (bits[c] = b.read(widths[c])) != 0;
            blen = b.read(w_len);
            count = 0;
            bnd = !any ? 0 : i_bound == 15 ? b.read_float() : bound(b.read(w_bound), w_bound, L.bounds[i_bound]);
            if (block_modes) mode = b.read(2);
        }
        for (int c = 0; c < L.ncomp; c++) {
            float smp = unpack(b.read(bits[c]), bits[c], bnd, true);
            step[c] = second ? step[c] + smp : smp;
            key[c] += step[c];
        }
        fix(key);
        put(i, t[(size_t)i], key, (uint8_t)mode);
    }
    if (bits_used) { bits_used[0] = b.pos; bits_used[1] = time_bits; }
    return ok && !b.over;
}

// CompressedTransformKeys::Initialize 0x1fda08 / ReadBlock 0x1fd870: header bits 0-13 key count;
// 14-34 seven 3-bit widths (quaternion x y z w, position x y z); 35-38 bound width; 39-42 bound
// index; 43-45 block count width - 1; 46-47 mode; 48 per-block modes; blocks from 49. Start:
// Transform::kIdentity; the quaternion is normalised after each key.
const Layout kTransformLayout = {7, 14, 35, 39, 43, 46, 48, 49, kTransformBounds};
// CompressedVector3Keys2::Initialize 0x1fee2c / ReadBlock 0x1fefa4: 14/17/20 widths, 23-26 bound
// width, 27-30 bound index, 31-33 block count width - 1, 34-35 mode, 36 per-block modes, blocks
// from 37. Start: Vector3::Zero.
const Layout kVector3Layout = {3, 14, 23, 27, 31, 34, 36, 37, kVector3Bounds};

}  // namespace

const char *const kPhonemeNames[13] = {"AA", "EE", "I",  "O",  "U",       "MM",     "FV",
                                       "TH", "LL", "NN", "SH", "Default", "Neutral"};

bool decode_transform_keys(const std::string &keys, const std::string &times, std::vector<TransformKey> &out,
                           size_t bits_used[2]) {
    static const float start[7] = {0, 0, 0, 1, 0, 0, 0};
    std::vector<float> t;
    out.resize(keys.size() >= 2 ? ((uint8_t)keys[0] | (uint8_t)keys[1] << 8) & 0x3fff : 0);   // (header bits 0-13)
    bool ok = delta_keys(keys, times, kTransformLayout, start, t, bits_used, [](float *k) {
        float l = std::sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2] + k[3] * k[3]);
        if (l > 0)
            for (int c = 0; c < 4; c++) k[c] /= l;
    }, [&out](int i, float time, const float *k, uint8_t mode) {
        TransformKey &o = out[(size_t)i];
        o.time = time;
        memcpy(o.rot, k, sizeof o.rot);
        memcpy(o.pos, k + 4, sizeof o.pos);
        o.mode = mode;
    });
    return ok;
}

bool decode_vector3_keys(const std::string &keys, const std::string &times, std::vector<Vector3Key> &out,
                         size_t bits_used[2]) {
    static const float start[3] = {0, 0, 0};
    std::vector<float> t;
    out.resize(keys.size() >= 2 ? ((uint8_t)keys[0] | (uint8_t)keys[1] << 8) & 0x3fff : 0);   // (header bits 0-13)
    bool ok = delta_keys(keys, times, kVector3Layout, start, t, bits_used, [](float *) {},
                         [&out](int i, float time, const float *k, uint8_t mode) {
        Vector3Key &o = out[(size_t)i];
        o.time = time;
        memcpy(o.v, k, sizeof o.v);
        o.mode = mode;
    });
    return ok;
}

// CompressedPhonemeKeys: header bits 0-13 key count, 14/17/20/23 widths of the four sample
// sizes (fade in, hold, fade out, contribution), 26-28 block count width - 1, 29-31 width of the
// phoneme index; blocks from bit 32: the four sizes, the key count, a raw float bound. Each key:
// phoneme index, then the four samples. The times are in [0, bound] (fade in / out default to
// the bound, hold to 0), the contribution in [0, 1] (default 1).
bool decode_phoneme_keys(const std::string &keys, const std::string &times, std::vector<PhonemeKeyValue> &out,
                         size_t bits_used[2]) {
    Bits b((const uint8_t *)keys.data(), keys.size());
    int n = (int)b.at(0, 14);
    unsigned widths[4], bits[4] = {0, 0, 0, 0};
    for (int c = 0; c < 4; c++) widths[c] = b.at(14 + 3 * c, 3);
    unsigned w_len = b.at(26, 3) + 1, w_ph = b.at(29, 3);
    b.pos = 32;
    std::vector<float> t;
    size_t time_bits = 0;
    bool ok = decode_time_keys((const uint8_t *)times.data(), times.size(), n, t, &time_bits);
    uint32_t blen = 1, count = 0;
    float bnd = 0;
    out.clear();
    out.reserve(n);
    for (int i = 0; i < n; i++) {
        if (++count >= blen) {
            for (int c = 0; c < 4; c++) bits[c] = b.read(widths[c]);
            blen = b.read(w_len);
            count = 0;
            bnd = b.read_float();
        }
        PhonemeKeyValue k;
        k.time = i < (int)t.size() ? t[i] : 0;
        k.phoneme = (int)b.read(w_ph);
        uint32_t v[4];
        for (int c = 0; c < 4; c++) v[c] = b.read(bits[c]);
        k.fade_in = bits[0] ? unpack(v[0], bits[0], bnd, false) : bnd;
        k.hold = unpack(v[1], bits[1], bnd, false);
        k.fade_out = bits[2] ? unpack(v[2], bits[2], bnd, false) : bnd;
        k.contribution = bits[3] ? unpack(v[3], bits[3], 1.0f, false) : 1.0f;
        if (k.phoneme >= 13) ok = false;
        out.push_back(k);
    }
    if (bits_used) { bits_used[0] = b.pos; bits_used[1] = time_bits; }
    return ok && !b.over;
}

}  // namespace tt
