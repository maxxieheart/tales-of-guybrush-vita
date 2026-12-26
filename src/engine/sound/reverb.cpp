#include "sound/reverb.h"

#include <cmath>
#include <cstring>

namespace tt {

// room, room HF, decay, decay HF ratio, reflections, reflections delay, reverb, reverb delay,
// diffusion, density, HF reference - from SoundReverbPreset::msPresets (0x5f7694)
const ReverbPreset kReverbPresets[27] = {
    {-10000, -10000,  1.00f,  1.00f,  -2602,   0.007f,    200,  0.011f,   0.00f,   0.00f,  5000.0f},   //  0 OFF
    {-1000,   -100,  1.49f,  0.83f,  -2602,   0.007f,    200,  0.011f, 100.00f, 100.00f,  5000.0f},   //  1 GENERIC
    {-1000,  -6000,  0.17f,  0.10f,  -1204,   0.001f,    207,  0.002f, 100.00f, 100.00f,  5000.0f},   //  2 PADDEDCELL
    {-1000,   -454,  0.40f,  0.83f,  -1646,   0.002f,     53,  0.003f, 100.00f, 100.00f,  5000.0f},   //  3 ROOM
    {-1000,  -1200,  1.49f,  0.54f,   -370,   0.007f,   1030,  0.011f, 100.00f,  60.00f,  5000.0f},   //  4 BATHROOM
    {-1000,  -6000,  0.50f,  0.10f,  -1376,   0.003f,  -1104,  0.004f, 100.00f, 100.00f,  5000.0f},   //  5 LIVINGROOM
    {-1000,   -300,  2.31f,  0.64f,   -711,   0.012f,     83,  0.017f, 100.00f, 100.00f,  5000.0f},   //  6 STONEROOM
    {-1000,   -476,  4.32f,  0.59f,   -789,   0.020f,   -289,  0.030f, 100.00f, 100.00f,  5000.0f},   //  7 AUDITORIUM
    {-1000,   -500,  3.92f,  0.70f,  -1230,   0.020f,     -2,  0.029f, 100.00f, 100.00f,  5000.0f},   //  8 CONCERTHALL
    {-1000,      0,  2.91f,  1.30f,   -602,   0.015f,   -302,  0.022f, 100.00f, 100.00f,  5000.0f},   //  9 CAVE
    {-1000,   -698,  7.24f,  0.33f,  -1166,   0.020f,     16,  0.030f, 100.00f, 100.00f,  5000.0f},   // 10 ARENA
    {-1000,  -1000, 10.05f,  0.23f,   -602,   0.020f,    198,  0.030f, 100.00f, 100.00f,  5000.0f},   // 11 HANGAR
    {-1000,  -4000,  0.30f,  0.10f,  -1831,   0.002f,  -1630,  0.030f, 100.00f, 100.00f,  5000.0f},   // 12 CARPETTEDHALLWAY
    {-1000,   -300,  1.49f,  0.59f,  -1219,   0.007f,    441,  0.011f, 100.00f, 100.00f,  5000.0f},   // 13 HALLWAY
    {-1000,   -237,  2.70f,  0.79f,  -1214,   0.013f,    395,  0.020f, 100.00f, 100.00f,  5000.0f},   // 14 STONECORRIDOR
    {-1000,   -270,  1.49f,  0.86f,  -1204,   0.007f,     -4,  0.011f, 100.00f, 100.00f,  5000.0f},   // 15 ALLEY
    {-1000,  -3300,  1.49f,  0.54f,  -2560,   0.162f,   -229,  0.088f,  79.00f, 100.00f,  5000.0f},   // 16 FOREST
    {-1000,   -800,  1.49f,  0.67f,  -2273,   0.007f,  -1691,  0.011f,  50.00f, 100.00f,  5000.0f},   // 17 CITY
    {-1000,  -2500,  1.49f,  0.21f,  -2780,   0.300f,  -1434,  0.100f,  27.00f, 100.00f,  5000.0f},   // 18 MOUNTAINS
    {-1000,  -1000,  1.49f,  0.83f, -10000,   0.061f,    500,  0.025f, 100.00f, 100.00f,  5000.0f},   // 19 QUARRY
    {-1000,  -2000,  1.49f,  0.50f,  -2466,   0.179f,  -1926,  0.100f,  21.00f, 100.00f,  5000.0f},   // 20 PLAIN
    {-1000,      0,  1.65f,  1.50f,  -1363,   0.008f,  -1153,  0.012f, 100.00f, 100.00f,  5000.0f},   // 21 PARKINGLOT
    {-1000,  -1000,  2.81f,  0.14f,    429,   0.014f,   1023,  0.021f,  80.00f,  60.00f,  5000.0f},   // 22 SEWERPIPE
    {-1000,  -4000,  1.49f,  0.10f,   -449,   0.007f,   1700,  0.011f, 100.00f, 100.00f,  5000.0f},   // 23 UNDERWATER
    {-1000,      0,  8.39f,  1.39f,   -115,   0.002f,    985,  0.030f, 100.00f, 100.00f,  5000.0f},   // 24 DRUGGED
    {-1000,   -400, 17.23f,  0.56f,  -1713,   0.020f,   -613,  0.030f, 100.00f, 100.00f,  5000.0f},   // 25 DIZZY
    {-1000,   -151,  7.56f,  0.91f,   -626,   0.020f,    774,  0.030f, 100.00f, 100.00f,  5000.0f},   // 26 PSYCHOTIC
};

namespace {
const int kLen[8] = {479, 557, 631, 743, 829, 937, 1033, 1151};   // the late lines (no common factor)
const int kAp1 = 113, kAp2 = 337;

float db(float mb) { return mb <= -10000.0f ? 0.0f : powf(10.0f, mb / 2000.0f); }

// the one-pole low-pass y = (1 - a) x + a y with power gain g2 at the angle whose cosine is cw
float pole(float g2, float cw) {
    if (g2 >= 0.9999f) return 0.0f;
    if (g2 < 1e-4f) g2 = 1e-4f;
    float b = 1.0f - g2 * cw, c = 1.0f - g2;
    float d = b * b - c * c;
    return (b - sqrtf(d > 0.0f ? d : 0.0f)) / c;
}
}  // namespace

Reverb::Reverb(int rate) : rate_(rate), half_(rate / 2) {}

int Reverb::frames(float seconds, int most) const {
    int n = (int)(seconds * half_ + 0.5f);
    return n < 1 ? 1 : n > most ? most : n;
}

void Reverb::set(int preset) {
    if (preset == preset_) return;
    preset_ = preset;
    const ReverbPreset &p = kReverbPresets[preset >= 0 && preset < 27 ? preset : 0];
    float room = db((float)p.room);
    on_ = p.room > -10000 && (p.reverb > -10000 || p.reflections > -10000);
    if (!on_) { early_ = late_ = 0.0f; return; }   // what is in the air dies away with the old settings
    float hf = p.hf_reference > 0.0f ? p.hf_reference : 5000.0f;
    if (hf > 0.45f * half_) hf = 0.45f * half_;
    float cw = cosf(6.2831853f * hf / half_);
    float ghf = db((float)p.room_hf);
    in_a_ = pole(ghf * ghf, cw);
    early_ = room * db((float)p.reflections) * 0.70710678f * 0.5f;   // half the power each side, four taps
    float span = p.reverb_delay > 0.005f ? p.reverb_delay : 0.005f;
    static const float sl[4] = {0.0f, 0.31f, 0.58f, 0.93f}, sr[4] = {0.09f, 0.23f, 0.71f, 0.86f};
    for (int i = 0; i < 4; i++) {
        tap_l_[i] = frames(p.reflections_delay + span * sl[i], kPre - 1);
        tap_r_[i] = frames(p.reflections_delay + span * sr[i], kPre - 1);
    }
    late_at_ = frames(p.reflections_delay + p.reverb_delay, kPre - 1);
    ap_ = 0.65f * (p.diffusion < 0.0f ? 0.0f : p.diffusion > 100.0f ? 100.0f : p.diffusion) * 0.01f;
    float t = p.decay < 0.1f ? 0.1f : p.decay > 20.0f ? 20.0f : p.decay;
    float r = p.decay_hf_ratio < 0.1f ? 0.1f : p.decay_hf_ratio > 1.0f ? 1.0f : p.decay_hf_ratio;
    float left = 0.0f;   // the power left after once round, all lines' mean
    for (int i = 0; i < kLines; i++) {
        float sec = (float)kLen[i] / half_;
        float g = powf(10.0f, -3.0f * sec / t), gh = powf(10.0f, -3.0f * sec / (t * r));
        a_[i] = pole(gh * gh / (g * g), cw);
        g_[i] = g * (1.0f - a_[i]);
        left += g * g / kLines;
    }
    late_ = room * db((float)p.reverb) * sqrtf(1.0f - left);
}

void Reverb::clear() {
    in_z_ = last_in_ = last_l_ = last_r_ = 0.0f;
    memset(pre_, 0, sizeof pre_);
    memset(ap1_, 0, sizeof ap1_);
    memset(ap2_, 0, sizeof ap2_);
    memset(line_, 0, sizeof line_);
    memset(lp_, 0, sizeof lp_);
}

void Reverb::run(const float *in, float *out, int n) {
    float top = 0.0f;
    for (int i = 0; i < n; i++) { float x = fabsf(in[i]); if (x > top) top = x; }
    if (!awake_) {
        if (top < 0.5f || !on_) return;
        awake_ = 1;
        quiet_ = 0;
    }
    uint32_t at = at_;
    float in_z = in_z_, li = last_in_, ll = last_l_, lr = last_r_, in_a = in_a_, in_b = 1.0f - in_a_, ap = ap_;
    float de = (early_ - early_now_) / (float)(n / 2), dl = (late_ - late_now_) / (float)(n / 2);
    float ge = early_now_, gl = late_now_;
    float heard = 0.0f;
    for (int i = 0; i + 1 < n; i += 2, at++) {
        float x = 0.25f * (li + in[i + 1]) + 0.5f * in[i];   // to half the rate: 1/4, 1/2, 1/4
        li = in[i + 1];
        in_z = in_b * x + in_a * in_z;
        pre_[at & (kPre - 1)] = in_z;
        ge += de;
        gl += dl;
        float l = pre_[(at - tap_l_[0]) & (kPre - 1)] - pre_[(at - tap_l_[1]) & (kPre - 1)] +
                  pre_[(at - tap_l_[2]) & (kPre - 1)] - pre_[(at - tap_l_[3]) & (kPre - 1)];
        float r = pre_[(at - tap_r_[0]) & (kPre - 1)] + pre_[(at - tap_r_[1]) & (kPre - 1)] -
                  pre_[(at - tap_r_[2]) & (kPre - 1)] - pre_[(at - tap_r_[3]) & (kPre - 1)];
        l *= ge;
        r *= ge;
        float y = pre_[(at - late_at_) & (kPre - 1)] * gl;
        float z = ap1_[(at - kAp1) & 255], w = y - ap * z;
        ap1_[at & 255] = w;
        y = z + ap * w;
        z = ap2_[(at - kAp2) & 511];
        w = y - ap * z;
        ap2_[at & 511] = w;
        y = (z + ap * w) * 0.35355339f;   // 1 / sqrt(8) into each line
        float s[kLines];
        for (int k = 0; k < kLines; k++) {
            float v = line_[(at - (uint32_t)kLen[k]) & (kLine - 1)][k];
            s[k] = lp_[k] = g_[k] * v + a_[k] * lp_[k];
        }
        l += s[0] - s[2] + s[4] - s[6];
        r += s[1] - s[3] + s[5] - s[7];
        float a0 = s[0] + s[1], a1 = s[0] - s[1], a2 = s[2] + s[3], a3 = s[2] - s[3];
        float a4 = s[4] + s[5], a5 = s[4] - s[5], a6 = s[6] + s[7], a7 = s[6] - s[7];
        float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
        float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
        float *q = line_[at & (kLine - 1)];
        const float h = 0.35355339f;   // a Hadamard matrix: the lines feed each other
        q[0] = y + h * (b0 + b4); q[1] = y + h * (b1 + b5); q[2] = y + h * (b2 + b6); q[3] = y + h * (b3 + b7);
        q[4] = y + h * (b0 - b4); q[5] = y + h * (b1 - b5); q[6] = y + h * (b2 - b6); q[7] = y + h * (b3 - b7);
        out[2 * i] += 0.5f * (ll + l);   // back to the output rate
        out[2 * i + 1] += 0.5f * (lr + r);
        out[2 * i + 2] += l;
        out[2 * i + 3] += r;
        ll = l;
        lr = r;
        float lv = fabsf(l) + fabsf(r);
        if (lv > heard) heard = lv;
    }
    at_ = at;
    in_z_ = in_z;
    last_in_ = li;
    last_l_ = ll;
    last_r_ = lr;
    early_now_ = early_;
    late_now_ = late_;
    // nothing sent and nothing heard for longer than anything can hide in the lines: asleep, empty
    if (top >= 0.5f || heard >= 0.5f) quiet_ = 0;
    else if (++quiet_ * n > rate_ / 2) {
        awake_ = 0;
        clear();
    }
}

}  // namespace tt
